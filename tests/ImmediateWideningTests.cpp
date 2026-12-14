// clang++ -std=c++17 -Wall -Isrc tests/ImmediateWideningTests.cpp src/Characters/ImmediateWidening.cpp
// Optional argument: a file that receives every cave (value 200) back to back,
// to check with `objdump -D -b binary -m i386`.
#include "Characters/ImmediateWidening.h"

#include <cstdio>
#include <cstdlib>
#include <set>

using namespace HookCrashers::Characters;
using Bytes = std::vector<std::uint8_t>;

namespace {
int g_checks = 0;
void Check(bool good, const char* message) {
    ++g_checks;
    if (!good) {
        std::printf("FAIL %s\n", message);
        std::exit(1);
    }
}

std::uint32_t Le32(const Bytes& b, std::size_t at) {
    return b[at] | (b[at + 1] << 8) | (b[at + 2] << 16) | (static_cast<std::uint32_t>(b[at + 3]) << 24);
}
} // namespace

int main(int argc, char** argv) {
    using namespace ImmediateWidening;

    Check(FitsImm8(127) && FitsImm8(-128) && !FitsImm8(128) && !FitsImm8(-129), "imm8 range");
    // 55 addons: last network id 32 + 55 + 40 + 1 = 128.
    Check(!FitsImm8(32 + 55 + 40 + 1) && FitsImm8(32 + 54 + 40 + 1), "54 addons is the imm8 limit");

    Check((Widen({0x83, 0xFE, 0x49}, 200) == Bytes {0x81, 0xFE, 200, 0, 0, 0}), "cmp esi,imm32");
    Check((Widen({0x83, 0xC0, 0xE0}, -200) == Bytes {0x81, 0xC0, 0x38, 0xFF, 0xFF, 0xFF}), "add eax,-200");
    Check((Widen({0x66, 0x83, 0xFF, 0x2A}, 300) == Bytes {0x66, 0x81, 0xFF, 0x2C, 0x01}), "cmp di,imm16");
    Check((Widen({0x66, 0x83, 0x3E, 0x2A}, 300) == Bytes {0x66, 0x81, 0x3E, 0x2C, 0x01}), "cmp word [esi],imm16");
    Check((Widen({0x8D, 0x46, 0xE0}, -200) == Bytes {0x8D, 0x86, 0x38, 0xFF, 0xFF, 0xFF}), "lea eax,[esi-200]");
    Check((Widen({0x6A, 0x49}, 200) == Bytes {0x68, 200, 0, 0, 0}), "push imm32");
    Check(Widen({0x3B, 0xC8}, 200).empty(), "cmp r,r refused");
    Check(Widen({0x8D, 0x04, 0x40}, 200).empty(), "lea without disp8 refused");
    Check(!FitsWide({0x66, 0x83, 0xFF, 0x2A}, 70000) && FitsWide({0x83, 0xFE, 0x49}, 70000), "imm16 range");

    // Every site: the region starts with the imm8 instruction and its imm8 byte is at immRva.
    std::set<std::uintptr_t> starts;
    std::uintptr_t previousEnd = 0;
    for (const Site& site : Sites()) {
        std::size_t total = 0;
        for (auto length : site.lengths) total += length;
        Check(total == site.original.size() && total >= 5, "region covers the jmp");
        Check(site.immRva > site.rva && site.immRva < site.rva + site.lengths[0], "imm8 inside the first instruction");
        Check(site.immRva == site.rva + site.lengths[0] - 1, "imm8 is the last byte of the first instruction");
        Check(site.rva >= previousEnd, "regions sorted and disjoint");
        previousEnd = site.rva + total;
        Check(starts.insert(site.rva).second, "one site per region");
        Check(FindSite(site.immRva) == &site, "FindSite");
    }
    Check(Sites().size() == 51, "51 sites");
    Check(FindSite(0x12345) == nullptr, "unknown site");

    // cmp esi,0x49 ; jge rel32 (RVA 0x1056DC): widened compare, branch to the same target, jmp back.
    const Site* site = FindSite(0x1056DE);
    Check(site != nullptr, "0x1056DE");
    const std::uint32_t siteVa = 0x400000 + 0x1056DC;
    const std::uint32_t caveVa = 0x10000000;
    Bytes cave = BuildCave(*site, 128, siteVa, caveVa);
    Check(cave.size() == 6 + 6 + 5, "cave size");
    Check((Bytes(cave.begin(), cave.begin() + 6) == Bytes {0x81, 0xFE, 0x80, 0, 0, 0}), "cmp esi,128");
    Check(cave[6] == 0x0F && cave[7] == 0x8D, "jge rel32");
    Check(caveVa + 12 + Le32(cave, 8) == 0x400000 + 0x10483F, "jge target kept");
    Check(cave[12] == 0xE9 && caveVa + 17 + Le32(cave, 13) == siteVa + 9, "jmp back after the region");

    // cmp eax,0x49 ; jae rel8 (RVA 0x8310E): short branch becomes rel32.
    site = FindSite(0x083110);
    cave = BuildCave(*site, 128, 0x400000 + 0x8310E, caveVa);
    Check(cave.size() == 6 + 6 + 5 && cave[6] == 0x0F && cave[7] == 0x83, "jae rel8 -> rel32");
    Check(caveVa + 12 + Le32(cave, 8) == 0x400000 + 0x8311D, "jae target kept");

    // cmp eax,0x49 ; sbb esi,esi (RVA 0x8D662): non-branch copied as is.
    site = FindSite(0x08D664);
    cave = BuildCave(*site, 128, 0x400000 + 0x8D662, caveVa);
    Check(cave.size() == 6 + 2 + 5 && cave[6] == 0x1B && cave[7] == 0xF6, "sbb copied");

    // 16-bit compare past 65535 is refused.
    Check(BuildCave(*FindSite(0x12F26E), 70000, 0x52F26B, caveVa).empty(), "imm16 overflow refused");

    FILE* dump = argc > 1 ? std::fopen(argv[1], "wb") : nullptr;
    std::uint32_t at = caveVa;
    for (const Site& s : Sites()) {
        const std::int32_t value = s.original[s.lengths[0] - 1] >= 0x80 ? -200 : 200;
        const Bytes code = BuildCave(s, value, static_cast<std::uint32_t>(0x400000 + s.rva), at);
        Check(!code.empty(), "every site builds");
        if (dump) std::fwrite(code.data(), 1, code.size(), dump);
        at += static_cast<std::uint32_t>(code.size());
    }
    if (dump) std::fclose(dump);

    std::printf("ImmediateWidening: %d checks passed\n", g_checks);
    return 0;
}
