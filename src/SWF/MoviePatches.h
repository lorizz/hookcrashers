#pragma once

#include "SWFStructures.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Movie API runtime: mods register patches per movie (HookCrashers_RegisterMoviePatch);
// they run on an editable copy when the movie loads (Cok6LoadHook).
namespace HookCrashers::SWF::Edit { class Movie; }

namespace HookCrashers::SWF::MoviePatches {

bool HasPatches();
// A patch of HookCrashers itself (not a mod): `edit` changes the movie, or sets
// the error and returns false. Registered once per (movie, owner).
void RegisterBuiltin(const std::string& movie, const std::string& owner,
                     std::function<bool(Edit::Movie&, std::string&)> edit);
// "data/swf/map_new.cok6" -> "map_new".
std::string MovieName(const std::string& path);
// Applies the patches registered for the movie. On success the scene uses a
// new buffer, which is appended to `owned` (kept alive by the caller).
bool Apply(SWFScene* scene, const std::string& path, std::vector<std::unique_ptr<std::vector<std::uint8_t>>>& owned);

} // namespace HookCrashers::SWF::MoviePatches
