#pragma once

#include <cstdint>
#include <string>

namespace HookCrashers::Localization {

bool Install();
void Remove();
void Reset();
bool LoadFile(const std::string& path, const std::string& sourceName);
bool Resolve(const std::string& logicalId, std::string& value);
// Text of an interned SWF string id (as passed to natives), or null.
const std::string* SwfString(std::uint16_t id);

} // namespace HookCrashers::Localization
