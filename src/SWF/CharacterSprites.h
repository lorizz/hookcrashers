#pragma once

// Graphics of addon characters in the game movies (docs/character-sprite-injections.md).
// Every sprite tied to a character gets frames for the addons: the body parts
// (player, player_new), the HUD portrait (main), the map portraits (map,
// map_new) and the select portraits (lobby). The art comes from the symbols
// that `characters/<name>/character.swf` exports; a missing symbol repeats
// the frame of the addon's base character.
// Platform independent and unit tested.
#include "Edit/FrameOps.h"
#include "Edit/ShapeColors.h"
#include "Edit/SwfImport.h"
#include "Edit/SwfMovie.h"

#include <cstdint>
#include <string>
#include <vector>

namespace HookCrashers::SWF::CharacterSprites {

// Frame of the first addon in the body part sprites and in the HUD portrait
// (the vanilla HUD portrait has 174 frames, the parts at most 120). The
// fresh HUD portrait is at this frame + 100, as in vanilla.
constexpr int kAddonPartFrame = 175;
constexpr int kHudFreshOffset = 100;
// Select and map portraits: character p at frame p + 3 (Classic), p + 103
// (Fresh). The addon Fresh frames are inserted after frame 135.
constexpr int kClassicPortraitOffset = 3;
constexpr int kFreshPortraitOffset = 103;
constexpr int kFreshPortraitLastVanilla = 135;
// Addon portraits that fit between the vanilla Classic ones and the Fresh
// ones (frames 36 to 102; the frame after the last one removes the object).
constexpr int kMaxClassicPortraits = 67;

struct Addon {
    std::string name;
    int base = 1;                         // vanilla character (1-based) missing art comes from
    const Edit::Library* library = nullptr; // character.swf (may be null)
    int classicIndex = -1;                // index among the Classic addons (-1: Fresh only)
    bool hasColor = false;
    std::uint32_t color = 0;              // 0xRRGGBB tint of the character
    bool hasControllerColor = false;
    std::uint32_t controllerColor = 0;    // 0xRRGGBB controller light
    int magic = 7;                        // vanilla character whose magic it uses (7: the Thief's arrows)
    bool bleed = false;                   // its magic makes enemies bleed
    bool legacyClassicPortrait = false;   // portrait_classic.swf (lobby, Cok6LoadHook)
    bool legacyFreshPortrait = false;     // portrait.swf
};

// helmet/shield/emblem of vanilla character p (main.swf f_SpawnPlayer).
struct PartFrames {
    int helmet = 0, shield = 0, emblem = 0;
};
PartFrames VanillaPartFrames(int p);

// A body part: a sprite that goes to the frame of a player field.
struct PartSprite {
    std::uint16_t id = 0;
    char field = 0;    // 'h' helmet, 's' shield, 'e' emblem (f_Emblem and f_Belt)
    int skinSlot = 0;  // AttachSkinGraphic slot (player_new), 0 if none
};
std::vector<PartSprite> FindPartSprites(Edit::Movie& movie);
// Export name of a part's art in character.swf by sprite id: old_<id>,
// new_slotNN, new_<id> (player_new parts without a skin slot).
std::string PartSymbol(const PartSprite& part, bool fresh);
// Names the loader accepts for a part, preferred first: in player_new the only
// part of its field without a skin slot is also new_helmet / new_shield /
// new_belt, which does not change with the game's sprite ids.
std::vector<std::string> PartSymbols(const std::vector<PartSprite>& parts, const PartSprite& part, bool fresh);

// What PatchPlayer found in one addon's character.swf.
struct PartReport {
    int parts = 0;                     // body part sprites in the movie
    int found = 0;                     // drawn from character.swf
    std::vector<std::string> missing;  // preferred names of the others (base character's art)
};

// Places recolored copies of the characters of `list`: the art's main color
// becomes `color` (Edit::HueMap); greys, whites, blacks and other hues stay.
bool RecolorDisplayList(Edit::Movie& movie, Edit::DisplayList& list, Edit::Rgb color, std::string& error);

// player / player_new: frame kAddonPartFrame + k of every part. `report`, if
// given, gets one entry per addon.
bool PatchPlayer(Edit::Movie& movie, bool fresh, const std::vector<Addon>& addons, std::string& error,
                 std::vector<PartReport>* report = nullptr);

// main: addons use frames kAddonPartFrame + k, workshop characters (shifted
// by the addons) keep their vanilla frames; HUD portraits and colors.
bool PatchMain(Edit::Movie& movie, const std::vector<Addon>& addons, int firstAddonId, int firstWorkshopId,
               std::string& error);

// map (Classic) / map_new (Fresh): the portrait with labels customslots_*.
bool PatchMapPortraits(Edit::Movie& movie, bool fresh, const std::vector<Addon>& addons, std::string& error);

// map / map_new: the stat screen's pips and highlight get, for every addon
// with a color, the red knight's recolored to that color (others: grey).
bool PatchStatColors(Edit::Movie& movie, const std::vector<Addon>& addons, int firstAddonId, std::string& error);

// lobby: the Classic selectors list every id up to the last addon. Painter Jr.
// (id 32, Fresh only: he had an empty portrait) and the Fresh only addons are
// listed only with the Fresh graphics on.
bool PatchClassicRoster(Edit::Movie& movie, const std::vector<int>& freshOnlyIds, std::string& error);

// lobby: art of the select portraits (the frames are added by Cok6LoadHook).
bool PatchLobbyPortraits(Edit::Movie& movie, const std::vector<Addon>& addons, std::string& error);

// menu: the portrait of the player card (`stats`, character p at frame p
// Classic, p + 100 Fresh) and of its Fresh overlay (`pbp_charicons_stats`).
// The addon Fresh frames are inserted after frame 132 (workshop slots follow).
constexpr int kMenuFreshOffset = 100;
constexpr int kMenuFreshLastVanilla = 132;
bool PatchMenu(Edit::Movie& movie, const std::vector<Addon>& addons, std::string& error);

// Magic. An addon has the magic type of its `magic` character: damage,
// sounds and moves are the vanilla ones. character.swf can replace the art:
//   magic_splash      ground magic (one step of the chain; frame labels "hit"
//                     and "chain" say when it hits and starts the next step)
//   magic_projectile  the shot in the air (loops)
//   magic_impact      where the shot hits
//   magic_jump        the magic jump
//   magic_bleed       drawn on a bleeding enemy (default: the game's blood drops)
// Bleeding is poison (time, strength, resistances) with its own color and
// effect; only magic damage without an element causes it.
// Art plays once, except the projectile; a missing symbol keeps the vanilla art.
int MagicType(int character);
// Whether that character's ground magic is a chain magic_splash can replace.
bool HasSplashChain(int character);
bool HasMagicArt(const Addon& addon);
// main: magic type and art of every addon.
bool PatchMainMagic(Edit::Movie& movie, const std::vector<Addon>& addons, int firstAddonId, std::string& error);
// fx: the frames with the art.
bool PatchFxMagic(Edit::Movie& movie, const std::vector<Addon>& addons, std::string& error);

// The entries of `list` that are drawing only (what a symbol replaces).
Edit::DisplayList ArtOf(Edit::Movie& movie, const Edit::DisplayList& list);

// Sprites with a frame label `label`, in definition order.
std::vector<std::uint16_t> SpritesWithLabel(Edit::Movie& movie, const std::string& label);

} // namespace HookCrashers::SWF::CharacterSprites
