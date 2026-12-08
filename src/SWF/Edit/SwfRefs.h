#pragma once

// Character id references inside SWF tags: which bytes of a tag hold the id
// of another character (placements, bitmap fills, fonts, button parts,
// exports, tags attached to a definition). Used to import symbols and to
// renumber a movie's characters.
#include "SwfMovie.h"

#include <cstdint>
#include <string>
#include <vector>

namespace HookCrashers::SWF::Edit {

std::uint16_t Get16(const std::vector<std::uint8_t>& p, std::size_t at);
void Put16(std::vector<std::uint8_t>& p, std::size_t at, std::uint16_t v);

// Tags that belong to a definition: they start with its id.
bool IsAttachment(std::uint16_t code);

// Payload offsets of the character ids `tag` refers to, not counting the id
// a definition defines (offset 0). For a DefineSprite only its own payload is
// looked at: call it on each child too. Returns false with `error` when the
// tag cannot be read or holds references this code does not understand.
bool CharacterReferences(const Tag& tag, std::vector<std::size_t>& offsets, std::string& error);

// The engine adds a root frame's definitions to its dictionary when the
// timeline reaches that frame, and needs ids in ascending order. This moves
// every added definition (Tag::added) right before the first top-level tag
// that uses it, keeps its attached tags after it, then renumbers all
// characters in stream order (later ids shift up) and updates every
// reference. Call it once, after all edits; ids handed out before are stale.
// With Movie::definitionsAtFrameEnd they go at the end of that root frame
// instead, and only the ids of later root frames shift.
bool FinalizeDefinitions(Movie& movie, std::string& error);

} // namespace HookCrashers::SWF::Edit
