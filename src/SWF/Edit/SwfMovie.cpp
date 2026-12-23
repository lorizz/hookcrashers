#include "SwfMovie.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace HookCrashers::SWF::Edit {
namespace {

std::uint16_t U16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t U32(const std::uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
void PutU16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v));
    out.push_back(static_cast<std::uint8_t>(v >> 8));
}
void PutU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

class BitReader {
public:
    BitReader(const std::uint8_t* data, std::size_t size, std::size_t byte) : m_data(data), m_size(size), m_bit(byte * 8) {}
    bool Ok() const { return m_ok; }
    std::uint32_t U(int n) {
        std::uint32_t v = 0;
        for (int i = 0; i < n; ++i) {
            if ((m_bit >> 3) >= m_size) { m_ok = false; return 0; }
            v = (v << 1) | ((m_data[m_bit >> 3] >> (7 - (m_bit & 7))) & 1);
            ++m_bit;
        }
        return v;
    }
    std::int32_t S(int n) {
        if (n == 0) return 0;
        const std::uint32_t v = U(n);
        return (v & (1u << (n - 1))) ? static_cast<std::int32_t>(v | (~0u << n)) : static_cast<std::int32_t>(v);
    }
    std::size_t BytePosition() const { return (m_bit + 7) / 8; }

private:
    const std::uint8_t* m_data;
    std::size_t m_size;
    std::size_t m_bit;
    bool m_ok = true;
};

class BitWriter {
public:
    void U(std::uint32_t v, int n) {
        for (int i = n - 1; i >= 0; --i) {
            if ((m_bit & 7) == 0) m_out.push_back(0);
            if ((v >> i) & 1) m_out.back() |= static_cast<std::uint8_t>(0x80 >> (m_bit & 7));
            ++m_bit;
        }
    }
    std::vector<std::uint8_t> Bytes() const { return m_out; }

private:
    std::vector<std::uint8_t> m_out;
    std::size_t m_bit = 0;
};

int SignedBits(std::int32_t v) {
    std::uint32_t magnitude = v < 0 ? ~static_cast<std::uint32_t>(v) : static_cast<std::uint32_t>(v);
    int bits = 1;
    while (magnitude) { ++bits; magnitude >>= 1; }
    return bits;
}

bool ReadMatrix(BitReader& r, Matrix& m) {
    if (r.U(1)) {
        const int n = static_cast<int>(r.U(5));
        m.scaleX = r.S(n) / 65536.0;
        m.scaleY = r.S(n) / 65536.0;
    }
    if (r.U(1)) {
        const int n = static_cast<int>(r.U(5));
        m.rotate0 = r.S(n) / 65536.0;
        m.rotate1 = r.S(n) / 65536.0;
    }
    const int n = static_cast<int>(r.U(5));
    m.translateX = r.S(n) / 20.0;
    m.translateY = r.S(n) / 20.0;
    return r.Ok();
}

std::vector<std::uint8_t> WriteMatrix(const Matrix& m) {
    BitWriter w;
    auto fixed = [](double v) { return static_cast<std::int32_t>(std::lround(v * 65536.0)); };
    const std::int32_t sx = fixed(m.scaleX), sy = fixed(m.scaleY), r0 = fixed(m.rotate0), r1 = fixed(m.rotate1);
    if (sx != 65536 || sy != 65536) {
        const int n = (std::max)(SignedBits(sx), SignedBits(sy));
        w.U(1, 1);
        w.U(static_cast<std::uint32_t>(n), 5);
        w.U(static_cast<std::uint32_t>(sx), n);
        w.U(static_cast<std::uint32_t>(sy), n);
    } else {
        w.U(0, 1);
    }
    if (r0 || r1) {
        const int n = (std::max)(SignedBits(r0), SignedBits(r1));
        w.U(1, 1);
        w.U(static_cast<std::uint32_t>(n), 5);
        w.U(static_cast<std::uint32_t>(r0), n);
        w.U(static_cast<std::uint32_t>(r1), n);
    } else {
        w.U(0, 1);
    }
    const auto tx = static_cast<std::int32_t>(std::lround(m.translateX * 20.0));
    const auto ty = static_cast<std::int32_t>(std::lround(m.translateY * 20.0));
    const int n = (tx || ty) ? (std::max)(SignedBits(tx), SignedBits(ty)) : 0;
    w.U(static_cast<std::uint32_t>(n), 5);
    w.U(static_cast<std::uint32_t>(tx), n);
    w.U(static_cast<std::uint32_t>(ty), n);
    return w.Bytes();
}

