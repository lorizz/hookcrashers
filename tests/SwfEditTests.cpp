// clang++ -std=c++17 -Wall -Isrc tests/SwfEditTests.cpp src/SWF/Edit/*.cpp
// Optional: HC_TEST_SWF_DIR=<folder with the game's movie_*.cok6.swf dumps> (never in CI).
#include "SWF/Edit/As2Assembler.h"
#include "SWF/Edit/As2Code.h"
#include "SWF/Edit/SwfImport.h"
#include "SWF/Edit/SwfRefs.h"
#include "SWF/Edit/SwfMovie.h"
#include "SWF/Edit/MovieOps.h"

#include <algorithm>
#include <map>

#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace HookCrashers::SWF;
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

As2::Code Assemble(const std::string& text) {
    As2::Code code;
    std::string error;
    const bool ok = As2::Assemble(text, code.actions, error);
    if (!ok) std::printf("assembler: %s\n", error.c_str());
    Check(ok, "assembles");
    code.actions.push_back(As2::MakeAction(As2::End));
    return code;
}


// --- Graphics import ------------------------------------------------------------

void PutTag(Bytes& out, std::uint16_t code, const Bytes& body) {
    const std::uint16_t header = static_cast<std::uint16_t>((code << 6) | 0x3F);
    out.push_back(static_cast<std::uint8_t>(header));
    out.push_back(static_cast<std::uint8_t>(header >> 8));
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(body.size() >> (8 * i)));
    out.insert(out.end(), body.begin(), body.end());
}

// FWS with a zero-size stage and the given tags (End added).
Bytes MakeSwf(const std::vector<std::pair<std::uint16_t, Bytes>>& tags) {
    Bytes swf = {'F', 'W', 'S', 8, 0, 0, 0, 0, 0x00, 0, 30, 1, 0};
    for (const auto& tag : tags) PutTag(swf, tag.first, tag.second);
    PutTag(swf, 0, {});
    for (int i = 0; i < 4; ++i) swf[4 + i] = static_cast<std::uint8_t>(swf.size() >> (8 * i));
    return swf;
}

Bytes Sprite(std::uint16_t id, const Bytes& timeline, int frames) {
    Bytes body = {static_cast<std::uint8_t>(id), static_cast<std::uint8_t>(id >> 8), static_cast<std::uint8_t>(frames), 0};
    body.insert(body.end(), timeline.begin(), timeline.end());
    return body;
}

std::uint16_t U16At(const Bytes& p, std::size_t at) { return static_cast<std::uint16_t>(p[at] | (p[at + 1] << 8)); }

// The engine needs top-level definitions in ascending id order.
bool AscendingIds(const Edit::Movie& movie) {
    int last = 0;
    for (const Edit::Tag& tag : movie.tags) {
        if (!Edit::IsDefinition(tag.code) || tag.payload.size() < 2) continue;
        const int id = tag.payload[0] | (tag.payload[1] << 8);
        if (id <= last) return false;
        last = id;
    }
    return true;
}

