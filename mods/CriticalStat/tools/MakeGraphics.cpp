// Writes graphics/critical_stat.swf, the starting point of the mod's graphics.
// The file can be edited in JPEXS or Animate afterwards (keep the linkage
// names and save it uncompressed); this tool only recreates the original.
//
//   clang++ -std=c++17 -I../../src tools/MakeGraphics.cpp ../../src/SWF/Edit/*.cpp -o make-graphics
//   ./make-graphics graphics/critical_stat.swf
#include "SWF/Edit/MovieOps.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace HookCrashers::SWF::Edit;

namespace {

std::vector<double> Rect(double x0, double y0, double x1, double y1) { return {x0, y0, x1, y0, x1, y1, x0, y1}; }

std::vector<double> Star(double outer, double inner, int tips) {
    std::vector<double> points;
    for (int i = 0; i < tips * 2; ++i) {
        const double angle = -3.14159265358979 / 2 + i * 3.14159265358979 / tips;
        const double r = (i % 2) ? inner : outer;
        points.push_back(r * std::cos(angle));
        points.push_back(r * std::sin(angle));
    }
    return points;
}

void PutTag(std::vector<std::uint8_t>& out, std::uint16_t code, const std::vector<std::uint8_t>& body) {
    const std::uint16_t header = static_cast<std::uint16_t>((code << 6) | 0x3F);
    out.push_back(static_cast<std::uint8_t>(header));
    out.push_back(static_cast<std::uint8_t>(header >> 8));
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(body.size() >> (8 * i)));
    out.insert(out.end(), body.begin(), body.end());
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <output.swf>\n", argv[0]);
        return 1;
    }
    // A stat segment is 25x67 px centred on its placement: a red ring and a
    // dark red tint over it.
    const std::vector<Polygon> glow = {
        {Rect(-12.5, -33.5, 12.5, -30.0), 0xFF2A1ADD}, {Rect(-12.5, 30.0, 12.5, 33.5), 0xFF2A1ADD},
        {Rect(-12.5, -30.0, -9.0, 30.0), 0xFF2A1ADD},  {Rect(9.0, -30.0, 12.5, 30.0), 0xFF2A1ADD},
        {Rect(-9.0, -30.0, 9.0, 30.0), 0xFF20204C}};
    // Icon: a red burst with a dark outline, centred on 0,0.
    const std::vector<Polygon> icon = {
        {Star(36, 17, 8), 0x000000FF}, {Star(30, 13, 8), 0xE8281EFF}, {Star(9, 9, 8), 0xFFE08CFF}};

    std::vector<std::uint8_t> swf = {'F', 'W', 'S', 8, 0, 0, 0, 0};
    // Stage 200x100 px: RECT with 15-bit fields (0, 4000, 0, 2000 twips).
    {
        std::vector<std::uint8_t> rect;
        std::uint64_t bits = 0;
        int count = 0;
        auto put = [&](std::uint32_t v, int n) {
            for (int i = n - 1; i >= 0; --i) {
                bits = (bits << 1) | ((v >> i) & 1);
                if (++count % 8 == 0) rect.push_back(static_cast<std::uint8_t>(bits & 0xFF));
            }
        };
        put(15, 5);
        put(0, 15);
        put(4000, 15);
        put(0, 15);
        put(2000, 15);
        while (count % 8) put(0, 1);
        swf.insert(swf.end(), rect.begin(), rect.end());
    }
    swf.insert(swf.end(), {0, 30, 1, 0}); // 30 fps, 1 frame
    PutTag(swf, 32, BuildShape(1, glow));
    PutTag(swf, 32, BuildShape(2, icon));
    std::vector<std::uint8_t> exports = {2, 0};
    for (auto [id, name] : {std::pair<int, std::string>{1, "CritSegmentGlow"}, {2, "CritIcon"}}) {
        exports.push_back(static_cast<std::uint8_t>(id));
        exports.push_back(0);
        exports.insert(exports.end(), name.begin(), name.end());
        exports.push_back(0);
    }
    PutTag(swf, 56, exports);
    PutTag(swf, 1, {});
    PutTag(swf, 0, {});
    for (int i = 0; i < 4; ++i) swf[4 + i] = static_cast<std::uint8_t>(swf.size() >> (8 * i));

    std::FILE* file = std::fopen(argv[1], "wb");
    if (!file || std::fwrite(swf.data(), 1, swf.size(), file) != swf.size()) {
        std::fprintf(stderr, "cannot write %s\n", argv[1]);
        return 1;
    }
    std::fclose(file);
    std::printf("wrote %s (%zu bytes)\n", argv[1], swf.size());
    return 0;
}