// Byte range of the matrix in a PlaceObject2 payload (start == end when absent).
bool MatrixRange(const std::vector<std::uint8_t>& p, std::size_t& start, std::size_t& end, Placement* out) {
    if (p.size() < 3) return false;
    const std::uint8_t flags = p[0];
    std::size_t at = 3;
    if (out) {
        out->flags = flags;
        out->depth = U16(&p[1]);
    }
    if (flags & 0x02) {
        if (at + 2 > p.size()) return false;
        if (out) out->characterId = U16(&p[at]);
        at += 2;
    }
    start = end = at;
    if (flags & 0x04) {
        BitReader r(p.data(), p.size(), at);
        Matrix m;
        if (!ReadMatrix(r, m)) return false;
        end = r.BytePosition();
        if (out) {
            out->hasMatrix = true;
            out->matrix = m;
        }
    }
    return true;
}

bool ReadTags(const std::uint8_t* data, std::size_t size, std::vector<Tag>& out, std::string& error, std::size_t base);

// `base`: address modulo 32 of data[0].
bool ReadTag(const std::uint8_t* data, std::size_t size, std::size_t& at, Tag& tag, std::string& error, std::size_t base) {
    if (at + 2 > size) { error = "truncated tag header"; return false; }
    const std::uint16_t header = U16(data + at);
    at += 2;
    tag.code = header >> 6;
    std::uint32_t length = header & 0x3F;
    tag.longHeader = length == 0x3F;
    if (tag.longHeader) {
        if (at + 4 > size) { error = "truncated long tag header"; return false; }
        length = U32(data + at);
        at += 4;
    }
    if (length > size - at) { error = "tag past the end"; return false; }
    const std::uint8_t* body = data + at;
    tag.alignment = static_cast<int>((base + at) % 32);
    at += length;
    if (tag.code == TagDefineSprite) {
        if (length < 4) { error = "short sprite"; return false; }
        tag.payload.assign(body, body + 4);
        return ReadTags(body + 4, length - 4, tag.children, error, (base + (body + 4 - data)) % 32);
    }
    tag.payload.assign(body, body + length);
    return true;
}

bool ReadTags(const std::uint8_t* data, std::size_t size, std::vector<Tag>& out, std::string& error, std::size_t base) {
    std::size_t at = 0;
    while (at < size) {
        Tag tag;
        if (!ReadTag(data, size, at, tag, error, base)) return false;
        const bool end = tag.code == TagEnd;
        out.push_back(std::move(tag));
        if (end) break;
    }
    return true;
}

void WriteTags(const std::vector<Tag>& tags, std::vector<std::uint8_t>& out);

void WriteTag(const Tag& tag, std::vector<std::uint8_t>& out) {
    std::vector<std::uint8_t> body = tag.payload;
    if (tag.code == TagDefineSprite) WriteTags(tag.children, body);
    const bool longForm = tag.longHeader || body.size() >= 0x3F;
    PutU16(out, static_cast<std::uint16_t>((tag.code << 6) | (longForm ? 0x3F : body.size())));
    if (longForm) PutU32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
}

void WriteTags(const std::vector<Tag>& tags, std::vector<std::uint8_t>& out) {
    for (const Tag& tag : tags) WriteTag(tag, out);
}

std::uint16_t DefinedId(const Tag& tag) {
    return IsDefinition(tag.code) && tag.payload.size() >= 2 ? U16(tag.payload.data()) : 0;
}

} // namespace

