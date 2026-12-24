#include "MovieSlots.h"
#include "MovieSlotsInternal.h"
#include "../Core/Logger.h"
#include "../Core/Memory.h"

#include <windows.h>
#include <cstdio>

namespace HookCrashers::SWF::MovieSlots {
namespace {
using namespace Detail;

constexpr std::uintptr_t kConstructRva = 0x107870;
bool g_Installed = false;
char g_Failure[96] = "not installed";

const char* Text(const GameString& string) {
    if (string.length < string.inlineCapacity) return reinterpret_cast<const char*>(string.inlineText);
    if (string.length < string.heapCapacity) return reinterpret_cast<const char*>(string.heap);
    return reinterpret_cast<const char*>(&string);
}

void* __fastcall Construct(void* manager, void*) {
    using ConstructFn = void*(__thiscall*)(void*);
    // The game initializes its 20 slots; the others start the same way, free.
    void* result = reinterpret_cast<ConstructFn>(Core::Memory::Va(kConstructRva))(manager);
    for (std::uint32_t i = kFirstExtra; i <= kSink; ++i) {
        Slot* slot = SlotAt(manager, i);
        std::memset(slot, 0, sizeof(*slot));
        slot->name.inlineText = reinterpret_cast<std::uint32_t>(slot->name.text);
        slot->name.inlineCapacity = sizeof(slot->name.text);
    }
    return result;
}

// Replaces the game's search by name (an empty name finds a free slot).
int __fastcall Find(void* manager, void*, const GameString* name) {
    const char* text = Text(*name);
    for (std::uint32_t i = 0; i < kEnd; i = Next(i)) {
        const GameString& candidate = SlotAt(manager, i)->name;
        if (candidate.length == name->length &&
            (name->length <= 0 || std::memcmp(Text(candidate), text, name->length) == 0)) {
            return static_cast<int>(i);
        }
    }
    if (name->length > 0) return -1;
    Core::Logger::Error("All %u SWF slots are in use: a movie will not load", kNativeSlots + kExtraSlots);
    return static_cast<int>(kSink);
}
} // namespace

bool Install() {
    if (g_Installed) return true;
    const auto base = static_cast<std::uint32_t>(Core::Memory::GameBase());
    auto* cave = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!cave) {
        std::snprintf(g_Failure, sizeof(g_Failure), "no memory for the code");
        return false;
    }
    Bytes code;
    const auto patches = BuildPatches(base, reinterpret_cast<std::uint32_t>(cave),
                                      reinterpret_cast<std::uint32_t>(&Construct),
                                      reinterpret_cast<std::uint32_t>(&Find), code);
    for (const auto& patch : patches) {
        if (std::memcmp(reinterpret_cast<const void*>(base + patch.rva), patch.expected.data(), patch.expected.size())) {
            std::snprintf(g_Failure, sizeof(g_Failure), "the game code at 0x%X was changed by another mod", patch.rva);
            VirtualFree(cave, 0, MEM_RELEASE);
            return false;
        }
    }
    std::memcpy(cave, code.data(), code.size());
    DWORD oldProtect = 0;
    if (!VirtualProtect(cave, 0x1000, PAGE_EXECUTE_READ, &oldProtect)) {
        std::snprintf(g_Failure, sizeof(g_Failure), "the code could not be made executable");
        VirtualFree(cave, 0, MEM_RELEASE);
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), cave, code.size());
    for (std::size_t i = 0; i < patches.size(); ++i) {
        if (Core::Memory::WriteBytes(patches[i].rva, patches[i].replacement)) continue;
        while (i-- > 0) Core::Memory::WriteBytes(patches[i].rva, patches[i].expected);
        std::snprintf(g_Failure, sizeof(g_Failure), "the game code could not be written");
        return false; // The cave stays: nothing proves the rollback worked.
    }
    g_Installed = true;
    return true;
}

bool IsInstalled() { return g_Installed; }
const char* FailureReason() { return g_Failure; }

} // namespace HookCrashers::SWF::MovieSlots