void ImportTests() {
    // Library: bitmap 5, shape 7 filled with bitmap 5, sprite 9 placing 7 in two frames, a scaling grid for 9.
    const Bytes bitmap = {5, 0, 5, 1, 0, 1, 0, 0x78, 0x9C, 0x63, 0, 0, 0, 1, 0, 1};
    const Bytes shape = {7, 0, 0x00, 0x01, 0x41, 5, 0, 0x00, 0x00, 0x10, 0x00};
    Bytes timeline;
    PutTag(timeline, 26, {0x02, 1, 0, 7, 0});
    PutTag(timeline, 1, {});
    PutTag(timeline, 26, {0x02, 2, 0, 7, 0});
    PutTag(timeline, 1, {});
    PutTag(timeline, 0, {});
    Bytes exports = {1, 0, 9, 0};
    for (char c : std::string("Thing")) exports.push_back(static_cast<std::uint8_t>(c));
    exports.push_back(0);
    const Bytes libraryBytes = MakeSwf({{20, bitmap}, {32, shape}, {39, Sprite(9, timeline, 2)}, {78, {9, 0, 0x00}}, {56, exports}, {1, {}}});
    Edit::Library library;
    std::string error;
    Check(library.Load(libraryBytes.data(), libraryBytes.size(), error), "library loads: " + error);
    Check(library.Find("Thing") == 9 && library.Find("#7") == 7 && library.Find("Missing") == 0, "library symbols");
    Bytes compressed = libraryBytes;
    compressed[0] = 'C';
    Edit::Library rejected;
    Check(!rejected.Load(compressed.data(), compressed.size(), error) && error.find("uncompressed") != std::string::npos,
          "compressed library rejected");

    Edit::Polygon square;
    square.points = {0, 0, 10, 0, 10, 10, 0, 10};
    const Bytes targetBytes = MakeSwf({{32, Edit::BuildShape(1, {square})}, {1, {}}});
    Edit::Movie target;
    Check(target.Parse(targetBytes.data(), targetBytes.size(), error, 0), "target parses");
    Edit::ImportMap imported;
    const std::uint16_t thing = Edit::ImportSymbol(target, library, 9, imported, "HCThing", error);
    Check(thing != 0, "sprite imported: " + error);
    Check(imported.size() == 3 && imported.at(9) == thing, "dependencies imported");
    const std::uint16_t newBitmap = imported.at(5), newShape = imported.at(7);
    Check(newBitmap == 2 && newShape == 3 && thing == 4, "dependencies take the lower ids");
    Check(AscendingIds(target), "ascending ids after import");
    Check(U16At(target.FindDefinition(newShape)->payload, 5) == newBitmap, "bitmap fill remapped");
    const Edit::Tag* sprite = target.FindSprite(thing);
    Check(sprite && U16At(sprite->children[0].payload, 3) == newShape && U16At(sprite->children[2].payload, 3) == newShape,
          "placements remapped");
    Check(target.FrameCount(thing) == 2, "frames kept");
    // Definition order: bitmap, shape, sprite, scaling grid, export, before the first frame.
    std::vector<std::uint16_t> codes;
    for (const Edit::Tag& tag : target.tags) codes.push_back(tag.code);
    Check((codes == std::vector<std::uint16_t>{32, 20, 32, 39, 78, 56, 1, 0}), "definition order");
    Check(U16At(target.tags[4].payload, 0) == thing && U16At(target.tags[5].payload, 2) == thing, "grid and export ids");
    Check(Edit::ImportSymbol(target, library, 9, imported, "", error) == thing && target.tags.size() == 8,
          "second import reuses the symbol");

    const std::uint16_t empty = target.CreateSprite(3);
    Check(empty && target.FrameCount(empty) == 3, "sprite created");
    Check(target.AddFrames(empty, 2) && target.FrameCount(empty) == 5, "frames added");
    Edit::Placement place;
    place.characterId = newShape;
    Check(target.AddPlacement(empty, 5, place), "placement in a new frame");
    const std::uint16_t clone = target.CloneSprite(thing);
    Check(clone == empty + 1 && AscendingIds(target), "clone keeps ascending ids");
    Check(!target.AddFrames(0, 1), "root frames refused");
    const Bytes out = target.Serialize();
    Edit::Movie again;
    Check(again.Parse(out.data(), out.size(), error, 0) && again.FrameCount(empty) == 5, "import serializes");

    // A shape tween is refused with a clear message.
    Bytes morphExports = {1, 0, 3, 0, 'M', 0};
    const Bytes morphLibrary = MakeSwf({{46, {3, 0, 0, 0}}, {56, morphExports}});
    Edit::Library morph;
    Check(morph.Load(morphLibrary.data(), morphLibrary.size(), error), "morph library loads");
    Edit::ImportMap none;
    Check(!Edit::ImportSymbol(target, morph, 3, none, "", error) && error.find("morph") != std::string::npos,
          "morph shapes refused");
}