bool IsDefinition(std::uint16_t code) {
    switch (code) {
    case 2: case 6: case 7: case 10: case 11: case 14: case 20: case 21: case 22: case 32: case 33:
    case 34: case 35: case 36: case 37: case 39: case 46: case 48: case 60: case 75: case 83: case 84:
    case 87: case 90: case 91:
    case 148: // the game's own texture definition
        return true;
    default:
        return false;
    }
}

static std::vector<std::uint8_t> WriteColorTransform(const ColorTransform& c) {
    bool mult = false, add = false;
    int n = 1;
    for (int i = 0; i < 4; ++i) {
        mult |= c.multiply[i] != 256;
        add |= c.add[i] != 0;
    }
    for (int i = 0; i < 4; ++i) {
        if (mult) n = (std::max)(n, SignedBits(c.multiply[i]));
        if (add) n = (std::max)(n, SignedBits(c.add[i]));
    }
    BitWriter w;
    w.U(add ? 1 : 0, 1);
    w.U(mult ? 1 : 0, 1);
    w.U(static_cast<std::uint32_t>(n), 4);
    for (int i = 0; mult && i < 4; ++i) w.U(static_cast<std::uint32_t>(c.multiply[i]), n);
    for (int i = 0; add && i < 4; ++i) w.U(static_cast<std::uint32_t>(c.add[i]), n);
    return w.Bytes();
}

namespace {
// Parses up to the name: `nameAt` is where the name is (or would go).
bool ParseUpToName(const std::vector<std::uint8_t>& payload, Placement& out, std::size_t& nameAt) {
    out = Placement {};
    std::size_t start, end;
    if (!MatrixRange(payload, start, end, &out)) return false;
    std::size_t at = end;
    if (out.flags & 0x08) {
        BitReader r(payload.data(), payload.size(), at);
        const bool add = r.U(1), mult = r.U(1);
        const int n = static_cast<int>(r.U(4));
        for (int i = 0; mult && i < 4; ++i) out.colorTransform.multiply[i] = r.S(n);
        for (int i = 0; add && i < 4; ++i) out.colorTransform.add[i] = r.S(n);
        if (!r.Ok()) return false;
        out.hasColorTransform = true;
        at = r.BytePosition();
    }
    if (out.flags & 0x10) at += 2;
    nameAt = at;
    return at <= payload.size();
}
} // namespace

bool ParsePlacement(const std::vector<std::uint8_t>& payload, Placement& out) {
    std::size_t at;
    if (!ParseUpToName(payload, out, at)) return false;
    if (out.flags & 0x20) {
        if (at >= payload.size()) return false;
        const void* zero = std::memchr(payload.data() + at, 0, payload.size() - at);
        if (!zero) return false;
        out.name.assign(reinterpret_cast<const char*>(payload.data() + at),
                        static_cast<const std::uint8_t*>(zero) - (payload.data() + at));
    }
    return true;
}

bool SetPlacementCharacter(std::vector<std::uint8_t>& payload, std::uint16_t characterId) {
    if (!characterId || payload.size() < 3) return false;
    const std::uint8_t id[2] = {static_cast<std::uint8_t>(characterId), static_cast<std::uint8_t>(characterId >> 8)};
    if (payload[0] & 0x02) {
        if (payload.size() < 5) return false;
        payload[3] = id[0];
        payload[4] = id[1];
    } else {
        payload.insert(payload.begin() + 3, id, id + 2);
        payload[0] |= 0x02;
    }
    return true;
}

bool SetPlacementName(std::vector<std::uint8_t>& payload, const std::string& name) {
    Placement p;
    std::size_t at;
    if (name.empty() || name.find('\0') != std::string::npos || !ParseUpToName(payload, p, at)) return false;
    if (p.flags & 0x20) {
        if (at >= payload.size()) return false;
        const void* zero = std::memchr(payload.data() + at, 0, payload.size() - at);
        if (!zero) return false;
        payload.erase(payload.begin() + static_cast<std::ptrdiff_t>(at),
                      payload.begin() + (static_cast<const std::uint8_t*>(zero) - payload.data()) + 1);
    }
    std::vector<std::uint8_t> bytes(name.begin(), name.end());
    bytes.push_back(0);
    payload.insert(payload.begin() + static_cast<std::ptrdiff_t>(at), bytes.begin(), bytes.end());
    payload[0] |= 0x20;
    return true;
}

