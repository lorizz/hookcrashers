// clang++ -std=c++17 -Wall -Isrc tests/CharacterFieldsTests.cpp src/Characters/CharacterFields.cpp src/Characters/StridePatchCode.cpp
#include "Characters/CharacterFields.h"
#include "Characters/StridePatchCode.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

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

struct Site {
    std::uint32_t rva;
    Bytes bytes;
};

// Bytes of castle.exe 0x6A4D42BF at the `index * 0x30` sites (CharacterStridePatch.cpp).
const std::vector<Site> kLeaShlSites = {
    {0x0C073E, {0x8D, 0x04, 0x76, 0x8B, 0xB5, 0xFC, 0xFD, 0xFF, 0xFF, 0xC1, 0xE0, 0x04}},
    {0x0C8158, {0x8D, 0x0C, 0x40, 0x8B, 0x44, 0xBE, 0x14, 0xC1, 0xE1, 0x04}},
    {0x0C81F9, {0x8D, 0x04, 0x76, 0x8B, 0x35, 0x80, 0x12, 0x79, 0x00, 0xC1, 0xE0, 0x04}},
    {0x12FD88, {0x8D, 0x04, 0x7F, 0xC1, 0xE0, 0x04}},
    {0x1307D3, {0x8D, 0x34, 0x52, 0xC7, 0x45, 0xF4, 0x00, 0x00, 0x00, 0x00, 0xC1, 0xE6, 0x04}},
    {0x130946, {0x8D, 0x34, 0x52, 0x8B, 0x15, 0x80, 0x12, 0x79, 0x00, 0x83, 0xC2, 0x14, 0xC1, 0xE6, 0x04}},
    {0x130A36, {0x8D, 0x34, 0x52, 0x8B, 0x15, 0x80, 0x12, 0x79, 0x00, 0x83, 0xC2, 0x14, 0xC1, 0xE6, 0x04}},
    {0x14AB02, {0x8D, 0x14, 0x40, 0xA1, 0x80, 0x12, 0x79, 0x00, 0xC1, 0xE2, 0x04}},
    {0x14AC39, {0x8D, 0x04, 0x40, 0x8B, 0x54, 0xB1, 0x14, 0xC1, 0xE0, 0x04}},
    {0x14AFBF, {0x8D, 0x04, 0x40, 0xC1, 0xE0, 0x04}},
    {0x14C4C4, {0x8D, 0x04, 0x40, 0xC1, 0xE0, 0x04}},
    {0x14CBE2, {0x8D, 0x14, 0x40, 0xA1, 0x80, 0x12, 0x79, 0x00, 0xC1, 0xE2, 0x04}},
    {0x14CE71, {0x8D, 0x14, 0x40, 0xA1, 0x80, 0x12, 0x79, 0x00, 0xC1, 0xE2, 0x04}},
};
const Bytes kArenaA {0x8D, 0x14, 0x52, 0x53, 0x56, 0x8D, 0x04, 0xD0, 0x8D, 0x14, 0x45, 0x5E, 0x00, 0x00, 0x00};
const Bytes kArenaB {0x8D, 0x0C, 0x5B, 0x8D, 0x50, 0x01, 0xB8, 0xFF, 0xFF, 0x00, 0x00, 0x3B, 0xD0, 0x0F, 0x47, 0xD0,
                     0x8D, 0x04, 0xCE, 0x8D, 0x0C, 0x45, 0x5E, 0x00, 0x00, 0x00};
} // namespace

