#pragma once

// Character-ID comparisons that the game encodes with a sign-extended 8-bit
// immediate (`cmp esi,0x49`, `lea eax,[esi-0x20]`, `push 0x49`, ...). They hold
// -128..127, so past 54 addons the last network id (73 + addons) no longer fits.
// A site whose new value does not fit is moved to a code cave and rewritten with
// a full-width immediate; the instructions after it that the 5-byte jmp covers
// are relocated (short branches become rel32). Platform independent, unit tested.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace HookCrashers::Characters::ImmediateWidening {

using Bytes = std::vector<std::uint8_t>;

struct Site {
    std::uintptr_t immRva;              // byte the in-place patch writes (the imm8 / disp8)
    std::uintptr_t rva;                 // first instruction of the region the jmp replaces
    std::vector<std::uint8_t> lengths;  // instruction lengths in the region (first = the imm8 one)
    Bytes original;                     // region bytes in castle.exe 0x6A4D42BF
};

// Every 1-byte character-range constant CharacterExpansion patches. No branch or
// jump-table entry of the supported build lands inside a region (checked offline
// against the whole .text and every dword of the image).
const std::vector<Site>& Sites();
const Site* FindSite(std::uintptr_t immRva);

// The value an imm8 can hold for the instruction at the start of `region`.
bool FitsImm8(std::int32_t value);
// The value the widened instruction can hold (imm16 with a 0x66 prefix).
bool FitsWide(const Bytes& firstInstruction, std::int32_t value);

// The first instruction of `region` with `value` as imm32 (imm16 with 0x66):
// [66] 83 /r ib -> [66] 81 /r iw/id, 8D mod=01 disp8 -> mod=10 disp32, 6A ib -> 68 id.
// Empty when the instruction is none of these.
Bytes Widen(const Bytes& instruction, std::int32_t value);

// Cave code for `site` with `value`, placed at `caveVa`, for the region at
// `siteVa`: widened instruction, the rest of the region relocated, jmp back to
// siteVa + region size. Empty when the region holds an instruction that cannot
// be relocated.
Bytes BuildCave(const Site& site, std::int32_t value, std::uint32_t siteVa, std::uint32_t caveVa);

} // namespace HookCrashers::Characters::ImmediateWidening
