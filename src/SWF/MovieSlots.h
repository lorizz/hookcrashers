#pragma once

namespace HookCrashers::SWF::MovieSlots {

// Raises the number of SWF movies the game can hold at once from 20 to 200.
// Must run before the game creates its movie manager (DLL attach). All sites are
// checked before the first write; on a mismatch nothing changes.
bool Install();
bool IsInstalled();
const char* FailureReason();

} // namespace HookCrashers::SWF::MovieSlots