std::vector<std::uint8_t> EncodePlacement(const Placement& placement) {
    std::uint8_t flags = placement.flags & 0x01;
    if (placement.characterId) flags |= 0x02;
    if (placement.hasMatrix) flags |= 0x04;
    if (placement.hasColorTransform) flags |= 0x08;
    if (!placement.name.empty()) flags |= 0x20;
    std::vector<std::uint8_t> out {flags};
    PutU16(out, placement.depth);
    if (placement.characterId) PutU16(out, placement.characterId);
    if (placement.hasMatrix) {
        const auto m = WriteMatrix(placement.matrix);
        out.insert(out.end(), m.begin(), m.end());
    }
    if (placement.hasColorTransform) {
        const auto c = WriteColorTransform(placement.colorTransform);
        out.insert(out.end(), c.begin(), c.end());
    }
    if (!placement.name.empty()) {
        out.insert(out.end(), placement.name.begin(), placement.name.end());
        out.push_back(0);
    }
    return out;
}

bool SetPlacementMatrix(std::vector<std::uint8_t>& payload, const Matrix& matrix) {
    std::size_t start, end;
    if (!MatrixRange(payload, start, end, nullptr)) return false;
    const auto m = WriteMatrix(matrix);
    payload.erase(payload.begin() + start, payload.begin() + end);
    payload.insert(payload.begin() + start, m.begin(), m.end());
    payload[0] |= 0x04;
    return true;
}

bool Movie::Parse(const std::uint8_t* swf, std::size_t size, std::string& error, int baseAddress) {
    tags.clear();
    if (size < 21 || std::memcmp(swf, "FWS", 3) != 0) {
        error = "not an uncompressed SWF";
        return false;
    }
    // The engine does not keep the header FileLength in sync with the data:
    // `size` (up to and including the root End tag) is authoritative.
    const std::size_t fileLength = size;
    const int rectBits = swf[8] >> 3;
    const std::size_t rectBytes = (5 + 4 * rectBits + 7) / 8;
    const std::size_t headerSize = 8 + rectBytes + 4;
    if (headerSize > fileLength) {
        error = "bad SWF header";
        return false;
    }
    m_header.assign(swf, swf + headerSize);
    const std::size_t base = baseAddress >= 0 ? static_cast<std::size_t>(baseAddress)
                                              : static_cast<std::size_t>(reinterpret_cast<std::uintptr_t>(swf) % 32);
    return ReadTags(swf + headerSize, fileLength - headerSize, tags, error, (base + headerSize) % 32);
}

std::size_t Movie::MeasureLength(const std::uint8_t* swf, std::size_t limit) {
    if (limit < 21 || std::memcmp(swf, "FWS", 3) != 0) return 0;
    const std::size_t rectBytes = (5 + 4 * (swf[8] >> 3) + 7) / 8;
    std::size_t at = 8 + rectBytes + 4;
    while (at + 2 <= limit) {
        const std::uint16_t header = U16(swf + at);
        at += 2;
        std::size_t length = header & 0x3F;
        if (length == 0x3F) {
            if (at + 4 > limit) return 0;
            length = U32(swf + at);
            at += 4;
        }
        if (length > limit - at) return 0;
        at += length;
        if ((header >> 6) == TagEnd) return at;
    }
    return 0;
}

std::vector<std::uint8_t> Movie::Serialize(std::size_t baseAddress) const {
    std::vector<std::uint8_t> out = m_header;
    for (const Tag& tag : tags) {
        if (tag.code == kAlignedTag && tag.alignment >= 0) {
            const std::size_t header = tag.longHeader || tag.payload.size() >= 0x3F ? 6 : 2;
            const std::size_t at = (baseAddress + out.size() + header) % 32;
            std::size_t pad = (static_cast<std::size_t>(tag.alignment) + 32 - at) % 32;
            if (pad == 1) pad = 33; // a tag is at least 2 bytes
            if (pad) {
                Tag padding;
                padding.code = kPaddingTag;
                padding.payload.assign(pad - 2, 0);
                WriteTag(padding, out);
            }
        }
        WriteTag(tag, out);
    }
    const auto length = static_cast<std::uint32_t>(out.size());
    for (int i = 0; i < 4; ++i) out[4 + i] = static_cast<std::uint8_t>(length >> (8 * i));
    return out;
}

