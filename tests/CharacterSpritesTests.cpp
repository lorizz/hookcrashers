// clang++ -std=c++17 -Wall -Isrc tests/CharacterSpritesTests.cpp src/SWF/CharacterSprites.cpp src/SWF/SaveSlotButtonAsset.cpp src/SWF/Edit/*.cpp -lz
// Optional: HC_TEST_SWF_DIR=<folder with the game's movie_*.cok6.swf dumps> (never in CI).
#include "SWF/CharacterSprites.h"
#include "SWF/SaveSlotButtonAsset.h"
#include "SWF/Edit/As2Assembler.h"
#include "SWF/Edit/FrameOps.h"
#include "SWF/Edit/MovieOps.h"
#include "SWF/Edit/ShapeColors.h"
#include "SWF/Edit/SwfRefs.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace HookCrashers::SWF;
using namespace HookCrashers::SWF::Edit;
namespace CS = HookCrashers::SWF::CharacterSprites;
using Bytes = std::vector<std::uint8_t>;

namespace {
int g_checks = 0;
void Check(bool good, const std::string& message) {
    ++g_checks;
    if (!good) {
        std::printf("FAIL %s\n", message.c_str());
        std::exit(1);
    }
}
Bytes ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}

Bytes EmptyMovie() {
    Bytes swf = {'F', 'W', 'S', 8, 0, 0, 0, 0, 0x50, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    // RECT nbits=10: 5 + 40 bits = 6 bytes (0x50 = 01010 000)
    swf.resize(8);
    swf.insert(swf.end(), {0x50, 0, 0, 0, 0, 0});
    swf.insert(swf.end(), {0, 30, 1, 0});
    swf.insert(swf.end(), {0x40, 0x00, 0x00, 0x00});
    for (int i = 0; i < 4; ++i) swf[4 + i] = static_cast<std::uint8_t>(swf.size() >> (8 * i));
    return swf;
}

Polygon Box(double x, double y, double w, double h, std::uint32_t rgba) {
    return Polygon {{x, y, x + w, y, x + w, y + h, x, y + h}, rgba};
}

void Export(Movie& movie, std::uint16_t id, const std::string& name) {
    Tag tag;
    tag.code = TagExportAssets;
    tag.payload = {1, 0, static_cast<std::uint8_t>(id), static_cast<std::uint8_t>(id >> 8)};
    tag.payload.insert(tag.payload.end(), name.begin(), name.end());
    tag.payload.push_back(0);
    movie.tags.insert(movie.tags.end() - 1, tag);
}

// A library exporting `names` (one box each).
Library MakeLibrary(const std::vector<std::string>& names) {
    const Bytes empty = EmptyMovie();
    Movie movie;
    std::string error;
    Check(movie.Parse(empty.data(), empty.size(), error, 0), "empty movie: " + error);
    for (const std::string& name : names) Export(movie, AddShape(movie, {Box(-5, -5, 10, 10, 0x000000FF)}), name);
    const Bytes data = movie.Serialize();
    Library library;
    Check(library.Load(data.data(), data.size(), error), "library: " + error);
    return library;
}

std::uint16_t CharacterAt(Movie& movie, std::uint16_t sprite, int frame, std::uint16_t depth) {
    DisplayList list;
    std::string error;
    if (!DisplayListAt(movie, sprite, frame, list, error)) return 0;
    const auto it = list.find(depth);
    Placement p;
    return it != list.end() && ParsePlacement(it->second, p) ? p.characterId : 0;
}

Movie Reparse(Movie& movie);

// A Fresh only addon before two Classic ones: every portrait must be at the
// frame of its character id (id + 3), not one frame earlier.
void TestLobbyPortraitOrder() {
    const Bytes empty = EmptyMovie();
    Movie movie;
    std::string error;
    Check(movie.Parse(empty.data(), empty.size(), error, 0), "parse");
    const std::uint16_t vanilla = AddShape(movie, {Box(0, 0, 1, 1, 0xFF0000FF)});
    const std::uint16_t sprite = movie.CreateSprite(179);
    Placement p;
    p.depth = 1;
    p.characterId = vanilla;
    Check(movie.AddPlacement(sprite, 1, p), "place");
    Tag label;
    label.code = 43;
    for (const char c : std::string("customslots_1")) label.payload.push_back(static_cast<std::uint8_t>(c));
    label.payload.push_back(0);
    Tag* definition = movie.FindDefinition(sprite);
    definition->children.insert(definition->children.begin(), label);

    const Library art = MakeLibrary({"portrait_classic", "portrait_fresh"});
    std::vector<CS::Addon> addons(3);
    for (std::size_t k = 0; k < 3; ++k) addons[k].library = &art;
    addons[1].classicIndex = 0;
    addons[2].classicIndex = 1;
    Check(CS::PatchLobbyPortraits(movie, addons, error), "lobby order: " + error);
    const std::uint16_t freshOnly = CharacterAt(movie, sprite, 36, 1);
    const std::uint16_t a = CharacterAt(movie, sprite, 37, 1), b = CharacterAt(movie, sprite, 38, 1);
    Check(freshOnly && a && b, "no empty addon portrait");
    Check(freshOnly == CharacterAt(movie, sprite, 136, 1), "Fresh only addon keeps its Fresh art");
    Check(a != freshOnly && b != freshOnly, "Classic addons have their Classic art");
    Check(CharacterAt(movie, sprite, 39, 1) == vanilla, "next frame untouched");
}

// A small fx: three effects with one frame per type, the arrows with the hit box.
void TestMagic() {
    const Bytes empty = EmptyMovie();
    Movie movie;
    std::string error;
    Check(movie.Parse(empty.data(), empty.size(), error, 0), "parse");
    const std::uint16_t shape = AddShape(movie, {Box(0, 0, 1, 1, 0xFF0000FF)});
    const auto code = [&error](const std::string& text) {
        HookCrashers::SWF::As2::Code c;
        Check(HookCrashers::SWF::As2::Assemble(text, c.actions, error), "assemble: " + error);
        c.actions.push_back(HookCrashers::SWF::As2::MakeAction(HookCrashers::SWF::As2::End));
        Tag tag;
        tag.code = TagDoAction;
        tag.payload = c.Encode();
        return tag;
    };
    const char* labels[] = {"general_projectile", "impact_general", "generaljump", "area_arrows"};
    const char* fields[] = {"projectile_type", "projectile_type", "magic_type"};
    std::uint16_t sprites[4];
    Check(movie.AddRootFrames(4 - movie.FrameCount(0)), "root frames");
    for (int i = 0; i < 4; ++i) {
        sprites[i] = movie.CreateSprite(33);
        Placement p;
        p.depth = 1;
        p.characterId = shape;
        if (i == 3) p.name = "punch_pt";
        Check(movie.AddPlacement(sprites[i], 1, p), "effect art");
        if (i < 3) {
            const std::string type = std::string("Push '_parent'\nGetVariable\nPush '") + fields[i] + "'\nGetMember\n";
            std::vector<Tag>& timeline = *movie.Timeline(sprites[i]);
            Tag select = code(type + "Push 1\nEquals2\nNot\nIf other\nStop\nother:\n");
            HookCrashers::SWF::As2::Code c;
            Check(c.Decode(select.payload.data(), select.payload.size(), error), "decode: " + error);
            std::vector<HookCrashers::SWF::As2::Action> go;
            Check(HookCrashers::SWF::As2::Assemble(type, go, error), "assemble");
            go.push_back(HookCrashers::SWF::As2::MakeAction(0x9F, {0}));
            c.Insert(static_cast<int>(c.actions.size()) - 1, go);
            select.payload = c.Encode();
            timeline.insert(timeline.begin(), select);
        }
        p = Placement();
        p.depth = 1;
        p.characterId = sprites[i];
        p.name = "body";
        if (i) Check(movie.AddRemoval(0, i + 1, 1), "root removal");
        Check(movie.AddPlacement(0, i + 1, p), "root effect");
        Tag label;
        label.code = TagFrameLabel;
        label.payload.assign(labels[i], labels[i] + std::string(labels[i]).size() + 1);
        std::vector<Tag>& root = *movie.Timeline(0);
        int frame = 0;
        for (std::size_t t = 0; t < root.size(); ++t) {
            if (root[t].code == TagShowFrame && ++frame == i + 1) {
                root.insert(root.begin() + static_cast<std::ptrdiff_t>(t), label);
                break;
            }
        }
    }
    const Movie vanilla = movie;
    std::vector<CS::Addon> addons(3);
    Check(CS::PatchFxMagic(movie, addons, error), "no art: " + error);
    Check(movie.Serialize() == vanilla.Serialize(), "no art, no change");

    const Library art = MakeLibrary({"magic_splash", "magic_projectile", "magic_jump"});
    addons[1].library = &art;
    addons[1].magic = 4;
    addons[2].library = &art;
    addons[2].magic = 2; // no chain: magic_splash is not used
    Check(CS::PatchFxMagic(movie, addons, error), "fx: " + error);
    Check(movie.FrameCount(0) == 5, "one splash label");
    for (int i = 0; i < 3; ++i) Check(movie.FrameCount(sprites[i]) == 36, "a frame per addon");
    Check(CharacterAt(movie, sprites[0], 35, 1) != shape && CharacterAt(movie, sprites[0], 35, 1), "own projectile");
    Check(CharacterAt(movie, sprites[1], 35, 1) == shape, "vanilla impact without art");
    Check(CharacterAt(movie, sprites[0], 34, 1) == shape, "addon without magic art: nothing written");
    const std::uint16_t splash = CharacterAt(movie, 0, 5, 1);
    Check(movie.FrameCount(splash) == 21, "still art stays 20 frames");
    Check(CharacterAt(movie, splash, 3, 2) && !CharacterAt(movie, splash, 4, 2), "hit box for one frame");
    Check(!CharacterAt(movie, splash, 21, 1), "nothing left at the end");
    Movie out = Reparse(movie);
    Check(out.FrameCount(0) == 5, "root frames after saving");
    const Bytes saved = out.Serialize();
    Check(saved[8 + 6 + 2] == 5, "root frame count in the header"); // 6 bytes of RECT, 2 of frame rate
    out.EditCode([](HookCrashers::SWF::As2::Code&, bool&) { return false; }, error);
    Check(out.UndecodableBlocks() == 0, "all code readable: " + out.LastDecodeError());

    // Bleeding art adds its own root label, only with the effect on.
    const Library drops = MakeLibrary({"magic_bleed"});
    std::vector<CS::Addon> bleeding(1);
    bleeding[0].library = &drops;
    movie = vanilla;
    Check(CS::PatchFxMagic(movie, bleeding, error) && movie.FrameCount(0) == 4, "magic_bleed without the effect");
    bleeding[0].bleed = true;
    Check(CS::PatchFxMagic(movie, bleeding, error) && movie.FrameCount(0) == 5, "magic_bleed label: " + error);
    Check(movie.FrameCount(sprites[0]) == 33, "no projectile frame for bleeding alone");

    Check(CS::MagicType(1) == 1 && CS::MagicType(7) == 8 && CS::MagicType(28) == 26 && CS::MagicType(32) == 33, "types");
    Check(!CS::HasSplashChain(2) && CS::HasSplashChain(4) && CS::HasSplashChain(7), "chains");
}

Movie Reparse(Movie& movie) {
    std::string error;
    Check(FinalizeDefinitions(movie, error), "finalize: " + error);
    const Bytes data = movie.Serialize(0);
    Movie out;
    Check(out.Parse(data.data(), data.size(), error, 0), "reparse: " + error);
    return out;
}

void TestFrameOps() {
    const Bytes empty = EmptyMovie();
    Movie movie;
    std::string error;
    Check(movie.Parse(empty.data(), empty.size(), error, 0), "parse");
    const std::uint16_t a = AddShape(movie, {Box(0, 0, 1, 1, 0xFF0000FF)});
    const std::uint16_t b = AddShape(movie, {Box(0, 0, 2, 2, 0x00FF00FF)});
    const std::uint16_t c = AddShape(movie, {Box(0, 0, 3, 3, 0x0000FFFF)});
    const std::uint16_t sprite = movie.CreateSprite(4);
    // frame 1: a at 1; frame 2: b at 2; frame 3: remove 1; frame 4: nothing new
    Placement p;
    p.depth = 1;
    p.characterId = a;
    Check(movie.AddPlacement(sprite, 1, p), "place a");
    p.depth = 2;
    p.characterId = b;
    Check(movie.AddPlacement(sprite, 2, p), "place b");
    Check(movie.AddRemoval(sprite, 3, 1), "remove a");

    std::map<int, DisplayList> frames;
    frames[2] = SingleObject(c);
    frames[6] = SingleObject(c);
    Check(WriteFrames(movie, sprite, frames, error), "write: " + error);
    Check(movie.FrameCount(sprite) == 6, "frames added");
    Check(CharacterAt(movie, sprite, 1, 1) == a, "frame 1 unchanged");
    Check(CharacterAt(movie, sprite, 2, 1) == c && CharacterAt(movie, sprite, 2, 2) == 0, "frame 2 written");
    Check(CharacterAt(movie, sprite, 3, 1) == 0 && CharacterAt(movie, sprite, 3, 2) == b, "frame 3 as before");
    Check(CharacterAt(movie, sprite, 5, 2) == b, "frame 5 as before");
    Check(CharacterAt(movie, sprite, 6, 1) == c && CharacterAt(movie, sprite, 6, 2) == 0, "frame 6 written");

    Check(InsertFrames(movie, sprite, 1, 2, error), "insert: " + error);
    Check(movie.FrameCount(sprite) == 8, "inserted count");
    Check(CharacterAt(movie, sprite, 3, 1) == a, "inserted frame repeats frame 1");
    Check(CharacterAt(movie, sprite, 4, 1) == c, "old frame 2 moved to 4");
}

void TestPartFrames() {
    Check(CS::VanillaPartFrames(1).helmet == 2 && CS::VanillaPartFrames(2).helmet == 4, "first four");
    const CS::PartFrames f17 = CS::VanillaPartFrames(17);
    Check(f17.helmet == 18 && f17.emblem == 23 && f17.shield == 21, "exception 18");
    Check(CS::VanillaPartFrames(30).emblem == 18 && CS::VanillaPartFrames(22).emblem == 19, "emblem exceptions");
    Check(CS::VanillaPartFrames(10).helmet == 11, "p + 1");
}

void TestPartSymbols() {
    const std::vector<CS::PartSprite> parts = {{204, 'h', 1}, {2135, 'h', 0}, {162, 'e', 0}, {157, 'e', 6},
                                               {61, 's', 12}, {70, 'e', 0}, {71, 'e', 0}};
    using Names = std::vector<std::string>;
    Check((CS::PartSymbols(parts, parts[0], true) == Names {"new_slot01"}), "slot name");
    Check((CS::PartSymbols(parts, parts[1], true) == Names {"new_helmet", "new_2135"}), "helmet without slot");
    Check((CS::PartSymbols(parts, parts[4], true) == Names {"new_slot12"}), "shield slot");
    // Two emblem parts without a slot: no role name, the ids decide.
    Check((CS::PartSymbols(parts, parts[2], true) == Names {"new_162"}), "ambiguous belt keeps the id");
    const std::vector<CS::PartSprite> one = {{2135, 'h', 0}, {162, 'e', 0}};
    Check((CS::PartSymbols(one, one[1], true) == Names {"new_belt", "new_162"}), "belt without slot");
    Check((CS::PartSymbols(one, one[1], false) == Names {"old_162"}), "classic by id");
}

void TestGame(const std::string& dir) {
    const Library library = MakeLibrary({"new_slot01", "new_slot10", "old_76", "hud_classic", "hud_fresh",
                                         "portrait_classic", "portrait_fresh"});
    std::vector<CS::Addon> addons(2);
    addons[0].name = "stick";
    addons[0].library = &library;
    addons[0].classicIndex = 0;
    addons[0].hasColor = true;
    addons[0].color = 0x3C701F;
    addons[1].name = "plain";
    addons[1].base = 5;
    addons[1].classicIndex = 1;
    std::string error;

    {
        const Bytes raw = ReadFile(dir + "/movie_player_new.cok6.swf");
        Movie movie;
        Check(movie.Parse(raw.data(), Movie::MeasureLength(raw.data(), raw.size()), error, 0), "player_new: " + error);
        const std::vector<CS::PartSprite> parts = CS::FindPartSprites(movie);
        int slots = 0;
        for (const auto& part : parts) slots += part.skinSlot ? 1 : 0;
        std::printf("player_new parts=%zu skin slots=%d\n", parts.size(), slots);
        Check(slots == 39, "39 skin slots");
        Check(CS::PatchPlayer(movie, true, addons, error), "patch player_new: " + error);
        Movie& out = movie;
        Check(out.FrameCount(172) == CS::kAddonPartFrame + 1, "helmet frames " + std::to_string(out.FrameCount(172)));
        // slot 1 (#172): the export replaces the drawing
        const std::uint16_t art = CharacterAt(out, 172, CS::kAddonPartFrame, 1);
        Check(art && art != CharacterAt(out, 172, 2, 1), "slot 1 art");
        // addon 2 (base 5, helmet 6) repeats frame 6
        Check(CharacterAt(out, 172, CS::kAddonPartFrame + 1, 1) == CharacterAt(out, 172, 6, 1), "base fallback");
        // body #763 keeps flag and wings
        DisplayList body, vanilla;
        Check(DisplayListAt(out, 763, CS::kAddonPartFrame, body, error) && DisplayListAt(out, 763, 2, vanilla, error),
              "body lists");
        Check(body.size() == vanilla.size() && body.count(3) && body.count(5), "body keeps flag/wings");
        Check(CharacterAt(out, 763, CS::kAddonPartFrame, 3) == CharacterAt(out, 763, 2, 3), "wings kept");
        Check(CharacterAt(out, 763, CS::kAddonPartFrame, 1) != CharacterAt(out, 763, 2, 1), "body art replaced");
        Reparse(movie);
    }
    {
        const Bytes raw = ReadFile(dir + "/movie_player.cok6.swf");
        Movie movie;
        Check(movie.Parse(raw.data(), Movie::MeasureLength(raw.data(), raw.size()), error, 0), "player: " + error);
        const auto parts = CS::FindPartSprites(movie);
        std::printf("player parts=%zu\n", parts.size());
        Check(CS::PatchPlayer(movie, false, addons, error), "patch player: " + error);
        Movie& out = movie;
        Check(out.FrameCount(76) == CS::kAddonPartFrame + 1, "classic part frames");
        Reparse(movie);
    }
    {
        const Bytes raw = ReadFile(dir + "/movie_main.cok6.swf");
        Movie movie;
        Check(movie.Parse(raw.data(), Movie::MeasureLength(raw.data(), raw.size()), error, 0), "main: " + error);
        Check(CS::PatchMain(movie, addons, 33, 35, error), "patch main: " + error);
        std::vector<std::string> text = FunctionText(movie, "f_SpawnPlayer", error);
        std::string all;
        for (const auto& line : text) all += line + "\n";
        Check(all.find("Push r2, 'helmet', r4, 142") != std::string::npos, "addon remap");
        Check(all.find("Push r2, 'emblem', r4, -1") != std::string::npos, "workshop remap");
        text = FunctionText(movie, "f_InitControllerColors", error);
        all.clear();
        for (const auto& line : text) all += line + "\n";
        Check(all.find("Push 33") != std::string::npos, "addon color");
        Movie& out = movie;
        Check(out.FrameCount(167) == CS::kAddonPartFrame + CS::kHudFreshOffset + 1, "HUD frames");
        Check(CharacterAt(out, 167, 174, 1) == CharacterAt(out, 167, 174, 1), "HUD vanilla");
        Check(out.FrameCount(98) == CS::kAddonPartFrame + 1 && out.FrameCount(231) == CS::kAddonPartFrame + 1,
              "HUD backgrounds");
        Reparse(movie);
    }
    {
        // Runtime dump: Cok6LoadHook already added the frames of one addon.
        const Bytes raw = ReadFile(dir + "/movie_lobby.cok6.swf");
        Movie movie;
        Check(movie.Parse(raw.data(), Movie::MeasureLength(raw.data(), raw.size()), error, 0), "lobby: " + error);
        const std::uint16_t sprite = CS::SpritesWithLabel(movie, "customslots_1").at(0);
        const std::uint16_t before36 = CharacterAt(movie, sprite, 36, 1);
        const std::vector<CS::Addon> one(addons.begin(), addons.begin() + 1);
        Check(CS::PatchLobbyPortraits(movie, one, error), "patch lobby: " + error);
        Check(CharacterAt(movie, sprite, 36, 1) && CharacterAt(movie, sprite, 36, 1) != before36, "lobby classic art");
        Check(CharacterAt(movie, sprite, 136, 1) != CharacterAt(movie, sprite, 135, 1), "lobby fresh art");
        Check(CharacterAt(movie, sprite, 37, 1) == 0, "lobby removal kept");
        Reparse(movie);
    }
    for (const bool fresh : {false, true}) {
        const Bytes raw = ReadFile(dir + (fresh ? "/movie_map_new.cok6.swf" : "/movie_map.runtime.swf"));
        if (raw.empty()) continue;
        Movie movie;
        Check(movie.Parse(raw.data(), Movie::MeasureLength(raw.data(), raw.size()), error, 0), "map: " + error);
        const std::uint16_t sprite = CS::SpritesWithLabel(movie, "customslots_1").at(0);
        const int before = movie.FrameCount(sprite);
        const std::uint16_t workshop = CharacterAt(movie, sprite, 136, 1);
        Check(CS::PatchMapPortraits(movie, fresh, addons, error), "patch map: " + error);
        Movie& out = movie;
        if (fresh) {
            Check(out.FrameCount(sprite) == before + 2, "fresh map frames inserted");
            Check(CharacterAt(out, sprite, 138, 1) == workshop, "workshop portrait moved");
            Check(CharacterAt(out, sprite, 137, 1) == CharacterAt(out, sprite, 5 + 103, 1), "fresh map fallback");
            Check(CS::SpritesWithLabel(out, "customslots_1").size() == 1, "label kept");
        } else {
            Check(out.FrameCount(sprite) == before, "classic map frame count");
            Check(CharacterAt(out, sprite, 36, 1) != 0, "classic map addon");
            Check(CharacterAt(out, sprite, 37, 1) == CharacterAt(out, sprite, 8, 1), "classic map fallback");
            Check(CharacterAt(out, sprite, 38, 1) == 0, "classic map after addons as before");
        }
        Reparse(movie);
    }
    {
        const Bytes raw = ReadFile(dir + "/movie_menu.cok6.swf");
        if (!raw.empty()) {
            Movie movie;
            Check(movie.Parse(raw.data(), Movie::MeasureLength(raw.data(), raw.size()), error, 0), "menu: " + error);
            std::vector<std::uint8_t> button;
            Check(SaveSlotButtonAsset::Build(raw.data(), raw.size(), button, error), "vanilla save button: " + error);
            const std::uint16_t card = 357, icon = 47; // stats.portrait, pbp_charicons_stats.portrait
            const int cardFrames = movie.FrameCount(card), iconFrames = movie.FrameCount(icon);
            const std::uint16_t slot1 = CharacterAt(movie, card, 133, 1);
            const std::size_t tagCount = movie.tags.size();
            Check(CS::PatchMenu(movie, addons, error), "patch menu: " + error);
            Movie out = Reparse(movie);
            Check(out.tags.size() > tagCount, "art added");
            Check(out.FrameCount(card) == cardFrames + 2 && out.FrameCount(icon) == iconFrames + 2, "menu frames");
            Check(CharacterAt(out, card, 135, 1) == slot1, "workshop card moved");
            Check(CharacterAt(out, card, 134, 1) == CharacterAt(out, card, 105, 1), "card fresh fallback");
            Check(CharacterAt(out, icon, 134, 1) == CharacterAt(out, icon, 105, 1), "icon fresh fallback");
            Check(CharacterAt(out, card, 33, 1) == CharacterAt(out, card, 1, 1), "card classic fallback");
            Check(CharacterAt(out, card, 34, 1) == CharacterAt(out, card, 5, 1), "card classic fallback 2");
            Check(CharacterAt(out, card, 103, 1) == 323, "vanilla ids kept");
            // Fixed ids of the vanilla movie stay valid (save slot button).
            const Bytes data = out.Serialize(0);
            Check(SaveSlotButtonAsset::Build(data.data(), data.size(), button, error), "save button after: " + error);
        }
    }
}

} // namespace

