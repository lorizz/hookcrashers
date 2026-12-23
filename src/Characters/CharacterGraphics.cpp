#include "CharacterGraphics.h"

#include "CharacterRegistry.h"
#include "../Core/Logger.h"
#include "../SWF/CharacterSprites.h"
#include "../SWF/MoviePatches.h"

#include <windows.h>

#include <fstream>
#include <iterator>
#include <memory>
#include <regex>
#include <string>
#include <vector>

namespace HookCrashers::Characters::Graphics {
namespace {

namespace CS = SWF::CharacterSprites;

std::vector<std::unique_ptr<SWF::Edit::Library>> g_libraries;
std::vector<CS::Addon> g_addons;

bool FileExists(const std::string& path) {
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::string Join(const std::string& directory, const char* file) {
    if (directory.empty()) return file;
    const char last = directory.back();
    return directory + (last == '\\' || last == '/' ? "" : "\\") + file;
}

// Flat character.json: "base", "magic": <int>, "effect": "bleed", "color"/"controller_color": "#RRGGBB".
void ReadSettings(const std::string& path, CS::Addon& addon) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::smatch m;
    if (std::regex_search(text, m, std::regex(R"re("base"\s*:\s*(\d+))re"))) {
        const int base = std::stoi(m[1].str());
        if (base >= 1 && base <= 32) addon.base = base;
        else Core::Logger::Warn("%s: base %d is not a vanilla character (1-32), using 1", path.c_str(), base);
    }
    if (std::regex_search(text, m, std::regex(R"re("magic"\s*:\s*(\d+))re"))) {
        const int magic = std::stoi(m[1].str());
        if (magic >= 1 && magic <= 32) addon.magic = magic;
        else Core::Logger::Warn("%s: magic %d is not a vanilla character (1-32), using 7 (arrows)", path.c_str(), magic);
    }
    if (std::regex_search(text, m, std::regex(R"re("effect"\s*:\s*"([^"]*)")re"))) {
        if (m[1].str() == "bleed") addon.bleed = true;
        else Core::Logger::Warn("%s: unknown effect '%s' (known: bleed)", path.c_str(), m[1].str().c_str());
    }
    if (std::regex_search(text, m, std::regex(R"re("color"\s*:\s*"#?([0-9A-Fa-f]{6})")re"))) {
        addon.hasColor = true;
        addon.color = static_cast<std::uint32_t>(std::stoul(m[1].str(), nullptr, 16));
    }
    if (std::regex_search(text, m, std::regex(R"re("controller_color"\s*:\s*"#?([0-9A-Fa-f]{6})")re"))) {
        addon.hasControllerColor = true;
        addon.controllerColor = static_cast<std::uint32_t>(std::stoul(m[1].str(), nullptr, 16));
    }
}

void Register(const char* movie, std::function<bool(SWF::Edit::Movie&, std::string&)> edit) {
    SWF::MoviePatches::RegisterBuiltin(movie, "HookCrashers (addon character graphics)", std::move(edit));
}

// Body parts with each addon's art: says which parts character.swf draws and
// which ones fall back to the base character.
bool PatchPlayerAndLog(SWF::Edit::Movie& movie, bool fresh, std::string& error) {
    std::vector<CS::PartReport> report;
    if (!CS::PatchPlayer(movie, fresh, g_addons, error, &report)) return false;
    const char* movieName = fresh ? "player_new" : "player";
    for (std::size_t k = 0; k < g_addons.size() && k < report.size(); ++k) {
        const CS::Addon& addon = g_addons[k];
        if (!fresh && addon.classicIndex < 0) continue; // Fresh-only addon: no Classic art expected
        std::string missing;
        for (const std::string& name : report[k].missing) missing += (missing.empty() ? "" : " ") + name;
        Core::Logger::Info("Character '%s' %s: %d/%d body parts from character.swf%s%s", addon.name.c_str(), movieName,
                           report[k].found, report[k].parts, missing.empty() ? "" : "; base character art for: ",
                           missing.c_str());
    }
    return true;
}

} // namespace

void Install() {
    const Registry& registry = Registry::Instance();
    if (registry.AddonCount() <= 0 || !g_addons.empty()) return;
    int classic = 0;
    for (const AddonCharacter& character : registry.Addons()) {
        CS::Addon addon;
        addon.name = character.name;
        addon.classicIndex = character.freshOnly ? -1 : classic++;
        addon.legacyClassicPortrait = FileExists(Join(character.assetDirectory, "portrait_classic.swf"));
        addon.legacyFreshPortrait = FileExists(Join(character.assetDirectory, "portrait.swf"));
        ReadSettings(Join(character.assetDirectory, "character.json"), addon);
        const std::string swf = Join(character.assetDirectory, "character.swf");
        if (FileExists(swf)) {
            auto library = std::make_unique<SWF::Edit::Library>();
            std::string error;
            if (library->LoadFile(swf, error)) {
                addon.library = library.get();
                g_libraries.push_back(std::move(library));
                Core::Logger::Info("Character '%s': character.swf loaded, %u symbols", addon.name.c_str(),
                                   static_cast<unsigned>(addon.library->Symbols().size()));
            } else {
                Core::Logger::Error("Character '%s': %s", addon.name.c_str(), error.c_str());
            }
        }
        Core::Logger::Info("Character '%s' graphics: base=%d classicIndex=%d color=%d", addon.name.c_str(), addon.base,
                           addon.classicIndex, addon.hasColor ? 1 : 0);
        if (addon.bleed) {
            Core::Logger::Info("Character '%s' magic makes enemies bleed (%s)", addon.name.c_str(),
                               addon.library && addon.library->Find("magic_bleed") ? "magic_bleed" : "blood drops");
            const int type = CS::MagicType(addon.magic);
            if (type <= 4 || type == 12 || type == 25 || type == 27)
                Core::Logger::Warn("Character '%s': the magic of character %d has an element, so it does not cause bleeding",
                                   addon.name.c_str(), addon.magic);
        }
        if (CS::HasMagicArt(addon)) {
            std::string art;
            for (const char* symbol : {"magic_splash", "magic_projectile", "magic_impact", "magic_jump"})
                art += std::string(" ") + symbol + (addon.library->Find(symbol) ? "=own" : "=vanilla");
            Core::Logger::Info("Character '%s' magic of character %d, art:%s", addon.name.c_str(), addon.magic, art.c_str());
            if (addon.library->Find("magic_splash") && !CS::HasSplashChain(addon.magic))
                Core::Logger::Warn("Character '%s': the ground magic of character %d cannot be replaced, magic_splash is not used",
                                   addon.name.c_str(), addon.magic);
        }
        g_addons.push_back(std::move(addon));
    }

    const int firstAddonId = registry.FirstAddonId();
    const int firstWorkshopId = registry.FirstWorkshopId();
    Register("main", [firstAddonId, firstWorkshopId](SWF::Edit::Movie& movie, std::string& error) {
        return CS::PatchMain(movie, g_addons, firstAddonId, firstWorkshopId, error) &&
               CS::PatchMainMagic(movie, g_addons, firstAddonId, error);
    });
    Register("fx", [](SWF::Edit::Movie& movie, std::string& error) {
        return CS::PatchFxMagic(movie, g_addons, error);
    });
    Register("player", [](SWF::Edit::Movie& movie, std::string& error) {
        return PatchPlayerAndLog(movie, false, error);
    });
    Register("player_new", [](SWF::Edit::Movie& movie, std::string& error) {
        return PatchPlayerAndLog(movie, true, error);
    });
    Register("map", [firstAddonId](SWF::Edit::Movie& movie, std::string& error) {
        return CS::PatchMapPortraits(movie, false, g_addons, error) &&
               CS::PatchStatColors(movie, g_addons, firstAddonId, error);
    });
    Register("map_new", [firstAddonId](SWF::Edit::Movie& movie, std::string& error) {
        return CS::PatchMapPortraits(movie, true, g_addons, error) &&
               CS::PatchStatColors(movie, g_addons, firstAddonId, error);
    });
    Register("lobby", [](SWF::Edit::Movie& movie, std::string& error) {
        return CS::PatchLobbyPortraits(movie, g_addons, error);
    });
    Register("menu", [](SWF::Edit::Movie& movie, std::string& error) {
        return CS::PatchMenu(movie, g_addons, error);
    });
}

} // namespace HookCrashers::Characters::Graphics
