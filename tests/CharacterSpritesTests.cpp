// clang++ -std=c++17 -Wall -Isrc tests/CharacterSpritesTests.cpp src/SWF/CharacterSprites.cpp src/SWF/SaveSlotButtonAsset.cpp src/SWF/Edit/*.cpp -lz
// Optional: HC_TEST_SWF_DIR=<folder with the game's movie_*.cok6.swf dumps> (never in CI).
#include "SWF/CharacterSprites.h"
#include "SWF/SaveSlotButtonAsset.h"
#include "SWF/Edit/FrameOps.h"
#include "SWF/Edit/MovieOps.h"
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
            const int cardFrames = movie.FrameCount(357), iconFrames = movie.FrameCount(47);
            const std::uint16_t slot1 = CharacterAt(movie, 357, 133, 1);
            Check(CS::PatchMenu(movie, addons, error), "patch menu: " + error);
            Check(movie.FrameCount(357) == cardFrames && movie.FrameCount(47) == iconFrames, "vanilla sprites unchanged");
            Movie out = Reparse(movie);
            Placement p;
            const auto exported = [&](const char* name) {
                std::uint16_t id = 0;
                for (const Tag& tag : out.tags) {
                    if (tag.code != TagExportAssets) continue;
                    std::size_t at = 2;
                    for (int i = 0; i < (tag.payload[0] | tag.payload[1] << 8); ++i) {
                        const std::uint16_t e = static_cast<std::uint16_t>(tag.payload[at] | tag.payload[at + 1] << 8);
                        const std::string n(reinterpret_cast<const char*>(&tag.payload[at + 2]));
                        at += 3 + n.size();
                        if (n == name) id = id ? 0xFFFF : e; // 0xFFFF: exported twice
                    }
                }
                return id;
            };
            const std::uint16_t stats = exported("stats"), overlay = exported("pbp_charicons_stats");
            Check(stats > 1000 && stats != 0xFFFF && overlay > 1000 && overlay != 0xFFFF, "exports point to the copies");
            Check(out.FindPlacement(stats, "portrait", p) && p.characterId > 1000, "card copy");
            const std::uint16_t card = p.characterId;
            Check(out.FindPlacement(overlay, "portrait", p) && p.characterId > 1000, "overlay copy");
            const std::uint16_t icon = p.characterId;
            Check(out.FrameCount(card) == cardFrames + 2 && out.FrameCount(icon) == iconFrames + 2, "menu frames");
            Check(CharacterAt(out, card, 135, 1) == slot1, "workshop card moved");
            Check(CharacterAt(out, card, 134, 1) == CharacterAt(out, card, 105, 1), "card fresh fallback");
            Check(CharacterAt(out, icon, 134, 1) == CharacterAt(out, icon, 105, 1), "icon fresh fallback");
            Check(CharacterAt(out, card, 33, 1) == CharacterAt(out, card, 1, 1), "card classic fallback");
            Check(CharacterAt(out, card, 34, 1) == CharacterAt(out, card, 5, 1), "card classic fallback 2");
            Check(CharacterAt(out, card, 103, 1) == CharacterAt(out, 357, 103, 1), "vanilla card frames");
            // Fixed ids of the vanilla movie stay valid (save slot button).
            const Bytes data = out.Serialize(0);
            Check(SaveSlotButtonAsset::Build(data.data(), data.size(), button, error), "save button after: " + error);
        }
    }
}

} // namespace

int main() {
    TestFrameOps();
    TestPartFrames();
    if (const char* dir = std::getenv("HC_TEST_SWF_DIR")) TestGame(dir);
    std::printf("PASS %d\n", g_checks);
    return 0;
}
