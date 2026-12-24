#pragma once

// The movie manager keeps its loaded movies in 20 slots inside its own object
// (slot i at +0x7C + i * 0x5C), followed by other fields up to +0x898. The game
// reaches a slot with that formula, so the extra slots go after the end of the
// object with the indices the formula gives there: 0..19, then 24 and up.
// Indices 20..23 are the other fields and are never used. Platform independent,
// unit tested in tests/MovieSlotsTests.cpp.
#include <cstdint>
#include <cstring>
#include <vector>

namespace HookCrashers::SWF::MovieSlots::Detail {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t kSlotsOffset = 0x7C;
constexpr std::uint32_t kSlotSize = 0x5C;
constexpr std::uint32_t kOriginalObjectSize = 0x898;
constexpr std::uint32_t kNativeSlots = 20;
constexpr std::uint32_t kFirstExtra = 24;
constexpr std::uint32_t kExtraSlots = 180;
constexpr std::uint32_t kEnd = kFirstExtra + kExtraSlots; // One past the last usable index.
// With no free slot the game writes to slot -1, over its own fields. This one,
// which no loop visits, takes those writes: the movie does not load, nothing breaks.
constexpr std::uint32_t kSink = kEnd;
constexpr std::uint32_t kGapBytes = (kFirstExtra - kNativeSlots) * kSlotSize;
constexpr std::uint32_t kObjectSize = kSlotsOffset + (kSink + 1) * kSlotSize;
static_assert(kSlotsOffset + kFirstExtra * kSlotSize >= kOriginalObjectSize);
static_assert(kEnd <= 0xFFFF); // The index being loaded is stored in 16 bits.

// Game string: heap text, inline text, length, heap capacity, inline capacity.
struct GameString {
    std::uint32_t heap;
    std::uint32_t inlineText;
    std::int32_t length;
    std::int32_t heapCapacity;
    std::int32_t inlineCapacity;
    char text[0x40];
};
static_assert(sizeof(GameString) == 0x54);

struct Slot {
    std::uint32_t movie;
    GameString name;
    std::uint16_t users;
    std::uint16_t padding;
};
static_assert(sizeof(Slot) == kSlotSize);

inline Slot* SlotAt(void* manager, std::uint32_t index) {
    return reinterpret_cast<Slot*>(static_cast<std::uint8_t*>(manager) + kSlotsOffset) + index;
}
inline std::uint32_t Next(std::uint32_t index) {
    return index + 1 == kNativeSlots ? kFirstExtra : index + 1;
}

struct Patch {
    std::uint32_t rva;
    Bytes expected;
    Bytes replacement;
};

inline void Append32(Bytes& out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}
inline Bytes Le32(std::uint32_t value) {
    Bytes out;
    Append32(out, value);
    return out;
}
// opcode + rel32 from an instruction at `from`.
inline Bytes Branch(Bytes opcode, std::uint32_t from, std::uint32_t to) {
    const auto next = from + static_cast<std::uint32_t>(opcode.size()) + 4;
    Append32(opcode, to - next);
    return opcode;
}

// A loop step moved to a cave, where it skips indices 20..23.
struct LoopStep {
    std::uint32_t rva;
    Bytes original;
    Bytes body;
    std::uint32_t loopRva;  // Not 0: the step ends with `jl loopRva`.
};

inline std::vector<LoopStep> LoopSteps() {
    const auto cat = [](std::initializer_list<Bytes> parts) {
        Bytes out;
        for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
        return out;
    };
    const Bytes gap = Le32(kGapBytes);
    const Bytes last = Le32(kNativeSlots - 1);
    constexpr auto beforeGap = static_cast<std::uint8_t>(kFirstExtra - 1);
    return {
        // Next slot to load: inc ebx / add esi,5C / cmp ebx,14 / jl
        {0x109B46, {0x43, 0x83, 0xC6, 0x5C, 0x83, 0xFB, 0x14, 0x7C, 0xE1},
         cat({{0x43, 0x83, 0xC6, 0x5C, 0x83, 0xFB, 0x14, 0x75, 0x09, 0x83, 0xC3, 0x04, 0x81, 0xC6}, gap,
              {0x81, 0xFB}, Le32(kEnd)}), 0x109B30},
        // Upload every movie's textures, backwards: dec ecx / sub edx,5C / mov [ebp+8],ecx
        {0x1082AC, {0x49, 0x83, 0xEA, 0x5C, 0x89, 0x4D, 0x08},
         cat({{0x49, 0x83, 0xEA, 0x5C, 0x83, 0xF9, beforeGap, 0x75, 0x0B, 0x81, 0xEA}, gap, {0xB9}, last,
              {0x89, 0x4D, 0x08}}), 0},
        // Unload everything, backwards: dec eax / sub edi,5C / mov [ebp-10],eax
        {0x108130, {0x48, 0x83, 0xEF, 0x5C, 0x89, 0x45, 0xF0},
         cat({{0x48, 0x83, 0xEF, 0x5C, 0x83, 0xF8, beforeGap, 0x75, 0x0B, 0x81, 0xEF}, gap, {0xB8}, last,
              {0x89, 0x45, 0xF0}}), 0},
        // Look for level61 / pbp_editor (two loops, counters from 15 down to 0).
        {0x38FDA, {0x8B, 0x4D, 0xEC, 0x83, 0xC7, 0x5C},
         cat({{0x8B, 0x4D, 0xEC, 0x83, 0xC7, 0x5C, 0x3D}, Le32(kExtraSlots + 1), {0x75, 0x06, 0x81, 0xC7}, gap}), 0},
        {0x39125, {0x83, 0xC0, 0x5C, 0x83, 0xE9, 0x01},
         cat({{0x83, 0xC0, 0x5C, 0x83, 0xE9, 0x01, 0x81, 0xF9}, Le32(kExtraSlots), {0x75, 0x05, 0x05}, gap,
              {0x85, 0xC9}}), 0},
    };
}

// Every change to the game code. `constructVa` / `findVa` are our functions;
// the loop steps are assembled into `cave`, which will be at `caveVa`.
inline std::vector<Patch> BuildPatches(std::uint32_t base, std::uint32_t caveVa, std::uint32_t constructVa,
                                       std::uint32_t findVa, Bytes& cave) {
    constexpr std::uint32_t last = kEnd - 1;
    constexpr std::uint32_t lastOffset = kSlotsOffset + last * kSlotSize;
    std::vector<Patch> patches {
        {0x10C36F, Le32(kOriginalObjectSize), Le32(kObjectSize)}, // new
        {0x107DF2, Le32(kOriginalObjectSize), Le32(kObjectSize)}, // delete
        {0x10C3A0, Branch({0xE8}, 0x10C3A0, 0x107870), Branch({0xE8}, base + 0x10C3A0, constructVa)},
        {0x10B130, {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08}, Branch({0xE9}, base + 0x10B130, findVa)},
        {0x108023, Le32(kNativeSlots - 1), Le32(last)},
        {0x10803A, Le32(0x758), Le32(lastOffset + 8)},
        {0x10826E, Le32(kNativeSlots - 1), Le32(last)},
        {0x108274, Le32(0x750), Le32(lastOffset)},
        {0x38F85, Le32(15), Le32(15 + kExtraSlots)},
        {0x390C6, Le32(15), Le32(15 + kExtraSlots)},
    };
    patches[3].replacement.push_back(0x90);
    for (const auto& step : LoopSteps()) {
        const auto start = caveVa + static_cast<std::uint32_t>(cave.size());
        cave.insert(cave.end(), step.body.begin(), step.body.end());
        const auto here = [&] { return caveVa + static_cast<std::uint32_t>(cave.size()); };
        const auto append = [&](const Bytes& code) { cave.insert(cave.end(), code.begin(), code.end()); };
        if (step.loopRva) append(Branch({0x0F, 0x8C}, here(), base + step.loopRva));
        append(Branch({0xE9}, here(), base + step.rva + static_cast<std::uint32_t>(step.original.size())));
        Bytes jump = Branch({0xE9}, base + step.rva, start);
        jump.resize(step.original.size(), 0x90);
        patches.push_back({step.rva, step.original, std::move(jump)});
    }
    return patches;
}

} // namespace HookCrashers::SWF::MovieSlots::Detail
