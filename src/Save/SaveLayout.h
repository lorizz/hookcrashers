#pragma once

// Character-slot layout of a decrypted Castle Crashers save, platform independent.
//
//   0x000  global data (0x40)
//   0x040  32 base characters       (stride bytes each: 0x30 + mod fields)
//   ...    N addon characters        (HookCrashers, in registration order)
//   ...    10 workshop characters
//   ...    zero padding up to a multiple of 8 (only with mod fields)
//   ...    keybinds (0x2C)
//   end-4  checksum
//
// The game encrypts the save in 8-byte Blowfish blocks and rounds the last
// block up past the end of the buffer, so a save whose size is not a multiple
// of 8 loses its last bytes (and its checksum) when written. With 0x30-byte
// records the size is always a multiple of 8; larger records get padding
// before the keybinds (0x2C + 4 = 0x30 bytes of tail keep the alignment).
//
// Vanilla is N = 0 (0x850 bytes). Remap() moves a save from one addon list to
// another by character key, so adding, removing or reordering mods never shifts
// another character's progress. Characters that are no longer installed go to
// a stash (kept in the slot metadata) and come back when the mod returns.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace HookCrashers::Save::Layout {

constexpr std::size_t kGlobalSize = 0x40;
constexpr std::size_t kCharacterSize = 0x30;
constexpr std::size_t kBaseCharacters = 32;
constexpr std::size_t kWorkshopCharacters = 10;
constexpr std::size_t kVanillaSize = 0x850;
constexpr std::size_t kTailSize = 0x2C + 4;   // keybinds + checksum
constexpr std::size_t kFirstAddonOffset = kGlobalSize + kBaseCharacters * kCharacterSize; // 0x640

// Stashed records are kept in the slot's current record format.
using CharacterBytes = std::vector<std::uint8_t>;
using Stash = std::map<std::string, CharacterBytes>;

// A mod field of the character record (after the vanilla 0x30 bytes).
struct FieldInfo {
    std::string name;
    std::size_t size = 0;
    std::vector<std::uint8_t> defaultValue; // `size` bytes; only used for the target format
    bool operator==(const FieldInfo& other) const { return name == other.name && size == other.size; }
    bool operator!=(const FieldInfo& other) const { return !(*this == other); }
};

// Record layout: the vanilla 0x30 bytes followed by `extras`, in order.
struct RecordFormat {
    std::vector<FieldInfo> extras;
    std::size_t Stride() const;
    bool operator==(const RecordFormat& other) const { return extras == other.extras; }
    bool operator!=(const RecordFormat& other) const { return !(*this == other); }
};

// Copies the vanilla bytes, then every field of `to` from the field of the same
// name in `from` (the common bytes when the size changed); missing fields get
// their default value.
void ConvertRecord(const std::uint8_t* source, const RecordFormat& from, std::uint8_t* target, const RecordFormat& to);
// Converts every stashed record from one format to the other.
void ConvertStash(Stash& stash, const RecordFormat& from, const RecordFormat& to);
// Fills the default data of addon `addonIndex` (0-based) of the new layout.
using InitAddon = std::function<void(std::size_t addonIndex, std::uint8_t* character)>;

constexpr std::size_t kSaveAlignment = 8;
// Offset of the keybinds: the end of the records, rounded up to kSaveAlignment.
constexpr std::size_t KeybindsOffsetFor(std::size_t recordsEnd) {
    return (recordsEnd + kSaveAlignment - 1) / kSaveAlignment * kSaveAlignment;
}
constexpr std::size_t SizeFor(std::size_t addonCount, std::size_t stride = kCharacterSize) {
    return KeybindsOffsetFor(kGlobalSize + (kBaseCharacters + addonCount + kWorkshopCharacters) * stride) + kTailSize;
}
constexpr std::size_t FirstAddonOffset(std::size_t stride) {
    return kGlobalSize + kBaseCharacters * stride;
}

// Saves written by 5.4.0 development builds with mod fields had no padding:
// their size was not a multiple of 8 and the game cut the last cipher block,
// losing only checksum bytes (size % 8 <= 3: the first one survives and
// is checked). `plain` (decrypted, with the
// cut bytes still encrypted) becomes the padded layout with a fresh checksum.
// False when the size is aligned already or more than the checksum was lost.
bool RepairUnalignedSave(std::vector<std::uint8_t>& plain);

// Addon count implied by a save size, or -1 if the size is not a valid layout.
int AddonCountForSize(std::size_t size, std::size_t stride = kCharacterSize);

// Stable keys for an addon list: the character name, with "#2", "#3"... appended
// to repeated names so each slot has its own key.
std::vector<std::string> MakeKeys(const std::vector<std::string>& names);

// Separator between the owning mod and the character name in a key.
constexpr char kOwnerSeparator = '/';

// Mod name as used in keys: lower snake case ("Halloween Variety Pack" ->
// "halloween_variety_pack"). ASCII letters are lowercased, runs of other ASCII
// characters become one '_', bytes >= 0x80 (UTF-8) are kept.
std::string OwnerId(const std::string& modName);

// Run of consecutive addons registered by one mod (registration order).
struct OwnerRun {
    std::string owner;
    std::size_t count = 0;
};

// Keys of the form "<OwnerId(mod)>/<character>" so two mods may register the same
// name and a mod's characters keep their keys whatever the load order is.
// Addons not covered by `owners` (registered outside the mod scan) keep the
// bare name.
std::vector<std::string> NamespacedKeys(const std::vector<std::string>& names, const std::vector<OwnerRun>& owners);

// Saves written by 5.3.0 used bare keys (MakeKeys of the names). Maps every
// bare key that matches one of the current characters to that character's
// namespaced key; other keys are returned unchanged. Stash keys likewise.
// Returns true if anything changed.
bool UpgradeBareKeys(std::vector<std::string>& keys,
                     Stash& stash,
                     const std::vector<std::string>& currentNames,
                     const std::vector<std::string>& currentKeys);

struct RemapReport {
    std::size_t kept = 0;       // addon characters found in the old layout
    std::size_t restored = 0;   // taken back from the stash
    std::size_t created = 0;    // new characters (default data)
    std::size_t stashed = 0;    // old characters no longer installed
};

// `plain` must be a decrypted save with plain.size() == SizeFor(oldKeys.size(), oldFormat.Stride()).
// Every record (base, addon, workshop, stash) is converted to `newFormat`.
// On success `out` holds the remapped save with a fresh checksum.
bool Remap(const std::vector<std::uint8_t>& plain,
           const std::vector<std::string>& oldKeys,
           const RecordFormat& oldFormat,
           const std::vector<std::string>& newKeys,
           const RecordFormat& newFormat,
           Stash& stash,
           const InitAddon& initAddon,
           std::vector<std::uint8_t>& out,
           RemapReport& report,
           std::string& error);

// Same, with vanilla 0x30-byte records on both sides.
bool Remap(const std::vector<std::uint8_t>& plain,
           const std::vector<std::string>& oldKeys,
           const std::vector<std::string>& newKeys,
           Stash& stash,
           const InitAddon& initAddon,
           std::vector<std::uint8_t>& out,
           RemapReport& report,
           std::string& error);

bool SameLayout(const std::vector<std::string>& a, const std::vector<std::string>& b);

} // namespace HookCrashers::Save::Layout
