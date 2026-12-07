#pragma once

#include "SWFStructures.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Movie API runtime: mods register patches per movie (HookCrashers_RegisterMoviePatch);
// they run on an editable copy when the movie loads (Cok6LoadHook).
namespace HookCrashers::SWF::MoviePatches {

bool HasPatches();
// "data/swf/map_new.cok6" -> "map_new".
std::string MovieName(const std::string& path);
// Applies the patches registered for the movie. On success the scene uses a
// new buffer, which is appended to `owned` (kept alive by the caller).
bool Apply(SWFScene* scene, const std::string& path, std::vector<std::unique_ptr<std::vector<std::uint8_t>>>& owned);

} // namespace HookCrashers::SWF::MoviePatches
