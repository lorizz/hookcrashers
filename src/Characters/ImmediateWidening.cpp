#include "ImmediateWidening.h"

#include <algorithm>

namespace HookCrashers::Characters::ImmediateWidening {
namespace {

void PushLe(Bytes& out, std::uint32_t value, int size) {
    for (int i = 0; i < size; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}

std::int32_t ReadLe32(const std::uint8_t* at) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(at[0]) | (static_cast<std::uint32_t>(at[1]) << 8) |
                                     (static_cast<std::uint32_t>(at[2]) << 16) | (static_cast<std::uint32_t>(at[3]) << 24));
}

// Bytes taken by ModRM (+ SIB + displacement), 32-bit addressing.
std::size_t ModRmSize(const Bytes& code, std::size_t at) {
    if (at >= code.size()) return 0;
    const std::uint8_t modrm = code[at];
    const int mod = modrm >> 6;
    const int rm = modrm & 7;
    std::size_t size = 1;
    if (mod == 3) return size;
    if (rm == 4) {
        if (at + 1 >= code.size()) return 0;
        ++size;
        if (mod == 0 && (code[at + 1] & 7) == 5) size += 4;
    } else if (mod == 0 && rm == 5) {
        size += 4;
    }
    if (mod == 1) size += 1;
    if (mod == 2) size += 4;
    return size;
}

// Rewrites one relocated instruction from `from` to `to`. Empty if it cannot move.
Bytes Relocate(const Bytes& insn, std::uint32_t from, std::uint32_t to) {
    if (insn.empty()) return {};
    const std::uint8_t op = insn[0];
    Bytes out;
    if (op >= 0x70 && op <= 0x7F && insn.size() == 2) { // jcc rel8 -> jcc rel32
        const std::uint32_t target = from + 2 + static_cast<std::uint32_t>(static_cast<std::int8_t>(insn[1]));
        out = {0x0F, static_cast<std::uint8_t>(0x80 | (op & 0x0F))};
        PushLe(out, target - (to + 6), 4);
        return out;
    }
    if (op == 0xEB && insn.size() == 2) { // jmp rel8 -> jmp rel32
        const std::uint32_t target = from + 2 + static_cast<std::uint32_t>(static_cast<std::int8_t>(insn[1]));
        out = {0xE9};
        PushLe(out, target - (to + 5), 4);
        return out;
    }
    if ((op == 0xE8 || op == 0xE9) && insn.size() == 5) { // call/jmp rel32
        const std::uint32_t target = from + 5 + static_cast<std::uint32_t>(ReadLe32(&insn[1]));
        out = {op};
        PushLe(out, target - (to + 5), 4);
        return out;
    }
    if (op == 0x0F && insn.size() == 6 && insn[1] >= 0x80 && insn[1] <= 0x8F) { // jcc rel32
        const std::uint32_t target = from + 6 + static_cast<std::uint32_t>(ReadLe32(&insn[2]));
        out = {0x0F, insn[1]};
        PushLe(out, target - (to + 6), 4);
        return out;
    }
    // loop/jcxz/short forms with no rel32 equivalent, ret/far control flow.
    if ((op >= 0xE0 && op <= 0xE3) || op == 0xC2 || op == 0xC3 || op == 0xCA || op == 0xCB || op == 0xEA ||
        op == 0x9A || op == 0xFF) {
        return {};
    }
    return insn; // position independent
}

} // namespace

bool FitsImm8(std::int32_t value) {
    return value >= -128 && value <= 127;
}

bool FitsWide(const Bytes& firstInstruction, std::int32_t value) {
    if (!firstInstruction.empty() && firstInstruction[0] == 0x66) return value >= -32768 && value <= 65535;
    return true;
}

Bytes Widen(const Bytes& insn, std::int32_t value) {
    if (insn.size() < 2) return {};
    const auto v = static_cast<std::uint32_t>(value);
    if (insn[0] == 0x6A && insn.size() == 2) { // push imm8
        Bytes out {0x68};
        PushLe(out, v, 4);
        return out;
    }
    const bool operand16 = insn[0] == 0x66;
    const std::size_t op = operand16 ? 1 : 0;
    if (op + 1 >= insn.size()) return {};
    if (insn[op] == 0x83) { // group-1 op r/m, imm8
        const std::size_t modrm = ModRmSize(insn, op + 1);
        if (modrm == 0 || op + 1 + modrm + 1 != insn.size()) return {};
        Bytes out(insn.begin(), insn.end() - 1);
        out[op] = 0x81;
        PushLe(out, v, operand16 ? 2 : 4);
        return out;
    }
    if (insn[op] == 0x8D && !operand16) { // lea r, [base + disp8]
        const std::uint8_t modrm = insn[1];
        if ((modrm >> 6) != 1) return {};
        const std::size_t modrmSize = ModRmSize(insn, 1);
        if (modrmSize == 0 || 1 + modrmSize != insn.size()) return {};
        Bytes out(insn.begin(), insn.end() - 1);
        out[1] = static_cast<std::uint8_t>((modrm & 0x3F) | 0x80);
        PushLe(out, v, 4);
        return out;
    }
    return {};
}

