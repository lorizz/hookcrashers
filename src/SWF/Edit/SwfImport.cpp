#include "SwfImport.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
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

std::uint16_t Get16(const std::vector<std::uint8_t>& p, std::size_t at) {
    return static_cast<std::uint16_t>(p[at] | (p[at + 1] << 8));
}

void Put16(std::vector<std::uint8_t>& p, std::size_t at, std::uint16_t v) {
    p[at] = static_cast<std::uint8_t>(v);
    p[at + 1] = static_cast<std::uint8_t>(v >> 8);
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

bool IsDefinitionTag(std::uint16_t code) { return IsDefinition(code); }

const char* Unsupported(std::uint16_t code) {
    switch (code) {
    case 6: return "DefineBits (JPEG with shared tables): re-save the bitmap as lossless or JPEG with alpha";
    case 7: case 34: return "buttons";
    case 46: case 84: return "morph shapes (shape tweens): break them into frames";
    default: return nullptr;
    }
}

class Importer {
public:
    Importer(Movie& target, const Library& library, ImportMap& imported, std::uint16_t beforeId, std::string& error)
        : m_target(target), m_library(library), m_imported(imported), m_beforeId(beforeId), m_error(error),
          m_next(target.AllocateId()) {}

    std::uint16_t Import(std::uint16_t id) {
        const auto known = m_imported.find(id);
        if (known != m_imported.end()) return known->second;
        const Tag* source = Definition(id);
        if (!source) return Fail("character " + std::to_string(id) + " is not defined in the library");
        if (const char* what = Unsupported(source->code)) return Fail(std::string("unsupported: ") + what);
        if (!m_next) return Fail("the movie has no free character ids");

        const std::uint16_t newId = m_next++;
        m_imported[id] = newId;
        Tag copy = *source;
        Put16(copy.payload, 0, newId);
        if (!RemapDependencies(copy)) return 0;

        if (!m_target.AddDefinition(copy, m_beforeId)) return Fail("no place to insert the definition");
        for (const Tag& tag : m_library.movie.tags) {
            if (!IsAttachment(tag.code) || tag.payload.size() < 2 || Get16(tag.payload, 0) != id) continue;
            Tag attached = tag;
            Put16(attached.payload, 0, newId);
            if (!m_target.AddDefinition(attached, m_beforeId)) return Fail("no place to insert a tag");
        }
        return newId;
    }

private:
    const Tag* Definition(std::uint16_t id) const {
        for (const Tag& tag : m_library.movie.tags) {
            if (IsDefinitionTag(tag.code) && tag.payload.size() >= 2 && Get16(tag.payload, 0) == id) return &tag;
        }
        return nullptr;
    }

    std::uint16_t Fail(const std::string& message) {
        if (m_error.empty()) m_error = message;
        return 0;
    }

    bool Remap(std::vector<std::uint8_t>& payload, std::size_t at) {
        if (at + 2 > payload.size()) return Fail("truncated reference") != 0;
        const std::uint16_t id = Get16(payload, at);
        if (id == 0xFFFF) return true; // "no bitmap"
        const std::uint16_t newId = Import(id);
        if (!newId) return false;
        Put16(payload, at, newId);
        return true;
    }

    bool RemapAll(std::vector<std::uint8_t>& payload, const std::vector<std::size_t>& offsets) {
        for (std::size_t at : offsets) {
            if (!Remap(payload, at)) return false;
        }
        return true;
    }

    bool RemapDependencies(Tag& tag) {
        std::vector<std::size_t> offsets;
        switch (tag.code) {
        case 2: case 22: case 32: case 83:
            if (!ShapeBitmaps(tag, offsets)) return Fail("cannot read shape " + std::to_string(Get16(tag.payload, 0))) != 0;
            return RemapAll(tag.payload, offsets);
        case 11: case 33:
            if (!TextFonts(tag, offsets)) return Fail("cannot read text " + std::to_string(Get16(tag.payload, 0))) != 0;
            return RemapAll(tag.payload, offsets);
        case 37:
            if (!EditTextFont(tag, offsets)) return Fail("cannot read text field") != 0;
            return RemapAll(tag.payload, offsets);
        case 39:
            for (Tag& child : tag.children) {
                if (IsDefinitionTag(child.code)) return Fail("definition inside a sprite") != 0;
                const std::size_t at = TimelineReference(child);
                if (at != std::string::npos && !Remap(child.payload, at)) return false;
            }
            return true;
        default:
            return true; // bitmaps (and the game's textures), fonts, sounds, binary data, video: no references
        }
    }

    Movie& m_target;
    const Library& m_library;
    ImportMap& m_imported;
    std::uint16_t m_beforeId;
    std::string& m_error;
    std::uint16_t m_next;
};

} // namespace

