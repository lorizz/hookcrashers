#include "CharacterSprites.h"

#include "Edit/As2Assembler.h"
#include "Edit/As2Code.h"
#include "Edit/FrameOps.h"
#include "Edit/MovieOps.h"
#include "Edit/ShapeColors.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <regex>
#include <set>

namespace HookCrashers::SWF::CharacterSprites {
namespace {

using Edit::DisplayList;
using Edit::Movie;
using Edit::Tag;

std::uint16_t DefinedId(const Tag& tag) {
    return tag.payload.size() >= 2 ? static_cast<std::uint16_t>(tag.payload[0] | (tag.payload[1] << 8)) : 0;
}

// Imports of every library into one movie.
class Importer {
public:
    explicit Importer(Movie& movie) : m_movie(movie) {}

    // Id of `symbol` of the addon's library in the movie: 0 when it does not
    // export it, -1 on error.
    int Get(const Addon& addon, const std::string& symbol, std::string& error) {
        if (!addon.library) return 0;
        const std::uint16_t source = addon.library->Find(symbol);
        if (!source) return 0;
        const std::uint16_t id = Edit::ImportSymbol(m_movie, *addon.library, source, m_maps[addon.library], "", error);
        if (!id) {
            error = addon.name + " " + symbol + ": " + error;
            return -1;
        }
        return id;
    }

private:
    Movie& m_movie;
    std::map<const Edit::Library*, Edit::ImportMap> m_maps;
};

bool CallsRootFunction(const Tag& sprite) {
    static const char* kNames[] = {"'f_Helmet'", "'f_Shield'", "'f_Emblem'", "'f_Belt'",
                                   "'f_Flag'",   "'f_Wings'",  "'f_Weapon'"};
    for (const Tag& child : sprite.children) {
        if (child.code == Edit::TagShowFrame) break;
        if (child.code != Edit::TagDoAction) continue;
        As2::Code code;
        std::string error;
        if (!code.Decode(child.payload.data(), child.payload.size(), error)) continue;
        for (const std::string& line : code.Lines()) {
            for (const char* name : kNames) {
                if (line.find(name) != std::string::npos) return true;
            }
        }
    }
    return false;
}

// Drawing only: shapes, morph shapes and sprites without body parts, flag,
// wings or weapon inside (those are driven by the game and stay).
class ArtTest {
public:
    explicit ArtTest(Movie& movie) : m_movie(movie) {}

    bool IsArt(std::uint16_t id) {
        const auto known = m_cache.find(id);
        if (known != m_cache.end()) return known->second;
        m_cache[id] = false; // cycles
        const Tag* tag = m_movie.FindDefinition(id);
        bool art = false;
        if (tag) {
            switch (tag->code) {
            case 2: case 22: case 32: case 83: case 46: case 84:
                art = true;
                break;
            case Edit::TagDefineSprite:
                art = !CallsRootFunction(*tag);
                for (const Tag& child : tag->children) {
                    if (!art) break;
                    Edit::Placement p;
                    if (child.code == Edit::TagPlaceObject2 && Edit::ParsePlacement(child.payload, p) &&
                        p.characterId && (!p.name.empty() || !IsArt(p.characterId))) {
                        art = false;
                    }
                }
                break;
            default:
                break;
            }
        }
        return m_cache[id] = art;
    }

private:
    Movie& m_movie;
    std::map<std::uint16_t, bool> m_cache;
};

// `base` with its drawing replaced by `art` (at the depth of the first
// drawing, identity matrix); named instances and game-driven sprites stay.
DisplayList ReplaceArt(Movie& movie, const DisplayList& base, std::uint16_t art) {
    ArtTest test(movie);
    DisplayList out;
    std::uint16_t depth = 0;
    std::uint16_t highest = 0;
    for (const auto& entry : base) {
        Edit::Placement p;
        highest = entry.first;
        if (Edit::ParsePlacement(entry.second, p) && p.name.empty() && test.IsArt(p.characterId)) {
            if (!depth) depth = entry.first;
            continue;
        }
        out[entry.first] = entry.second;
    }
    if (!depth) depth = out.count(1) ? static_cast<std::uint16_t>(highest + 1) : 1;
    DisplayList single = Edit::SingleObject(art);
    std::vector<std::uint8_t> payload = single.begin()->second;
    payload[1] = static_cast<std::uint8_t>(depth);
    payload[2] = static_cast<std::uint8_t>(depth >> 8);
    out[depth] = payload;
    return out;
}

} // namespace

DisplayList ArtOf(Movie& movie, const DisplayList& list) {
    ArtTest test(movie);
    DisplayList out;
    for (const auto& entry : list) {
        Edit::Placement p;
        if (Edit::ParsePlacement(entry.second, p) && p.name.empty() && test.IsArt(p.characterId)) out.insert(entry);
    }
    return out;
}

namespace {

// The art for one frame: frame `fallback` of the sprite (the base
// character), with its drawing replaced by the first of `symbols` the library
// has. `found` (optional) tells whether one was.
bool Content(Movie& movie, Importer& importer, const Addon& addon, const std::vector<std::string>& symbols,
             std::uint16_t sprite, int fallback, DisplayList& out, std::string& error, bool* found = nullptr) {
    out.clear();
    if (found) *found = false;
    if (fallback >= 1 && fallback <= movie.FrameCount(sprite) &&
        !Edit::DisplayListAt(movie, sprite, fallback, out, error)) {
        return false;
    }
    for (const std::string& symbol : symbols) {
        const int id = symbol.empty() ? 0 : importer.Get(addon, symbol, error);
        if (id < 0) return false;
        if (id == 0) continue;
        out = ReplaceArt(movie, out, static_cast<std::uint16_t>(id));
        if (found) *found = true;
        break;
    }
    return true;
}

bool Content(Movie& movie, Importer& importer, const Addon& addon, const std::string& symbol, std::uint16_t sprite,
             int fallback, DisplayList& out, std::string& error) {
    return Content(movie, importer, addon, std::vector<std::string> {symbol}, sprite, fallback, out, error);
}

// Copies of the characters a display list uses, with the art's main color
// turned into `color` (shapes recolored, sprites copied with their children;
// other characters are shared). The list then places the copies.
class Recolorer {
public:
    Recolorer(Movie& movie, Edit::Rgb color) : m_movie(movie), m_color(color) {}

