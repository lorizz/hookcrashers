// Platform independent: clang++ -std=c++20 tests/MovieSlotsTests.cpp -o t && ./t [unpacked castle.exe [patched copy]]
// Runs the relocated loop steps in a tiny x86 interpreter and checks which slots
// each game loop visits. With an executable, also checks the original bytes.
#include "../src/SWF/MovieSlotsInternal.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>

using namespace HookCrashers::SWF::MovieSlots::Detail;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (false)

constexpr std::uint32_t kBase = 0x400000, kCave = 0x10000000;
enum { eax, ecx, edx, ebx, esp, ebp, esi, edi };

struct Cpu {
    const Bytes& code;
    std::uint32_t r[8] {};
    std::uint32_t local = 0; // The one [ebp+disp8] each step uses.
    bool zero = false, less = false;

    std::uint32_t Imm(std::uint32_t at) const { std::uint32_t v; std::memcpy(&v, code.data() + at, 4); return v; }
    void Compare(std::uint32_t a, std::uint32_t b) { zero = a == b; less = std::int32_t(a) < std::int32_t(b); }
    // Runs from `ip` until the code leaves the cave; returns the target RVA.
    std::uint32_t Run(std::uint32_t ip) {
        for (int steps = 0; steps < 50; ++steps) {
            CHECK(ip < code.size());
            const auto op = code[ip], next = ip + 1 < code.size() ? code[ip + 1] : std::uint8_t(0);
            if (op >= 0x40 && op <= 0x47) { ++r[op - 0x40]; ip += 1; }
            else if (op >= 0x48 && op <= 0x4F) { --r[op - 0x48]; ip += 1; }
            else if (op >= 0xB8 && op <= 0xBF) { r[op - 0xB8] = Imm(ip + 1); ip += 5; }
            else if (op == 0x05) { r[eax] += Imm(ip + 1); ip += 5; }
            else if (op == 0x3D) { Compare(r[eax], Imm(ip + 1)); ip += 5; }
            else if (op == 0x85) { CHECK(next == 0xC9); zero = r[ecx] == 0; ip += 2; }
            else if (op == 0x83 || op == 0x81) {
                CHECK(next >= 0xC0);
                const auto value = op == 0x83 ? std::uint32_t(std::int32_t(std::int8_t(code[ip + 2]))) : Imm(ip + 2);
                auto& reg = r[next & 7];
                switch ((next >> 3) & 7) {
                    case 0: reg += value; break;
                    case 5: reg -= value; zero = reg == 0; break;
                    case 7: Compare(reg, value); break;
                    default: CHECK(!"operation");
                }
                ip += op == 0x83 ? 3 : 6;
            }
            else if (op == 0x89) { CHECK((next & 0xC7) == 0x45); local = r[(next >> 3) & 7]; ip += 3; }
            else if (op == 0x8B) { CHECK((next & 0xC7) == 0x45); r[(next >> 3) & 7] = 0xDEAD; ip += 3; }
            else if (op == 0x75) { ip += 2 + (zero ? 0 : next); }
            else if (op == 0x0F) { CHECK(next == 0x8C); if (less) return kCave + ip + 6 + Imm(ip + 2) - kBase; ip += 6; }
            else if (op == 0xE9) return kCave + ip + 5 + Imm(ip + 1) - kBase;
            else CHECK(!"opcode");
        }
        CHECK(!"endless"); return 0;
    }
};