// Colors of the first style table and of a style-change record's new styles
// (after an edge), and the hue map that turns the main color into another.
void TestShapeColors() {
    using HookCrashers::SWF::Edit::Rgb;
    Tag shape;
    shape.code = 22; // DefineShape2
    shape.payload = {1, 0, 0x08, 0x00,                // id, empty rect
                     1, 0x00, 0x2B, 0x69, 0x1C, 0,   // fill: solid green; no lines
                     0x11,                           // 1 fill bit, 1 line bit
                     0xC2, 0xA8, 0x00,               // straight edge, style change with new styles
                     1, 0x00, 0xFF, 0x00, 0x00, 0,   // fill: solid red; no lines
                     0x00, 0x00};                    // bits, end of shape
    std::vector<Rgb> colors;
    Check(HookCrashers::SWF::Edit::EditShapeColors(shape, [&colors](Rgb& c) { colors.push_back(c); }),
          "shape colors read");
    Check(colors.size() == 2 && colors[0].g == 0x69 && colors[1].r == 0xFF, "both style tables read");

    const HookCrashers::SWF::Edit::HueMap exact({{0x2B, 0x69, 0x1C}}, {0x70, 0x2F, 0x78});
    Rgb main {0x2B, 0x69, 0x1C};
    exact.Apply(main);
    Check(main.r == 0x70 && main.g == 0x2F && main.b == 0x78, "the main color becomes the target");
    const HookCrashers::SWF::Edit::HueMap map({{0x2B, 0x69, 0x1C}, {0x4F, 0xBC, 0x32}, {0x3A, 0x23, 0x23}},
                                              {0x70, 0x2F, 0x78});
    Check(map.Valid(), "hue map built");
    HookCrashers::SWF::Edit::EditShapeColors(shape, [&map](Rgb& c) { map.Apply(c); });
    Check(shape.payload[6] > shape.payload[7] + 0x20 && shape.payload[8] > shape.payload[7] + 0x20,
          "main green becomes purple");
    Check(shape.payload[16] == 0xFF && shape.payload[17] == 0 && shape.payload[18] == 0, "other hues stay");
    Rgb grey {0x80, 0x80, 0x80}, outline {0x3A, 0x23, 0x23};
    map.Apply(grey);
    map.Apply(outline);
    Check(grey.r == 0x80 && grey.g == 0x80 && outline.r == 0x3A, "greys and dark outlines stay");
    Check(!HookCrashers::SWF::Edit::HueMap({{0x80, 0x80, 0x80}}, {0x70, 0x2F, 0x78}).Valid(), "no main color in greys");
}

int main() {
    TestFrameOps();
    TestPartFrames();
    TestPartSymbols();
    TestLobbyPortraitOrder();
    TestMagic();
    TestShapeColors();
    if (const char* dir = std::getenv("HC_TEST_SWF_DIR")) TestGame(dir);
    std::printf("PASS %d\n", g_checks);
    return 0;
}
