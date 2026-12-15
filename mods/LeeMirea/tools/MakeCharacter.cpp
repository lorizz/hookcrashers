// Writes characters/lee_mirea/character.swf: every piece of the Green
// Knight (body parts in Fresh and Classic, HUD, select and map portraits)
// taken from the game movies with the green turned purple, plus the Lee Mirea
// portrait (art/portrait.svg) for the select, map and menu cards.
//
// From mods/LeeMirea:
//   python3 tools/svg2swf.py art/portrait.svg portrait.swf
//   clang++ -std=c++17 -I../../src tools/MakeCharacter.cpp ../../src/SWF/CharacterSprites.cpp \
//       ../../src/SWF/Edit/*.cpp -lz -o make-character
//   ./make-character <folder with the movie_*.cok6.swf dumps> characters/lee_mirea/character.swf portrait.swf
// The portrait SWF gives the portrait_fresh, map_fresh, menu_fresh and
// menu_icon symbols (vector art; the engine does not draw bitmap fills). A
// JPEG also works for a quick test: it is stretched over the vanilla portrait
// as a bitmap fill, which the engine leaves blank.
// Dumps (uncompressed): movie_player_new, movie_player, movie_main, movie_lobby,
// movie_map (Classic), movie_map_new, movie_menu.
#include "SWF/CharacterSprites.h"
#include "SWF/Edit/FrameOps.h"
#include "SWF/Edit/MovieOps.h"
#include "SWF/Edit/SwfImport.h"
#include "SWF/Edit/SwfMovie.h"
#include "SWF/Edit/SwfRefs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <utility>
#include <iterator>
#include <string>
#include <vector>

#include <zlib.h>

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


// Width and height of a baseline/progressive JPEG (SOF marker).
bool JpegSize(const std::vector<std::uint8_t>& jpeg, int& width, int& height) {
    for (std::size_t at = 2; at + 9 < jpeg.size();) {
        if (jpeg[at] != 0xFF) return false;
        const int marker = jpeg[at + 1];
        const int length = (jpeg[at + 2] << 8) | jpeg[at + 3];
        if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            height = (jpeg[at + 5] << 8) | jpeg[at + 6];
            width = (jpeg[at + 7] << 8) | jpeg[at + 8];
            return true;
        }
        at += 2 + static_cast<std::size_t>(length);
    }
    return false;
}

class BitWriter {
public:
    void U(std::uint32_t v, int n) {
        for (int i = n - 1; i >= 0; --i) {
            if (m_bit == 0) out.push_back(0);
            if ((v >> i) & 1) out.back() |= static_cast<std::uint8_t>(0x80 >> m_bit);
            m_bit = (m_bit + 1) & 7;
        }
    }
    std::vector<std::uint8_t> out;

private:
    int m_bit = 0;
};

int SignedBits(std::int32_t v) {
    std::uint32_t m = v < 0 ? ~static_cast<std::uint32_t>(v) : static_cast<std::uint32_t>(v);
    int n = 1;
    while (m) {
        ++n;
        m >>= 1;
    }
    return n;
}

// Bounds (pixels) of the drawing of a portrait frame: its first shape, placed
// without rotation.
bool ArtBounds(Source& source, std::uint16_t sprite, int frame, double out[4]) {
    DisplayList list;
    std::string error;
    if (!DisplayListAt(source.movie, sprite, frame, list, error)) return false;
    for (const auto& entry : CS::ArtOf(source.movie, list)) {
        Placement p;
        ParsePlacement(entry.second, p);
        Tag* shape = source.movie.FindDefinition(p.characterId);
        if (!shape || (shape->code != 2 && shape->code != 22 && shape->code != 32)) continue;
        Bits b(shape->payload, 2);
        const int n = static_cast<int>(b.U(5));
        std::int32_t v[4];
        for (int i = 0; i < 4; ++i) {
            const std::uint32_t raw = b.U(n);
            v[i] = static_cast<std::int32_t>(raw << (32 - n)) >> (32 - n);
        }
        const double sx = p.hasMatrix ? p.matrix.scaleX : 1, sy = p.hasMatrix ? p.matrix.scaleY : 1;
        const double tx = p.hasMatrix ? p.matrix.translateX : 0, ty = p.hasMatrix ? p.matrix.translateY : 0;
        out[0] = v[0] / 20.0 * sx + tx;
        out[1] = v[1] / 20.0 * sx + tx;
        out[2] = v[2] / 20.0 * sy + ty;
        out[3] = v[3] / 20.0 * sy + ty;
        return true;
    }
    return false;
}