Bytes BuildCave(const Site& site, std::int32_t value, std::uint32_t siteVa, std::uint32_t caveVa) {
    std::size_t total = 0;
    for (const auto length : site.lengths) total += length;
    if (site.lengths.empty() || total != site.original.size() || total < 5) return {};
    if (!FitsWide(site.original, value)) return {};

    const Bytes first(site.original.begin(), site.original.begin() + site.lengths[0]);
    Bytes out = Widen(first, value);
    if (out.empty()) return {};

    std::size_t offset = site.lengths[0];
    for (std::size_t i = 1; i < site.lengths.size(); ++i) {
        const Bytes insn(site.original.begin() + static_cast<std::ptrdiff_t>(offset),
                         site.original.begin() + static_cast<std::ptrdiff_t>(offset + site.lengths[i]));
        const Bytes moved = Relocate(insn, siteVa + static_cast<std::uint32_t>(offset),
                                     caveVa + static_cast<std::uint32_t>(out.size()));
        if (moved.empty()) return {};
        out.insert(out.end(), moved.begin(), moved.end());
        offset += site.lengths[i];
    }
    out.push_back(0xE9); // jmp back after the region
    PushLe(out, (siteVa + static_cast<std::uint32_t>(total)) - (caveVa + static_cast<std::uint32_t>(out.size()) + 4), 4);
    return out;
}

