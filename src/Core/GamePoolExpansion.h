#pragma once
#include <cstdint>
#include <vector>

namespace HookCrashers::Core::GamePoolExpansion {
// Total budget: the game's own pool plus the overflow arenas. The process is
// 32-bit (large address aware: 4 GiB on 64-bit Windows); the rest is left to
// the executable, Direct3D and the driver.
constexpr std::uint32_t kOriginalMiB = 576;
constexpr std::uint32_t kMaxBudgetMiB = 3072;

bool Install(std::uint32_t budgetMiB);
bool IsInstalled(); // False also when game_pool_mib disables it.
void Shutdown();
// One line with the memory in use, at most every 10 seconds. If it keeps growing
// when the same levels are played again, something leaks.
void LogUsage(std::uint32_t texturePageMiB);

// For hooks on code that may be running: adds every other thread to the current
// Detours transaction. The caller closes the handles after the commit.
bool EnlistThreads(std::vector<void*>& handles);
}