int main(int argc, char** argv) {
    Bytes cave;
    const auto patches = BuildPatches(kBase, kCave, 0x20000000, 0x20001000, cave);
    const auto patch = [&](std::uint32_t rva) -> const Patch& {
        for (const auto& p : patches) if (p.rva == rva) return p;
        CHECK(!"patch"); return patches[0];
    };
    const auto value = [&](std::uint32_t rva) { std::uint32_t v; std::memcpy(&v, patch(rva).replacement.data(), 4); return v; };
    const auto start = [&](std::uint32_t rva) {
        CHECK(patch(rva).replacement[0] == 0xE9);
        std::uint32_t v; std::memcpy(&v, patch(rva).replacement.data() + 1, 4);
        return kBase + rva + 5 + v - kCave;
    };
    std::set<std::uint32_t> all;
    for (std::uint32_t i = 0; i < kEnd; i = Next(i)) all.insert(i);
    CHECK(all.size() == kNativeSlots + kExtraSlots && !all.count(20) && !all.count(23) && all.count(24) && !all.count(kSink));
    for (const auto& p : patches) CHECK(p.expected.size() == p.replacement.size());
    const auto slot = [](std::uint32_t offset) { CHECK((offset - kSlotsOffset) % kSlotSize == 0); return (offset - kSlotsOffset) / kSlotSize; };
    auto fromFive = all;
    for (std::uint32_t i = 0; i < 5; ++i) fromFive.erase(i);

    { // Next slot to load (esi = name, slot + 4).
        Cpu cpu {cave}; cpu.r[ebx] = 5; cpu.r[esi] = 0x24C;
        std::set<std::uint32_t> seen; std::uint32_t to;
        do { CHECK(slot(cpu.r[esi] - 4) == cpu.r[ebx]); CHECK(seen.insert(cpu.r[ebx]).second); to = cpu.Run(start(0x109B46)); } while (to == 0x109B30);
        CHECK(to == 0x109B4F && seen == fromFive);
    }
    { // Texture upload.
        Cpu cpu {cave}; cpu.r[ecx] = value(0x10826E); cpu.r[edx] = value(0x108274);
        std::set<std::uint32_t> seen;
        do { CHECK(slot(cpu.r[edx]) == cpu.r[ecx]); CHECK(seen.insert(cpu.r[ecx]).second);
             CHECK(cpu.Run(start(0x1082AC)) == 0x1082B3 && cpu.local == cpu.r[ecx]); } while (std::int32_t(cpu.r[ecx]) >= 0);
        CHECK(seen == all);
    }
    { // Unload everything (edi = slot + 8).
        Cpu cpu {cave}; cpu.r[eax] = value(0x108023); cpu.r[edi] = value(0x10803A);
        std::set<std::uint32_t> seen;
        do { CHECK(slot(cpu.r[edi] - 8) == cpu.r[eax]); CHECK(seen.insert(cpu.r[eax]).second);
             CHECK(cpu.Run(start(0x108130)) == 0x108137 && cpu.local == cpu.r[eax]); } while (std::int32_t(cpu.r[eax]) >= 0);
        CHECK(seen == all);
    }
    { // level61 / pbp_editor, first loop: the game decrements eax after the step.
        Cpu cpu {cave}; cpu.r[eax] = value(0x38F85); cpu.r[edi] = 0x248;
        std::set<std::uint32_t> seen;
        do { CHECK(seen.insert(slot(cpu.r[edi])).second); CHECK(cpu.Run(start(0x38FDA)) == 0x38FE0); } while (--cpu.r[eax]);
        CHECK(seen == fromFive);
    }
    { // Second loop: the flags of the counter must survive.
        Cpu cpu {cave}; cpu.r[ecx] = value(0x390C6); cpu.r[eax] = 0x248;
        std::set<std::uint32_t> seen;
        do { CHECK(seen.insert(slot(cpu.r[eax])).second); CHECK(cpu.Run(start(0x39125)) == 0x3912B); CHECK(cpu.zero == (cpu.r[ecx] == 0)); } while (!cpu.zero);
        CHECK(seen == fromFive);
    }
    std::puts("PASS every loop visits each slot once and skips the manager's own fields");

    if (argc > 1) {
        std::ifstream in(argv[1], std::ios::binary);
        Bytes file((std::istreambuf_iterator<char>(in)), {});
        CHECK(file.size() > 0x400);
        const auto u32 = [&](std::size_t at) { std::uint32_t v; std::memcpy(&v, file.data() + at, 4); return v; };
        const auto pe = u32(60); const auto count = u32(pe + 4) >> 16; const auto table = pe + 24 + (u32(pe + 20) & 0xFFFF);
        const auto offset = [&](std::uint32_t rva) -> std::size_t {
            for (std::uint32_t i = 0; i < count; ++i) { const auto s = table + 40 * i;
                if (rva >= u32(s + 12) && rva < u32(s + 12) + u32(s + 16)) return rva - u32(s + 12) + u32(s + 20); }
            CHECK(!"rva"); return 0;
        };
        for (const auto& p : patches) CHECK(std::memcmp(file.data() + offset(p.rva), p.expected.data(), p.expected.size()) == 0);
        std::puts("PASS original bytes in the executable");
        if (argc > 2) {
            for (const auto& p : patches) std::memcpy(file.data() + offset(p.rva), p.replacement.data(), p.replacement.size());
            std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char*>(file.data()), file.size());
        }
    }
}
