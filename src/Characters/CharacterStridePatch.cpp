#include "CharacterStridePatch.h"

#include "StridePatchCode.h"
#include "../Core/Logger.h"
#include "../Core/Memory.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace HookCrashers::Characters::StridePatch {
namespace {

using Bytes = std::vector<std::uint8_t>;

// `index * 0x30` written as `lea r,[i+2*i] ... shl r,4` (13 sites). Each entry is
// the RVA of the lea and the length up to and including the shl.
struct LeaShlSite {
    std::uintptr_t rva;
    std::size_t length;
};
constexpr LeaShlSite kLeaShlSites[] = {
    {0x0C073E, 12}, // CC_IsWorkshopCharacterAvailableForSession: level (+0x11, index-1)
    {0x0C8158, 10}, // arena results: +0x6A
    {0x0C81F9, 12}, // arena results: +0x66
    {0x12FD88, 6},  // level (+0x41)
    {0x1307D3, 13}, // arena wins (+0x5E)
    {0x130946, 15}, // +0x66
    {0x130A36, 15}, // +0x6A
    {0x14AB02, 11}, // unlock (+0x40)
    {0x14AC39, 10}, // unlock (+0x40)
    {0x14AFBF, 6},  // relics (+0x53)
    {0x14C4C4, 6},  // weapon (+0x46)
    {0x14CBE2, 11}, // unlock (+0x40)
    {0x14CE71, 11}, // unlock (+0x40)
};

constexpr std::uintptr_t kArenaARva = 0x1308A6;   // 15 bytes
constexpr std::uintptr_t kArenaBRva = 0x0C80AE;   // 26 bytes

// Loops and reads that need more bytes than the original: rewritten in a code
// cave reached by a jmp.
constexpr std::uintptr_t kSanitizeStepRva = 0x12EE2F; // add edi,0x30 ; cmp edi,0x821  (then jb)
const Bytes kSanitizeStep {0x83, 0xC7, 0x30, 0x81, 0xFF, 0x21, 0x08, 0x00, 0x00};
constexpr std::uintptr_t kDlcStepRva = 0x130711;      // add edx,0x30 ; sub ecx,1 ; mov [ebp-4],ecx  (then jne)
const Bytes kDlcStep {0x83, 0xC2, 0x30, 0x83, 0xE9, 0x01, 0x89, 0x4D, 0xFC};
constexpr std::uintptr_t kUnlockReadRva = 0x0F0C35;   // lea eax,[esi+2*esi]; add eax,eax; pop esi; movzx eax,[edi+8*eax+0x40]
const Bytes kUnlockRead {0x8D, 0x04, 0x76, 0x03, 0xC0, 0x5E, 0x0F, 0xB6, 0x44, 0xC7, 0x40};

// CC_CreateDefaultSave: clears the unlock byte of 42 records, then unlocks the
// four starting knights, both stepping 0x30.
constexpr std::uintptr_t kDefaultClearStepRva = 0x12F268;  // add esi,0x30 ; cmp di,0x2a  (then jb)
const Bytes kDefaultClearStep {0x83, 0xC6, 0x30, 0x66, 0x83, 0xFF, 0x2A};
constexpr std::uintptr_t kDefaultUnlockStepRva = 0x12F2A0; // add edx,0x30 ; sub esi,1  (then jne)
const Bytes kDefaultUnlockStep {0x83, 0xC2, 0x30, 0x83, 0xEE, 0x01};

// Absolute record offsets in the DLC unlock mirror (FUN_00230640).
constexpr std::uintptr_t kDlcPainterCmpRva = 0x1306B3; // cmp eax,0x610 (record 31)
constexpr std::uintptr_t kDlcPainterSeekRva = 0x1306BC; // mov [esi+0xc],0x610
constexpr std::uintptr_t kDlcWorkshopRva = 0x1306DF;   // mov edx,0x640 (first workshop record)

struct Write {
    std::uintptr_t rva;
    Bytes original;
    Bytes replacement;
};

Layout g_applied;
bool g_done = false;
std::uint8_t* g_caves = nullptr;
std::size_t g_caveUsed = 0;

Bytes ReadBytes(std::uintptr_t rva, std::size_t size) {
    const auto* at = reinterpret_cast<const std::uint8_t*>(Core::Memory::Va(rva));
    return Bytes(at, at + size);
}

Bytes U32(std::uint32_t value) {
    return {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8),
            static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 24)};
}