// The JPEG (once per movie) and a sprite with a rectangle filled by it over
// `bounds`, exported as `name`.
bool TakePicture(Movie& out, const std::vector<std::uint8_t>& jpeg, std::uint16_t& bitmap, const double bounds[4],
                 const std::string& name) {
    int width = 0, height = 0;
    if (!JpegSize(jpeg, width, height)) {
        std::fprintf(stderr, "%s: not a JPEG\n", name.c_str());
        return false;
    }
    if (!bitmap) {
        // DefineBitsJPEG3: id, JPEG size, JPEG, zlib alpha (opaque).
        std::vector<std::uint8_t> alpha(static_cast<std::size_t>(width) * height, 0xFF);
        uLongf packedSize = compressBound(static_cast<uLong>(alpha.size()));
        std::vector<std::uint8_t> packed(packedSize);
        if (compress2(packed.data(), &packedSize, alpha.data(), static_cast<uLong>(alpha.size()), 9) != Z_OK) return false;
        packed.resize(packedSize);
        bitmap = out.AllocateId();
        Tag tag;
        tag.code = 35;
        tag.payload = {static_cast<std::uint8_t>(bitmap), static_cast<std::uint8_t>(bitmap >> 8)};
        for (int i = 0; i < 4; ++i) tag.payload.push_back(static_cast<std::uint8_t>(jpeg.size() >> (8 * i)));
        tag.payload.insert(tag.payload.end(), jpeg.begin(), jpeg.end());
        tag.payload.insert(tag.payload.end(), packed.begin(), packed.end());
        if (!out.AddDefinition(std::move(tag))) return false;
    }
    const std::uint16_t shapeId = out.AllocateId();
    Tag shape;
    shape.code = 32;
    shape.payload = BuildShape(shapeId, {Polygon {{bounds[0], bounds[2], bounds[1], bounds[2], bounds[1], bounds[3],
                                                   bounds[0], bounds[3]},
                                                  0xFFFFFFFF}});
    // The solid fill (type 0 + RGBA after id, RECT and the count) becomes a
    // clipped bitmap fill: the picture stretched over the bounds.
    std::size_t at = 2 + (5 + 4 * (shape.payload[2] >> 3) + 7) / 8;
    if (shape.payload[at] != 1 || shape.payload[at + 1] != 0x00) return false;
    BitWriter m;
    const auto fixed = [](double v) { return static_cast<std::int32_t>(std::lround(v * 65536.0)); };
    const std::int32_t scale[2] = {fixed(20.0 * (bounds[1] - bounds[0]) / width),
                                   fixed(20.0 * (bounds[3] - bounds[2]) / height)};
    const std::int32_t move[2] = {static_cast<std::int32_t>(std::lround(bounds[0] * 20)),
                                  static_cast<std::int32_t>(std::lround(bounds[2] * 20))};
    const int scaleBits = std::max(SignedBits(scale[0]), SignedBits(scale[1]));
    const int moveBits = std::max(SignedBits(move[0]), SignedBits(move[1]));
    m.U(1, 1);
    m.U(static_cast<std::uint32_t>(scaleBits), 5);
    m.U(static_cast<std::uint32_t>(scale[0]), scaleBits);
    m.U(static_cast<std::uint32_t>(scale[1]), scaleBits);
    m.U(0, 1);
    m.U(static_cast<std::uint32_t>(moveBits), 5);
    m.U(static_cast<std::uint32_t>(move[0]), moveBits);
    m.U(static_cast<std::uint32_t>(move[1]), moveBits);
    std::vector<std::uint8_t> fill = {0x41, static_cast<std::uint8_t>(bitmap), static_cast<std::uint8_t>(bitmap >> 8)};
    fill.insert(fill.end(), m.out.begin(), m.out.end());
    shape.payload.erase(shape.payload.begin() + static_cast<std::ptrdiff_t>(at + 1),
                        shape.payload.begin() + static_cast<std::ptrdiff_t>(at + 6));
    shape.payload.insert(shape.payload.begin() + static_cast<std::ptrdiff_t>(at + 1), fill.begin(), fill.end());
    if (!out.AddDefinition(std::move(shape))) return false;

    const std::uint16_t symbol = out.CreateSprite(1);
    Placement p;
    p.depth = 1;
    p.characterId = shapeId;
    p.hasMatrix = true;
    if (!out.AddPlacement(symbol, 1, p)) return false;
    Tag exports;
    exports.code = TagExportAssets;
    exports.payload = {1, 0, static_cast<std::uint8_t>(symbol), static_cast<std::uint8_t>(symbol >> 8)};
    exports.payload.insert(exports.payload.end(), name.begin(), name.end());
    exports.payload.push_back(0);
    out.tags.insert(out.tags.end() - 1, exports);
    ++g_symbols;
    std::printf("%s: %dx%d JPEG over (%.1f..%.1f, %.1f..%.1f)\n", name.c_str(), width, height, bounds[0], bounds[1],
                bounds[2], bounds[3]);
    return true;
}

