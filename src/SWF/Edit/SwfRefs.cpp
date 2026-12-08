#include "SwfRefs.h"

#include <algorithm>
#include <map>
#include <set>

namespace HookCrashers::SWF::Edit {
namespace {

// Byte/bit cursor over a tag payload; every byte-level read aligns first.
class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& data, std::size_t byte = 0) : m_data(data), m_bit(byte * 8) {}
    bool Ok() const { return m_ok; }
    std::uint32_t U(int n) {
        std::uint32_t v = 0;
        for (int i = 0; i < n; ++i) {
            if ((m_bit >> 3) >= m_data.size()) { m_ok = false; return 0; }
            v = (v << 1) | ((m_data[m_bit >> 3] >> (7 - (m_bit & 7))) & 1u);
            ++m_bit;
        }
        return v;
    }
    void Align() { m_bit = (m_bit + 7) & ~static_cast<std::size_t>(7); }
    std::size_t Byte() { Align(); return m_bit / 8; }
    std::uint32_t U8() { Align(); return U(8); }
    std::uint32_t U16() { const std::uint32_t lo = U8(); return lo | (U8() << 8); }
    void Skip(std::size_t bytes) {
        Align();
        m_bit += bytes * 8;
        if (m_bit / 8 > m_data.size()) m_ok = false;
    }
    void SkipString() {
        while (m_ok && U8() != 0) {}
    }

private:
    const std::vector<std::uint8_t>& m_data;
    std::size_t m_bit;
    bool m_ok = true;
};

void SkipRect(Reader& r) {
    r.Align();
    const int n = static_cast<int>(r.U(5));
    r.U(n * 4);
    r.Align();
}

void SkipMatrix(Reader& r) {
    r.Align();
    if (r.U(1)) { const int n = static_cast<int>(r.U(5)); r.U(2 * n); }
    if (r.U(1)) { const int n = static_cast<int>(r.U(5)); r.U(2 * n); }
    const int n = static_cast<int>(r.U(5));
    r.U(2 * n);
    r.Align();
}

// --- Shapes: offsets of the bitmap ids in fill styles -----------------------

bool FillStyle(Reader& r, int version, std::vector<std::size_t>& bitmaps) {
    const std::uint32_t type = r.U8();
    const std::size_t color = version >= 3 ? 4 : 3;
    if (type == 0x00) {
        r.Skip(color);
    } else if (type == 0x10 || type == 0x12 || type == 0x13) {
        SkipMatrix(r);
        const std::uint32_t count = r.U8() & 0x0F;
        r.Skip(count * (1 + color));
        if (type == 0x13) r.Skip(2);
    } else if (type >= 0x40 && type <= 0x43) {
        bitmaps.push_back(r.Byte());
        r.Skip(2);
        SkipMatrix(r);
    } else {
        return false;
    }
    return r.Ok();
}

std::uint32_t StyleCount(Reader& r, int version) {
    std::uint32_t count = r.U8();
    if (count == 0xFF && version >= 2) count = r.U16();
    return count;
}

bool Styles(Reader& r, int version, std::vector<std::size_t>& bitmaps) {
    for (std::uint32_t i = 0, n = StyleCount(r, version); i < n; ++i) {
        if (!FillStyle(r, version, bitmaps)) return false;
    }
    for (std::uint32_t i = 0, n = StyleCount(r, version); i < n && r.Ok(); ++i) {
        if (version < 4) {
            r.Skip(2 + (version >= 3 ? 4 : 3));
            continue;
        }
        r.Skip(2);
        const std::uint32_t flags = r.U8();
        r.U8();
        if (((flags >> 4) & 3) == 2) r.Skip(2); // miter limit
        if ((flags >> 3) & 1) {
            if (!FillStyle(r, version, bitmaps)) return false;
        } else {
            r.Skip(4);
        }
    }
    return r.Ok();
}

bool ShapeBitmaps(const Tag& tag, std::vector<std::size_t>& bitmaps) {
    const int version = tag.code == 2 ? 1 : tag.code == 22 ? 2 : tag.code == 32 ? 3 : 4;
    Reader r(tag.payload, 2);
    SkipRect(r);
    if (version == 4) {
        SkipRect(r);
        r.U8();
    }
    if (!Styles(r, version, bitmaps)) return false;
    r.Align();
    std::uint32_t fillBits = r.U(4), lineBits = r.U(4);
    while (r.Ok()) {
        if (r.U(1) == 0) {
            const std::uint32_t flags = r.U(5);
            if (flags == 0) return r.Ok();
            if (flags & 0x01) { const int n = static_cast<int>(r.U(5)); r.U(2 * n); }
            if (flags & 0x02) r.U(fillBits);
            if (flags & 0x04) r.U(fillBits);
            if (flags & 0x08) r.U(lineBits);
            if (flags & 0x10) {
                if (!Styles(r, version, bitmaps)) return false;
                r.Align();
                fillBits = r.U(4);
                lineBits = r.U(4);
            }
        } else {
            const bool straight = r.U(1) != 0;
            const int n = static_cast<int>(r.U(4)) + 2;
            if (!straight) {
                r.U(4 * n);
            } else if (r.U(1)) {
                r.U(2 * n);
            } else {
                r.U(1);
                r.U(n);
            }
        }
    }
    return false;
}

