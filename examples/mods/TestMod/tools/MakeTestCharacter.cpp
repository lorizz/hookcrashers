// Writes characters/test_character/character.swf: every piece of the Green
// Knight (body parts in Fresh and Classic, HUD, select and map portraits)
// taken from the game movies with the green turned purple. It exercises every
// symbol of docs/character-sprite-injections.md.
//
//   clang++ -std=c++17 -I../../../src tools/MakeTestCharacter.cpp ../../../src/SWF/CharacterSprites.cpp \
//       ../../../src/SWF/Edit/*.cpp -o make-test-character
//   ./make-test-character <folder with the movie_*.cok6.swf dumps> characters/test_character/character.swf
// Dumps (uncompressed): movie_player_new, movie_player, movie_main, movie_lobby,
// movie_map (Classic), movie_map_new.
#include "SWF/CharacterSprites.h"
#include "SWF/Edit/FrameOps.h"
#include "SWF/Edit/SwfImport.h"
#include "SWF/Edit/SwfMovie.h"
#include "SWF/Edit/SwfRefs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace HookCrashers::SWF;
using namespace HookCrashers::SWF::Edit;
namespace CS = HookCrashers::SWF::CharacterSprites;

namespace {

constexpr int kGreenKnight = 1;

std::vector<std::uint8_t> EmptyMovie() {
    std::vector<std::uint8_t> swf = {'F', 'W', 'S', 8, 0, 0, 0, 0, 0x50, 0, 0, 0, 0, 0, 0, 30, 1, 0, 0x40, 0, 0, 0};
    for (int i = 0; i < 4; ++i) swf[4 + i] = static_cast<std::uint8_t>(swf.size() >> (8 * i));
    return swf;
}

// Green hues to purple; other colors stay.
void Recolor(std::uint8_t* rgb) {
    const double r = rgb[0] / 255.0, g = rgb[1] / 255.0, b = rgb[2] / 255.0;
    const double max = std::max({r, g, b}), min = std::min({r, g, b}), delta = max - min;
    if (max <= 0 || delta / max < 0.25) return;
    double h = max == r ? std::fmod((g - b) / delta, 6.0) : max == g ? (b - r) / delta + 2 : (r - g) / delta + 4;
    h *= 60;
    if (h < 0) h += 360;
    if (h < 65 || h > 170) return;
    h = std::fmod(h + 180, 360.0);
    const double c = delta, x = c * (1 - std::fabs(std::fmod(h / 60, 2.0) - 1)), m = min;
    double rr = 0, gg = 0, bb = 0;
    if (h < 60) rr = c, gg = x;
    else if (h < 120) rr = x, gg = c;
    else if (h < 180) gg = c, bb = x;
    else if (h < 240) gg = x, bb = c;
    else if (h < 300) rr = x, bb = c;
    else rr = c, bb = x;
    rgb[0] = static_cast<std::uint8_t>(std::lround((rr + m) * 255));
    rgb[1] = static_cast<std::uint8_t>(std::lround((gg + m) * 255));
    rgb[2] = static_cast<std::uint8_t>(std::lround((bb + m) * 255));
}

class Bits {
public:
    Bits(std::vector<std::uint8_t>& data, std::size_t at) : m_data(data), m_bit(at * 8) {}
    std::uint32_t U(int n) {
        std::uint32_t v = 0;
        for (int i = 0; i < n; ++i, ++m_bit) {
            if (m_bit / 8 >= m_data.size()) {
                m_ok = false;
                return 0;
            }
            v = (v << 1) | ((m_data[m_bit / 8] >> (7 - m_bit % 8)) & 1);
        }
        return v;
    }
    void Align() { m_bit = (m_bit + 7) / 8 * 8; }
    std::size_t Byte() const { return m_bit / 8; }
    void Seek(std::size_t byte) { m_bit = byte * 8; }
    bool Ok() const { return m_ok; }

private:
    std::vector<std::uint8_t>& m_data;
    std::size_t m_bit;
    bool m_ok = true;
};

void SkipRect(Bits& b) {
    const int n = static_cast<int>(b.U(5));
    b.U(4 * n);
    b.Align();
}

void SkipMatrix(Bits& b) {
    if (b.U(1)) b.U(2 * static_cast<int>(b.U(5)));
    if (b.U(1)) b.U(2 * static_cast<int>(b.U(5)));
    b.U(2 * static_cast<int>(b.U(5)));
    b.Align();
}

// Recolors a FILLSTYLEARRAY and LINESTYLEARRAY at the reader's (aligned) position.
bool Styles(std::vector<std::uint8_t>& p, Bits& b, int shape) {
    const std::size_t colorSize = shape >= 3 ? 4 : 3;
    std::size_t at = b.Byte();
    auto count = [&]() -> int {
        int n = p.at(at++);
        if (n == 0xFF && shape >= 2) {
            n = p.at(at) | (p.at(at + 1) << 8);
            at += 2;
        }
        return n;
    };
    const int fills = count();
    for (int i = 0; i < fills; ++i) {
        const int type = p.at(at++);
        if (type == 0x00) {
            Recolor(&p.at(at));
            at += colorSize;
        } else if (type == 0x10 || type == 0x12 || type == 0x13) {
            b.Seek(at);
            SkipMatrix(b);
            at = b.Byte();
            const int n = p.at(at++) & 0x0F;
            for (int k = 0; k < n; ++k) {
                Recolor(&p.at(at + 1));
                at += 1 + colorSize;
            }
            if (type == 0x13) at += 2;
        } else if (type >= 0x40 && type <= 0x43) {
            at += 2;
            b.Seek(at);
            SkipMatrix(b);
            at = b.Byte();
        } else {
            return false;
        }
    }
    const int lines = count();
    for (int i = 0; i < lines; ++i) {
        if (shape < 4) {
            Recolor(&p.at(at + 2));
            at += 2 + colorSize;
            continue;
        }
        at += 2; // width
        const int first = p.at(at);
        at += 2;
        if (((first >> 4) & 3) == 2) at += 2; // miter limit
        if (first & 0x08) {                    // fill instead of a color
            if (p.at(at++) != 0x00) return false;
        }
        Recolor(&p.at(at));
        at += 4;
    }
    b.Seek(at);
    return b.Ok();
}

bool RecolorShape(Tag& tag) {
    const int shape = tag.code == 2 ? 1 : tag.code == 22 ? 2 : tag.code == 32 ? 3 : 4;
    std::vector<std::uint8_t>& p = tag.payload;
    Bits b(p, 2);
    SkipRect(b);
    if (shape == 4) {
        SkipRect(b);
        b.U(8);
    }
    // The style table at the start holds the colors of almost every shape;
    // the records after it (and their rare new style tables) are not read.
    return Styles(p, b, shape);
}

struct Source {
    Movie movie;
    Library library;
    ImportMap imported;
};

bool Load(const std::string& path, Source& source) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), {});
    std::string error;
    const std::size_t length = data.empty() ? 0 : Movie::MeasureLength(data.data(), data.size());
    if (!length || !source.library.Load(data.data(), length, error) ||
        !source.movie.Parse(data.data(), length, error, 0)) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), error.empty() ? "cannot read" : error.c_str());
        return false;
    }
    return true;
}

