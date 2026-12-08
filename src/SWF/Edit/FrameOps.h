#pragma once

// Frame-level edits of a sprite's display list: what a frame shows, and
// writing new content into frames (existing, appended or inserted) so that
// the frames after them keep showing what they showed before.
// Platform independent and unit tested.
#include "SwfMovie.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace HookCrashers::SWF::Edit {

// Depth -> PlaceObject2 payload of a new object (character set, no move flag).
using DisplayList = std::map<std::uint16_t, std::vector<std::uint8_t>>;

// What frame `frame` (1-based) of the sprite shows.
bool DisplayListAt(Movie& movie, std::uint16_t spriteId, int frame, DisplayList& out, std::string& error);

// One character at depth 1, identity matrix.
DisplayList SingleObject(std::uint16_t characterId);

// Makes every frame of `frames` show exactly its display list. Frames past
// the end are added. The display tags of a written frame are replaced (its
// labels and actions stay), and the frame after a written run gets back what
// it showed before, so the rest of the timeline is unchanged.
bool WriteFrames(Movie& movie, std::uint16_t spriteId, const std::map<int, DisplayList>& frames, std::string& error);

// Inserts `count` empty frames after frame `after` (they repeat what `after`
// shows; labels and actions after them move with their frames).
bool InsertFrames(Movie& movie, std::uint16_t spriteId, int after, int count, std::string& error);

} // namespace HookCrashers::SWF::Edit