void FinalizeTests() {
    // Frame 1: shape 1. Frame 2: sprite 2 (places 1), placed on the root.
    // Frame 3: shape 3. A new shape used by sprite 2 must move to frame 2.
    Edit::Polygon square;
    square.points = {0, 0, 10, 0, 10, 10, 0, 10};
    Bytes timeline;
    PutTag(timeline, 26, {0x02, 1, 0, 1, 0});
    PutTag(timeline, 1, {});
    PutTag(timeline, 0, {});
    const Bytes bytes = MakeSwf({{32, Edit::BuildShape(1, {square})}, {1, {}}, {39, Sprite(2, timeline, 1)},
                                 {26, {0x02, 1, 0, 2, 0}}, {1, {}}, {32, Edit::BuildShape(3, {square})}, {1, {}}});
    Edit::Movie movie;
    std::string error;
    Check(movie.Parse(bytes.data(), bytes.size(), error, 0), "finalize movie parses");
    const std::uint16_t added = Edit::AddShape(movie, {square});
    Check(added == 4, "new shape takes id 4");
    Edit::Placement place;
    place.characterId = added;
    Check(movie.AddPlacement(2, 1, place), "new shape placed in sprite 2");
    Edit::Tag exportTag;
    exportTag.code = Edit::TagExportAssets;
    exportTag.payload = {1, 0, 4, 0, 'N', 0};
    Check(movie.AddDefinition(exportTag), "export added");
    Check(Edit::FinalizeDefinitions(movie, error), "finalized: " + error);
    std::vector<std::pair<std::uint16_t, int>> order; // code, id
    for (const Edit::Tag& tag : movie.tags)
        order.push_back({tag.code, tag.payload.size() >= 2 ? U16At(tag.payload, 0) : -1});
    // shape 1, frame, NEW shape (id 2) + its export, sprite (id 3), root placement, frame, shape (id 4), frame, end
    Check(order.size() == 10 && order[2] == std::make_pair<std::uint16_t, int>(32, 2) && order[3].first == 56 &&
              order[4] == std::make_pair<std::uint16_t, int>(39, 3) && order[7] == std::make_pair<std::uint16_t, int>(32, 4),
          "new shape moved before its user and renumbered");
    Check(U16At(movie.tags[3].payload, 2) == 2, "export renumbered");
    const Edit::Tag* sprite = movie.FindSprite(3);
    Check(sprite && U16At(sprite->children[0].payload, 3) == 1 && U16At(sprite->children[1].payload, 3) == 2,
          "sprite placements renumbered");
    Check(U16At(movie.tags[5].payload, 3) == 3, "root placement renumbered");
    Check(AscendingIds(movie), "finalized ids ascending");
    Check(Edit::FinalizeDefinitions(movie, error) && movie.tags.size() == 10, "finalize is idempotent");
}

