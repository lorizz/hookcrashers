#pragma once

#include <cstdint>

// Makes castle.exe 0x6A4D42BF use a character record of `stride` bytes instead
// of 0x30 (see re-archive/analysis/character-stride.md). Every site is checked
// against the supported build first; on any mismatch nothing is written.
namespace HookCrashers::Characters::StridePatch {

struct Layout {
    std::uint32_t stride = 0x30;            // bytes per character record
    std::uint32_t sanitizeEnd = 0x821;      // CC_SanitizeCharacterSaveSlots loop end (keybinds + 1)
    std::uint32_t firstWorkshopIndex = 32;  // record index of the first workshop character
    std::uint32_t recordCount = 42;         // records CC_CreateDefaultSave clears (base + workshop)
};

// Idempotent: a second call with the same layout is a no-op.
bool Apply(const Layout& layout);

} // namespace HookCrashers::Characters::StridePatch
