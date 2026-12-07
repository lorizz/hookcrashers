// Critical Stat: a fifth character stat (critical hits). See README.md.
#include <HookCrashers.h>

#include "CriticalStatPatches.h"

#include <string>

namespace {

// HookCrashers::Movie plus the failure report the patches expect.
struct PatchMovie : HookCrashers::Movie {
    using HookCrashers::Movie::Movie;
    void Fail(const char* step) const {
        const std::string message = std::string("Critical Stat: ") + Name() + " patch failed at '" + step + "': " + LastError();
        HookCrashers::LogError(message.c_str());
    }
};

bool __stdcall PatchMain(HookCrashersMovie* movie, void*) {
    PatchMovie m(movie);
    return CriticalStat::PatchMain(m);
}

bool __stdcall PatchMap(HookCrashersMovie* movie, void*) {
    PatchMovie m(movie);
    return CriticalStat::PatchMap(m);
}

} // namespace

HOOKCRASHERS_MOD_EXPORT bool __stdcall HookCrashersModInit() {
    // 1..25 points (starts at 1 like the other stats), saved in every
    // character record after agility.
    if (!HookCrashers::RegisterCharacterField("critical", 1, "agility", 1)) {
        HookCrashers::LogError("Critical Stat: could not add the 'critical' character field");
        return false;
    }
    const bool ok = HookCrashers::RegisterMoviePatch("main", PatchMain) &&
                    HookCrashers::RegisterMoviePatch("map_new", PatchMap) &&
                    HookCrashers::RegisterMoviePatch("map", PatchMap);
    HookCrashers::LogInfo(ok ? "Critical Stat: ready" : "Critical Stat: movie patches not registered");
    return ok;
}

HOOKCRASHERS_MOD_EXPORT void __stdcall HookCrashersModShutdown() {}
