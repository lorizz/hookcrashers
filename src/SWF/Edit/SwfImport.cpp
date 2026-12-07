#include "SwfImport.h"
#include "SwfRefs.h"

#include <fstream>
#include <iterator>
#include <cstdlib>
#include <functional>
#include <set>

namespace HookCrashers::SWF::Edit {
namespace {

bool IsDefinitionTag(std::uint16_t code) { return IsDefinition(code); }

const char* Unsupported(std::uint16_t code) {
    switch (code) {
    case 6: return "DefineBits (JPEG with shared tables): re-save the bitmap as lossless or JPEG with alpha";
    default: return nullptr;
    }
}

class Importer {
public:
    Importer(Movie& target, const Library& library, ImportMap& imported, std::string& error)
        : m_target(target), m_library(library), m_imported(imported), m_error(error) {}

    std::uint16_t Import(std::uint16_t id) {
        const auto known = m_imported.find(id);
        if (known != m_imported.end()) return known->second;
        const Tag* source = Definition(id);
        if (!source) return Fail("character " + std::to_string(id) + " is not defined in the library");
        if (const char* what = Unsupported(source->code)) return Fail(std::string("unsupported: ") + what);
        if (!m_active.insert(id).second) return Fail("character " + std::to_string(id) + " contains itself");

        // Dependencies first: they take the lower ids.
        Tag copy = *source;
        if (!RemapDependencies(copy)) return 0;
        m_active.erase(id);
        const std::uint16_t newId = m_target.AllocateId();
        if (!newId) return Fail("the movie has no free character ids");
        Put16(copy.payload, 0, newId);
        if (!m_target.AddDefinition(copy)) return Fail("cannot add the definition");
        m_imported[id] = newId;
        for (const Tag& tag : m_library.movie.tags) {
            if (!IsAttachment(tag.code) || tag.payload.size() < 2 || Get16(tag.payload, 0) != id) continue;
            Tag attached = tag;
            Put16(attached.payload, 0, newId);
            if (!m_target.AddDefinition(attached)) return Fail("cannot add a tag");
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
        std::string error;
        if (tag.code == TagDefineSprite) {
            for (Tag& child : tag.children) {
                if (IsDefinitionTag(child.code)) return Fail("definition inside a sprite") != 0;
                offsets.clear();
                if (!CharacterReferences(child, offsets, error)) return Fail(error) != 0;
                if (!RemapAll(child.payload, offsets)) return false;
            }
            return true;
        }
        if (!CharacterReferences(tag, offsets, error)) return Fail(error) != 0;
        return RemapAll(tag.payload, offsets);
    }

    Movie& m_target;
    const Library& m_library;
    ImportMap& m_imported;
    std::string& m_error;
    std::set<std::uint16_t> m_active; // being imported (cycle check)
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
    if (!length || !movie.Parse(data, length, error, 0)) {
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
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open " + path;
        return false;
    }
    const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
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
                           const std::string& exportAs, std::string& error) {
    error.clear();
    Importer importer(target, library, imported, error);
    const std::uint16_t newId = importer.Import(id);
    if (!newId) return 0;
    if (!exportAs.empty()) {
        Tag tag;
        tag.code = TagExportAssets;
        tag.payload = {1, 0, static_cast<std::uint8_t>(newId), static_cast<std::uint8_t>(newId >> 8)};
        tag.payload.insert(tag.payload.end(), exportAs.begin(), exportAs.end());
        tag.payload.push_back(0);
        if (!target.AddDefinition(tag)) {
            error = "cannot add the export name";
            return 0;
        }
    }
    return newId;
}

} // namespace HookCrashers::SWF::Edit
