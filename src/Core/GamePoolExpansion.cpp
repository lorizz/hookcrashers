#include "GamePoolExpansion.h"
#include "GamePoolExpansionInternal.h"
#include "FileMemory.h"
#include "SmallBlocks.h"
#include "TexturePages.h"
#include "Logger.h"
#include "Memory.h"
#include <atomic>
#include <detours.h>
#include <tlhelp32.h>
#include <vector>

namespace HookCrashers::Core::GamePoolExpansion {
namespace {
using namespace Detail;
constexpr std::uintptr_t kAllocateRva = 0xDFE70;
constexpr std::uintptr_t kFreeRva = 0xDFF70;
constexpr std::uintptr_t kResetRva = 0xDFDF0;
constexpr std::uintptr_t kMakeFileRoomRva = 0xC9150;
constexpr std::uintptr_t kCreateTextureRva = 0xF8C90;
constexpr std::uintptr_t kFileManagerRva = 0x391298; // The pool of the open files is at +0x88.
using MakeFileRoomFn = bool(__thiscall*)(void*, std::uint32_t, int);
// Returns `result`: first dword 0 on success, 1 on failure.
struct TextureDescription { std::uint32_t unknown[4]; std::uint32_t width; std::uint32_t height; std::uint32_t format; };
using CreateTextureFn = std::uint32_t*(__fastcall*)(std::uint32_t* result, const TextureDescription* description);
MakeFileRoomFn g_MakeFileRoom = nullptr;
CreateTextureFn g_CreateTexture = nullptr;
FileMemory g_FileMemory;
SmallBlocks<> g_SmallBlocks;
bool g_FileHooks = false; // File memory and texture hooks: optional, the pool works without.
Functions g_Functions;
bool g_Installed = false;

void ReportGrowth(GrowthResult result, std::uint32_t requested, std::uint32_t capacity, std::uint32_t budget) {
    if (result == GrowthResult::Added) {
        const auto freeMiB = FreeAddressMiB();
        Logger::Info("Game pool expanded: request=%u capacityMiB=%u budgetMiB=%u freeAddressMiB=%u",
                     requested, capacity >> 20, budget >> 20, freeMiB);
        if (freeMiB < kLowAddressMiB) {
            Logger::Warn("Only %u MiB of the game's 4 GiB address space are free: textures may fail to load. "
                         "Lower the texture quality or the memory reserved by other mods", freeMiB);
        }
    } else {
        const DWORD error = result == GrowthResult::ReserveFailed ? GetLastError() : 0;
        Logger::Error("Game pool growth failed: reason=%u request=%u capacityMiB=%u budgetMiB=%u freeAddressMiB=%u gle=%lu",
                      static_cast<unsigned>(result), requested, capacity >> 20, budget >> 20, FreeAddressMiB(), error);
        if (result == GrowthResult::BudgetReached && (budget >> 20) < kMaxBudgetMiB) {
            Logger::Error("The game needs more memory than game_pool_mib allows: raise it (up to %u) in '%s\\HookCrashers.yaml'",
                          kMaxBudgetMiB, Logger::ModuleDirectory().c_str());
        }
    }
}
Expansion g_Expansion(&g_Functions, ReportGrowth);

bool IsMainPool(Pool* pool) {
    return *reinterpret_cast<std::uint8_t*>(Memory::Va(0x360EE1)) != 0 &&
           pool == *reinterpret_cast<Pool**>(Memory::Va(0x361138)) &&
           pool && pool->capacity == 0x24000000 && pool->alignment == 32;
}

bool IsFilePool(const Pool* pool) {
    if (!g_FileHooks) return false;
    const auto* manager = *reinterpret_cast<std::uint8_t**>(Memory::Va(kFileManagerRva));
    return manager && pool && pool == *reinterpret_cast<Pool* const*>(manager + 0x88);
}

void* __fastcall HookAllocate(Pool* pool, void*, int size) {
    if (void* page = TexturePages::TakePageMemory(size)) return page;
    const bool mainPool = IsMainPool(pool);
    if (mainPool) {
        if (void* block = g_SmallBlocks.Allocate(size)) return block;
    }
    void* result = g_Expansion.Allocate(pool, size, mainPool);
    if (result || !IsFilePool(pool)) return result;
    bool peak = false;
    result = g_FileMemory.Allocate(size, peak);
    if (!result) {
        Logger::Error("No memory for a file of %d bytes: freeAddressMiB=%u", size, FreeAddressMiB());
    } else if (peak) {
        Logger::Info("Files outside the game's 16 MiB: %u KiB, freeAddressMiB=%u", g_FileMemory.Bytes() >> 10, FreeAddressMiB());
    }
    return result;
}
void __fastcall HookFree(Pool* pool, void*, void* allocation) {
    if (g_SmallBlocks.Free(allocation)) return;
    if (!g_Expansion.Free(allocation) && !g_FileMemory.Free(allocation)) g_Functions.free(pool, allocation);
}
// The game asks for room in the file pool before it opens a file, and gives up
// (then retries forever) without it. It first drops the files nobody uses.
bool __fastcall HookMakeFileRoom(void* manager, void*, std::uint32_t size, int unused) {
    return g_MakeFileRoom(manager, size, unused) || g_FileMemory.Fits(size);
}
std::uint32_t* __fastcall HookCreateTexture(std::uint32_t* result, const TextureDescription* description) {
    g_Expansion.ReleaseIfLow();
    std::uint32_t* returned = g_CreateTexture(result, description);
    static LONG failures = 0;
    if (returned && *returned != 0 && InterlockedIncrement(&failures) <= 10) {
        Logger::Error("Direct3D could not create a texture: %ux%u format=%u freeAddressMiB=%u extraPoolMiB=%u filesKiB=%u",
                      description->width, description->height, description->format, FreeAddressMiB(),
                      g_Expansion.ExtraBytes() >> 20, g_FileMemory.Bytes() >> 10);
    }
    return returned;
}
void __fastcall HookReset(Pool* pool) {
    if (IsMainPool(pool)) g_SmallBlocks.Reset();
    g_Expansion.Reset(pool);
}

bool VerifiedNativeCode() {
    const std::uint8_t allocate[] {0x55,0x8B,0xEC,0x83,0xEC,0x0C,0x53,0x56,0x8B,0xF1,0xBB,0x01,0,0,0,0x33,0xC9,0x89,0x75,0xFC,0x57,0x89,0x4D,0xF4};
    const std::uint8_t free[] {0x55,0x8B,0xEC,0x8B,0x55,0x08,0x57,0x8B,0xF9,0x3B,0x57,0x08,0x0F,0x86,0xD7,0,0,0,0x3B,0x57,0x0C,0x0F,0x83,0xCE};
    const std::uint8_t reset[] {0x57,0x8B,0xF9,0x8B,0x47,0x08,0x85,0xC0,0x74,0x71,0x89,0x47,0x10,0xC7,0x40,0x0C,0,0,0,0,0x8B,0x47,0x10,0x56};
    return std::memcmp(reinterpret_cast<void*>(Memory::Va(kAllocateRva)), allocate, sizeof(allocate)) == 0 &&
           std::memcmp(reinterpret_cast<void*>(Memory::Va(kFreeRva)), free, sizeof(free)) == 0 &&
           std::memcmp(reinterpret_cast<void*>(Memory::Va(kResetRva)), reset, sizeof(reset)) == 0;
}

bool VerifiedFileCode() {
    const std::uint8_t makeFileRoom[] {0x55,0x8B,0xEC,0x51,0x53,0x8B,0xD9,0x56,0x57,0x8D,0x83,0xE0,0x38,0,0,0x50};
    const std::uint8_t createTexture[] {0x55,0x8B,0xEC,0x81,0xEC,0x14,0x01,0,0,0xA1};
    return std::memcmp(reinterpret_cast<void*>(Memory::Va(kMakeFileRoomRva)), makeFileRoom, sizeof(makeFileRoom)) == 0 &&
           std::memcmp(reinterpret_cast<void*>(Memory::Va(kCreateTextureRva)), createTexture, sizeof(createTexture)) == 0;
}

}

// Allocator code may already be in use by worker threads. Enlist them all so
// Detours can relocate any instruction pointers inside the overwritten bytes.
bool EnlistThreads(std::vector<HANDLE>& handles) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    THREADENTRY32 entry {sizeof(entry)};
    bool ok = true;
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == GetCurrentThreadId()) continue;
            HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_QUERY_INFORMATION,
                                       FALSE, entry.th32ThreadID);
            if (!thread) { ok = false; break; }
            handles.push_back(thread);
        } while (Thread32Next(snapshot, &entry));
    } else ok = false;
    CloseHandle(snapshot);
    // Build the handle vector before suspending any thread (no vector growth
    // while another thread might be suspended inside the CRT allocator).
    if (ok) for (HANDLE thread : handles) {
        if (DetourUpdateThread(thread) != NO_ERROR) { ok = false; break; }
    }
    return ok;
}

