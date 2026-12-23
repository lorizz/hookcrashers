#pragma once

// An uncompressed SWF (FWS) as an editable tag tree: sprites keep their own
// tag lists, PlaceObject2 placements can be read, moved and added, new
// definitions get free character ids, and DoAction code is edited through
// As2::Code. Platform independent and unit tested on the game's movies.
#include "As2Code.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace HookCrashers::SWF::Edit {

enum TagCode : std::uint16_t {
    TagEnd = 0,
    TagShowFrame = 1,
    TagDefineShape = 2,
    TagPlaceObject2 = 26,
    TagRemoveObject2 = 28,
    TagDoAction = 12,
    TagDefineSprite = 39,
    TagFrameLabel = 43,
    TagExportAssets = 56,
    TagDoInitAction = 59,
};

struct Tag {
    std::uint16_t code = 0;
    std::vector<std::uint8_t> payload; // DefineSprite: only id + frame count; the rest is in `children`
    std::vector<Tag> children;
    bool longHeader = false;           // keep the original header form
    // Payload address modulo 32 where the tag was read (-1: new tag). The
    // engine aligns the data of its texture tags (148) by address, so
    // Serialize keeps it (see kAlignedTag).
    int alignment = -1;
    // Added by an edit: FinalizeDefinitions moves it to where it is first
    // used and gives it its final id.
    bool added = false;
};

// The game's texture definition: its data is 32-byte aligned by address.
constexpr std::uint16_t kAlignedTag = 148;
// Tag the engine always skips (it marks processed tags with it): used as padding.
constexpr std::uint16_t kPaddingTag = 255;

// 2x3 matrix: scale/rotate-skew (1.0 = 100%) and translation in pixels.
struct Matrix {
    double scaleX = 1, scaleY = 1, rotate0 = 0, rotate1 = 0;
    double translateX = 0, translateY = 0;
};

// CXFORMWITHALPHA: channel = channel * multiply / 256 + add (r, g, b, a).
struct ColorTransform {
    std::int32_t multiply[4] = {256, 256, 256, 256};
    std::int32_t add[4] = {0, 0, 0, 0};
};

struct Placement {
    std::uint8_t flags = 0;
    std::uint16_t depth = 0;
    std::uint16_t characterId = 0;
    bool hasMatrix = false;
    Matrix matrix;
    bool hasColorTransform = false;
    ColorTransform colorTransform;
    std::string name;
};

bool IsDefinition(std::uint16_t code);

// PlaceObject2 payload <-> Placement. Encode keeps everything after the
// matrix (color transform, ratio, name, clip depth, clip actions) from
// `original` when given, so only the matrix/character/depth change.
bool ParsePlacement(const std::vector<std::uint8_t>& payload, Placement& out);
std::vector<std::uint8_t> EncodePlacement(const Placement& placement);
bool SetPlacementMatrix(std::vector<std::uint8_t>& payload, const Matrix& matrix);
// Shows another character at the placement (everything else is kept).
bool SetPlacementCharacter(std::vector<std::uint8_t>& payload, std::uint16_t characterId);
// Sets or replaces the instance name (everything else is kept).
bool SetPlacementName(std::vector<std::uint8_t>& payload, const std::string& name);

class Movie {
public:
    // `size`: bytes up to and including the root End tag (the header length
    // is not reliable in the game's movies). Serialize() writes the real length.
    // `baseAddress`: address the movie is loaded at modulo 32 (-1: the real
    // address of `swf`, for buffers the game uses; 0 for files).
    bool Parse(const std::uint8_t* swf, std::size_t size, std::string& error, int baseAddress = -1);
    // Size of a movie in memory: header + tags up to the root End (0 if invalid).
    static std::size_t MeasureLength(const std::uint8_t* swf, std::size_t limit);
    // `baseAddress`: address the result will be loaded at, modulo 32. Padding
    // tags keep every top-level texture tag at its original alignment.
    std::vector<std::uint8_t> Serialize(std::size_t baseAddress = 0) const;

    std::vector<Tag> tags;
    // FinalizeDefinitions: added definitions go at the end of the root frame
    // of their first user instead of right before it, so the movie's own ids
    // in that frame keep their values (for code that uses fixed ids).
    bool definitionsAtFrameEnd = false;

    Tag* FindDefinition(std::uint16_t id);
    Tag* FindSprite(std::uint16_t id);
    std::uint16_t AllocateId();
    // Adds `definition` (with an id from AllocateId), or a tag that refers
    // to one (export, scaling grid), after the last top-level definition.
    // FinalizeDefinitions (SwfRefs.h) later moves it to the frame that uses it.
    bool AddDefinition(Tag definition);
    // Copies a DefineSprite under a new id (added like AddDefinition).
    std::uint16_t CloneSprite(std::uint16_t id);
    // New empty sprite with `frames` frames.
    std::uint16_t CreateSprite(int frames);
    // Appends `count` empty frames to a sprite (not the root timeline).
    bool AddFrames(std::uint16_t spriteId, int count);
    // Appends `count` empty frames to the root timeline (and to the header's count).
    bool AddRootFrames(int count);

    // Placements in sprite `spriteId` (0 = root timeline).
    std::vector<Tag>* Timeline(std::uint16_t spriteId);
    bool FindPlacement(std::uint16_t spriteId, const std::string& name, Placement& out);
    bool MovePlacement(std::uint16_t spriteId, const std::string& name, const Matrix& matrix);
    // Adds a placement in frame `frame` (1-based); depth 0 = above everything.
    bool AddPlacement(std::uint16_t spriteId, int frame, Placement placement);
    std::uint16_t FreeDepth(std::uint16_t spriteId);
    // Adds a RemoveObject2 of `depth` at the end of frame `frame` (1-based).
    bool AddRemoval(std::uint16_t spriteId, int frame, std::uint16_t depth);
    // First sprite whose timeline places an instance with every given name (0 if none).
    std::uint16_t FindSpriteWithInstances(const std::vector<std::string>& names);
    int FrameCount(std::uint16_t spriteId);
    // PlaceObject2 tags of a timeline in order (all frames).
    int PlacementCount(std::uint16_t spriteId);
    // The 1-based frame of the index-th placement of a timeline; 0 when missing.
    int PlacementFrameAt(std::uint16_t spriteId, int index);
    bool PlacementAt(std::uint16_t spriteId, int index, Placement& out);
    bool SetPlacementMatrixAt(std::uint16_t spriteId, int index, const Matrix& matrix);
    bool SetPlacementNameAt(std::uint16_t spriteId, int index, const std::string& name);
    bool SetPlacementCharacterAt(std::uint16_t spriteId, int index, std::uint16_t characterId);

    // Calls `edit` on every DoAction/DoInitAction (root and sprites) until it
    // returns true; the code is re-encoded when `edit` reports a change.
    // Returns false when no call returned true or the code could not be decoded.
    bool EditCode(const std::function<bool(As2::Code& code, bool& changed)>& edit, std::string& error);
    // Edits the DoAction that defines function `name`.
    bool EditFunction(const std::string& name,
                      const std::function<bool(As2::Code& code, int function)>& edit,
                      std::string& error);

    // Action blocks the last EditCode could not decode (left untouched).
    int UndecodableBlocks() const { return m_undecodable; }
    const std::string& LastDecodeError() const { return m_lastDecodeError; }

private:
    std::vector<std::uint8_t> m_header; // signature .. frame count
    int m_undecodable = 0;
    std::string m_lastDecodeError;
};

} // namespace HookCrashers::SWF::Edit