Tag* Movie::FindDefinition(std::uint16_t id) {
    for (Tag& tag : tags) {
        if (id && DefinedId(tag) == id) return &tag;
    }
    return nullptr;
}

Tag* Movie::FindSprite(std::uint16_t id) {
    Tag* tag = FindDefinition(id);
    return tag && tag->code == TagDefineSprite ? tag : nullptr;
}

std::uint16_t Movie::AllocateId() {
    std::uint16_t highest = 0;
    for (const Tag& tag : tags) highest = (std::max)(highest, DefinedId(tag));
    return highest < 0xFFFF ? static_cast<std::uint16_t>(highest + 1) : 0;
}

bool Movie::AddDefinition(Tag definition) {
    definition.added = true;
    std::size_t last = tags.size();
    std::uint16_t lastId = 0;
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (const std::uint16_t id = DefinedId(tags[i])) {
            last = i;
            lastId = id;
        }
    }
    const std::uint16_t newId = DefinedId(definition);
    if (newId && newId <= lastId) return false; // would break the ascending order
    std::size_t at;
    if (last == tags.size()) {
        // No definitions yet: before the first frame.
        at = 0;
        while (at < tags.size() && tags[at].code != TagShowFrame && tags[at].code != TagEnd && tags[at].code != 142) ++at;
    } else {
        at = last + 1;
        // Keep the tags that belong to the last definition with it.
        while (at < tags.size() && tags[at].payload.size() >= 2 && U16(tags[at].payload.data()) == lastId &&
               (tags[at].code == 13 || tags[at].code == 62 || tags[at].code == 73 || tags[at].code == 74 ||
                tags[at].code == 78 || tags[at].code == 88)) {
            ++at;
        }
    }
    tags.insert(tags.begin() + static_cast<std::ptrdiff_t>(at), std::move(definition));
    return true;
}

std::uint16_t Movie::CloneSprite(std::uint16_t id) {
    for (auto it = tags.begin(); it != tags.end(); ++it) {
        if (it->code != TagDefineSprite || DefinedId(*it) != id) continue;
        const std::uint16_t newId = AllocateId();
        if (!newId) return 0;
        Tag copy = *it;
        copy.payload[0] = static_cast<std::uint8_t>(newId);
        copy.payload[1] = static_cast<std::uint8_t>(newId >> 8);
        return AddDefinition(std::move(copy)) ? newId : 0;
    }
    return 0;
}

std::uint16_t Movie::CreateSprite(int frames) {
    if (frames < 1 || frames > 0xFFFF) return 0;
    const std::uint16_t id = AllocateId();
    if (!id) return 0;
    Tag sprite;
    sprite.code = TagDefineSprite;
    sprite.payload = {static_cast<std::uint8_t>(id), static_cast<std::uint8_t>(id >> 8), static_cast<std::uint8_t>(frames),
                      static_cast<std::uint8_t>(frames >> 8)};
    Tag showFrame;
    showFrame.code = TagShowFrame;
    sprite.children.assign(static_cast<std::size_t>(frames), showFrame);
    sprite.children.push_back(Tag{});
    return AddDefinition(std::move(sprite)) ? id : 0;
}

bool Movie::AddRootFrames(int count) {
    if (count < 1 || m_header.size() < 2) return false;
    const int frames = FrameCount(0) + count;
    if (frames > 0xFFFF) return false;
    auto end = tags.end();
    if (!tags.empty() && tags.back().code == TagEnd) --end;
    Tag showFrame;
    showFrame.code = TagShowFrame;
    tags.insert(end, static_cast<std::size_t>(count), showFrame);
    m_header[m_header.size() - 2] = static_cast<std::uint8_t>(frames);
    m_header[m_header.size() - 1] = static_cast<std::uint8_t>(frames >> 8);
    return true;
}