void RealImports(const char* dir) {
    // Every sprite of every game movie imported into another one: the shape,
    // text and sprite readers must understand all of the game's graphics.
    DIR* d = opendir(dir);
    Check(d != nullptr, "dump folder opens");
    std::vector<std::string> names;
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name.rfind("movie_", 0) == 0 && name.size() > 4 && name.substr(name.size() - 4) == ".swf") names.push_back(name);
    }
    closedir(d);
    const Bytes mainBytes = ReadFile(std::string(dir) + "/movie_main.cok6.swf");
    const Bytes mapBytes = ReadFile(std::string(dir) + "/movie_map_new.cok6.swf");
    int sprites = 0, definitions = 0;
    std::map<std::string, int> refused;
    for (const std::string& name : names) {
        const Bytes libraryBytes = ReadFile(std::string(dir) + "/" + name);
        Edit::Library library;
        std::string error;
        Check(library.Load(libraryBytes.data(), libraryBytes.size(), error), name + " as library: " + error);
        const Bytes& targetBytes = name == "movie_main.cok6.swf" ? mapBytes : mainBytes;
        Edit::Movie target;
        Check(target.Parse(targetBytes.data(), targetBytes.size(), error, 0), "target parses");
        Edit::ImportMap imported;
        for (const Edit::Tag& tag : library.movie.tags) {
            if (tag.code != Edit::TagDefineSprite) continue;
            const std::uint16_t id = U16At(tag.payload, 0);
            if (Edit::ImportSymbol(target, library, id, imported, "", error)) {
                ++sprites;
            } else {
                Check(error.rfind("unsupported", 0) == 0, name + " sprite " + std::to_string(id) + ": " + error);
                ++refused[error];
            }
        }
        definitions += static_cast<int>(imported.size());
        Check(AscendingIds(target), name + " imports keep ascending ids");
        Check(Edit::FinalizeDefinitions(target, error) && AscendingIds(target), name + " finalizes: " + error);
        const Bytes out = target.Serialize();
        Edit::Movie again;
        Check(again.Parse(out.data(), out.size(), error, 0), name + " imports re-parse: " + error);
    }
    std::printf("real imports: %d sprites, %d definitions from %zu movies\n", sprites, definitions, names.size());
    for (const auto& r : refused) std::printf("  refused %d: %s\n", r.second, r.first.c_str());
}

void RealMovies(const char* dir) {
    DIR* d = opendir(dir);
    Check(d != nullptr, "dump folder opens");
    int movies = 0, blocks = 0;
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name.rfind("movie_", 0) != 0 || name.size() < 4 || name.substr(name.size() - 4) != ".swf") continue;
        const Bytes raw = ReadFile(std::string(dir) + "/" + name);
        Edit::Movie movie;
        std::string error;
        Check(movie.Parse(raw.data(), raw.size(), error, 0), name + " parses: " + error);
        const Bytes back = movie.Serialize();
        Check(Edit::Movie::MeasureLength(raw.data(), raw.size()) == raw.size(), name + " measured length");
        Check(back.size() == raw.size() && std::equal(back.begin() + 8, back.end(), raw.begin() + 8),
              name + " re-serializes byte for byte");
        movie.EditCode([&](As2::Code& code, bool& changed) {
            As2::Code copy = code;
            const Bytes encoded = code.Encode();
            // Re-decode the encoding: same text everywhere.
            As2::Code again;
            std::string e2;
            Check(again.Decode(encoded.data(), encoded.size(), e2) && again.Lines() == copy.Lines(), name + " code round trip");
            changed = true; // re-encode through the movie too
            ++blocks;
            return false;
        }, error);
        Check(movie.Serialize() == back, name + " unchanged after re-encoding every action block");
        Check(movie.UndecodableBlocks() == 0, name + " every action block decodes: " + movie.LastDecodeError());
        ++movies;
    }
    closedir(d);
    std::printf("real movies: %d movies, %d action blocks\n", movies, blocks);

    // Edits on the real movies used by Critical Stat.
    {
        const Bytes raw = ReadFile(std::string(dir) + "/movie_main.cok6.swf");
        Edit::Movie movie;
        std::string error;
        Check(movie.Parse(raw.data(), raw.size(), error, 0), "main parses");
        const bool edited = movie.EditFunction("f_Damage", [&](As2::Code& code, int f) {
            const int crit = code.Find({"Push r3, 'hitby'", "GetMember", "Push 'weapon_critical'", "GetMember", "Push 0", "Greater"},
                                       f, code.actions[f].bodyEnd);
            Check(crit > f, "vanilla crit test found in f_Damage");
            return crit > f;
        }, error);
        Check(edited, "f_Damage edit callback: " + error);
    }
}
} // namespace

