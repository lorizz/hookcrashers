#pragma once

// Imports symbols from a graphics library (an uncompressed SWF made with
// Animate or JPEXS) into another movie. A symbol is found by its linkage
// (ExportAssets) name or id and copied with everything it uses: shapes,
// sprites with their frames, bitmaps, fonts and texts. Ids are remapped to
// free ids of the target movie.
#include "SwfMovie.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace HookCrashers::SWF::Edit {

class Library {
public:
    // Only uncompressed (FWS) files: compressed ones are rejected with an error.
    bool Load(const std::uint8_t* data, std::size_t size, std::string& error);
    bool LoadFile(const std::string& path, std::string& error);

    // Id of a linkage name, or of "#<id>"; 0 when missing.
    std::uint16_t Find(const std::string& symbol) const;
    std::vector<std::string> Symbols() const;

    Movie movie;

private:
    std::map<std::string, std::uint16_t> m_exports;
};

// Source id -> target id of what one library already imported into a movie.
using ImportMap = std::map<std::uint16_t, std::uint16_t>;

// Imports `id` and its dependencies (skipping ones already in `imported`).
// Dependencies come first, and every definition gets the next id after the
// last one of the movie, so ids stay in ascending order as the engine needs.
// With `exportAs`, an ExportAssets tag names the new symbol.
// Returns the new id, or 0 with `error` set (the movie may then be partly
// changed: callers restore their copy).
std::uint16_t ImportSymbol(Movie& target, const Library& library, std::uint16_t id, ImportMap& imported,
                           const std::string& exportAs, std::string& error);

} // namespace HookCrashers::SWF::Edit