bool Install(std::uint32_t budgetMiB) {
    if (g_Installed) return true;
    if (budgetMiB == 0 || budgetMiB == kOriginalMiB) {
        Logger::Info("Game pool expansion disabled; retaining 576 MiB");
        return true;
    }
    if (budgetMiB < kOriginalMiB || budgetMiB > kMaxBudgetMiB || !VerifiedNativeCode()) {
        Logger::Error("Game pool expansion refused: invalid budget or unsupported allocator instructions");
        return false;
    }
    static_assert(kArenaCount * kArenaMiB >= kMaxBudgetMiB - kOriginalMiB, "not enough arenas for the largest budget");
    g_Expansion.Configure(budgetMiB * 1024u * 1024u);
    g_Functions.allocate = reinterpret_cast<AllocateFn>(Memory::Va(kAllocateRva));
    g_Functions.free = reinterpret_cast<FreeFn>(Memory::Va(kFreeRva));
    g_Functions.reset = reinterpret_cast<ResetFn>(Memory::Va(kResetRva));
    g_MakeFileRoom = reinterpret_cast<MakeFileRoomFn>(Memory::Va(kMakeFileRoomRva));
    g_CreateTexture = reinterpret_cast<CreateTextureFn>(Memory::Va(kCreateTextureRva));
    const bool fileHooks = VerifiedFileCode();
    if (!fileHooks) Logger::Warn("File memory stays at the game's 16 MiB: its code was changed by another mod");
    HMODULE pinned = nullptr;
    // Overflow allocations and their hooks must remain available until exit.
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCSTR>(&Install), &pinned)) return false;
    if (DetourTransactionBegin() != NO_ERROR) return false;
    std::vector<HANDLE> threads;
    bool ok = DetourAttach(reinterpret_cast<PVOID*>(&g_Functions.allocate), reinterpret_cast<PVOID>(HookAllocate)) == NO_ERROR;
    if (ok) ok = DetourAttach(reinterpret_cast<PVOID*>(&g_Functions.free), reinterpret_cast<PVOID>(HookFree)) == NO_ERROR;
    if (ok) ok = DetourAttach(reinterpret_cast<PVOID*>(&g_Functions.reset), reinterpret_cast<PVOID>(HookReset)) == NO_ERROR;
    if (ok && fileHooks) ok = DetourAttach(reinterpret_cast<PVOID*>(&g_MakeFileRoom), reinterpret_cast<PVOID>(HookMakeFileRoom)) == NO_ERROR;
    if (ok && fileHooks) ok = DetourAttach(reinterpret_cast<PVOID*>(&g_CreateTexture), reinterpret_cast<PVOID>(HookCreateTexture)) == NO_ERROR;
    if (ok) ok = EnlistThreads(threads);
    const LONG result = ok ? DetourTransactionCommit() : DetourTransactionAbort();
    for (HANDLE thread : threads) CloseHandle(thread);
    g_Installed = ok && result == NO_ERROR;
    g_FileHooks = g_Installed && fileHooks;
    Logger::Info("Game pool expansion install=%d originalMiB=576 budgetMiB=%u", g_Installed ? 1 : 0, budgetMiB);
    return g_Installed;
}