bool Movie::AddFrames(std::uint16_t spriteId, int count) {
    Tag* sprite = spriteId ? FindSprite(spriteId) : nullptr;
    if (!sprite || count < 1 || sprite->payload.size() < 4) return false;
    const int frames = U16(sprite->payload.data() + 2) + count;
    if (frames > 0xFFFF) return false;
    auto end = sprite->children.end();
    if (!sprite->children.empty() && sprite->children.back().code == TagEnd) --end;
    Tag showFrame;
    showFrame.code = TagShowFrame;
    sprite->children.insert(end, static_cast<std::size_t>(count), showFrame);
    sprite->payload[2] = static_cast<std::uint8_t>(frames);
    sprite->payload[3] = static_cast<std::uint8_t>(frames >> 8);
    return true;
}

std::vector<Tag>* Movie::Timeline(std::uint16_t spriteId) {
    if (spriteId == 0) return &tags;
    Tag* sprite = FindSprite(spriteId);
    return sprite ? &sprite->children : nullptr;
}

bool Movie::FindPlacement(std::uint16_t spriteId, const std::string& name, Placement& out) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    if (!timeline) return false;
    for (const Tag& tag : *timeline) {
        Placement p;
        if (tag.code == TagPlaceObject2 && ParsePlacement(tag.payload, p) && p.name == name) {
            out = p;
            return true;
        }
    }
    return false;
}

bool Movie::MovePlacement(std::uint16_t spriteId, const std::string& name, const Matrix& matrix) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    if (!timeline) return false;
    for (Tag& tag : *timeline) {
        Placement p;
        if (tag.code == TagPlaceObject2 && ParsePlacement(tag.payload, p) && p.name == name) {
            return SetPlacementMatrix(tag.payload, matrix);
        }
    }
    return false;
}

std::uint16_t Movie::FreeDepth(std::uint16_t spriteId) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    std::uint16_t highest = 0;
    if (timeline) {
        for (const Tag& tag : *timeline) {
            Placement p;
            if (tag.code == TagPlaceObject2 && ParsePlacement(tag.payload, p)) highest = (std::max)(highest, p.depth);
        }
    }
    return static_cast<std::uint16_t>(highest + 1);
}

namespace {
Tag* NthPlacement(std::vector<Tag>* timeline, int index) {
    if (!timeline || index < 0) return nullptr;
    for (Tag& tag : *timeline) {
        if (tag.code == TagPlaceObject2 && index-- == 0) return &tag;
    }
    return nullptr;
}
} // namespace

int Movie::PlacementCount(std::uint16_t spriteId) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    if (!timeline) return -1;
    return static_cast<int>(std::count_if(timeline->begin(), timeline->end(),
                                          [](const Tag& t) { return t.code == TagPlaceObject2; }));
}

int Movie::PlacementFrameAt(std::uint16_t spriteId, int index) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    if (!timeline || index < 0) return 0;
    int frame = 1;
    for (const Tag& tag : *timeline) {
        if (tag.code == TagShowFrame) ++frame;
        else if (tag.code == TagPlaceObject2 && index-- == 0) return frame;
    }
    return 0;
}

bool Movie::PlacementAt(std::uint16_t spriteId, int index, Placement& out) {
    Tag* tag = NthPlacement(Timeline(spriteId), index);
    return tag && ParsePlacement(tag->payload, out);
}

bool Movie::SetPlacementMatrixAt(std::uint16_t spriteId, int index, const Matrix& matrix) {
    Tag* tag = NthPlacement(Timeline(spriteId), index);
    return tag && SetPlacementMatrix(tag->payload, matrix);
}

bool Movie::SetPlacementCharacterAt(std::uint16_t spriteId, int index, std::uint16_t characterId) {
    Tag* tag = NthPlacement(Timeline(spriteId), index);
    return tag && SetPlacementCharacter(tag->payload, characterId);
}

bool Movie::SetPlacementNameAt(std::uint16_t spriteId, int index, const std::string& name) {
    Tag* tag = NthPlacement(Timeline(spriteId), index);
    return tag && SetPlacementName(tag->payload, name);
}

