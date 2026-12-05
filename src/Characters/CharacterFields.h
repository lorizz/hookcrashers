#pragma once

// Character record fields, by name.
//
// The game stores each character as a record of the save (vanilla 0x30 bytes,
// see NativeDB::CC_CharacterData). Mods can add fields with
// RegisterCharacterField: every record of the save (base, addon and workshop
// characters) grows by the field's size, so the record size ("stride") is
// 0x30 + the size of every registered field, with no upper limit.
//
// Physically the new fields follow the vanilla 0x30 bytes, in registration
// order, so every vanilla field keeps the offset the game code reads. "after"
// only sets the logical order (UI listings, ReadStorage by name); code that
// reads a field by name never needs its physical offset.
//
// Platform independent: unit tested on any host.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace HookCrashers::Characters {

constexpr std::size_t kVanillaRecordSize = 0x30;
constexpr std::size_t kMaxFieldSize = 0x10000;

struct CharacterField {
    std::string name;           // lower-case id, unique among base and mod fields
    std::size_t offset = 0;     // from the start of the record
    std::size_t size = 0;       // bytes
    bool vanilla = false;
    std::string after;          // logical predecessor ("" = after the vanilla fields)
    std::string owner;          // mod that registered it (empty for vanilla)
    std::vector<std::uint8_t> defaultValue; // `size` bytes, used for new and converted records
};

class FieldRegistry {
public:
    static FieldRegistry& Instance();

    FieldRegistry();

    // Adds a field of `size` bytes after `after` (a vanilla or mod field name;
    // empty = after the vanilla fields). `defaultValue` is stored little endian
    // in the first min(size, 8) bytes; the rest is zero. Fails (and changes
    // nothing) when the name is taken or invalid, the size is 0 or larger than
    // kMaxFieldSize, `after` is unknown, or the layout is frozen.
    bool Register(const std::string& name, std::size_t size, const std::string& after,
                  std::uint64_t defaultValue, const std::string& owner, std::string& error);

    // After the game patches are applied the record size must not change.
    void Freeze() { m_frozen = true; }
    bool Frozen() const { return m_frozen; }
    // Tests and full reloads only.
    void Reset();

    const CharacterField* Find(const std::string& name) const;
    // Vanilla fields first (record order), then mod fields (record order).
    const std::vector<CharacterField>& Fields() const { return m_fields; }
    // Every field in logical order (mod fields placed after their "after").
    std::vector<const CharacterField*> LogicalOrder() const;
    std::vector<CharacterField> ModFields() const;
    std::size_t ModFieldCount() const { return m_fields.size() - m_vanillaCount; }

    std::size_t Stride() const { return m_stride; }
    bool IsVanilla() const { return m_stride == kVanillaRecordSize; }

    // Writes the default value of every mod field into `record` (Stride() bytes).
    void FillModDefaults(std::uint8_t* record) const;

private:
    std::vector<CharacterField> m_fields;
    std::size_t m_vanillaCount = 0;
    std::size_t m_stride = kVanillaRecordSize;
    bool m_frozen = false;
};

// Field names: 1..48 characters of a-z, 0-9 and '_', starting with a letter.
bool IsValidFieldName(const std::string& name);

// Reads/writes a field value as an unsigned little-endian integer (first 8
// bytes at most).
std::uint64_t ReadFieldValue(const std::uint8_t* record, const CharacterField& field);
void WriteFieldValue(std::uint8_t* record, const CharacterField& field, std::uint64_t value);

} // namespace HookCrashers::Characters