int FieldFrame(const CS::PartSprite& part) {
    const CS::PartFrames f = CS::VanillaPartFrames(kGreenKnight);
    return part.field == 'h' ? f.helmet : part.field == 's' ? f.shield : f.emblem;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) {
        std::fprintf(stderr, "usage: %s <dumps folder> <character.swf> [fresh portrait.jpg]\n", argv[0]);
        return 1;
    }
    std::vector<std::uint8_t> picture;
    if (argc == 4) {
        std::ifstream in(argv[3], std::ios::binary);
        picture.assign(std::istreambuf_iterator<char>(in), {});
        if (picture.empty()) {
            std::fprintf(stderr, "cannot read %s\n", argv[3]);
            return 1;
        }
    }
    std::uint16_t pictureBitmap = 0;
    Library pictureLibrary;
    const bool pictureIsSwf = argc == 4 && std::string(argv[3]).size() > 4 &&
                              std::string(argv[3]).substr(std::string(argv[3]).size() - 4) == ".swf";
    ImportMap pictureImported;
    std::string pictureError;
    if (pictureIsSwf && !pictureLibrary.LoadFile(argv[3], pictureError)) {
        std::fprintf(stderr, "%s\n", pictureError.c_str());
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
        const std::vector<CS::PartSprite> parts = CS::FindPartSprites(source.movie);
        for (const CS::PartSprite& part : parts) {
            if (!Take(out, source, part.id, FieldFrame(part), CS::PartSymbols(parts, part, fresh).front())) return 1;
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
        if (entry[2] && pictureIsSwf) {
            const std::uint16_t source = pictureLibrary.Find(entry[2]);
            if (!source || !ImportSymbol(out, pictureLibrary, source, pictureImported, entry[2], error)) {
                std::fprintf(stderr, "%s: %s\n", entry[2], source ? error.c_str() : "missing");
                return 1;
            }
            ++g_symbols;
            std::printf("%s: copied from %s\n", entry[2], argv[3]);
        } else if (entry[2] && !picture.empty()) {
            double bounds[4];
            if (!ArtBounds(source, sprite, kGreenKnight + CS::kFreshPortraitOffset, bounds) ||
                !TakePicture(out, picture, pictureBitmap, bounds, entry[2])) {
                return 1;
            }
        } else if (entry[2] && !Take(out, source, sprite, kGreenKnight + CS::kFreshPortraitOffset, entry[2])) {
            return 1;
        }
    }

    {
        // Player card of the menu (`stats`.portrait #357) and its Fresh overlay (#47).
        Source menu;
        if (!Load(dir + "/movie_menu.cok6.swf", menu)) return 1;
        if (!Take(out, menu, 357, kGreenKnight, "menu_classic")) return 1;
        const std::pair<const char*, std::uint16_t> fresh[] = {{"menu_fresh", 357}, {"menu_icon", 47}};
        for (const auto& entry : fresh) {
            const std::uint16_t own = pictureIsSwf ? pictureLibrary.Find(entry.first) : 0;
            if (own) {
                if (!ImportSymbol(out, pictureLibrary, own, pictureImported, entry.first, error)) {
                    std::fprintf(stderr, "%s: %s\n", entry.first, error.c_str());
                    return 1;
                }
                ++g_symbols;
                std::printf("%s: copied from %s\n", entry.first, argv[3]);
            } else if (!Take(out, menu, entry.second, kGreenKnight + CS::kMenuFreshOffset, entry.first)) {
                return 1;
            }
        }
    }

    int recolored = 0, failed = 0;
    for (Tag& tag : out.tags) {
        bool picturePart = false; // the portrait from the SWF stays as drawn
        for (const auto& entry : pictureImported) {
            if (tag.payload.size() >= 2 && (tag.payload[0] | (tag.payload[1] << 8)) == entry.second) picturePart = true;
        }
        if (!picturePart && (tag.code == 2 || tag.code == 22 || tag.code == 32 || tag.code == 83)) {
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