// Generated from castle.exe 0x6A4D42BF (regions of at least 5 bytes, whole instructions).
const std::vector<Site>& Sites() {
    static const std::vector<Site> kSites = {
        {0x083110, 0x08310E, {3,2}, {0x83,0xF8,0x49,0x73,0x0A}},
        {0x083114, 0x083113, {2,3}, {0x6A,0x49,0x8D,0x4F,0x38}},
        {0x08406D, 0x08406B, {3,6}, {0x83,0xFB,0x21,0x0F,0x82,0xDC,0xFC,0xFF,0xFF}},
        {0x08482D, 0x08482B, {3,2}, {0x83,0xF8,0x21,0x73,0x10}},
        {0x084842, 0x084840, {3,3}, {0x83,0xC0,0xE0,0x89,0x45,0xD8}},
        {0x084A9C, 0x084A9A, {3,6}, {0x83,0xF8,0x49,0x0F,0x82,0x7D,0xFD,0xFF,0xFF}},
        {0x087461, 0x08745F, {3,2}, {0x83,0xF9,0x49,0x72,0xEF}},
        {0x087C5C, 0x087C5A, {3,6}, {0x83,0xFE,0x21,0x0F,0x82,0x41,0xFF,0xFF,0xFF}},
        {0x087DDC, 0x087DDA, {3,3}, {0x8D,0x46,0x21,0x8B,0x73,0x28}},
        {0x087FC8, 0x087FC6, {3,2}, {0x83,0xFF,0x21,0x72,0xD5}},
        {0x088047, 0x088045, {3,2}, {0x83,0xFB,0x21,0x72,0x3A}},
        {0x088090, 0x08808E, {3,2}, {0x83,0xFB,0x49,0x73,0x0D}},
        {0x08A639, 0x08A637, {3,4}, {0x8D,0x47,0xDF,0x66,0x83,0xF8,0x09}},
        {0x08A645, 0x08A643, {3,1,5}, {0x83,0xE8,0x20,0x50,0x68,0x2C,0x81,0x5C,0x00}},
        {0x08A654, 0x08A651, {4,2}, {0x66,0x83,0xF8,0x1F,0x77,0x39}},
        {0x08A6E8, 0x08A6E6, {3,4}, {0x8D,0x41,0xDF,0x66,0x83,0xF8,0x09}},
        {0x08A72B, 0x08A728, {4,2}, {0x66,0x83,0xF8,0x1F,0x77,0x12}},
        {0x08A7A0, 0x08A79E, {3,6}, {0x83,0xF9,0x49,0x0F,0x83,0x5C,0x01,0x00,0x00}},
        {0x08D2AC, 0x08D2AA, {3,2}, {0x83,0xFF,0x21,0x72,0x3C}},
        {0x08D2D5, 0x08D2D3, {3,2}, {0x8D,0x4F,0xE0,0x3B,0xC8}},
        {0x08D2DC, 0x08D2DA, {3,2}, {0x83,0xFF,0x21,0x75,0x19}},
        {0x08D664, 0x08D662, {3,2}, {0x83,0xF8,0x49,0x1B,0xF6}},
        {0x08D66B, 0x08D669, {3,2}, {0x83,0xFE,0x49,0x73,0x0C}},
        {0x08D695, 0x08D693, {3,2}, {0x83,0xFE,0x21,0x73,0x7F}},
        {0x08EA32, 0x08EA30, {3,2}, {0x83,0xFB,0x49,0x72,0xDB}},
        {0x08EA54, 0x08EA52, {3,2}, {0x83,0xFB,0x21,0x73,0xDE}},
        {0x08EBA4, 0x08EBA2, {3,2}, {0x83,0xFE,0x49,0x72,0x8A}},
        {0x08EBE6, 0x08EBE4, {3,2}, {0x83,0xFE,0x49,0x73,0x09}},
        {0x08FC81, 0x08FC7F, {3,2}, {0x83,0xFA,0x49,0x1B,0xC0}},
        {0x08FC95, 0x08FC93, {3,2}, {0x83,0xFA,0x49,0x1B,0xC0}},
        {0x08FCFC, 0x08FCFA, {3,2}, {0x83,0xF9,0x21,0x76,0x08}},
        {0x08FDA2, 0x08FDA0, {3,2}, {0x83,0xF9,0x21,0x77,0x49}},
        {0x10564C, 0x10564A, {3,2}, {0x83,0xFE,0x1F,0x77,0x0C}},
        {0x105675, 0x105673, {3,3}, {0x8D,0x46,0xE0,0x83,0xF8,0x27}},
        {0x1056AB, 0x1056A9, {3,2}, {0x83,0xFE,0x21,0x7C,0x09}},
        {0x1056B0, 0x1056AE, {3,2}, {0x83,0xFE,0x2B,0x7D,0x09}},
        {0x1056B9, 0x1056B7, {3,2}, {0x83,0xFE,0x2B,0x7C,0x09}},
        {0x1056BE, 0x1056BC, {3,2}, {0x83,0xFE,0x35,0x7D,0x09}},
        {0x1056C7, 0x1056C5, {3,2}, {0x83,0xFE,0x35,0x7C,0x09}},
        {0x1056CC, 0x1056CA, {3,2}, {0x83,0xFE,0x3F,0x7D,0x0D}},
        {0x1056D5, 0x1056D3, {3,6}, {0x83,0xFE,0x3F,0x0F,0x8C,0x63,0xF1,0xFF,0xFF}},
        {0x1056DE, 0x1056DC, {3,6}, {0x83,0xFE,0x49,0x0F,0x8D,0x5A,0xF1,0xFF,0xFF}},
        {0x105DF6, 0x105DF4, {3,2}, {0x83,0xFE,0x21,0x7C,0x28}},
        {0x105F2A, 0x105F28, {3,6}, {0x83,0xFE,0x21,0x0F,0x8C,0x2F,0x01,0x00,0x00}},
        {0x12F26E, 0x12F26B, {4,2}, {0x66,0x83,0xFF,0x2A,0x72,0xCF}},
        {0x14CF76, 0x14CF73, {4,2}, {0x66,0x83,0x3E,0x1F,0x72,0x4E}},
        {0x14CFA4, 0x14CFA2, {3,2}, {0x83,0xF8,0x1F,0x75,0x27}},
        {0x14CFBF, 0x14CFBC, {4,2}, {0x66,0x83,0x3E,0x2A,0x72,0xB1}},
        {0x14CFD0, 0x14CFCE, {3,2}, {0x83,0xF8,0x20,0x72,0xF4}},
        {0x14CFED, 0x14CFEB, {3,3}, {0x83,0xE8,0x20,0x83,0xF8,0x0A}},
        {0x1608AA, 0x1608A8, {3,5}, {0x8D,0x70,0xDF,0xB8,0x67,0x66,0x66,0x66}},
    };
    return kSites;
}

const Site* FindSite(std::uintptr_t immRva) {
    const auto& sites = Sites();
    const auto it = std::find_if(sites.begin(), sites.end(), [immRva](const Site& site) { return site.immRva == immRva; });
    return it == sites.end() ? nullptr : &*it;
}

} // namespace HookCrashers::Characters::ImmediateWidening
