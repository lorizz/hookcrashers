#pragma once

// ActionScript 2 bytecode of one DoAction/DoInitAction, as an editable list of
// actions (platform independent, unit tested on the game's movies).
//
// Branches (If/Jump) and function bodies (DefineFunction/DefineFunction2) are
// kept as action indices, so actions can be inserted, replaced or removed and
// Encode() recomputes every offset and body size. Actions that are not edited
// keep their original bytes, including the engine's compact push opcodes
// (0xA0-0xA3) and constant-pool references.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace HookCrashers::SWF::As2 {

enum Op : std::uint8_t {
    End = 0x00,
    ConstantPool = 0x88,
    DefineFunction2 = 0x8E,
    Try = 0x8F,
    With = 0x94,
    Push = 0x96,
    Jump = 0x99,
    DefineFunction = 0x9B,
    If = 0x9D,
};

struct Action {
    std::uint8_t code = 0;
    std::vector<std::uint8_t> data; // payload; for If/Jump and functions it is rebuilt by Encode()
    int target = -1;                // If/Jump: index of the destination action (== size(): the End)
    int bodyEnd = -1;               // DefineFunction(2): index one past the last body action
    std::string text;               // normalized text (see Describe), filled by Decode/Assemble
};

bool IsPush(std::uint8_t code);
bool IsFunction(std::uint8_t code);

class Code {
public:
    // `bytes` is the action stream including the final End (0x00).
    bool Decode(const std::uint8_t* bytes, std::size_t size, std::string& error);
    std::vector<std::uint8_t> Encode() const;

    std::vector<Action> actions;
    // Bytes after the End action (some of the game's blocks have them); kept as is.
    std::vector<std::uint8_t> trailer;

    // Index of the DefineFunction(2) named `name` (or -1). Searches nested
    // functions too.
    int FindFunction(const std::string& name) const;
    // Name of a DefineFunction(2) action.
    static std::string FunctionName(const Action& action);

    // First index >= from and < to where `pattern` matches the normalized text
    // of consecutive actions ("*" matches any single action), or -1.
    int Find(const std::vector<std::string>& pattern, int from = 0, int to = -1) const;

    // Inserts `inserted` before index `at`. Branches that pointed at `at` now
    // land on the inserted code when `branchesToInserted` is true. The
    // inserted actions belong to every function whose body strictly contains
    // `at`; use InsertAtFunctionEnd to append to a body.
    void Insert(int at, std::vector<Action> inserted, bool branchesToInserted = true);
    void InsertAtFunctionEnd(int function, std::vector<Action> inserted);
    // Replaces [from, to) with `replacement`; branches into the range go to
    // its start.
    void Replace(int from, int to, std::vector<Action> replacement);

    // Normalized one-line text of every action (for logs and patterns).
    std::vector<std::string> Lines() const;
};

// Normalized text: "Push r2, 'agility', 4", "GetMember", "If", "Jump",
// "StoreRegister r13", "DefineFunction2 f_Damage(zone, damage_pow, ...)".
// Push values: strings quoted with ', integral numbers without decimals.
std::string Describe(const Action& action, const std::vector<std::string>& pool);

// Opcode of an action name ("GetMember" -> 0x4E), or -1. "Push" is 0x96.
int OpcodeByName(const std::string& name);

// Encodes an action from its parts (used by the assembler).
Action MakeAction(std::uint8_t code, std::vector<std::uint8_t> data = {});

} // namespace HookCrashers::SWF::As2
