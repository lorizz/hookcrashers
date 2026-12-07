// Writes graphics/critical_stat.swf from the game's own art: "CritIcon" is the
// critical skull of the weapon panel (pause movie, shape 201: the icon of
// the weapons with magic type 5). The file can be edited in JPEXS or Animate
// afterwards (keep the linkage names and save it uncompressed); this tool
// only recreates the original.
//
//   clang++ -std=c++17 -I../../src tools/MakeGraphics.cpp ../../src/SWF/Edit/*.cpp -o make-graphics
//   ./make-graphics <dump of movie_pause.cok6 (uncompressed SWF)> graphics/critical_stat.swf
#include "SWF/Edit/SwfMovie.h"
#include "SWF/Edit/SwfRefs.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace HookCrashers::SWF::Edit;

namespace {

constexpr std::uint16_t kSkullShape = 201;

void PutTag(std::vector<std::uint8_t>& out, std::uint16_t code, const std::vector<std::uint8_t>& body) {
    const std::uint16_t header = static_cast<std::uint16_t>((code << 6) | 0x3F);
    out.push_back(static_cast<std::uint8_t>(header));
    out.push_back(static_cast<std::uint8_t>(header >> 8));
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(body.size() >> (8 * i)));
    out.insert(out.end(), body.begin(), body.end());
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <movie_pause.swf> <output.swf>\n", argv[0]);
        return 1;
    }
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), {});
    Movie pause;
    std::string error;
    if (!pause.Parse(data.data(), data.size(), error, 0)) {
        std::fprintf(stderr, "%s: %s\n", argv[1], error.c_str());
        return 1;
    }
    const Tag* skull = pause.FindDefinition(kSkullShape);
    std::vector<std::size_t> references;
    if (!skull || skull->code != 2 || !CharacterReferences(*skull, references, error) || !references.empty()) {
        std::fprintf(stderr, "shape %u is not a plain DefineShape in %s\n", kSkullShape, argv[1]);
        return 1;
    }
    std::vector<std::uint8_t> shape = skull->payload;
    shape[0] = 1;
    shape[1] = 0;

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
    PutTag(swf, 2, shape);
    const std::string name = "CritIcon";
    std::vector<std::uint8_t> exports = {1, 0, 1, 0};
    exports.insert(exports.end(), name.begin(), name.end());
    exports.push_back(0);
    PutTag(swf, 56, exports);
    PutTag(swf, 1, {});
    PutTag(swf, 0, {});
    for (int i = 0; i < 4; ++i) swf[4 + i] = static_cast<std::uint8_t>(swf.size() >> (8 * i));

    std::ofstream out(argv[2], std::ios::binary);
    out.write(reinterpret_cast<const char*>(swf.data()), static_cast<std::streamsize>(swf.size()));
    if (!out) {
        std::fprintf(stderr, "cannot write %s\n", argv[2]);
        return 1;
    }
    std::printf("wrote %s (%zu bytes)\n", argv[2], swf.size());
    return 0;
}