bool IsInstalled() { return g_Installed; }

void LogUsage(std::uint32_t texturePageMiB) {
    static std::atomic<ULONGLONG> last {0};
    const ULONGLONG now = GetTickCount64();
    ULONGLONG previous = last.load();
    if (!g_Installed || (previous && now - previous < 10000) || !last.compare_exchange_strong(previous, now)) return;
    const Pool* pool = *reinterpret_cast<Pool**>(Memory::Va(0x361138));
    if (!pool) return;
    Logger::Info("Memory in use: poolMiB=%u extraPoolMiB=%u smallBlocksMiB=%u filesMiB=%u texturePagesMiB=%u (outside the 4 GiB) freeAddressMiB=%u",
                 UsedBytes(*pool) >> 20, g_Expansion.ExtraUsedBytes() >> 20, g_SmallBlocks.Bytes() >> 20,
                 g_FileMemory.Bytes() >> 20, texturePageMiB, FreeAddressMiB());
}

void Shutdown() {
    if (!g_Installed) return;
    // The module is pinned; this runs at process shutdown. Windows reclaims
    // any remaining arenas. Do not invalidate live buffers during DLL teardown.
    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    DetourDetach(reinterpret_cast<PVOID*>(&g_Functions.allocate), reinterpret_cast<PVOID>(HookAllocate));
    DetourDetach(reinterpret_cast<PVOID*>(&g_Functions.free), reinterpret_cast<PVOID>(HookFree));
    DetourDetach(reinterpret_cast<PVOID*>(&g_Functions.reset), reinterpret_cast<PVOID>(HookReset));
    if (g_FileHooks) DetourDetach(reinterpret_cast<PVOID*>(&g_MakeFileRoom), reinterpret_cast<PVOID>(HookMakeFileRoom));
    if (g_FileHooks) DetourDetach(reinterpret_cast<PVOID*>(&g_CreateTexture), reinterpret_cast<PVOID>(HookCreateTexture));
    if (DetourTransactionCommit() == NO_ERROR) g_Installed = g_FileHooks = false;
}
}
