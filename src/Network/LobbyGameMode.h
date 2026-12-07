#pragma once
#include <cstdint>

namespace HookCrashers::Network {
enum class LobbyGameMode : std::uint8_t { Classic = 0, Fresh = 1, Unknown = 0xFF };
constexpr bool IsKnownLobbyMode(LobbyGameMode mode) {
    return mode == LobbyGameMode::Classic || mode == LobbyGameMode::Fresh;
}
// Same authority predicate as the original game's character-sync receiver.
constexpr bool ShouldAdoptHostMode(bool syncEnabled,bool authoritativePeer,bool localHost) {
    return syncEnabled && authoritativePeer && !localHost;
}
// The local Classic/Fresh setting (profile setting 0x120); false when unknown.
bool ReadLocalLobbyGameMode(LobbyGameMode& mode);
// Painter Jr. (the last vanilla character, id 31 counting from 0) exists only
// in Fresh. The Classic selectors scan past it once addons follow it.
constexpr bool IsHiddenInClassic(std::uint32_t characterId) { return characterId == 31; }
inline const char* LobbyGameModeName(LobbyGameMode mode) {
    return mode == LobbyGameMode::Classic ? "Classic" : mode == LobbyGameMode::Fresh ? "Fresh" : "Unknown";
}
}
