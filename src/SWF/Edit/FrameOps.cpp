#include "FrameOps.h"

#include <algorithm>
#include <iterator>
#include <set>

namespace HookCrashers::SWF::Edit {
namespace {

constexpr std::uint16_t TagPlaceObject = 4;
constexpr std::uint16_t TagRemoveObject = 5;
constexpr std::uint16_t TagPlaceObject3 = 70;

std::uint16_t U16(const std::vector<std::uint8_t>& p, std::size_t at) {
    return static_cast<std::uint16_t>(p[at] | (p[at + 1] << 8));
}

bool IsDisplayTag(std::uint16_t code) {
    return code == TagPlaceObject2 || code == TagRemoveObject2 || code == TagPlaceObject || code == TagRemoveObject ||
           code == TagPlaceObject3;
}

// Applies one display tag to `list`.
bool Apply(DisplayList& list, const Tag& tag, std::string& error) {
    if (tag.code == TagRemoveObject2) {
        if (tag.payload.size() < 2) return error = "bad RemoveObject2", false;
        list.erase(U16(tag.payload, 0));
        return true;
    }
    if (tag.code == TagRemoveObject) {
        if (tag.payload.size() < 4) return error = "bad RemoveObject", false;
        list.erase(U16(tag.payload, 2));
        return true;
    }
    if (tag.code != TagPlaceObject2) {
        error = "PlaceObject/PlaceObject3 are not supported";
        return false;
    }
    Placement now;
    if (!ParsePlacement(tag.payload, now)) return error = "bad PlaceObject2", false;
    const bool move = (now.flags & 0x01) != 0;
    const bool hasCharacter = (now.flags & 0x02) != 0;
    auto old = list.find(now.depth);
    if (!move) {
        if (!hasCharacter) return error = "PlaceObject2 without character", false;
        if (old == list.end()) list[now.depth] = tag.payload; // an occupied depth ignores a new object
        return true;
    }
    if (old == list.end()) {
        if (!hasCharacter) return true; // moving nothing
        std::vector<std::uint8_t> payload = tag.payload;
        payload[0] &= static_cast<std::uint8_t>(~0x01);
        list[now.depth] = payload;
        return true;
    }
    Placement before;
    if (!ParsePlacement(old->second, before)) return error = "bad PlaceObject2", false;
    std::vector<std::uint8_t> merged;
    if (hasCharacter) {
        // A new character at the depth keeps the old transform unless given.
        merged = tag.payload;
        merged[0] &= static_cast<std::uint8_t>(~0x01);
        if (!now.hasMatrix && before.hasMatrix && !SetPlacementMatrix(merged, before.matrix)) {
            return error = "cannot merge a placement", false;
        }
    } else {
        merged = old->second;
        if (now.hasMatrix && !SetPlacementMatrix(merged, now.matrix)) return error = "cannot merge a placement", false;
        if (now.hasColorTransform || !now.name.empty()) {
            Placement p;
            if (!ParsePlacement(merged, p)) return error = "bad PlaceObject2", false;
            if (now.hasColorTransform) {
                p.hasColorTransform = true;
                p.colorTransform = now.colorTransform;
            }
            if (!now.name.empty()) p.name = now.name;
            p.flags &= 0x01;
            merged = EncodePlacement(p);
        }
    }
    old->second = std::move(merged);
    return true;
}

// Index of the ShowFrame that ends frame `frame` (1-based), or -1.
int ShowFrameIndex(const std::vector<Tag>& timeline, int frame) {
    int seen = 0;
    for (std::size_t i = 0; i < timeline.size(); ++i) {
        if (timeline[i].code == TagShowFrame && ++seen == frame) return static_cast<int>(i);
    }
    return -1;
}

Tag Removal(std::uint16_t depth) {
    Tag tag;
    tag.code = TagRemoveObject2;
    tag.payload = {static_cast<std::uint8_t>(depth), static_cast<std::uint8_t>(depth >> 8)};
    return tag;
}

Tag Placing(const std::vector<std::uint8_t>& payload) {
    Tag tag;
    tag.code = TagPlaceObject2;
    tag.payload = payload;
    tag.payload[0] &= static_cast<std::uint8_t>(~0x01);
    return tag;
}

// Tags that make a frame showing `from` show `to`.
std::vector<Tag> Transition(const DisplayList& from, const DisplayList& to) {
    std::vector<Tag> out;
    for (const auto& entry : from) out.push_back(Removal(entry.first));
    for (const auto& entry : to) out.push_back(Placing(entry.second));
    return out;
}

bool AllDisplayLists(Movie& movie, std::uint16_t spriteId, std::vector<DisplayList>& out, std::string& error) {
    std::vector<Tag>* timeline = movie.Timeline(spriteId);
    if (!timeline) return error = "no sprite " + std::to_string(spriteId), false;
    out.clear();
    DisplayList list;
    for (const Tag& tag : *timeline) {
        if (tag.code == TagShowFrame) {
            out.push_back(list);
        } else if (IsDisplayTag(tag.code) && !Apply(list, tag, error)) {
            error = "sprite " + std::to_string(spriteId) + ": " + error;
            return false;
        }
    }
    return true;
}

} // namespace

bool DisplayListAt(Movie& movie, std::uint16_t spriteId, int frame, DisplayList& out, std::string& error) {
    std::vector<DisplayList> lists;
    if (!AllDisplayLists(movie, spriteId, lists, error)) return false;
    if (frame < 1 || frame > static_cast<int>(lists.size())) {
        error = "sprite " + std::to_string(spriteId) + " has no frame " + std::to_string(frame);
        return false;
    }
    out = lists[static_cast<std::size_t>(frame - 1)];
    return true;
}

DisplayList SingleObject(std::uint16_t characterId) {
    Placement p;
    p.depth = 1;
    p.characterId = characterId;
    p.hasMatrix = true;
    DisplayList list;
    list[1] = EncodePlacement(p);
    return list;
}

bool WriteFrames(Movie& movie, std::uint16_t spriteId, const std::map<int, DisplayList>& frames, std::string& error) {
    if (frames.empty()) return true;
    if (frames.begin()->first < 1) return error = "bad frame", false;
    const int last = frames.rbegin()->first;
    const int count = movie.FrameCount(spriteId);
    if (count < 0) return error = "no sprite " + std::to_string(spriteId), false;
    if (last > count && !(spriteId ? movie.AddFrames(spriteId, last - count) : movie.AddRootFrames(last - count))) return error = "cannot add frames", false;

    std::vector<DisplayList> original;
    if (!AllDisplayLists(movie, spriteId, original, error)) return false;
    std::vector<Tag>& timeline = *movie.Timeline(spriteId);
    const int total = static_cast<int>(original.size());

    // Last frame first, so the indexes of earlier frames stay valid.
    for (int frame = total; frame >= 1; --frame) {
        const auto written = frames.find(frame);
        const auto previousWritten = frames.find(frame - 1);
        if (written == frames.end() && previousWritten == frames.end()) continue;

        const int end = ShowFrameIndex(timeline, frame);
        const int begin = frame == 1 ? 0 : ShowFrameIndex(timeline, frame - 1) + 1;
        if (end < 0 || begin < 0) return error = "frame index", false;
        const DisplayList empty;
        const DisplayList& before = frame == 1 ? empty
                                    : previousWritten != frames.end() ? previousWritten->second
                                                                      : original[static_cast<std::size_t>(frame - 2)];
        std::vector<Tag> rebuilt;
        if (written != frames.end()) {
            // Keep labels/actions, replace the display tags.
            for (int i = begin; i < end; ++i) {
                if (!IsDisplayTag(timeline[static_cast<std::size_t>(i)].code)) rebuilt.push_back(timeline[static_cast<std::size_t>(i)]);
            }
            const std::vector<Tag> show = Transition(before, written->second);
            rebuilt.insert(rebuilt.end(), show.begin(), show.end());
        } else {
            // First frame after a written run: back to what the previous frame
            // showed originally, then the frame's own tags.
            rebuilt = Transition(before, original[static_cast<std::size_t>(frame - 2)]);
            rebuilt.insert(rebuilt.end(), timeline.begin() + begin, timeline.begin() + end);
        }
        timeline.erase(timeline.begin() + begin, timeline.begin() + end);
        timeline.insert(timeline.begin() + begin, rebuilt.begin(), rebuilt.end());
    }
    return true;
}

bool InsertFrames(Movie& movie, std::uint16_t spriteId, int after, int count, std::string& error) {
    if (count <= 0) return true;
    Tag* sprite = movie.FindSprite(spriteId);
    std::vector<Tag>* timeline = movie.Timeline(spriteId);
    if (!sprite || !timeline || sprite->payload.size() < 4) return error = "no sprite " + std::to_string(spriteId), false;
    const int frames = movie.FrameCount(spriteId);
    if (after < 1 || after > frames) return error = "bad frame", false;
    if (frames + count > 0xFFFF) return error = "too many frames", false;
    const int at = ShowFrameIndex(*timeline, after) + 1;
    Tag showFrame;
    showFrame.code = TagShowFrame;
    timeline->insert(timeline->begin() + at, static_cast<std::size_t>(count), showFrame);
    const int total = frames + count;
    sprite->payload[2] = static_cast<std::uint8_t>(total);
    sprite->payload[3] = static_cast<std::uint8_t>(total >> 8);
    return true;
}

} // namespace HookCrashers::SWF::Edit