int main() {
    // Encode/decode, branches and function bodies.
    As2::Code code = Assemble(R"(
        DefineFunction2 f_Test(a@r1, b) regs=3 flags=0x002A
            Push r1, 0
            Greater
            Not
            If skip
            Push 'x', 1
            SetVariable
        skip:
            Push r1
            Return
        EndFunction
        Push 'done', true
        SetVariable
    )");
    Bytes bytes = code.Encode();
    As2::Code decoded;
    std::string error;
    Check(decoded.Decode(bytes.data(), bytes.size(), error), "assembled code decodes: " + error);
    Check(decoded.Lines() == code.Lines(), "decoded text equals assembled text");
    const int f = decoded.FindFunction("f_Test");
    Check(f == 0 && decoded.actions[f].bodyEnd == 9, "function body");
    Check(decoded.actions[f].text == "DefineFunction2 f_Test(a, b)", "function text");
    const int branch = decoded.Find({"If"});
    Check(branch == 4 && decoded.actions[branch].target == 7, "branch target index");

    // Insert inside the body before the branch target: branch lands on the new code.
    std::vector<As2::Action> extra;
    Check(As2::Assemble("Push 'y', 2\nSetVariable", extra, error), "small snippet");
    decoded.Insert(7, extra);
    Check(decoded.actions[0].bodyEnd == 11 && decoded.actions[4].target == 7, "insert keeps body and branch");
    Bytes edited = decoded.Encode();
    As2::Code again;
    Check(again.Decode(edited.data(), edited.size(), error), "edited code decodes");
    Check(again.actions[0].bodyEnd == 11 && again.actions[4].target == 7 && again.actions[7].text == "Push 'y', 2",
          "edited offsets are consistent");

    // Replace the if-body; append at function end.
    std::vector<As2::Action> rep;
    Check(As2::Assemble("Push 'z', 3\nSetVariable\nPush 'w', 4\nSetVariable", rep, error), "replacement");
    again.Replace(5, 7, rep);
    Check(again.actions[4].target == 9 && again.actions[0].bodyEnd == 13, "replace shifts branch and body");
    std::vector<As2::Action> tail;
    Check(As2::Assemble("Push 'end', 5\nSetVariable", tail, error), "tail");
    again.InsertAtFunctionEnd(0, tail);
    Check(again.actions[0].bodyEnd == 15 && again.actions[15].text == "Push 'done', true", "append at function end");
    edited = again.Encode();
    As2::Code third;
    Check(third.Decode(edited.data(), edited.size(), error) && third.Lines() == again.Lines(), "final round trip");

    // Assembler errors.
    std::vector<As2::Action> bad;
    Check(!As2::Assemble("Jump nowhere", bad, error), "unknown label rejected");
    Check(!As2::Assemble("Frobnicate", bad, error), "unknown op rejected");
    Check(!As2::Assemble("DefineFunction f()", bad, error), "missing EndFunction rejected");
    Check(As2::Assemble("Push 1.5, -2, 'a\\'b', null, undefined, r0", bad, error) &&
          bad[0].text == "Push 1.5, -2, 'a\\'b', null, undefined, r0", "push literals");

    // Placements and matrices.
    Edit::Placement p;
    p.depth = 7;
    p.characterId = 706;
    p.hasMatrix = true;
    p.matrix.scaleX = 0.85;
    p.matrix.scaleY = 0.85;
    p.matrix.translateX = 102.5;
    p.matrix.translateY = -129.6;
    p.name = "critical";
    Edit::Placement parsed;
    Check(Edit::ParsePlacement(Edit::EncodePlacement(p), parsed), "placement parses");
    Check(parsed.depth == 7 && parsed.characterId == 706 && parsed.name == "critical" &&
          std::abs(parsed.matrix.translateY + 129.6) < 0.01 && std::abs(parsed.matrix.scaleX - 0.85) < 0.0001,
          "placement round trip");

    ImportTests();
    FinalizeTests();
    if (const char* dir = std::getenv("HC_TEST_SWF_DIR")) {
        RealMovies(dir);
        RealImports(dir);
    }
    std::printf("PASS swf edit (%d checks)\n", g_checks);
    return 0;
}
