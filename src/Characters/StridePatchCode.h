#pragma once

// x86 code builders for the character record stride patches (platform
// independent, unit tested). See re-archive/analysis/character-stride.md.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace HookCrashers::Characters::StrideCode {

enum Reg : std::uint8_t { Eax = 0, Ecx, Edx, Ebx, Esp, Ebp, Esi, Edi };

// `imul dst, src, imm32` (6 bytes).
std::vector<std::uint8_t> ImulImm32(Reg dst, Reg src, std::uint32_t value);
// `jmp rel32` from `from` (address of the jmp) to `to` (5 bytes).
std::vector<std::uint8_t> JmpRel32(std::uint32_t from, std::uint32_t to);

// Site `lea dst,[src+2*src] ; <middle> ; shl dst,4` (index * 0x30). Returns the
// same number of bytes: `imul dst,src,stride ; <middle> ; nop...`, or an empty
// vector when `original` is not that shape. `middle` must not read `dst`
// (checked by the caller's table, not here).
std::vector<std::uint8_t> RewriteLeaShl(const std::vector<std::uint8_t>& original, std::uint32_t stride);

// Arena wins: `lea edx,[edx+2*edx]; push ebx; push esi; lea eax,[eax+8*edx];
// lea edx,[2*eax+0x5E]` (RVA 0x1308A6) -> edx = i*stride + 2*j + 0x5E.
std::vector<std::uint8_t> RewriteArenaA(const std::vector<std::uint8_t>& original, std::uint32_t stride);
// Arena wins: `lea ecx,[ebx+2*ebx]; lea edx,[eax+1]; mov eax,0xFFFF; cmp edx,eax;
// cmova edx,eax; lea eax,[esi+8*ecx]; lea ecx,[2*eax+0x5E]` (RVA 0xC80AE).
std::vector<std::uint8_t> RewriteArenaB(const std::vector<std::uint8_t>& original, std::uint32_t stride);

} // namespace HookCrashers::Characters::StrideCode
