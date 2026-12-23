#pragma once
#include <cstdint>

namespace HookCrashers::Core::GamePoolExpansion {
// Total budget: the game's own pool plus the overflow arenas. The process is
// 32-bit (large address aware: 4 GiB on 64-bit Windows); the rest is left to
// the executable, Direct3D and the driver.
constexpr std::uint32_t kOriginalMiB = 576;
constexpr std::uint32_t kMaxBudgetMiB = 3072;

bool Install(std::uint32_t budgetMiB);
void Shutdown();
}