// Copies `code` + `jmp back` into executable memory and returns the jmp that
// replaces `length` bytes at `rva` (padded with nops).
bool BuildCave(std::uintptr_t rva, std::size_t length, std::uintptr_t backRva, Bytes code, Bytes& patch) {
    if (!g_caves) {
        g_caves = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_caves) return false;
    }
    auto* cave = g_caves + g_caveUsed;
    const auto caveAddress = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(cave));
    const Bytes back = StrideCode::JmpRel32(caveAddress + static_cast<std::uint32_t>(code.size()),
                                            static_cast<std::uint32_t>(Core::Memory::Va(backRva)));
    code.insert(code.end(), back.begin(), back.end());
    if (g_caveUsed + code.size() > 4096) return false;
    std::memcpy(cave, code.data(), code.size());
    FlushInstructionCache(GetCurrentProcess(), cave, code.size());
    g_caveUsed += (code.size() + 15) & ~std::size_t {15};

    patch = StrideCode::JmpRel32(static_cast<std::uint32_t>(Core::Memory::Va(rva)), caveAddress);
    patch.resize(length, 0x90);
    return true;
}

} // namespace

bool Apply(const Layout& layout) {
    if (layout.recordCount > 0xFFFF) {
        Core::Logger::Error("Character stride: %u records do not fit the 16-bit loop counter", layout.recordCount);
        return false;
    }
    if (g_done) {
        if (std::memcmp(&g_applied, &layout, sizeof(Layout)) == 0) return true;
        Core::Logger::Error("Character stride: already patched for record 0x%X; refusing 0x%X",
                            g_applied.stride, layout.stride);
        return false;
    }
    const std::uint32_t s = layout.stride;
    std::vector<Write> writes;
    bool ok = true;
    Bytes defaultClearOriginal;

    // Record-relative offsets that are absolute in the DLC unlock mirror.
    // (Also corrects the workshop range when addon characters exist.)
    const std::uint32_t painter = 0x40 + 31 * s;
    const std::uint32_t workshop = 0x40 + layout.firstWorkshopIndex * s;
    writes.push_back({kDlcPainterCmpRva, U32(0x610), U32(painter)});
    writes.push_back({kDlcPainterSeekRva, U32(0x610), U32(painter)});
    writes.push_back({kDlcWorkshopRva, U32(0x640), U32(workshop)});

    if (s != 0x30) {
        for (const LeaShlSite& site : kLeaShlSites) {
            const Bytes original = ReadBytes(site.rva, site.length);
            const Bytes replacement = StrideCode::RewriteLeaShl(original, s);
            if (replacement.empty()) {
                Core::Logger::Error("Character stride: unexpected code at rva=0x%06X", static_cast<unsigned>(site.rva));
                ok = false;
                continue;
            }
            writes.push_back({site.rva, original, replacement});
        }
        const Bytes arenaA = ReadBytes(kArenaARva, 15), arenaB = ReadBytes(kArenaBRva, 26);
        const Bytes newA = StrideCode::RewriteArenaA(arenaA, s), newB = StrideCode::RewriteArenaB(arenaB, s);
        if (newA.empty() || newB.empty()) {
            Core::Logger::Error("Character stride: unexpected arena code");
            ok = false;
        }
        writes.push_back({kArenaARva, arenaA, newA});
        writes.push_back({kArenaBRva, arenaB, newB});

        for (const auto& [rva, expected] : {std::pair<std::uintptr_t, const Bytes*> {kSanitizeStepRva, &kSanitizeStep},
                                            {kDlcStepRva, &kDlcStep},
                                            {kDefaultUnlockStepRva, &kDefaultUnlockStep},
                                            {kUnlockReadRva, &kUnlockRead}}) {
            if (ReadBytes(rva, expected->size()) != *expected) {
                Core::Logger::Error("Character stride: unexpected code at rva=0x%06X", static_cast<unsigned>(rva));
                ok = false;
            }
        }
        // The last byte (cmp di,count) may hold a count written by an earlier install, so only the
        // first six bytes are fixed; the cave uses layout.recordCount.
        defaultClearOriginal = ReadBytes(kDefaultClearStepRva, kDefaultClearStep.size());
        if (!std::equal(kDefaultClearStep.begin(), kDefaultClearStep.end() - 1, defaultClearOriginal.begin())) {
            Core::Logger::Error("Character stride: unexpected code at rva=0x%06X", static_cast<unsigned>(kDefaultClearStepRva));
            ok = false;
        }
    }
    for (const Write& write : writes) {
        if (ReadBytes(write.rva, write.original.size()) != write.original) {
            Core::Logger::Error("Character stride: unexpected bytes at rva=0x%06X", static_cast<unsigned>(write.rva));
            ok = false;
        }
    }
    if (!ok) {
        Core::Logger::Error("Character stride: game code does not match the supported build; nothing patched");
        return false;
    }

    if (s != 0x30) {
        Bytes patch;
        // add edi,stride ; cmp edi,end  -> back to the jb
        Bytes sanitize {0x81, 0xC7};
        for (auto b : U32(s)) sanitize.push_back(b);
        sanitize.insert(sanitize.end(), {0x81, 0xFF});
        for (auto b : U32(layout.sanitizeEnd)) sanitize.push_back(b);
        if (!BuildCave(kSanitizeStepRva, kSanitizeStep.size(), kSanitizeStepRva + 9, sanitize, patch)) return false;
        writes.push_back({kSanitizeStepRva, kSanitizeStep, patch});

        // add edx,stride ; sub ecx,1 ; mov [ebp-4],ecx  -> back to the jne
        Bytes dlc {0x81, 0xC2};
        for (auto b : U32(s)) dlc.push_back(b);
        dlc.insert(dlc.end(), {0x83, 0xE9, 0x01, 0x89, 0x4D, 0xFC});
        if (!BuildCave(kDlcStepRva, kDlcStep.size(), kDlcStepRva + 9, dlc, patch)) return false;
        writes.push_back({kDlcStepRva, kDlcStep, patch});

        // add esi,stride ; cmp di,count (imm16: the count passes 127 with 86 addons) -> back to the jb
        Bytes clear {0x81, 0xC6};
        for (auto b : U32(s)) clear.push_back(b);
        clear.insert(clear.end(), {0x66, 0x81, 0xFF, static_cast<std::uint8_t>(layout.recordCount),
                                   static_cast<std::uint8_t>(layout.recordCount >> 8)});
        if (!BuildCave(kDefaultClearStepRva, kDefaultClearStep.size(), kDefaultClearStepRva + 7, clear, patch)) return false;
        writes.push_back({kDefaultClearStepRva, defaultClearOriginal, patch});

        // add edx,stride ; sub esi,1  -> back to the jne
        Bytes unlockKnights {0x81, 0xC2};
        for (auto b : U32(s)) unlockKnights.push_back(b);
        unlockKnights.insert(unlockKnights.end(), {0x83, 0xEE, 0x01});
        if (!BuildCave(kDefaultUnlockStepRva, kDefaultUnlockStep.size(), kDefaultUnlockStepRva + 6, unlockKnights, patch)) {
            return false;
        }
        writes.push_back({kDefaultUnlockStepRva, kDefaultUnlockStep, patch});

        // imul eax,esi,stride ; pop esi ; movzx eax,byte [edi+eax+0x40]  -> back to shr eax,7
        Bytes unlock = StrideCode::ImulImm32(StrideCode::Eax, StrideCode::Esi, s);
        unlock.insert(unlock.end(), {0x5E, 0x0F, 0xB6, 0x44, 0x07, 0x40});
        if (!BuildCave(kUnlockReadRva, kUnlockRead.size(), kUnlockReadRva + 11, unlock, patch)) return false;
        writes.push_back({kUnlockReadRva, kUnlockRead, patch});
    }

    for (const Write& write : writes) {
        if (write.original == write.replacement) continue;
        ok = Core::Memory::WriteBytes(write.rva, write.replacement) && ok;
    }
    g_applied = layout;
    g_done = ok;
    Core::Logger::Info("Character stride: record 0x%X bytes, %u code sites patched (result=%d)",
                       s, static_cast<unsigned>(writes.size()), ok ? 1 : 0);
    return ok;
}

} // namespace HookCrashers::Characters::StridePatch
