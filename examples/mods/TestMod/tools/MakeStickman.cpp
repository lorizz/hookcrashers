// Writes characters/test_character/character.swf: a stick figure, to test
// the addon character graphics (docs/character-sprite-injections.md).
//
//   clang++ -std=c++17 -I../../../src tools/MakeStickman.cpp ../../../src/SWF/Edit/*.cpp -o make-stickman
//   ./make-stickman characters/test_character/character.swf
#include "SWF/Edit/MovieOps.h"
#include "SWF/Edit/SwfMovie.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace HookCrashers::SWF::Edit;

namespace {

constexpr std::uint32_t kInk = 0x111111FF;
constexpr std::uint32_t kPaper = 0xFFFFFFFF;
constexpr std::uint32_t kNone = 0xFFFFFF00;

std::vector<std::uint8_t> EmptyMovie() {
    std::vector<std::uint8_t> swf = {'F', 'W', 'S', 8, 0, 0, 0, 0, 0x50, 0, 0, 0, 0, 0, 0, 30, 1, 0, 0x40, 0, 0, 0};
    for (int i = 0; i < 4; ++i) swf[4 + i] = static_cast<std::uint8_t>(swf.size() >> (8 * i));
    return swf;
}

Polygon Circle(double x, double y, double r, std::uint32_t rgba) {
    Polygon p {{}, rgba};
    for (int i = 0; i < 28; ++i) {
        const double a = i * 2 * 3.14159265358979 / 28;
        p.points.push_back(x + r * std::cos(a));
        p.points.push_back(y + r * std::sin(a));
    }
    return p;
}

Polygon Line(double x1, double y1, double x2, double y2, double width, std::uint32_t rgba = kInk) {
    const double dx = x2 - x1, dy = y2 - y1, length = std::sqrt(dx * dx + dy * dy);
    const double nx = -dy / length * width / 2, ny = dx / length * width / 2;
    return Polygon {{x1 + nx, y1 + ny, x2 + nx, y2 + ny, x2 - nx, y2 - ny, x1 - nx, y1 - ny}, rgba};
}

std::vector<Polygon> Head(double x, double y, double r) {
    const double t = r / 7;
    return {Circle(x, y, r, kInk), Circle(x, y, r - t, kPaper), Circle(x - r * 0.35, y - r * 0.15, t, kInk),
            Circle(x + r * 0.35, y - r * 0.15, t, kInk), Line(x - r * 0.4, y + r * 0.4, x + r * 0.4, y + r * 0.35, t)};
}

std::vector<Polygon> Figure(double scale, double x, double y) {
    auto s = [&](double v) { return v * scale; };
    std::vector<Polygon> out = Head(x, y + s(-60), s(40));
    const double w = s(9);
    out.push_back(Line(x, y + s(-20), x, y + s(90), w));
    out.push_back(Line(x, y + s(10), x + s(-60), y + s(50), w));
    out.push_back(Line(x, y + s(10), x + s(60), y + s(-20), w));
    out.push_back(Line(x, y + s(90), x + s(-45), y + s(170), w));
    out.push_back(Line(x, y + s(90), x + s(45), y + s(170), w));
    return out;
}

std::vector<Polygon> Nothing() { return {Polygon {{0, 0, 1, 0, 1, 1}, kNone}}; }

struct Symbol {
    std::string name;
    std::vector<Polygon> art;
};

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <character.swf>\n", argv[0]);
        return 1;
    }
    std::vector<Symbol> symbols;
    auto add = [&](const std::string& name, std::vector<Polygon> art) { symbols.push_back({name, std::move(art)}); };
    char name[32];

    // Fresh (player_new): heads, a stick torso and stick limbs; no bands.
    for (int slot : {1, 2, 3, 4, 5, 13, 14, 36, 37, 39}) {
        std::snprintf(name, sizeof(name), "new_slot%02d", slot);
        add(name, Head(1, -22, 22));
    }
    for (int slot : {6, 7, 8, 9}) {
        std::snprintf(name, sizeof(name), "new_slot%02d", slot);
        add(name, Nothing());
    }
    for (int slot : {10, 15, 16, 17, 18, 19, 20}) {
        std::snprintf(name, sizeof(name), "new_slot%02d", slot);
        add(name, {Line(0, -12, 0, 22, 5)});
    }
    for (int slot = 21; slot <= 35; ++slot) {
        std::snprintf(name, sizeof(name), "new_slot%02d", slot);
        add(name, {Line(0, -14, 0, 14, 5), Circle(0, 14, 4, kInk)});
    }
    // Classic (player): head views, limbs; the helmet pieces disappear.
    for (int id : {76, 334, 350, 458, 536, 946, 1202, 1278, 1430, 1562, 1615}) {
        add("old_" + std::to_string(id), Head(0, 0, 18));
    }
    for (int id : {968, 991, 1069, 1150, 1173, 1225, 1249, 1301, 1324, 1388, 1453, 1487, 1524, 1585, 1638}) {
        add("old_" + std::to_string(id), {Line(0, -14, 0, 14, 5), Circle(0, 14, 4, kInk)});
    }
    for (int id : {138, 429, 574, 640, 686, 1800}) add("old_" + std::to_string(id), Nothing());
    // Portraits: lobby/map (about 230x440 around the origin), HUD (50x50 at -96,82).
    add("portrait_classic", Figure(1.0, 0, -20));
    add("portrait_fresh", Figure(1.0, 0, -20));
    add("hud_classic", Head(-72, 110, 24));
    add("hud_fresh", Head(-72, 108, 24));

    const std::vector<std::uint8_t> empty = EmptyMovie();
    Movie movie;
    std::string error;
    if (!movie.Parse(empty.data(), empty.size(), error, 0)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    Tag exports;
    exports.code = TagExportAssets;
    exports.payload = {static_cast<std::uint8_t>(symbols.size()), static_cast<std::uint8_t>(symbols.size() >> 8)};
    for (const Symbol& symbol : symbols) {
        const std::uint16_t id = AddShape(movie, symbol.art);
        if (!id) {
            std::fprintf(stderr, "%s: cannot add the shape\n", symbol.name.c_str());
            return 1;
        }
        exports.payload.push_back(static_cast<std::uint8_t>(id));
        exports.payload.push_back(static_cast<std::uint8_t>(id >> 8));
        exports.payload.insert(exports.payload.end(), symbol.name.begin(), symbol.name.end());
        exports.payload.push_back(0);
    }
    movie.tags.insert(movie.tags.end() - 1, exports);
    const std::vector<std::uint8_t> swf = movie.Serialize();
    std::ofstream out(argv[1], std::ios::binary);
    out.write(reinterpret_cast<const char*>(swf.data()), static_cast<std::streamsize>(swf.size()));
    if (!out) {
        std::fprintf(stderr, "cannot write %s\n", argv[1]);
        return 1;
    }
    std::printf("wrote %s (%zu bytes, %zu symbols)\n", argv[1], swf.size(), symbols.size());
    return 0;
}