bool Movie::AddPlacement(std::uint16_t spriteId, int frame, Placement placement) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    if (!timeline || frame < 1) return false;
    if (!placement.depth) placement.depth = FreeDepth(spriteId);
    placement.flags &= ~0x01; // new object
    int seen = 0;
    for (auto it = timeline->begin(); it != timeline->end(); ++it) {
        if (it->code == TagShowFrame && ++seen == frame) {
            Tag tag;
            tag.code = TagPlaceObject2;
            tag.payload = EncodePlacement(placement);
            timeline->insert(it, std::move(tag));
            return true;
        }
    }
    return false;
}

bool Movie::AddRemoval(std::uint16_t spriteId, int frame, std::uint16_t depth) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    if (!timeline || frame < 1 || !depth) return false;
    int seen = 0;
    for (auto it = timeline->begin(); it != timeline->end(); ++it) {
        if (it->code == TagShowFrame && ++seen == frame) {
            Tag tag;
            tag.code = TagRemoveObject2;
            tag.payload = {static_cast<std::uint8_t>(depth), static_cast<std::uint8_t>(depth >> 8)};
            timeline->insert(it, std::move(tag));
            return true;
        }
    }
    return false;
}

std::uint16_t Movie::FindSpriteWithInstances(const std::vector<std::string>& names) {
    for (const Tag& tag : tags) {
        if (tag.code != TagDefineSprite) continue;
        std::size_t found = 0;
        for (const std::string& name : names) {
            for (const Tag& child : tag.children) {
                Placement p;
                if (child.code == TagPlaceObject2 && ParsePlacement(child.payload, p) && p.name == name) {
                    ++found;
                    break;
                }
            }
        }
        if (found == names.size()) return DefinedId(tag);
    }
    return 0;
}

int Movie::FrameCount(std::uint16_t spriteId) {
    std::vector<Tag>* timeline = Timeline(spriteId);
    if (!timeline) return -1;
    return static_cast<int>(std::count_if(timeline->begin(), timeline->end(),
                                          [](const Tag& t) { return t.code == TagShowFrame; }));
}

bool Movie::EditCode(const std::function<bool(As2::Code& code, bool& changed)>& edit, std::string& error) {
    std::function<int(std::vector<Tag>&)> visit = [&](std::vector<Tag>& list) -> int {
        for (Tag& tag : list) {
            if (tag.code == TagDefineSprite) {
                const int result = visit(tag.children);
                if (result) return result;
                continue;
            }
            if (tag.code != TagDoAction && tag.code != TagDoInitAction) continue;
            const std::size_t skip = tag.code == TagDoInitAction ? 2 : 0;
            if (tag.payload.size() <= skip) continue;
            As2::Code code;
            std::string decodeError;
            if (!code.Decode(tag.payload.data() + skip, tag.payload.size() - skip, decodeError)) {
                ++m_undecodable;
                m_lastDecodeError = decodeError;
                continue;
            }
            bool changed = false;
            const bool done = edit(code, changed);
            if (changed) {
                std::vector<std::uint8_t> payload(tag.payload.begin(), tag.payload.begin() + skip);
                const auto bytes = code.Encode();
                payload.insert(payload.end(), bytes.begin(), bytes.end());
                tag.payload.swap(payload);
            }
            if (done) return 1;
        }
        return 0;
    };
    error.clear();
    m_undecodable = 0;
    return visit(tags) == 1;
}

bool Movie::EditFunction(const std::string& name,
                         const std::function<bool(As2::Code& code, int function)>& edit,
                         std::string& error) {
    bool found = false, ok = false;
    const bool done = EditCode([&](As2::Code& code, bool& changed) {
        const int function = code.FindFunction(name);
        if (function < 0) return false;
        found = true;
        ok = edit(code, function);
        changed = ok;
        return true;
    }, error);
    if (!found && error.empty()) error = "function " + name + " not found";
    else if (found && !ok && error.empty()) error = "edit of " + name + " failed";
    return done && ok;
}

} // namespace HookCrashers::SWF::Edit