    bool Apply(DisplayList& list, std::string& error) {
        std::vector<Edit::Rgb> samples;
        std::set<std::uint16_t> seen;
        for (const auto& entry : list) {
            Edit::Placement p;
            // Clipping masks are not drawn.
            if (Edit::ParsePlacement(entry.second, p) && p.characterId && !(p.flags & kClipFlag))
                Collect(p.characterId, samples, seen);
        }
        m_map = std::make_unique<Edit::HueMap>(samples, m_color);
        if (!m_map->Valid()) return true; // nothing colored to change
        for (auto& entry : list) {
            Edit::Placement p;
            if (!Edit::ParsePlacement(entry.second, p) || !p.characterId) continue;
            const std::uint16_t copy = Copy(p.characterId);
            if (!copy || !Edit::SetPlacementCharacter(entry.second, copy)) {
                error = "cannot recolor character " + std::to_string(p.characterId);
                return false;
            }
        }
        return true;
    }

private:
    static std::uint16_t PlacedId(const Tag& child) {
        if (child.code == Edit::TagPlaceObject2 && child.payload.size() >= 5 && (child.payload[0] & 0x02))
            return static_cast<std::uint16_t>(child.payload[3] | (child.payload[4] << 8));
        if (child.code == kPlaceObject3 && child.payload.size() >= 6 && (child.payload[0] & 0x02) &&
            !(child.payload[1] & 0x18)) // no class name before the id
            return static_cast<std::uint16_t>(child.payload[4] | (child.payload[5] << 8));
        return 0;
    }

    void Collect(std::uint16_t id, std::vector<Edit::Rgb>& samples, std::set<std::uint16_t>& seen) {
        if (!seen.insert(id).second) return;
        Tag* tag = m_movie.FindDefinition(id);
        if (!tag) return;
        if (Edit::IsShapeTag(*tag)) {
            Tag copy = *tag;
            Edit::EditShapeColors(copy, [&samples](Edit::Rgb& c) { samples.push_back(c); });
        } else if (tag->code == Edit::TagDefineSprite) {
            for (const Tag& child : tag->children) {
                const std::uint16_t placed = PlacedId(child);
                if (placed && !(child.payload[0] & kClipFlag)) Collect(placed, samples, seen);
            }
        }
    }

    // Id of the recolored copy of `id` (`id` itself for characters with no colors to change).
    std::uint16_t Copy(std::uint16_t id) {
        const auto done = m_copies.find(id);
        if (done != m_copies.end()) return done->second;
        Tag* found = m_movie.FindDefinition(id);
        if (!found || (!Edit::IsShapeTag(*found) && found->code != Edit::TagDefineSprite)) return m_copies[id] = id;
        Tag copy = *found;
        if (Edit::IsShapeTag(copy)) {
            if (!Edit::EditShapeColors(copy, [this](Edit::Rgb& c) { m_map->Apply(c); })) return m_copies[id] = id;
        } else {
            for (Tag& child : copy.children) {
                const std::uint16_t placed = PlacedId(child);
                if (!placed) continue;
                const std::uint16_t newChild = Copy(placed);
                if (!newChild) return 0;
                const std::size_t at = child.code == Edit::TagPlaceObject2 ? 3 : 4;
                child.payload[at] = static_cast<std::uint8_t>(newChild);
                child.payload[at + 1] = static_cast<std::uint8_t>(newChild >> 8);
            }
        }
        const std::uint16_t newId = m_movie.AllocateId();
        if (!newId) return 0;
        copy.payload[0] = static_cast<std::uint8_t>(newId);
        copy.payload[1] = static_cast<std::uint8_t>(newId >> 8);
        if (!m_movie.AddDefinition(std::move(copy))) return 0;
        return m_copies[id] = newId;
    }

