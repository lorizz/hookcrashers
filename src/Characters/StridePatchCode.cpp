#include "StridePatchCode.h"

namespace HookCrashers::Characters::StrideCode {
namespace {

constexpr std::uint8_t kNop = 0x90;

void PushU32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

bool Matches(const std::vector<std::uint8_t>& bytes, const std::vector<std::uint8_t>& expected) {
    return bytes == expected;
}

} // namespace

std::vector<std::uint8_t> ImulImm32(Reg dst, Reg src, std::uint32_t value) {
    std::vector<std::uint8_t> out {0x69, static_cast<std::uint8_t>(0xC0 | (dst << 3) | src)};
    PushU32(out, value);
    return out;
}

std::vector<std::uint8_t> JmpRel32(std::uint32_t from, std::uint32_t to) {
    std::vector<std::uint8_t> out {0xE9};
    PushU32(out, to - (from + 5));
    return out;
}

std::vector<std::uint8_t> RewriteLeaShl(const std::vector<std::uint8_t>& original, std::uint32_t stride) {
    // lea r32,[base+index*2] without displacement: 8D /r, ModRM mod=00 rm=100, SIB scale=1.
    if (original.size() < 6 || original[0] != 0x8D || (original[1] & 0xC7) != 0x04) return {};
    const std::uint8_t sib = original[2];
    const auto dst = static_cast<Reg>((original[1] >> 3) & 7);
    const auto base = static_cast<Reg>(sib & 7);
    const auto index = static_cast<Reg>((sib >> 3) & 7);
    if ((sib >> 6) != 1 || base != index || base == Ebp || base == Esp) return {};
    const std::size_t shl = original.size() - 3;
    if (original[shl] != 0xC1 || original[shl + 1] != (0xE0 | dst) || original[shl + 2] != 0x04) return {};

    std::vector<std::uint8_t> out = ImulImm32(dst, base, stride);
    out.insert(out.end(), original.begin() + 3, original.begin() + static_cast<std::ptrdiff_t>(shl));
    while (out.size() < original.size()) out.push_back(kNop);
    return out;
}

std::vector<std::uint8_t> RewriteArenaA(const std::vector<std::uint8_t>& original, std::uint32_t stride) {
    const std::vector<std::uint8_t> expected {0x8D, 0x14, 0x52, 0x53, 0x56, 0x8D, 0x04, 0xD0,
                                              0x8D, 0x14, 0x45, 0x5E, 0x00, 0x00, 0x00};
    if (!Matches(original, expected)) return {};
    std::vector<std::uint8_t> out = ImulImm32(Edx, Edx, stride); // edx = i * stride
    out.insert(out.end(), {0x53, 0x56});                         // push ebx; push esi
    out.insert(out.end(), {0x8D, 0x54, 0x42, 0x5E});             // lea edx,[edx+eax*2+0x5E]
    while (out.size() < original.size()) out.push_back(kNop);
    return out;
}

std::vector<std::uint8_t> RewriteArenaB(const std::vector<std::uint8_t>& original, std::uint32_t stride) {
    const std::vector<std::uint8_t> expected {0x8D, 0x0C, 0x5B, 0x8D, 0x50, 0x01, 0xB8, 0xFF, 0xFF, 0x00, 0x00,
                                              0x3B, 0xD0, 0x0F, 0x47, 0xD0, 0x8D, 0x04, 0xCE, 0x8D, 0x0C, 0x45,
                                              0x5E, 0x00, 0x00, 0x00};
    if (!Matches(original, expected)) return {};
    std::vector<std::uint8_t> out = ImulImm32(Ecx, Ebx, stride);            // ecx = i * stride
    out.insert(out.end(), original.begin() + 3, original.begin() + 16);      // lea edx; mov eax; cmp; cmova
    out.insert(out.end(), {0x8D, 0x4C, 0x71, 0x5E});                        // lea ecx,[ecx+esi*2+0x5E]
    while (out.size() < original.size()) out.push_back(kNop);
    return out;
}

} // namespace HookCrashers::Characters::StrideCode
