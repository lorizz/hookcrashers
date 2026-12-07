#include "SaveLayout.h"

#include "SaveCrypto.h"

#include <algorithm>
#include <cstring>

namespace HookCrashers::Save::Layout {

int AddonCountForSize(std::size_t size, std::size_t stride) {
    if (stride < kCharacterSize || size < SizeFor(0, stride)) return -1;
    // The padding before the keybinds is under 8 bytes (less than a record),
    // so the count is this estimate or the next one.
    const std::size_t estimate = (size - SizeFor(0, stride)) / stride;
    for (std::size_t count = estimate; count <= estimate + 1; ++count) {
        if (SizeFor(count, stride) == size) return static_cast<int>(count);
    }
    return -1;
}

bool RepairUnalignedSave(std::vector<std::uint8_t>& plain) {
    const std::size_t size = plain.size();
    const std::size_t cut = size % kSaveAlignment;
    if (cut == 0 || cut > 3 || size < kGlobalSize + kTailSize) return false;
    // The first checksum byte is in the last whole block: it must match, or
    // this is not such a save (other Steam account, damaged file).
    if ((Crypto::Checksum(plain.data(), size) & 0xFF) != plain[size - 4]) return false;
    const std::size_t recordsEnd = size - kTailSize;
    std::vector<std::uint8_t> fixed(plain.begin(), plain.begin() + static_cast<std::ptrdiff_t>(recordsEnd));
    fixed.resize(KeybindsOffsetFor(recordsEnd), 0);
    fixed.insert(fixed.end(), plain.end() - static_cast<std::ptrdiff_t>(kTailSize), plain.end());
    Crypto::StoreChecksum(fixed);
    plain = std::move(fixed);
    return true;
}

std::size_t RecordFormat::Stride() const {
    std::size_t stride = kCharacterSize;
    for (const FieldInfo& field : extras) stride += field.size;
    return stride;
}

void ConvertRecord(const std::uint8_t* source, const RecordFormat& from, std::uint8_t* target, const RecordFormat& to) {
    std::memcpy(target, source, kCharacterSize);
    std::size_t targetOffset = kCharacterSize;
    for (const FieldInfo& field : to.extras) {
        std::uint8_t* out = target + targetOffset;
        std::memset(out, 0, field.size);
        std::memcpy(out, field.defaultValue.data(), (std::min)(field.size, field.defaultValue.size()));
        std::size_t sourceOffset = kCharacterSize;
        for (const FieldInfo& old : from.extras) {
            if (old.name == field.name) {
                std::memcpy(out, source + sourceOffset, (std::min)(old.size, field.size));
                if (field.size > old.size) std::memset(out + old.size, 0, field.size - old.size);
                break;
            }
            sourceOffset += old.size;
        }
        targetOffset += field.size;
    }
}

void ConvertStash(Stash& stash, const RecordFormat& from, const RecordFormat& to) {
    if (from == to) return;
    const std::size_t oldStride = from.Stride(), newStride = to.Stride();
    for (auto it = stash.begin(); it != stash.end();) {
        if (it->second.size() != oldStride) {
            it = stash.erase(it); // unreadable entry
            continue;
        }
        CharacterBytes converted(newStride, 0);
        ConvertRecord(it->second.data(), from, converted.data(), to);
        it->second.swap(converted);
        ++it;
    }
}

std::vector<std::string> MakeKeys(const std::vector<std::string>& names) {
    std::vector<std::string> keys;
    keys.reserve(names.size());
    std::map<std::string, int> seen;
    for (const std::string& name : names) {
        const int count = ++seen[name];
        keys.push_back(count == 1 ? name : name + "#" + std::to_string(count));
    }
    return keys;
}

std::string OwnerId(const std::string& modName) {
    std::string id;
    bool pendingSeparator = false;
    for (const char ch : modName) {
        const unsigned char c = static_cast<unsigned char>(ch);
        const bool keep = c >= 0x80 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!keep) {
            pendingSeparator = !id.empty();
            continue;
        }
        if (pendingSeparator) id.push_back('_');
        pendingSeparator = false;
        id.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : ch);
    }
    return id;
}

std::vector<std::string> NamespacedKeys(const std::vector<std::string>& names, const std::vector<OwnerRun>& owners) {
    std::vector<std::string> keys;
    keys.reserve(names.size());
    std::size_t run = 0, usedInRun = 0;
    for (const std::string& name : names) {
        while (run < owners.size() && usedInRun >= owners[run].count) {
            ++run;
            usedInRun = 0;
        }
        const std::string owner = run < owners.size() ? OwnerId(owners[run].owner) : std::string();
        if (!owner.empty()) {
            keys.push_back(owner + kOwnerSeparator + name);
        } else {
            keys.push_back(name);
        }
        ++usedInRun;
    }
    return MakeKeys(keys);
}