int g_symbols = 0;

// Exports the drawing of frame `frame` of `sprite` as `name`.
bool Take(Movie& out, Source& source, std::uint16_t sprite, int frame, const std::string& name) {
    DisplayList list;
    std::string error;
    if (!DisplayListAt(source.movie, sprite, frame, list, error)) {
        std::fprintf(stderr, "%s: %s\n", name.c_str(), error.c_str());
        return false;
    }
    const DisplayList art = CS::ArtOf(source.movie, list);
    if (art.empty()) return true; // this piece draws nothing for the Green Knight
    const std::uint16_t symbol = out.CreateSprite(1);
    for (const auto& entry : art) {
        Placement p;
        ParsePlacement(entry.second, p);
        const std::uint16_t id = ImportSymbol(out, source.library, p.characterId, source.imported, "", error);
        if (!id) {
            std::fprintf(stderr, "%s: %s\n", name.c_str(), error.c_str());
            return false;
        }
        p.characterId = id;
        if (!out.AddPlacement(symbol, 1, p)) return false;
    }
    Tag exports;
    exports.code = TagExportAssets;
    exports.payload = {1, 0, static_cast<std::uint8_t>(symbol), static_cast<std::uint8_t>(symbol >> 8)};
    exports.payload.insert(exports.payload.end(), name.begin(), name.end());
    exports.payload.push_back(0);
    out.tags.insert(out.tags.end() - 1, exports);
    ++g_symbols;
    return true;
}

