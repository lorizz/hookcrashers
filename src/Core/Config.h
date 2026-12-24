#pragma once

#include <string>

namespace HookCrashers::Core::Config {

enum class UpdateChannel {
    Stable,
    Testing
};

struct RuntimeConfig {
    bool updatesEnabled = true;
    UpdateChannel channel = UpdateChannel::Stable;
    std::string testingKey;
    bool showExternalConsole = false;
    bool enableOverlay = true;
    unsigned int overlayToggleKey = 0x24; // VK_HOME
    unsigned int gamePoolMiB = 3072; // Limit only: 576 MiB original pool plus arenas added on demand.
    bool texturePages = true; // Texture pixels outside the game's 4 GiB (see TexturePages.h).
};

RuntimeConfig LoadOrCreate(const std::string& moduleDirectory);
const char* ChannelName(UpdateChannel channel);

} // namespace HookCrashers::Core::Config