    static constexpr std::uint16_t kPlaceObject3 = 70;
    static constexpr std::uint8_t kClipFlag = 0x40;
    Movie& m_movie;
    Edit::Rgb m_color;
    std::unique_ptr<Edit::HueMap> m_map;
    std::map<std::uint16_t, std::uint16_t> m_copies;
};

int FieldFrame(const PartFrames& frames, char field) {
    return field == 'h' ? frames.helmet : field == 's' ? frames.shield : frames.emblem;
}

std::string Hex(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.6f", value);
    return text;
}

// ActionScript that sets the tint of `array`[id] (0xRRGGBB, as the vanilla
// colors: ra/ga/ba in percent of 255).
std::string ColorCode(const char* array, int id, std::uint32_t rgb) {
    const double channel[3] = {((rgb >> 16) & 0xFF) * 100.0 / 255.0, ((rgb >> 8) & 0xFF) * 100.0 / 255.0,
                               (rgb & 0xFF) * 100.0 / 255.0};
    const char* names[3] = {"ra", "ga", "ba"};
    std::string code;
    for (int i = 0; i < 3; ++i) {
        code += std::string("Push '") + array + "'\nGetVariable\nPush " + std::to_string(id) +
                "\nGetMember\nPush '" + names[i] + "', " + Hex(channel[i]) + "\nSetMember\n";
    }
    return code;
}

} // namespace

bool RecolorDisplayList(Movie& movie, DisplayList& list, Edit::Rgb color, std::string& error) {
    Recolorer recolor(movie, color);
    return recolor.Apply(list, error);
}

PartFrames VanillaPartFrames(int p) {
    PartFrames f;
    static const int first[4] = {2, 4, 3, 5};
    if (p >= 1 && p <= 4) {
        f.helmet = f.shield = f.emblem = first[p - 1];
        return f;
    }
    f.helmet = f.shield = f.emblem = p + 1;
    if (p + 1 == 23) {
        f.emblem = 19;
    } else if (p + 1 == 18) {
        f.emblem = 23;
        f.shield = 21;
    } else if (p + 1 == 31) {
        f.emblem = 18;
    }
    return f;
}

std::vector<std::uint16_t> SpritesWithLabel(Movie& movie, const std::string& label) {
    std::vector<std::uint16_t> out;
    for (const Tag& tag : movie.tags) {
        if (tag.code != Edit::TagDefineSprite) continue;
        for (const Tag& child : tag.children) {
            if (child.code == Edit::TagFrameLabel &&
                std::string(reinterpret_cast<const char*>(child.payload.data()),
                            strnlen(reinterpret_cast<const char*>(child.payload.data()), child.payload.size())) == label) {
                out.push_back(DefinedId(tag));
                break;
            }
        }
    }
    return out;
}

std::vector<PartSprite> FindPartSprites(Movie& movie) {
    static const std::regex slot(R"(^Push (\d+), 'this'$)");
    std::vector<PartSprite> out;
    for (const Tag& tag : movie.tags) {
        if (tag.code != Edit::TagDefineSprite) continue;
        PartSprite part;
        part.id = DefinedId(tag);
        for (const Tag& child : tag.children) {
            if (child.code == Edit::TagShowFrame) break; // frame 1 only
            if (child.code != Edit::TagDoAction) continue;
            As2::Code code;
            std::string error;
            if (!code.Decode(child.payload.data(), child.payload.size(), error)) continue;
            const std::vector<std::string> lines = code.Lines();
            for (std::size_t i = 0; i < lines.size(); ++i) {
                const std::string& line = lines[i];
                if (line.find("'f_Helmet'") != std::string::npos) part.field = 'h';
                else if (line.find("'f_Shield'") != std::string::npos) part.field = 's';
                else if (line.find("'f_Emblem'") != std::string::npos || line.find("'f_Belt'") != std::string::npos)
                    part.field = 'e';
                std::smatch m;
                if (i + 2 < lines.size() && std::regex_match(line, m, slot) && lines[i + 1] == "GetVariable" &&
                    lines[i + 2] == "Push 2, 'AttachSkinGraphic'") {
                    part.skinSlot = std::stoi(m[1].str());
                }
            }
        }
        if (part.field) out.push_back(part);
    }
    return out;
}

std::string PartSymbol(const PartSprite& part, bool fresh) {
    char name[32];
    if (!fresh) std::snprintf(name, sizeof(name), "old_%u", part.id);
    else if (part.skinSlot) std::snprintf(name, sizeof(name), "new_slot%02d", part.skinSlot);
    else std::snprintf(name, sizeof(name), "new_%u", part.id);
    return name;
}

std::vector<std::string> PartSymbols(const std::vector<PartSprite>& parts, const PartSprite& part, bool fresh) {
    std::vector<std::string> names;
    if (fresh && !part.skinSlot) {
        // The only part of its field without a skin slot gets a name that does not
        // depend on sprite ids (they differ between game versions).
        const auto sameField = std::count_if(parts.begin(), parts.end(), [&part](const PartSprite& other) {
            return !other.skinSlot && other.field == part.field;
        });
        if (sameField == 1) {
            names.push_back(part.field == 'h' ? "new_helmet" : part.field == 's' ? "new_shield" : "new_belt");
        }
    }
    names.push_back(PartSymbol(part, fresh));
    return names;
}

bool PatchPlayer(Movie& movie, bool fresh, const std::vector<Addon>& addons, std::string& error,
                 std::vector<PartReport>* report) {
    const std::vector<PartSprite> parts = FindPartSprites(movie);
    if (parts.empty()) return error = "no body part sprites", false;
    Importer importer(movie);
    if (report) report->assign(addons.size(), PartReport {});
    for (const PartSprite& part : parts) {
        if (movie.FrameCount(part.id) >= kAddonPartFrame) {
            error = "part sprite " + std::to_string(part.id) + " already has frame " + std::to_string(kAddonPartFrame);
            return false;
        }
        const std::vector<std::string> symbols = PartSymbols(parts, part, fresh);
        std::map<int, DisplayList> frames;
        for (std::size_t k = 0; k < addons.size(); ++k) {
            const int fallback = FieldFrame(VanillaPartFrames(addons[k].base), part.field);
            bool found = false;
            if (!Content(movie, importer, addons[k], symbols, part.id, fallback,
                         frames[kAddonPartFrame + static_cast<int>(k)], error, &found)) {
                return false;
            }
            if (report) {
                ++(*report)[k].parts;
                if (found) ++(*report)[k].found;
                else (*report)[k].missing.push_back(symbols.front());
            }
        }
        if (!Edit::WriteFrames(movie, part.id, frames, error)) return false;
    }
    return true;
}

bool PatchMain(Movie& movie, const std::vector<Addon>& addons, int firstAddonId, int firstWorkshopId,
               std::string& error) {
    const int count = static_cast<int>(addons.size());
    if (!count) return true;
    // Player fields: addons at kAddonPartFrame + k; workshop characters
    // (ids shifted by the addons) at their vanilla frames, p + 1.
    const int toAddon = kAddonPartFrame - firstAddonId;
    const int toWorkshop = 1 - (firstWorkshopId - firstAddonId);
    std::string code = "Push r4, " + std::to_string(firstAddonId) + "\nLess2\nIf hc_parts_done\n" +
                       "Push r4, " + std::to_string(firstAddonId + count) + "\nLess2\nNot\nIf hc_parts_workshop\n";
    for (const char* field : {"helmet", "shield", "emblem"}) {
        code += std::string("Push r2, '") + field + "', r4, " + std::to_string(toAddon) + "\nAdd2\nSetMember\n";
    }
    code += "Jump hc_parts_done\nhc_parts_workshop:\n";
    for (const char* field : {"helmet", "shield", "emblem"}) {
        code += std::string("Push r2, '") + field + "', r4, " + std::to_string(toWorkshop) + "\nAdd2\nSetMember\n";
    }
    code += "hc_parts_done:\n";
    if (!Edit::InsertCode(movie, "f_SpawnPlayer", "Push true, r4, 1\nAdd2\nPush r2, 3, 'f_SetPlayerMagic'", 1, 0, code,
                          error)) {
        error = "f_SpawnPlayer: " + error;
        return false;
    }

    std::string colors;
    for (int k = 0; k < count; ++k) {
        if (addons[k].hasColor) colors += ColorCode("char_colors", firstAddonId + k, addons[k].color);
        if (addons[k].hasControllerColor)
            colors += ColorCode("controller_colors", firstAddonId + k, addons[k].controllerColor);
    }
    if (!colors.empty() && !Edit::InsertCode(movie, "f_InitControllerColors", "", 1, -1, colors, error)) {
        error = "f_InitControllerColors: " + error;
        return false;
    }

    // HUD portrait: frame helmet (Classic) / helmet + 100 (Fresh).
    constexpr std::uint16_t kHudPortrait = 167;
    if (movie.FrameCount(kHudPortrait) != kAddonPartFrame - 1) {
        error = "HUD portrait sprite 167 is not the vanilla one";
        return false;
    }
    Importer importer(movie);
    std::map<int, DisplayList> hud;
    for (int k = 0; k < count; ++k) {
        const int base = VanillaPartFrames(addons[k].base).helmet;
        if (!Content(movie, importer, addons[k], "hud_classic", kHudPortrait, base, hud[kAddonPartFrame + k], error) ||
            !Content(movie, importer, addons[k], "hud_fresh", kHudPortrait, base + kHudFreshOffset,
                     hud[kAddonPartFrame + kHudFreshOffset + k], error)) {
            return false;
        }
    }
    if (!Edit::WriteFrames(movie, kHudPortrait, hud, error)) return false;

    // HUD backgrounds (picbg, then itembg): frame helmet.
    const std::vector<std::uint16_t> backgrounds = SpritesWithLabel(movie, "fixme_painter");
    if (backgrounds.size() != 2) return error = "HUD background sprites not found", false;
    // Without its own art an addon with a color gets the base character's,
    // recolored to that color.
    const char* symbols[2] = {"hud_bg", "hud_itembg"};
    for (int b = 0; b < 2; ++b) {
        std::map<int, DisplayList> frames;
        for (int k = 0; k < count; ++k) {
            DisplayList& frame = frames[kAddonPartFrame + k];
            bool found = false;
            if (!Content(movie, importer, addons[k], std::vector<std::string> {symbols[b]}, backgrounds[b],
                         VanillaPartFrames(addons[k].base).helmet, frame, error, &found)) {
                return false;
            }
            if (!found && addons[k].hasColor) {
                const Edit::Rgb color {static_cast<std::uint8_t>(addons[k].color >> 16),
                                       static_cast<std::uint8_t>(addons[k].color >> 8),
                                       static_cast<std::uint8_t>(addons[k].color)};
                if (!RecolorDisplayList(movie, frame, color, error)) return false;
            }
        }
        if (!Edit::WriteFrames(movie, backgrounds[b], frames, error)) return false;
    }
    return true;
}

bool PatchStatColors(Movie& movie, const std::vector<Addon>& addons, int firstAddonId, std::string& error) {
    int last = 0;
    for (int k = 0; k < static_cast<int>(addons.size()); ++k)
        if (addons[k].hasColor) last = firstAddonId + k;
    if (!last) return true;
    // The stat screen's pips and highlight: an instance "color" that shows
    // frame p_type (1-4: the four knights; 5, grey, for everyone else).
    constexpr int kGrey = 5, kRed = 2;
    std::set<std::uint16_t> found;
    for (const Tag& tag : movie.tags) {
        if (tag.code != Edit::TagDefineSprite) continue;
        for (const Tag& child : tag.children) {
            Edit::Placement placement;
            if (child.code == Edit::TagPlaceObject2 && Edit::ParsePlacement(child.payload, placement) &&
                placement.name == "color" && placement.characterId &&
                movie.FrameCount(placement.characterId) == kGrey) {
                found.insert(placement.characterId);
            }
        }
    }
    if (found.size() != 1) return error = "stat screen color sprite not found", false;
    const std::uint16_t sprite = *found.begin();
    DisplayList grey, red;
    if (!Edit::DisplayListAt(movie, sprite, kGrey, grey, error) || !Edit::DisplayListAt(movie, sprite, kRed, red, error))
        return false;
    std::map<int, DisplayList> frames;
    for (int id = kGrey + 1; id <= last; ++id) {
        const int k = id - firstAddonId;
        if (k < 0 || !addons[k].hasColor) {
            frames[id] = grey;
            continue;
        }
        DisplayList list = red;
        const Edit::Rgb color {static_cast<std::uint8_t>(addons[k].color >> 16),
                               static_cast<std::uint8_t>(addons[k].color >> 8),
                               static_cast<std::uint8_t>(addons[k].color)};
        if (!RecolorDisplayList(movie, list, color, error)) return false;
        frames[id] = std::move(list);
    }
    return Edit::WriteFrames(movie, sprite, frames, error);
}

// map_classic / map_fresh, else the select portrait's symbol.
std::string MapSymbol(const Addon& addon, bool fresh) {
    const char* own = fresh ? "map_fresh" : "map_classic";
    return addon.library && addon.library->Find(own) ? own : fresh ? "portrait_fresh" : "portrait_classic";
}

bool PatchMapPortraits(Movie& movie, bool fresh, const std::vector<Addon>& addons, std::string& error) {
    const std::vector<std::uint16_t> found = SpritesWithLabel(movie, "customslots_1");
    if (found.size() != 1) return error = "map portrait sprite not found", false;
    const std::uint16_t sprite = found[0];
    const int count = static_cast<int>(addons.size());
    Importer importer(movie);
    std::map<int, DisplayList> frames;
    if (fresh) {
        // Content first (the fallback frames are before the insertion).
        std::vector<DisplayList> content(static_cast<std::size_t>(count));
        for (int k = 0; k < count; ++k) {
            if (!Content(movie, importer, addons[k], MapSymbol(addons[k], true), sprite, addons[k].base + kFreshPortraitOffset,
                         content[static_cast<std::size_t>(k)], error)) {
                return false;
            }
        }
        if (!Edit::InsertFrames(movie, sprite, kFreshPortraitLastVanilla, count, error)) return false;
        for (int k = 0; k < count; ++k) frames[kFreshPortraitLastVanilla + 1 + k] = content[static_cast<std::size_t>(k)];
    } else {
        for (int k = 0; k < count; ++k) {
            if (!Content(movie, importer, addons[k], MapSymbol(addons[k], false), sprite, addons[k].base + kClassicPortraitOffset,
                         frames[33 + k + kClassicPortraitOffset], error)) {
                return false;
            }
        }
    }
    return Edit::WriteFrames(movie, sprite, frames, error);
}

bool PatchClassicRoster(Movie& movie, const std::vector<int>& freshOnlyIds, std::string& error) {
    // On the stack: whether the character r3 is unlocked.
    std::string hide = "Push r3, 32\nEquals2\n";
    for (const int id : freshOnlyIds) hide += "Push r3, " + std::to_string(id) + "\nEquals2\nOr\n";
    hide += "Not\nPush 'g_bEnableNewGraphics', 1, 'GetFlashGlobal'\nCallFunction\nOr\nAnd\n";
    // The character to start on may be a hidden one: start on the first listed.
    const std::string start = "Push r2, 'char_index'\nGetMember\nPush 0\nEquals2\nNot\nIf hc_listed\n"
                              "Push r2, 'char_index', 1\nSetMember\nhc_listed:\n";
    const char* selectors[2][2] = {
        {"f_LobbySelectingChar", "Push 2, 'IsCharacterUnlockedForPlayer'\nCallFunction"},
        {"f_SelectingChar", "Push r3, r5, 2, r1, 'f_IsCharacterUnlocked'\nCallMethod"}};
    for (const auto& selector : selectors) {
        if (!Edit::InsertCode(movie, selector[0], selector[1], 0, 2, hide, error) ||
            !Edit::InsertCode(movie, selector[0], "Push r2, 'targ_scroll', r2, 'cur_scroll', r2, 'char_index'", 0, 0, start,
                              error)) {
            error = std::string(selector[0]) + ": " + error;
            return false;
        }
    }
    return true;
}

bool PatchLobbyPortraits(Movie& movie, const std::vector<Addon>& addons, std::string& error) {
    const std::vector<std::uint16_t> found = SpritesWithLabel(movie, "customslots_1");
    if (found.size() != 1) return error = "lobby portrait sprite not found", false;
    const std::uint16_t sprite = found[0];
    Importer importer(movie);
    std::map<int, DisplayList> frames;
    for (std::size_t k = 0; k < addons.size(); ++k) {
        const Addon& addon = addons[k];
        // Fallbacks only where Cok6LoadHook had no portrait file (it then repeats
        // the last vanilla portrait); its frames are vanilla frames until 135.
        // The frame follows the character id, which counts every addon. A Fresh
        // only addon is not listed in Classic (PatchClassicRoster); its frame
        // shows its Fresh art.
        if (k < static_cast<std::size_t>(kMaxClassicPortraits)) {
            const int frame = 33 + static_cast<int>(k) + kClassicPortraitOffset;
            const char* art = addon.classicIndex >= 0 ? "portrait_classic" : "portrait_fresh";
            // With a portrait file the frame already shows it: only a symbol changes it.
            const bool symbol = addon.library && addon.library->Find(art);
            if (symbol || !addon.legacyClassicPortrait) {
                const int fallback = addon.legacyClassicPortrait ? frame : addon.base + kClassicPortraitOffset;
                if (!Content(movie, importer, addon, art, sprite, fallback, frames[frame], error)) return false;
            }
        }
        const int frame = kFreshPortraitLastVanilla + 1 + static_cast<int>(k);
        const bool symbol = addon.library && addon.library->Find("portrait_fresh");
        if (symbol || !addon.legacyFreshPortrait) {
            const int fallback = addon.legacyFreshPortrait ? frame : addon.base + kFreshPortraitOffset;
            if (!Content(movie, importer, addon, "portrait_fresh", sprite, fallback, frames[frame], error)) return false;
        }
    }
    return Edit::WriteFrames(movie, sprite, frames, error);
}

namespace {

// Id of the sprite exported as `symbol` (0 if none).
std::uint16_t Exported(Movie& movie, const std::string& symbol) {
    for (const Tag& tag : movie.tags) {
        if (tag.code != Edit::TagExportAssets || tag.payload.size() < 2) continue;
        const std::size_t count = tag.payload[0] | (tag.payload[1] << 8);
        std::size_t at = 2;
        for (std::size_t i = 0; i < count && at + 2 < tag.payload.size(); ++i) {
            const std::uint16_t id = static_cast<std::uint16_t>(tag.payload[at] | (tag.payload[at + 1] << 8));
            at += 2;
            std::string name;
            while (at < tag.payload.size() && tag.payload[at]) name += static_cast<char>(tag.payload[at++]);
            ++at;
            if (name == symbol) return id;
        }
    }
    return 0;
}

} // namespace

bool PatchMenu(Movie& movie, const std::vector<Addon>& addons, std::string& error) {
    struct Target {
        const char* symbol;
        const char* classicArt; // nullptr: no Classic frames
        const char* freshArt;
    };
    const Target targets[] = {{"stats", "menu_classic", "menu_fresh"}, {"pbp_charicons_stats", nullptr, "menu_icon"}};
    const int count = static_cast<int>(addons.size());
    Importer importer(movie);
    for (const Target& target : targets) {
        const std::uint16_t card = Exported(movie, target.symbol);
        Edit::Placement portrait;
        if (!card || !movie.FindPlacement(card, "portrait", portrait)) {
            return error = std::string("menu: no portrait in ") + target.symbol, false;
        }
        const std::uint16_t sprite = portrait.characterId;
        std::map<int, DisplayList> frames;
        std::vector<DisplayList> content(static_cast<std::size_t>(count));
        for (int k = 0; k < count; ++k) {
            if (!Content(movie, importer, addons[k], target.freshArt, sprite, addons[k].base + kMenuFreshOffset,
                         content[static_cast<std::size_t>(k)], error)) {
                return false;
            }
            if (target.classicArt &&
                !Content(movie, importer, addons[k], addons[k].classicIndex >= 0 ? target.classicArt : target.freshArt, sprite, addons[k].base, frames[33 + k], error)) {
                return false;
            }
        }
        if (!Edit::InsertFrames(movie, sprite, kMenuFreshLastVanilla, count, error)) return false;
        for (int k = 0; k < count; ++k) frames[kMenuFreshLastVanilla + 1 + k] = content[static_cast<std::size_t>(k)];
        if (!Edit::WriteFrames(movie, sprite, frames, error)) return false;
    }
    // The native code and HookCrashers' menu assets (save slot button) use
    // fixed ids of MENU: the art goes after the movie's own definitions.
    // (Copies of the card would also copy its code, and MENU almost fills
    // the engine's 1 MB string table.)
    movie.definitionsAtFrameEnd = true;
    return true;
}

int MagicType(int character) {
    // As f_SpawnPlayer and f_SetPlayerMagic: type 29 uses the magic of 26.
    const int type = character <= 4 ? character : character + 1;
    return type == 29 ? 26 : type;
}

bool HasSplashChain(int character) {
    switch (MagicType(character)) {
    case 2:  // lightning beam
    case 12: // fireball
    case 13: // heal
    case 16: case 20: // tornado
    case 30: case 31: case 32: case 33: // their own functions
        return false;
    default:
        return true;
    }
}

namespace {

const char* const kMagicSymbols[] = {"magic_splash", "magic_projectile", "magic_impact", "magic_jump"};
constexpr int kStillFrames = 20; // how long one-frame art stays

std::string SplashLabel(int index) {
    return "hc_magic_splash_" + std::to_string(index);
}

std::string BleedLabel(int index) {
    return "hc_magic_bleed_" + std::to_string(index);
}

bool HasBleedArt(const Addon& addon) {
    return addon.bleed && addon.library && addon.library->Find("magic_bleed");
}

// Bleeding. r3 of f_Damage is the victim, r6 the damage type; the attacker is
// its `hitby` or, for effects, their owner.
bool PatchBleed(Movie& movie, std::string& error) {
    const std::string hitby = "Push r3, 'hitby'\nGetMember\n", owner = hitby + "Push 'owner'\nGetMember\n";
    const std::string bleeds = "Push 'hc_bleed'\nGetMember\nNot\nIf ";
    const std::string turn =
        "Push r3\nNot\nIf hc_done\nPush r3, 'hc_bleed_hit', false\nSetMember\n"
        "Push r6, 'DMG_MAGIC'\nGetVariable\nEquals2\nNot\nIf hc_done\n" + hitby + "Not\nIf hc_done\n" +
        hitby + bleeds + "hc_owner\nPush r3, 'hc_bleed_hit', r3, 'hitby'\nGetMember\nSetMember\nJump hc_poison\n"
        "hc_owner:\n" + owner + "Not\nIf hc_done\n" + owner + bleeds + "hc_done\n"
        "Push r3, 'hc_bleed_hit', r3, 'hitby'\nGetMember\nPush 'owner'\nGetMember\nSetMember\n"
        "hc_poison:\nPush 'DMG_POISON'\nGetVariable\nStoreRegister r6\nPop\nhc_done:\n";
    if (!Edit::InsertCode(movie, "f_Damage", "", 1, 0, turn, error) ||
        !Edit::ReplaceCode(movie, "f_Damage", "Push 'color_dark_green'\nGetVariable", 0, 0, -1,
                           "Push r3, 'hc_bleeding', r3, 'hc_bleed_hit'\nGetMember\nSetMember\n"
                           "Push r3, 'hc_bleeding'\nGetMember\nNot\nIf hc_green\n"
                           "Push 'color_darkred'\nGetVariable\nJump hc_color\n"
                           "hc_green:\nPush 'color_dark_green'\nGetVariable\nhc_color:\n", error)) {
        return error = "f_Damage: " + error, false;
    }
    // The magic jump does not tell the victim who hit it. r1 victim, r2 player,
    // r4 damage type.
    if (!Edit::InsertCode(movie, "f_MagicExplosionCheckHit", "Push true\nStoreRegister r3\nPop", 0, 3,
                          "Push r2, 'hc_bleed'\nGetMember\nNot\nIf hc_done\n"
                          "Push r4, 'DMG_MAGIC'\nGetVariable\nEquals2\nNot\nIf hc_done\n"
                          "Push r1, 'hitby', r2\nSetMember\nhc_done:\n", error)) {
        return error = "f_MagicExplosionCheckHit: " + error, false;
    }
    // The poison bubbles, or the bleeding: every 8 ticks the addon's art, or
    // every 4 a drop from the middle of the body.
    const auto overlay = [](const char* name) {
        return std::string("Push '") + name + "', r1, 2, 'f_RandomOverlay'\nCallFunction\nPop\n";
    };
    const auto every = [](const char* ticks, const char* other) {
        return std::string("Push r1, 'poison_timer'\nGetMember\nPush ") + ticks + "\nModulo\nPush 0\nEquals2\nNot\nIf " +
               other + "\n";
    };
    const std::string art = "Push r1, 'hc_bleeding'\nGetMember\nPush 'hc_bleed_art'\nGetMember\n";
    const std::string effects =
        "Push r1, 'hc_bleeding'\nGetMember\nNot\nIf hc_bubbles\n" + art + "Not\nIf hc_drops\n" + every("8", "hc_end") +
        art + "Push r1, 2, 'f_RandomOverlay'\nCallFunction\nPop\nJump hc_end\nhc_drops:\n" + every("4", "hc_end") +
        "Push false, r1, 'y'\nGetMember\nPush r1, 'body_y'\nGetMember\nAdd2\nPush 40\nSubtract\n"
        "Push r1, 'y'\nGetMember\nPush r1, 'x'\nGetMember\nPush 4, 'f_BloodShrapnel2'\nCallFunction\nPop\nJump hc_end\n"
        "hc_bubbles:\n" + every("12", "hc_8") + overlay("poison_fx2") + overlay("poison_fx4") + "Jump hc_end\nhc_8:\n" +
        every("8", "hc_4") + overlay("poison_fx1") + overlay("poison_fx2") + overlay("poison_fx3") + "Jump hc_end\nhc_4:\n" +
        every("4", "hc_end") + overlay("poison_fx2") + "hc_end:\n";
    if (!Edit::ReplaceBetween(movie, "f_PoisonClock", "Push r1, 'poison_timer'\nGetMember\nPush 12\nModulo", 0,
                              "Push r1, 'poison_timer', r1, 'poison_timer'", effects, error)) {
        return error = "f_PoisonClock: " + error, false;
    }
    return true;
}

std::string LabelOf(const Tag& tag) {
    const char* text = reinterpret_cast<const char*>(tag.payload.data());
    return std::string(text, strnlen(text, tag.payload.size()));
}

// Frame (1-based) of a label in a timeline; 0 when missing.
int LabelFrame(const std::vector<Tag>& timeline, const std::string& label) {
    int frame = 1;
    for (const Tag& tag : timeline) {
        if (tag.code == Edit::TagShowFrame) ++frame;
        else if (tag.code == Edit::TagFrameLabel && LabelOf(tag) == label) return frame;
    }
    return 0;
}

// Puts `added` in frame `frame` (1-based), before its ShowFrame.
bool AddToFrame(Movie& movie, std::uint16_t sprite, int frame, const std::vector<Tag>& added) {
    std::vector<Tag>* timeline = movie.Timeline(sprite);
    int seen = 0;
    for (std::size_t i = 0; timeline && i < timeline->size(); ++i) {
        if ((*timeline)[i].code != Edit::TagShowFrame || ++seen != frame) continue;
        timeline->insert(timeline->begin() + static_cast<std::ptrdiff_t>(i), added.begin(), added.end());
        return true;
    }
    return false;
}

bool AddCode(Movie& movie, std::uint16_t sprite, int frame, const std::string& text, std::string& error) {
    As2::Code code;
    if (!As2::Assemble(text, code.actions, error)) return false;
    code.actions.push_back(As2::MakeAction(As2::End));
    Tag tag;
    tag.code = Edit::TagDoAction;
    tag.payload = code.Encode();
    return AddToFrame(movie, sprite, frame, {tag}) || (error = "no frame for the code", false);
}

// The DoAction tags of a frame.
std::vector<Tag> CodeOfFrame(Movie& movie, std::uint16_t sprite, int frame) {
    std::vector<Tag> out;
    int at = 1;
    for (const Tag& tag : *movie.Timeline(sprite)) {
        if (tag.code == Edit::TagShowFrame) ++at;
        else if (at == frame && tag.code == Edit::TagDoAction) out.push_back(tag);
    }
    return out;
}

// A sprite that plays `art` once, then shows nothing and stops: the game
// leaves a finished effect on the stage until its slot is used again.
std::uint16_t PlayOnce(Movie& movie, std::uint16_t art, int& frames, std::string& error) {
    frames = movie.FrameCount(art);
    if (frames < 2) frames = kStillFrames;
    const std::uint16_t sprite = movie.CreateSprite(frames + 1);
    Edit::Placement p;
    p.depth = 1;
    p.characterId = art;
    if (!sprite || !movie.AddPlacement(sprite, 1, p) || !movie.AddRemoval(sprite, frames + 1, 1) ||
        !AddCode(movie, sprite, frames + 1, "Stop\n", error)) {
        if (error.empty()) error = "cannot build a magic sprite";
        return 0;
    }
    return sprite;
}

const char* MagicDamage(int type) {
    switch (type) {
    case 1: return "DMG_POISON";
    case 3: case 27: return "DMG_ICE";
    case 4: case 25: return "DMG_FIRE";
    default: return "DMG_MAGIC";
    }
}

// One step of a ground magic, as the vanilla area_* sprites: hits what its
// "punch_pt" box touches and starts the next step further on.
bool AddSplashCode(Movie& movie, std::uint16_t sprite, int hit, int chain, int type, const std::string& label,
                   const std::vector<std::uint8_t>& hitBox, std::string& error) {
    const std::string parent = "Push '_parent'\nGetVariable\n", root = "Push '_root'\nGetVariable\n";
    const std::string next =
        parent + "Push 'current_chain'\nGetMember\n" + parent + "Push 'magic_chain'\nGetMember\nLess2\nNot\nIf hc_end\n" +
        parent + "Push '_xscale'\nGetMember\nPush 0\nGreater\nNot\nIf hc_left\n"
        "Push 'x', 65\nDefineLocal\nPush 'u_xscale', 100\nDefineLocal\nJump hc_next\nhc_left:\n"
        "Push 'x', -65\nDefineLocal\nPush 'u_xscale', -100\nDefineLocal\nhc_next:\n"
        "Push 'u_temp', 100, 'u_xscale'\nGetVariable\nPush '" + label + "'\n" +
        parent + "Push '_y'\nGetMember\nPush 1\nAdd2\n" + parent + "Push '_y'\nGetMember\n" + parent +
        "Push '_x'\nGetMember\nPush 6\n" + root + "Push 'f_FX'\nCallMethod\nDefineLocal\n"
        "Push 'u_temp'\nGetVariable\n" + parent + "Push 2\n" + root + "Push 'f_InitSplashChild'\nCallMethod\nPop\n"
        "Push 0, 'x'\nGetVariable\nPush 'u_temp'\nGetVariable\nPush 3\n" + root + "Push 'f_MoveCharH'\nCallMethod\nPop\n"
        "hc_end:\n";
    const std::string strike =
        parent + "Push 'force_x', 8, 4\nRandomNumber\nAdd2\nSetMember\n" +
        parent + "Push 'force_y', 0, 20, 4\nRandomNumber\nAdd2\nSubtract\nSetMember\n" +
        parent + "Push 'punch_group', 400\nSetMember\n" +
        parent + "Push 'attack_type'\n" + root + "Push '" + MagicDamage(type) + "'\nGetMember\nSetMember\n" +
        parent + "Push 1\n" + parent + "Push 'fp_PunchHit'\nCallMethod\nPop\n";
    Tag box;
    box.code = Edit::TagPlaceObject2;
    box.payload = hitBox;
    box.payload[1] = 2; // depth
    box.payload[2] = 0;
    if (!AddToFrame(movie, sprite, hit, {box}) || !movie.AddRemoval(sprite, hit + 1, 2)) {
        return error = "cannot place the hit box", false;
    }
    return AddCode(movie, sprite, chain, next, error) && AddCode(movie, sprite, hit, strike, error);
}

// The first frame of the fx sprites sends them to the frame of their type.
// For the magic of an addon with its own art, to that art instead: frame
// `first` + hc_magic.
bool RedirectFrames(Movie& movie, std::uint16_t sprite, const std::string& field, int first, std::string& error) {
    const std::string parent = "Push '_parent'\nGetVariable\n", owner = parent + "Push 'owner'\nGetMember\n";
    // Goes to `other` unless the effect is the owner's own magic.
    const auto unlessOwn = [&](const std::string& other) {
        return owner + "Not\nIf " + other + "\n" + owner + "Push 'hc_magic'\nGetMember\nNot\nIf " + other + "\n" + owner +
               "Push 'magic_type'\nGetMember\n" + parent + "Push '" + field + "'\nGetMember\nEquals2\nNot\nIf " + other + "\n";
    };
    std::vector<As2::Action> type1, target;
    // On the stack: whether the type is 1, whose art is this very frame.
    if (!As2::Assemble("Not\nIf hc_no\n" + unlessOwn("hc_yes") +
                           "hc_no:\nPush false\nJump hc_done\nhc_yes:\nPush true\nhc_done:\n", type1, error) ||
        // On the stack: the frame to go to.
        !As2::Assemble(unlessOwn("hc_done") + "Pop\n" + owner + "Push 'hc_magic'\nGetMember\nPush " +
                           std::to_string(first) + "\nAdd2\nhc_done:\n", target, error)) {
        return false;
    }
    for (Tag& tag : *movie.Timeline(sprite)) {
        if (tag.code == Edit::TagShowFrame) break;
        if (tag.code != Edit::TagDoAction) continue;
        As2::Code code;
        if (!code.Decode(tag.payload.data(), tag.payload.size(), error)) return false;
        const int compare = code.Find({"Push '" + field + "'", "GetMember", "Push 1", "Equals2"});
        int go = -1;
        for (int i = 0; i < static_cast<int>(code.actions.size()); ++i)
            if (code.actions[static_cast<std::size_t>(i)].code == 0x9F) go = i; // GotoFrame2
        if (compare < 0 || go <= compare) continue;
        code.Insert(go, target);
        code.Insert(compare + 4, type1);
        tag.payload = code.Encode();
        return true;
    }
    return error = "no frame selection by " + field + " in sprite " + std::to_string(sprite), false;
}

} // namespace

bool HasMagicArt(const Addon& addon) {
    for (const char* symbol : kMagicSymbols)
        if (addon.library && addon.library->Find(symbol)) return true;
    return false;
}

bool PatchMainMagic(Movie& movie, const std::vector<Addon>& addons, int firstAddonId, std::string& error) {
    if (addons.empty()) return true;
    // r1 player, r2 character id + 1. The native lookup does not know the addons.
    std::string code = "Push r1, 'hc_magic', 0\nSetMember\nPush r1, 'hc_splash', false\nSetMember\n"
                       "Push r1, 'hc_bleed', false\nSetMember\nPush r1, 'hc_bleed_art', false\nSetMember\n";
    for (std::size_t k = 0; k < addons.size(); ++k) {
        const std::string next = "hc_magic_" + std::to_string(k), index = std::to_string(k + 1);
        code += "Push r2, " + std::to_string(firstAddonId + 1 + static_cast<int>(k)) + "\nEquals2\nNot\nIf " + next +
                "\nPush r1, 'magic_type', " + std::to_string(MagicType(addons[k].magic)) + "\nSetMember\n";
        if (HasMagicArt(addons[k])) code += "Push r1, 'hc_magic', " + index + "\nSetMember\n";
        if (addons[k].library && addons[k].library->Find("magic_splash") && HasSplashChain(addons[k].magic))
            code += "Push r1, 'hc_splash', '" + SplashLabel(static_cast<int>(k + 1)) + "'\nSetMember\n";
        if (addons[k].bleed) code += "Push r1, 'hc_bleed', true\nSetMember\n";
        if (HasBleedArt(addons[k])) code += "Push r1, 'hc_bleed_art', '" + BleedLabel(static_cast<int>(k + 1)) + "'\nSetMember\n";
        code += next + ":\n";
    }
    if (!Edit::InsertCode(movie, "f_SetPlayerMagic",
                          "Push r1, 'magic_type', r3, r2, 2, 'GetMagicTypeOverride'\nCallFunction\nSetMember", 0, 3, code,
                          error)) {
        return error = "f_SetPlayerMagic: " + error, false;
    }
    // r2 player, r5 label of the ground magic.
    if (!Edit::InsertCode(movie, "f_AreaGeneral", "", 1, 0,
                          "Push r2, 'hc_splash'\nGetMember\nNot\nIf hc_vanilla\n"
                          "Push r2, 'hc_splash'\nGetMember\nStoreRegister r5\nPop\nhc_vanilla:\n", error)) {
        return error = "f_AreaGeneral: " + error, false;
    }
    if (std::any_of(addons.begin(), addons.end(), [](const Addon& addon) { return addon.bleed; })) {
        return PatchBleed(movie, error);
    }
    return true;
}

bool PatchFxMagic(Movie& movie, const std::vector<Addon>& addons, std::string& error) {
    if (std::none_of(addons.begin(), addons.end(), [](const Addon& a) { return HasMagicArt(a) || HasBleedArt(a); })) return true;
    // Sprite placed by the root frame with `label`.
    const auto effect = [&movie](const std::string& label) -> std::uint16_t {
        DisplayList list;
        std::string ignored;
        const int frame = LabelFrame(movie.tags, label);
        Edit::Placement p;
        if (!frame || !Edit::DisplayListAt(movie, 0, frame, list, ignored) || list.empty() ||
            !Edit::ParsePlacement(list.begin()->second, p) || !movie.FindSprite(p.characterId)) {
            return 0;
        }
        return p.characterId;
    };
    Importer importer(movie);
    struct Effect {
        const char* label;
        const char* field;
        const char* symbol;
        bool once;
    };
    const Effect effects[] = {{"general_projectile", "projectile_type", "magic_projectile", false},
                              {"impact_general", "projectile_type", "magic_impact", true},
                              {"generaljump", "magic_type", "magic_jump", true}};
    for (const Effect& e : effects) {
        const std::uint16_t sprite = effect(e.label);
        if (!sprite) return error = std::string("fx: no sprite at ") + e.label, false;
        const int first = movie.FrameCount(sprite);
        std::map<int, DisplayList> frames;
        std::map<int, std::vector<Tag>> scripts;
        for (std::size_t k = 0; k < addons.size(); ++k) {
            if (!HasMagicArt(addons[k])) continue;
            const int frame = first + static_cast<int>(k) + 1, vanilla = MagicType(addons[k].magic);
            int art = importer.Get(addons[k], e.symbol, error);
            if (art < 0) return false;
            if (art && e.once) {
                int length = 0;
                art = PlayOnce(movie, static_cast<std::uint16_t>(art), length, error);
                if (!art) return false;
            }
            if (art) frames[frame] = Edit::SingleObject(static_cast<std::uint16_t>(art));
            else if (!Edit::DisplayListAt(movie, sprite, vanilla, frames[frame], error)) return false;
            scripts[frame] = CodeOfFrame(movie, sprite, vanilla); // damage, sound, trail
        }
        if (!Edit::WriteFrames(movie, sprite, frames, error)) return false;
        for (const auto& script : scripts) {
            if (!AddToFrame(movie, sprite, script.first, script.second)) return error = "fx: frame missing", false;
        }
        if (!RedirectFrames(movie, sprite, e.field, first, error)) return false;
    }

    const std::uint16_t arrows = effect("area_arrows");
    std::vector<std::uint8_t> hitBox;
    if (arrows) {
        for (const Tag& tag : *movie.Timeline(arrows)) {
            Edit::Placement p;
            if (tag.code == Edit::TagPlaceObject2 && Edit::ParsePlacement(tag.payload, p) && p.name == "punch_pt" &&
                p.characterId) {
                hitBox = tag.payload;
            }
        }
    }
    if (hitBox.empty()) return error = "fx: no hit box in area_arrows", false;
    std::map<int, DisplayList> frames;
    std::map<int, std::string> labels;
    int frame = movie.FrameCount(0);
    for (std::size_t k = 0; k < addons.size(); ++k) {
        if (HasBleedArt(addons[k])) {
            const int art = importer.Get(addons[k], "magic_bleed", error);
            int length = 0;
            const std::uint16_t sprite = art > 0 ? PlayOnce(movie, static_cast<std::uint16_t>(art), length, error) : 0;
            if (!sprite) return false;
            frames[++frame] = Edit::SingleObject(sprite);
            if (!Edit::SetPlacementName(frames[frame].begin()->second, "body")) return error = "fx: name", false;
            labels[frame] = BleedLabel(static_cast<int>(k + 1));
        }
        if (!HasSplashChain(addons[k].magic)) continue;
        const int art = importer.Get(addons[k], "magic_splash", error);
        if (art < 0) return false;
        if (!art) continue;
        int length = 0;
        const std::uint16_t sprite = PlayOnce(movie, static_cast<std::uint16_t>(art), length, error);
        if (!sprite) return false;
        const std::vector<Tag>* timeline = movie.Timeline(static_cast<std::uint16_t>(art));
        const int hit = timeline ? LabelFrame(*timeline, "hit") : 0, chain = timeline ? LabelFrame(*timeline, "chain") : 0;
        const std::string label = SplashLabel(static_cast<int>(k + 1));
        if (!AddSplashCode(movie, sprite, std::min(hit ? hit : 3, length), std::min(chain ? chain : 5, length),
                           MagicType(addons[k].magic), label, hitBox, error)) {
            return false;
        }
        DisplayList list = Edit::SingleObject(sprite);
        if (!Edit::SetPlacementName(list.begin()->second, "body")) return error = "fx: name", false;
        frames[++frame] = std::move(list);
        labels[frame] = label;
    }
    if (!Edit::WriteFrames(movie, 0, frames, error)) return false;
    for (const auto& entry : labels) {
        Tag tag;
        tag.code = Edit::TagFrameLabel;
        tag.payload.assign(entry.second.begin(), entry.second.end());
        tag.payload.push_back(0);
        if (!AddToFrame(movie, 0, entry.first, {tag})) return error = "fx: root frame missing", false;
    }
    return true;
}

} // namespace HookCrashers::SWF::CharacterSprites