// --- Texts: offsets of the font ids -------------------------------------------

bool TextFonts(const Tag& tag, std::vector<std::size_t>& fonts) {
    Reader r(tag.payload, 2);
    SkipRect(r);
    SkipMatrix(r);
    const int glyphBits = static_cast<int>(r.U8()), advanceBits = static_cast<int>(r.U8());
    while (r.Ok()) {
        const std::uint32_t flags = r.U8();
        if (flags == 0) return r.Ok();
        if (!(flags & 0x80)) return false;
        if (flags & 0x08) {
            fonts.push_back(r.Byte());
            r.Skip(2);
        }
        if (flags & 0x04) r.Skip(tag.code == 33 ? 4 : 3);
        if (flags & 0x01) r.Skip(2);
        if (flags & 0x02) r.Skip(2);
        if (flags & 0x08) r.Skip(2);
        const std::uint32_t glyphs = r.U8();
        r.U(static_cast<int>(glyphs) * (glyphBits + advanceBits));
        r.Align();
    }
    return false;
}

bool EditTextFont(const Tag& tag, std::vector<std::size_t>& fonts) {
    Reader r(tag.payload, 2);
    SkipRect(r);
    const std::uint32_t flags = r.U8();
    r.U8();
    if (flags & 0x01) fonts.push_back(r.Byte());
    return r.Ok();
}

// --- Timeline tags inside sprites ------------------------------------------------

// Offset of the character id a timeline tag refers to, or npos.
std::size_t TimelineReference(const Tag& tag) {
    const auto& p = tag.payload;
    switch (tag.code) {
    case 4:  // PlaceObject
    case 5:  // RemoveObject
    case 15: // StartSound
        return p.size() >= 2 ? 0 : std::string::npos;
    case 26: // PlaceObject2
        return p.size() >= 5 && (p[0] & 0x02) ? 3 : std::string::npos;
    case 70: { // PlaceObject3
        if (p.size() < 4 || !(p[0] & 0x02)) return std::string::npos;
        std::size_t at = 4;
        if ((p[1] & 0x08) || (p[1] & 0x10)) {
            while (at < p.size() && p[at]) ++at;
            ++at;
        }
        return at + 2 <= p.size() ? at : std::string::npos;
    }
    default:
        return std::string::npos;
    }
}

// --- Morph shapes: bitmap ids in the fill styles ---------------------------------

bool MorphBitmaps(const Tag& tag, std::vector<std::size_t>& bitmaps) {
    Reader r(tag.payload, 2);
    SkipRect(r);
    SkipRect(r);
    if (tag.code == 84) {
        SkipRect(r);
        SkipRect(r);
        r.U8();
    }
    r.Skip(4); // offset to the end edges
    std::uint32_t count = r.U8();
    if (count == 0xFF) count = r.U16();
    for (std::uint32_t i = 0; i < count && r.Ok(); ++i) {
        const std::uint32_t type = r.U8();
        if (type == 0x00) {
            r.Skip(8);
        } else if (type == 0x10 || type == 0x12 || type == 0x13) {
            SkipMatrix(r);
            SkipMatrix(r);
            r.Skip((r.U8() & 0x0F) * 10);
            if (type == 0x13) r.Skip(4);
        } else if (type >= 0x40 && type <= 0x43) {
            bitmaps.push_back(r.Byte());
            r.Skip(2);
            SkipMatrix(r);
            SkipMatrix(r);
        } else {
            return false;
        }
    }
    return r.Ok(); // line styles hold no ids
}

// --- Buttons: the characters of each state ------------------------------------------

bool ButtonParts(const Tag& tag, std::vector<std::size_t>& parts, std::string& error) {
    Reader r(tag.payload, 2);
    if (tag.code == 34) r.Skip(3); // flags, action offset
    while (r.Ok()) {
        const std::uint32_t flags = r.U8();
        if (flags == 0) return r.Ok();
        parts.push_back(r.Byte());
        r.Skip(4); // character, depth
        SkipMatrix(r);
        if (tag.code == 34) {
            // CXFORMWITHALPHA
            r.Align();
            const bool add = r.U(1) != 0, mult = r.U(1) != 0;
            const int bits = static_cast<int>(r.U(4));
            r.U(bits * 4 * ((add ? 1 : 0) + (mult ? 1 : 0)));
            r.Align();
            if (flags & 0x10) {
                error = "button with filters";
                return false;
            }
            if (flags & 0x20) r.U8();
        }
    }
    return false;
}

} // namespace

