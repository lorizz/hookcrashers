// Writes graphics/critical_stat.swf from the game's own art (dumps of the
// game movies, uncompressed):
//   CritIcon   the critical skull of the weapon panel (pause, shape 201: the
//              icon of the weapons with magic type 5)
//   CritFrame  the stat row frame (map_new, shape 704: the blue one of the
//              magic row) with the blue made red
//   CritSegBlank, CritSegOld
//              the borders of the magic row's points (map_new, shapes 696
//              and 697, blue) made red
//   CritArrow  the bobbing arrow of the character select (lobby, sprite 234;
//              it points left: rotate it)
// The file can be edited in JPEXS or Animate afterwards (keep the linkage
// names and save it uncompressed); this tool only recreates the original.
//
//   clang++ -std=c++17 -I../../src tools/MakeGraphics.cpp ../../src/SWF/Edit/*.cpp -o make-graphics
//   ./make-graphics <movie_pause.swf> <movie_map_new.swf> <movie_lobby.swf> graphics/critical_stat.swf
#include "SWF/Edit/SwfImport.h"
#include "SWF/Edit/SwfMovie.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace HookCrashers::SWF::Edit;

namespace {

// Empty movie: 200x100 px stage, 30 fps, one frame.
std::vector<std::uint8_t> EmptyMovie() {
    std::vector<std::uint8_t> swf = {'F', 'W', 'S', 8, 0, 0, 0, 0};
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
    swf.insert(swf.end(), {0, 30, 1, 0});
    swf.insert(swf.end(), {0x40, 0x00, 0x00, 0x00}); // ShowFrame, End
    for (int i = 0; i < 4; ++i) swf[4 + i] = static_cast<std::uint8_t>(swf.size() >> (8 * i));
    return swf;
}

bool Import(Movie& target, const char* path, std::uint16_t id, const char* name, std::uint16_t& out) {
    Library library;
    std::string error;
    ImportMap imported;
    if (!library.LoadFile(path, error) ||
        !(out = ImportSymbol(target, library, id, imported, name, error))) {
        std::fprintf(stderr, "%s #%u: %s\n", path, id, error.c_str());
        return false;
    }
    return true;
}

// Turns the single blue fill (00 00 99) of a shape red.
bool MakeRed(Movie& movie, std::uint16_t id, const char* name) {
    Tag* shape = movie.FindDefinition(id);
    const std::vector<std::uint8_t> blue = {0x00, 0x00, 0x00, 0x99};
    int found = 0;
    for (std::size_t i = 0; shape && i + blue.size() <= shape->payload.size(); ++i) {
        if (std::equal(blue.begin(), blue.end(), shape->payload.begin() + static_cast<std::ptrdiff_t>(i))) {
            shape->payload[i + 1] = 0xCC;
            shape->payload[i + 2] = 0x10;
            shape->payload[i + 3] = 0x10;
            ++found;
        }
    }
    if (found != 1) std::fprintf(stderr, "%s: expected one blue fill, found %d\n", name, found);
    return found == 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fprintf(stderr, "usage: %s <movie_pause.swf> <movie_map_new.swf> <movie_lobby.swf> <output.swf>\n", argv[0]);
        return 1;
    }
    const std::vector<std::uint8_t> empty = EmptyMovie();
    Movie movie;
    std::string error;
    if (!movie.Parse(empty.data(), empty.size(), error, 0)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::uint16_t icon = 0, frame = 0, segBlank = 0, segOld = 0, arrow = 0;
    if (!Import(movie, argv[1], 201, "CritIcon", icon) || !Import(movie, argv[2], 704, "CritFrame", frame) ||
        !Import(movie, argv[2], 696, "CritSegBlank", segBlank) || !Import(movie, argv[2], 697, "CritSegOld", segOld) ||
        !Import(movie, argv[3], 234, "CritArrow", arrow)) {
        return 1;
    }
    if (!MakeRed(movie, frame, "CritFrame") || !MakeRed(movie, segBlank, "CritSegBlank") ||
        !MakeRed(movie, segOld, "CritSegOld")) {
        return 1;
    }
    const std::vector<std::uint8_t> swf = movie.Serialize();
    std::ofstream out(argv[4], std::ios::binary);
    out.write(reinterpret_cast<const char*>(swf.data()), static_cast<std::streamsize>(swf.size()));
    if (!out) {
        std::fprintf(stderr, "cannot write %s\n", argv[4]);
        return 1;
    }
    std::printf("wrote %s (%zu bytes): CritIcon=%u CritFrame=%u CritSegBlank=%u CritSegOld=%u CritArrow=%u\n", argv[4],
                swf.size(), icon, frame, segBlank, segOld, arrow);
    return 0;
}