int main() {
    // --- Field registry ---
    FieldRegistry& registry = FieldRegistry::Instance();
    registry.Reset();
    std::string error;
    Check(registry.IsVanilla() && registry.Stride() == 0x30, "vanilla record is 0x30 bytes");
    const CharacterField* agility = registry.Find("agility");
    Check(agility && agility->offset == 0x0B && agility->size == 1 && agility->vanilla, "agility at 0x0B");
    const CharacterField* gold = registry.Find("gold");
    Check(gold && gold->offset == 0x13 && gold->size == 4, "gold at 0x13, 4 bytes");
    Check(registry.Find("arena_points") && registry.Find("arena_points")->offset == 0x2A, "arena_points at 0x2A");

    Check(registry.Register("critical", 1, "agility", 1, "Critical Stat", error), "register critical after agility");
    Check(registry.Stride() == 0x31 && !registry.IsVanilla(), "record grows by 1");
    Check(registry.Find("critical")->offset == 0x30, "mod fields are appended after the vanilla bytes");
    Check(registry.Register("big_blob", 1000, "", 0, "Other", error), "large field");
    Check(registry.Stride() == 0x31 + 1000, "record grows by the field size");
    Check(registry.Register("after_mod", 2, "critical", 0x1234, "Other", error), "after a mod field");
    Check(!registry.Register("critical", 1, "", 0, "x", error), "duplicate name rejected");
    Check(!registry.Register("Bad Name", 1, "", 0, "x", error), "invalid name rejected");
    Check(!registry.Register("zero", 0, "", 0, "x", error), "size 0 rejected");
    Check(!registry.Register("huge", kMaxFieldSize + 1, "", 0, "x", error), "size above the limit rejected");
    Check(!registry.Register("orphan", 1, "nope", 0, "x", error), "unknown after rejected");
    Check(registry.ModFieldCount() == 3, "3 mod fields");

    const auto order = registry.LogicalOrder();
    std::size_t agilityAt = 0, criticalAt = 0, afterModAt = 0;
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (order[i]->name == "agility") agilityAt = i;
        if (order[i]->name == "critical") criticalAt = i;
        if (order[i]->name == "after_mod") afterModAt = i;
    }
    Check(criticalAt == agilityAt + 1 && afterModAt == criticalAt + 1, "logical order follows `after`");

    Bytes record(registry.Stride(), 0xCC);
    registry.FillModDefaults(record.data());
    Check(record[0] == 0xCC && record[0x2F] == 0xCC, "vanilla bytes untouched by defaults");
    Check(record[0x30] == 1, "critical default");
    const CharacterField* afterMod = registry.Find("after_mod");
    Check(ReadFieldValue(record.data(), *afterMod) == 0x1234, "2-byte default little endian");
    WriteFieldValue(record.data(), *gold, 0xDEADBEEF);
    Check(record[0x13] == 0xEF && record[0x16] == 0xDE && ReadFieldValue(record.data(), *gold) == 0xDEADBEEF, "gold round trip");

    registry.Freeze();
    Check(!registry.Register("late", 1, "", 0, "x", error), "frozen registry rejects fields");
    registry.Reset();
    Check(registry.IsVanilla() && !registry.Frozen() && !registry.Find("critical"), "reset");

    Check(IsValidFieldName("critical_2") && !IsValidFieldName("2crit") && !IsValidFieldName("") &&
          !IsValidFieldName(std::string(49, 'a')), "field name rules");

    // --- Stride code ---
    Check((StrideCode::ImulImm32(StrideCode::Eax, StrideCode::Esi, 0x31) == Bytes {0x69, 0xC6, 0x31, 0, 0, 0}),
          "imul eax,esi,0x31");
    Check((StrideCode::JmpRel32(0x1000, 0x2000) == Bytes {0xE9, 0xFB, 0x0F, 0, 0}), "jmp rel32");
    for (const Site& site : kLeaShlSites) {
        const Bytes out = StrideCode::RewriteLeaShl(site.bytes, 0x31);
        if (out.size() != site.bytes.size()) std::printf("site 0x%06X\n", site.rva);
        Check(out.size() == site.bytes.size(), "lea/shl site rewritten in place");
        Check(out[0] == 0x69 && out[2] == 0x31 && out[3] == 0 && out[4] == 0 && out[5] == 0, "imul with the stride");
        const std::uint8_t dst = (site.bytes[1] >> 3) & 7, src = site.bytes[2] & 7;
        Check(out[1] == (0xC0 | (dst << 3) | src), "imul keeps the lea registers");
        const std::size_t middle = site.bytes.size() - 6;
        Check(Bytes(out.begin() + 6, out.begin() + 6 + middle) == Bytes(site.bytes.begin() + 3, site.bytes.end() - 3),
              "middle instructions kept");
    }
    Check(StrideCode::RewriteLeaShl({0x8D, 0x04, 0x40, 0xC1, 0xE0, 0x05}, 0x31).empty(), "shl 5 refused");
    Check(StrideCode::RewriteLeaShl({0x8D, 0x04, 0x41, 0xC1, 0xE0, 0x04}, 0x31).empty(), "base != index refused");

    const Bytes a = StrideCode::RewriteArenaA(kArenaA, 0x31);
    Check((a == Bytes {0x69, 0xD2, 0x31, 0, 0, 0, 0x53, 0x56, 0x8D, 0x54, 0x42, 0x5E, 0x90, 0x90, 0x90}), "arena A");
    const Bytes b = StrideCode::RewriteArenaB(kArenaB, 0x31);
    Check(b.size() == kArenaB.size() && b[0] == 0x69 && b[1] == 0xCB && b[2] == 0x31, "arena B imul ecx,ebx");
    Check(Bytes(b.begin() + 6, b.begin() + 19) == Bytes(kArenaB.begin() + 3, kArenaB.begin() + 16), "arena B clamp kept");
    Check((Bytes(b.begin() + 19, b.begin() + 23) == Bytes {0x8D, 0x4C, 0x71, 0x5E}), "arena B lea ecx,[ecx+2*esi+0x5E]");
    Check(StrideCode::RewriteArenaA(kArenaB, 0x31).empty() && StrideCode::RewriteArenaB(kArenaA, 0x31).empty(),
          "arena shapes checked");

    std::printf("PASS character fields (%d checks)\n", g_checks);
    return 0;
}