bool UpgradeBareKeys(std::vector<std::string>& keys,
                     Stash& stash,
                     const std::vector<std::string>& currentNames,
                     const std::vector<std::string>& currentKeys) {
    if (currentNames.size() != currentKeys.size()) return false;
    const std::vector<std::string> bare = MakeKeys(currentNames);
    auto upgrade = [&](const std::string& key) -> std::string {
        if (key.find(kOwnerSeparator) != std::string::npos) return key;
        const auto found = std::find(bare.begin(), bare.end(), key);
        return found == bare.end() ? key : currentKeys[static_cast<std::size_t>(found - bare.begin())];
    };

    std::vector<std::string> upgraded;
    upgraded.reserve(keys.size());
    for (const std::string& key : keys) upgraded.push_back(upgrade(key));
    Stash upgradedStash;
    for (const auto& [key, bytes] : stash) {
        if (!upgradedStash.emplace(upgrade(key), bytes).second) return false;
    }
    if (MakeKeys(upgraded) != upgraded) return false;
    for (const std::string& key : upgraded) {
        if (upgradedStash.count(key)) return false;
    }
    const bool changed = upgraded != keys || upgradedStash != stash;
    keys = std::move(upgraded);
    stash = std::move(upgradedStash);
    return changed;
}

bool SameLayout(const std::vector<std::string>& a, const std::vector<std::string>& b) {
    return a == b;
}

bool Remap(const std::vector<std::uint8_t>& plain,
           const std::vector<std::string>& oldKeys,
           const std::vector<std::string>& newKeys,
           Stash& stash,
           const InitAddon& initAddon,
           std::vector<std::uint8_t>& out,
           RemapReport& report,
           std::string& error) {
    return Remap(plain, oldKeys, RecordFormat {}, newKeys, RecordFormat {}, stash, initAddon, out, report, error);
}

bool Remap(const std::vector<std::uint8_t>& plain,
           const std::vector<std::string>& oldKeys,
           const RecordFormat& oldFormat,
           const std::vector<std::string>& newKeys,
           const RecordFormat& newFormat,
           Stash& stash,
           const InitAddon& initAddon,
           std::vector<std::uint8_t>& out,
           RemapReport& report,
           std::string& error) {
    report = {};
    const std::size_t oldCount = oldKeys.size();
    const std::size_t newCount = newKeys.size();
    const std::size_t oldStride = oldFormat.Stride();
    const std::size_t newStride = newFormat.Stride();
    if (plain.size() != SizeFor(oldCount, oldStride)) {
        error = "save size does not match its recorded character list";
        return false;
    }
    if (MakeKeys(oldKeys) != oldKeys || MakeKeys(newKeys) != newKeys) {
        error = "character keys are not unique";
        return false;
    }
    ConvertStash(stash, oldFormat, newFormat);

    std::vector<std::uint8_t> result(SizeFor(newCount, newStride), 0);
    std::memcpy(result.data(), plain.data(), kGlobalSize);
    auto oldRecord = [&](std::size_t index) { return &plain[kGlobalSize + index * oldStride]; };
    auto newRecord = [&](std::size_t index) { return &result[kGlobalSize + index * newStride]; };

    for (std::size_t b = 0; b < kBaseCharacters; ++b) {
        ConvertRecord(oldRecord(b), oldFormat, newRecord(b), newFormat);
    }

    std::vector<bool> used(oldCount, false);
    for (std::size_t n = 0; n < newCount; ++n) {
        std::uint8_t* target = newRecord(kBaseCharacters + n);
        const auto found = std::find(oldKeys.begin(), oldKeys.end(), newKeys[n]);
        if (found != oldKeys.end()) {
            const std::size_t o = static_cast<std::size_t>(found - oldKeys.begin());
            ConvertRecord(oldRecord(kBaseCharacters + o), oldFormat, target, newFormat);
            used[o] = true;
            ++report.kept;
            continue;
        }
        const auto stashed = stash.find(newKeys[n]);
        if (stashed != stash.end()) {
            std::memcpy(target, stashed->second.data(), newStride);
            stash.erase(stashed);
            ++report.restored;
            continue;
        }
        // Mod fields get their defaults; the callback fills the vanilla bytes.
        std::vector<std::uint8_t> blank(kCharacterSize, 0);
        ConvertRecord(blank.data(), RecordFormat {}, target, newFormat);
        if (initAddon) {
            initAddon(n, target);
        }
        ++report.created;
    }

    for (std::size_t o = 0; o < oldCount; ++o) {
        if (used[o]) {
            continue;
        }
        CharacterBytes bytes(newStride, 0);
        ConvertRecord(oldRecord(kBaseCharacters + o), oldFormat, bytes.data(), newFormat);
        stash[oldKeys[o]] = std::move(bytes);
        ++report.stashed;
    }

    for (std::size_t w = 0; w < kWorkshopCharacters; ++w) {
        ConvertRecord(oldRecord(kBaseCharacters + oldCount + w), oldFormat,
                      newRecord(kBaseCharacters + newCount + w), newFormat);
    }
    std::memcpy(&result[result.size() - kTailSize], &plain[plain.size() - kTailSize], kTailSize);

    Crypto::StoreChecksum(result);
    out.swap(result);
    return true;
}

} // namespace HookCrashers::Save::Layout
