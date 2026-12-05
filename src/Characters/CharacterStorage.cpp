#include "CharacterStorage.h"

#include "CharacterFields.h"
#include "CharacterRegistry.h"
#include "../Core/Logger.h"
#include "../Core/Memory.h"
#include "../Localization/LocalizationSystem.h"
#include "../NativeDB/Classes.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <string>

// RVAs of castle.exe 0x6A4D42BF; ReadStorage/WriteStorage are cases 0x3F/0x40 of
// the AS2 dispatcher (RVA 0x11B766 / 0x11B7C6).
namespace HookCrashers::Characters::Storage {
namespace {

constexpr std::uintptr_t kSaveManagerPointerRva = 0x391280; // manager; +0x14 + port*4 -> save stream
constexpr std::uintptr_t kReadIntegerArgumentRva = 0x115E50; // fastcall u32(SWFArgument*)
constexpr std::uint16_t kReadStorage = 0x3F;
constexpr std::uint16_t kWriteStorage = 0x40;
constexpr std::uint32_t kStringArgument = 8;

struct SWFArgument {
    std::uint32_t unknown0;
    std::uint32_t type;
    std::uint32_t unknown8;
    union { std::uint32_t raw; std::uint16_t stringId; } value;
};

struct SWFReturn {
    std::uint32_t status;
    std::uint32_t type;
    std::uint32_t padding;
    std::int32_t value;
};

// The game's save stream (one per local player).
struct SaveStream {
    std::uint8_t valid;
    std::uint8_t pad[3];
    std::uint8_t* buffer;
    std::uint32_t size;
    std::uint32_t position;
};

std::array<std::atomic<int>, 4> g_currentRecord {-1, -1, -1, -1};

SaveStream* Stream(int port) {
    if (port < 0 || port > 3) return nullptr;
    const auto manager = *reinterpret_cast<std::uintptr_t*>(Core::Memory::Va(kSaveManagerPointerRva));
    if (!manager) return nullptr;
    auto* stream = *reinterpret_cast<SaveStream**>(manager + 0x14 + port * 4);
    return stream && stream->valid && stream->buffer ? stream : nullptr;
}

std::uint32_t ReadInteger(void* argument) {
    using ReadIntegerFn = std::uint32_t(__fastcall*)(void*);
    return reinterpret_cast<ReadIntegerFn>(Core::Memory::Va(kReadIntegerArgumentRva))(argument);
}

std::uint8_t* Record(int port, int record, const CharacterField& field) {
    SaveStream* stream = Stream(port);
    const Registry& registry = Registry::Instance();
    if (!stream || record < 0 || record >= registry.SaveCharacterSlotCount()) return nullptr;
    const std::size_t start = NativeDB::kGlobalDataSize + static_cast<std::size_t>(registry.RecordSize()) * record;
    if (start + field.offset + field.size > stream->size) return nullptr;
    return stream->buffer + start;
}

void TrackOffset(int port, std::uint32_t offset) {
    if (port < 0 || port > 3) return;
    const Registry& registry = Registry::Instance();
    const std::uint32_t stride = static_cast<std::uint32_t>(registry.RecordSize());
    const std::uint32_t end = static_cast<std::uint32_t>(registry.KeybindsOffset());
    if (offset >= NativeDB::kGlobalDataSize && offset < end) {
        g_currentRecord[port] = static_cast<int>((offset - NativeDB::kGlobalDataSize) / stride);
    }
}

void SetInteger(std::uint32_t* raw, std::int32_t value) {
    auto* result = reinterpret_cast<SWFReturn*>(raw);
    if (!result) return;
    result->status = 0;
    result->type = 4;
    result->padding = 0;
    result->value = value;
}

const std::string* FieldName(void* argument) {
    auto* arg = static_cast<SWFArgument*>(argument);
    if (!arg || arg->type != kStringArgument) return nullptr;
    return Localization::SwfString(arg->value.stringId);
}

} // namespace

int CurrentRecord(int port) {
    return port >= 0 && port < 4 ? g_currentRecord[port].load() : -1;
}

bool ReadField(int port, int record, const char* name, std::uint64_t& value) {
    const CharacterField* field = name ? FieldRegistry::Instance().Find(name) : nullptr;
    const std::uint8_t* bytes = field ? Record(port, record, *field) : nullptr;
    if (!bytes) return false;
    value = ReadFieldValue(bytes, *field);
    return true;
}

bool WriteField(int port, int record, const char* name, std::uint64_t value) {
    const CharacterField* field = name ? FieldRegistry::Instance().Find(name) : nullptr;
    std::uint8_t* bytes = field ? Record(port, record, *field) : nullptr;
    if (!bytes) return false;
    WriteFieldValue(bytes, *field, value);
    return true;
}

bool HandleNative(std::uint32_t functionId, int paramCount, void** args, std::uint32_t* result) {
    const std::uint16_t id = static_cast<std::uint16_t>(functionId & 0xFFFFu);
    if ((id != kReadStorage && id != kWriteStorage) || paramCount < 1 || !args || !args[0]) return false;

    const std::string* name = paramCount >= 2 && args[1] ? FieldName(args[1]) : nullptr;
    const int port = static_cast<int>(ReadInteger(args[0]));
    if (!name) {
        // Vanilla call: remember which character record the port works on.
        const bool seeks = (id == kReadStorage && paramCount == 2) || (id == kWriteStorage && paramCount == 3);
        if (seeks && args[1]) TrackOffset(port, ReadInteger(args[1]));
        return false;
    }

    if (id == kReadStorage) {
        const int record = paramCount >= 3 && args[2] ? static_cast<int>(ReadInteger(args[2])) : CurrentRecord(port);
        std::uint64_t value = 0;
        if (!ReadField(port, record, name->c_str(), value)) {
            Core::Logger::Warn("ReadStorage(%d, \"%s\") failed: unknown field or no character record (record=%d)",
                               port, name->c_str(), record);
            value = 0;
        }
        SetInteger(result, static_cast<std::int32_t>(value));
        return true;
    }

    if (paramCount < 3 || !args[2]) return true;
    const std::uint32_t value = ReadInteger(args[2]);
    const int record = paramCount >= 4 && args[3] ? static_cast<int>(ReadInteger(args[3])) : CurrentRecord(port);
    if (!WriteField(port, record, name->c_str(), value)) {
        Core::Logger::Warn("WriteStorage(%d, \"%s\") failed: unknown field or no character record (record=%d)",
                           port, name->c_str(), record);
    }
    return true;
}

} // namespace HookCrashers::Characters::Storage
