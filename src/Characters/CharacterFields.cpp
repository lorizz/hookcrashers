#include "CharacterFields.h"

#include <algorithm>
#include <cstring>

namespace HookCrashers::Characters {
namespace {

struct VanillaField {
    const char* name;
    std::size_t offset;
    std::size_t size;
};

// NativeDB::CC_CharacterData, by name.
constexpr VanillaField kVanillaFields[] = {
    {"unlocked", 0x00, 1},
    {"level", 0x01, 1},
    {"experience", 0x02, 4},
    {"weapon", 0x06, 1},
    {"animal", 0x07, 1},
    {"strength", 0x08, 1},
    {"defense", 0x09, 1},
    {"magic", 0x0A, 1},
    {"agility", 0x0B, 1},
    {"normal_levels", 0x0C, 3},
    {"potions", 0x0F, 1},
    {"bombs", 0x10, 1},
    {"beefies", 0x11, 1},
    {"relics", 0x12, 1},
    {"gold", 0x13, 4},
    {"insane_mode", 0x17, 1},
    {"insane_levels", 0x18, 3},
    {"skull", 0x1B, 1},
    {"shovel_items", 0x1C, 1},
    {"princess_kisses", 0x1D, 1},
    {"arena_wins", 0x1E, 8},
    {"arena_losses", 0x26, 4},
    {"arena_points", 0x2A, 4},
};

} // namespace

FieldRegistry& FieldRegistry::Instance() {
    static FieldRegistry registry;
    return registry;
}

FieldRegistry::FieldRegistry() {
    Reset();
}

void FieldRegistry::Reset() {
    m_fields.clear();
    for (const VanillaField& field : kVanillaFields) {
        CharacterField entry;
        entry.name = field.name;
        entry.offset = field.offset;
        entry.size = field.size;
        entry.vanilla = true;
        entry.defaultValue.assign(field.size, 0);
        m_fields.push_back(std::move(entry));
    }
    m_vanillaCount = m_fields.size();
    m_stride = kVanillaRecordSize;
    m_frozen = false;
}

bool IsValidFieldName(const std::string& name) {
    if (name.empty() || name.size() > 48 || name[0] < 'a' || name[0] > 'z') return false;
    return std::all_of(name.begin(), name.end(), [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_';
    });
}

bool FieldRegistry::Register(const std::string& name, std::size_t size, const std::string& after,
                             std::uint64_t defaultValue, const std::string& owner, std::string& error) {
    if (m_frozen) {
        error = "character fields must be registered while mods load";
        return false;
    }
    if (!IsValidFieldName(name)) {
        error = "invalid field name '" + name + "' (use a-z, 0-9, _; start with a letter)";
        return false;
    }
    if (Find(name)) {
        error = "character field '" + name + "' already exists";
        return false;
    }
    if (size == 0 || size > kMaxFieldSize) {
        error = "character field '" + name + "' has an invalid size";
        return false;
    }
    if (!after.empty() && !Find(after)) {
        error = "character field '" + name + "': unknown field '" + after + "' in after";
        return false;
    }

    CharacterField field;
    field.name = name;
    field.offset = m_stride;
    field.size = size;
    field.after = after;
    field.owner = owner;
    field.defaultValue.assign(size, 0);
    for (std::size_t i = 0; i < size && i < sizeof(defaultValue); ++i) {
        field.defaultValue[i] = static_cast<std::uint8_t>(defaultValue >> (8 * i));
    }
    m_stride += size;
    m_fields.push_back(std::move(field));
    return true;
}

const CharacterField* FieldRegistry::Find(const std::string& name) const {
    for (const CharacterField& field : m_fields) {
        if (field.name == name) return &field;
    }
    return nullptr;
}

std::vector<const CharacterField*> FieldRegistry::LogicalOrder() const {
    std::vector<const CharacterField*> order;
    for (std::size_t i = 0; i < m_vanillaCount; ++i) order.push_back(&m_fields[i]);
    // Mod fields in registration order; each goes right after its predecessor
    // and after the fields already placed behind that predecessor.
    for (std::size_t i = m_vanillaCount; i < m_fields.size(); ++i) {
        const CharacterField& field = m_fields[i];
        std::size_t at = order.size();
        if (!field.after.empty()) {
            for (std::size_t p = 0; p < order.size(); ++p) {
                if (order[p]->name != field.after) continue;
                at = p + 1;
                while (at < order.size() && !order[at]->vanilla && order[at]->after == field.after) ++at;
                break;
            }
        }
        order.insert(order.begin() + static_cast<std::ptrdiff_t>(at), &field);
    }
    return order;
}

std::vector<CharacterField> FieldRegistry::ModFields() const {
    return {m_fields.begin() + static_cast<std::ptrdiff_t>(m_vanillaCount), m_fields.end()};
}

void FieldRegistry::FillModDefaults(std::uint8_t* record) const {
    if (!record) return;
    for (std::size_t i = m_vanillaCount; i < m_fields.size(); ++i) {
        const CharacterField& field = m_fields[i];
        std::memcpy(record + field.offset, field.defaultValue.data(), field.size);
    }
}

std::uint64_t ReadFieldValue(const std::uint8_t* record, const CharacterField& field) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < field.size && i < 8; ++i) {
        value |= static_cast<std::uint64_t>(record[field.offset + i]) << (8 * i);
    }
    return value;
}

void WriteFieldValue(std::uint8_t* record, const CharacterField& field, std::uint64_t value) {
    for (std::size_t i = 0; i < field.size; ++i) {
        record[field.offset + i] = i < 8 ? static_cast<std::uint8_t>(value >> (8 * i)) : 0;
    }
}

} // namespace HookCrashers::Characters