int FieldFrame(const CS::PartSprite& part) {
    const CS::PartFrames f = CS::VanillaPartFrames(kGreenKnight);
    return part.field == 'h' ? f.helmet : part.field == 's' ? f.shield : f.emblem;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <dumps folder> <character.swf>\n", argv[0]);
        return 1;
    }
    const std::string dir = argv[1];
    const std::vector<std::uint8_t> empty = EmptyMovie();
    Movie out;
    std::string error;
    if (!out.Parse(empty.data(), empty.size(), error, 0)) return 1;

    for (const bool fresh : {true, false}) {
        Source source;
        if (!Load(dir + (fresh ? "/movie_player_new.cok6.swf" : "/movie_player.cok6.swf"), source)) return 1;
        for (const CS::PartSprite& part : CS::FindPartSprites(source.movie)) {
            if (!Take(out, source, part.id, FieldFrame(part), CS::PartSymbol(part, fresh))) return 1;
        }
    }
    {
        Source main;
        if (!Load(dir + "/movie_main.cok6.swf", main)) return 1;
        const int helmet = CS::VanillaPartFrames(kGreenKnight).helmet;
        const std::vector<std::uint16_t> backgrounds = CS::SpritesWithLabel(main.movie, "fixme_painter");
        if (backgrounds.size() != 2 || !Take(out, main, 167, helmet, "hud_classic") ||
            !Take(out, main, 167, helmet + CS::kHudFreshOffset, "hud_fresh") ||
            !Take(out, main, backgrounds[0], helmet, "hud_bg") || !Take(out, main, backgrounds[1], helmet, "hud_itembg")) {
            return 1;
        }
    }
    const char* portraits[3][3] = {{"/movie_lobby.cok6.swf", "portrait_classic", "portrait_fresh"},
                                   {"/movie_map.cok6.swf", "map_classic", nullptr},
                                   {"/movie_map_new.cok6.swf", nullptr, "map_fresh"}};
    for (const auto& entry : portraits) {
        Source source;
        if (!Load(dir + entry[0], source)) return 1;
        const std::uint16_t sprite = CS::SpritesWithLabel(source.movie, "customslots_1").at(0);
        if (entry[1] && !Take(out, source, sprite, kGreenKnight + CS::kClassicPortraitOffset, entry[1])) return 1;
        if (entry[2] && !Take(out, source, sprite, kGreenKnight + CS::kFreshPortraitOffset, entry[2])) return 1;
    }

    int recolored = 0, failed = 0;
    for (Tag& tag : out.tags) {
        if (tag.code == 2 || tag.code == 22 || tag.code == 32 || tag.code == 83) {
            if (RecolorShape(tag)) ++recolored;
            else ++failed;
        }
    }
    if (!FinalizeDefinitions(out, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    const std::vector<std::uint8_t> swf = out.Serialize();
    std::ofstream file(argv[2], std::ios::binary);
    file.write(reinterpret_cast<const char*>(swf.data()), static_cast<std::streamsize>(swf.size()));
    if (!file) return 1;
    std::printf("wrote %s (%zu bytes): %d symbols, %d shapes recolored, %d not parsed\n", argv[2], swf.size(),
                g_symbols, recolored, failed);
    return failed ? 1 : 0;
}