std::uint16_t Get16(const std::vector<std::uint8_t>& p, std::size_t at) {
    return static_cast<std::uint16_t>(p[at] | (p[at + 1] << 8));
}

void Put16(std::vector<std::uint8_t>& p, std::size_t at, std::uint16_t v) {
    p[at] = static_cast<std::uint8_t>(v);
    p[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

// Tags that belong to a definition (they start with its id).
bool IsAttachment(std::uint16_t code) {
    switch (code) {
    case 13: // DefineFontInfo
    case 59: // DoInitAction
    case 62: // DefineFontInfo2
    case 73: // DefineFontAlignZones
    case 74: // CSMTextSettings
    case 78: // DefineScalingGrid
    case 88: // DefineFontName
        return true;
    default:
        return false;
    }
}


bool CharacterReferences(const Tag& tag, std::vector<std::size_t>& offsets, std::string& error) {
    const auto& p = tag.payload;
    const std::string id = p.size() >= 2 ? std::to_string(Get16(p, 0)) : "?";
    switch (tag.code) {
    case 2: case 22: case 32: case 83:
        if (ShapeBitmaps(tag, offsets)) return true;
        error = "cannot read shape " + id;
        return false;
    case 46: case 84:
        if (MorphBitmaps(tag, offsets)) return true;
        error = "cannot read morph shape " + id;
        return false;
    case 11: case 33:
        if (TextFonts(tag, offsets)) return true;
        error = "cannot read text " + id;
        return false;
    case 37:
        if (EditTextFont(tag, offsets)) return true;
        error = "cannot read text field " + id;
        return false;
    case 7: case 34:
        if (ButtonParts(tag, offsets, error)) return true;
        if (error.empty()) error = "cannot read button " + id;
        return false;
    case 17: // DefineButtonSound: button id, then 4 sound ids each followed by SOUNDINFO
        error = "button sounds";
        return false;
    case 23: // DefineButtonCxform
    case 61: // VideoFrame
        if (p.size() >= 2) offsets.push_back(0);
        return true;
    case 56: case 76: { // ExportAssets, SymbolClass
        if (p.size() < 2) return true;
        std::size_t at = 2;
        for (std::uint16_t i = 0, n = Get16(p, 0); i < n; ++i) {
            if (at + 2 > p.size()) {
                error = "truncated export list";
                return false;
            }
            if (Get16(p, at)) offsets.push_back(at);
            at += 2;
            while (at < p.size() && p[at]) ++at;
            ++at;
        }
        return true;
    }
    case 57: case 71:
        error = "imported assets (ImportAssets)";
        return false;
    default:
        break;
    }
    if (IsAttachment(tag.code)) {
        if (p.size() >= 2) offsets.push_back(0);
        return true;
    }
    const std::size_t at = TimelineReference(tag);
    if (at != std::string::npos) offsets.push_back(at);
    return true;
}

namespace {

std::uint16_t DefinitionId(const Tag& tag) {
    return IsDefinition(tag.code) && tag.payload.size() >= 2 ? Get16(tag.payload, 0) : 0;
}

// Ids `tag` refers to (with its sprite children).
bool ReferencedIds(const Tag& tag, std::set<std::uint16_t>& ids, std::string& error) {
    std::vector<std::size_t> offsets;
    if (!CharacterReferences(tag, offsets, error)) return false;
    for (std::size_t at : offsets) ids.insert(Get16(tag.payload, at));
    for (const Tag& child : tag.children) {
        offsets.clear();
        if (!CharacterReferences(child, offsets, error)) return false;
        for (std::size_t at : offsets) ids.insert(Get16(child.payload, at));
    }
    return true;
}

bool Renumber(Tag& tag, const std::map<std::uint16_t, std::uint16_t>& ids, std::string& error) {
    std::vector<std::size_t> offsets;
    if (!CharacterReferences(tag, offsets, error)) return false;
    if (IsDefinition(tag.code) && tag.payload.size() >= 2) offsets.push_back(0);
    for (std::size_t at : offsets) {
        const auto it = ids.find(Get16(tag.payload, at));
        if (it != ids.end()) Put16(tag.payload, at, it->second);
    }
    for (Tag& child : tag.children) {
        if (!Renumber(child, ids, error)) return false;
    }
    return true;
}

} // namespace

bool FinalizeDefinitions(Movie& movie, std::string& error) {
    auto& tags = movie.tags;
    if (std::none_of(tags.begin(), tags.end(), [](const Tag& t) { return t.added; })) return true;

    // References of every top-level tag (read once; moves keep the tags intact).
    std::vector<std::set<std::uint16_t>> uses(tags.size());
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (!ReferencedIds(tags[i], uses[i], error)) {
            error = "cannot renumber the movie: " + error;
            return false;
        }
    }
    auto move = [&](std::size_t from, std::size_t to) {
        Tag tag = std::move(tags[from]);
        std::set<std::uint16_t> used = std::move(uses[from]);
        tags.erase(tags.begin() + static_cast<std::ptrdiff_t>(from));
        uses.erase(uses.begin() + static_cast<std::ptrdiff_t>(from));
        if (to > from) --to;
        tags.insert(tags.begin() + static_cast<std::ptrdiff_t>(to), std::move(tag));
        uses.insert(uses.begin() + static_cast<std::ptrdiff_t>(to), std::move(used));
    };

    // 1. Each added definition goes right before its first user. Users that
    //    are added definitions move too, so repeat until nothing moves.
    for (std::size_t round = 0, changed = 1; changed; ++round) {
        if (round > tags.size()) {
            error = "added definitions refer to each other in a cycle";
            return false;
        }
        changed = 0;
        for (std::size_t i = 0; i < tags.size(); ++i) {
            const std::uint16_t id = DefinitionId(tags[i]);
            if (!tags[i].added || !id) continue;
            std::size_t user = i;
            for (std::size_t j = 0; j < i; ++j) {
                if (uses[j].count(id)) { user = j; break; }
            }
            if (user == i) continue;
            // Everything it uses that is already in the movie must stay before it.
            for (std::uint16_t dependency : uses[i]) {
                for (std::size_t k = user; k < i; ++k) {
                    if (DefinitionId(tags[k]) == dependency && !tags[k].added) {
                        error = "character " + std::to_string(id) + " is used before " + std::to_string(dependency) +
                                ", which it contains, is defined";
                        return false;
                    }
                }
            }
            move(i, user);
            changed = 1;
        }
    }
    // 1b. Optionally the added definitions of each root frame go to its end
    //     (same root frame, same relative order).
    if (movie.definitionsAtFrameEnd) {
        std::vector<Tag> ordered;
        std::vector<std::set<std::uint16_t>> orderedUses;
        std::vector<std::size_t> pending;
        auto flush = [&]() {
            for (std::size_t k : pending) {
                ordered.push_back(std::move(tags[k]));
                orderedUses.push_back(std::move(uses[k]));
            }
            pending.clear();
        };
        for (std::size_t i = 0; i < tags.size(); ++i) {
            const bool frameEnd = tags[i].code == TagShowFrame || tags[i].code == 142 || tags[i].code == TagEnd;
            if (frameEnd) flush();
            if (tags[i].added && DefinitionId(tags[i])) {
                pending.push_back(i);
                continue;
            }
            ordered.push_back(std::move(tags[i]));
            orderedUses.push_back(std::move(uses[i]));
        }
        flush();
        tags = std::move(ordered);
        uses = std::move(orderedUses);
    }
    // 2. Added attachments (scaling grids, export names, ...) follow their definition.
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (!tags[i].added || DefinitionId(tags[i])) continue;
        // Attached tags start with the id; an added export names one symbol.
        std::uint16_t owner = 0;
        if (IsAttachment(tags[i].code) && tags[i].payload.size() >= 2) owner = Get16(tags[i].payload, 0);
        if (tags[i].code == TagExportAssets && tags[i].payload.size() >= 4) owner = Get16(tags[i].payload, 2);
        if (!owner) continue;
        for (std::size_t k = 0; k < tags.size(); ++k) {
            if (DefinitionId(tags[k]) != owner) continue;
            if (k + 1 != i) move(i, k + 1); // right after its definition
            break;
        }
    }
    // 3. Ids in stream order: added definitions take the next id, the
    //    original ones after them shift up by the number added before.
    std::map<std::uint16_t, std::uint16_t> ids;
    int last = 0, shift = 0, lastOriginal = 0;
    for (const Tag& tag : tags) {
        const std::uint16_t id = DefinitionId(tag);
        if (!id) continue;
        int newId;
        if (tag.added) {
            newId = last + 1;
            ++shift;
        } else {
            if (id <= lastOriginal) {
                error = "the movie's own ids are not in ascending order (" + std::to_string(id) + ")";
                return false;
            }
            lastOriginal = id;
            newId = id + shift;
        }
        if (newId > 0xFFFE) {
            error = "too many characters";
            return false;
        }
        if (ids.count(id)) {
            error = "character " + std::to_string(id) + " is defined twice";
            return false;
        }
        ids[id] = static_cast<std::uint16_t>(newId);
        last = newId;
    }
    for (Tag& tag : tags) {
        if (!Renumber(tag, ids, error)) {
            error = "cannot renumber the movie: " + error;
            return false;
        }
        tag.added = false;
    }
    return true;
}

} // namespace HookCrashers::SWF::Edit