bool Library::Load(const std::uint8_t* data, std::size_t size, std::string& error) {
    m_exports.clear();
    if (size < 8 || data[1] != 'W' || data[2] != 'S') {
        error = "not a SWF file";
        return false;
    }
    if (data[0] != 'F') {
        error = "compressed SWF: save it uncompressed (JPEXS: File > Save as, uncheck compression; "
                "Animate: Publish Settings, uncheck Compress movie)";
        return false;
    }
    const std::size_t length = Movie::MeasureLength(data, size);
    if (!length || !movie.Parse(data, length, error)) {
        if (error.empty()) error = "malformed SWF";
        return false;
    }
    for (const Tag& tag : movie.tags) {
        if (tag.code != TagExportAssets && tag.code != 76) continue;
        const auto& p = tag.payload;
        if (p.size() < 2) continue;
        std::size_t at = 2;
        for (std::uint16_t i = 0, n = Get16(p, 0); i < n && at + 2 < p.size(); ++i) {
            const std::uint16_t id = Get16(p, at);
            at += 2;
            std::string name;
            while (at < p.size() && p[at]) name.push_back(static_cast<char>(p[at++]));
            ++at;
            if (id) m_exports[name] = id;
        }
    }
    return true;
}

bool Library::LoadFile(const std::string& path, std::string& error) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) {
        error = "cannot open " + path;
        return false;
    }
    std::vector<std::uint8_t> data;
    std::uint8_t buffer[65536];
    for (std::size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;) data.insert(data.end(), buffer, buffer + n);
    std::fclose(file);
    if (!Load(data.data(), data.size(), error)) {
        error = path + ": " + error;
        return false;
    }
    return true;
}

std::uint16_t Library::Find(const std::string& symbol) const {
    if (!symbol.empty() && symbol[0] == '#') {
        const long id = std::strtol(symbol.c_str() + 1, nullptr, 10);
        return id > 0 && id < 0xFFFF ? static_cast<std::uint16_t>(id) : 0;
    }
    const auto it = m_exports.find(symbol);
    return it == m_exports.end() ? 0 : it->second;
}

std::vector<std::string> Library::Symbols() const {
    std::vector<std::string> names;
    for (const auto& entry : m_exports) names.push_back(entry.first);
    return names;
}

std::uint16_t ImportSymbol(Movie& target, const Library& library, std::uint16_t id, ImportMap& imported,
                           std::uint16_t beforeId, const std::string& exportAs, std::string& error) {
    error.clear();
    Importer importer(target, library, imported, beforeId, error);
    const std::uint16_t newId = importer.Import(id);
    if (!newId) return 0;
    if (!exportAs.empty()) {
        Tag tag;
        tag.code = TagExportAssets;
        tag.payload = {1, 0, static_cast<std::uint8_t>(newId), static_cast<std::uint8_t>(newId >> 8)};
        tag.payload.insert(tag.payload.end(), exportAs.begin(), exportAs.end());
        tag.payload.push_back(0);
        if (!target.AddDefinition(tag, beforeId)) {
            error = "cannot add the export name";
            return 0;
        }
    }
    return newId;
}

} // namespace HookCrashers::SWF::Edit
