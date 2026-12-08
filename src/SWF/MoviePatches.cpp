#include "MoviePatches.h"

#include "Edit/MovieOps.h"
#include "Edit/SwfImport.h"
#include "Edit/SwfMovie.h"
#include "Edit/SwfRefs.h"
#include "../Core/Logger.h"
#include "../Core/ModLoader.h"
#include "../../sdk/include/HookCrashersMovieTypes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

using HookCrashersMoviePatch = bool(__stdcall*)(HookCrashersMovie* movie, void* userData);

struct HookCrashersMovie {
    HookCrashers::SWF::Edit::Movie movie;
    std::string name;
    std::string error;
    std::string modDirectory;                                           // of the running patch
    std::map<std::string, HookCrashers::SWF::Edit::ImportMap> imported; // per library file
};

namespace HookCrashers::SWF::MoviePatches {
namespace {

struct Registration {
    std::string movie;
    HookCrashersMoviePatch patch = nullptr;
    void* userData = nullptr;
    std::string owner;
    std::string directory; // mod folder, for graphics/
    std::function<bool(Edit::Movie&, std::string&)> builtin; // instead of `patch`
};

std::mutex g_mutex;
std::vector<Registration> g_patches;

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool Fail(HookCrashersMovie* movie, const std::string& error) {
    if (movie) movie->error = error;
    return false;
}

Edit::Matrix ToMatrix(const HookCrashersMatrix& m) {
    Edit::Matrix out;
    out.scaleX = m.scaleX;
    out.scaleY = m.scaleY;
    out.rotate0 = m.rotate0;
    out.rotate1 = m.rotate1;
    out.translateX = m.translateX;
    out.translateY = m.translateY;
    return out;
}

Edit::ColorTransform ToColorTransform(const HookCrashersColorTransform& c) {
    Edit::ColorTransform out;
    for (int i = 0; i < 4; ++i) {
        out.multiply[i] = static_cast<std::int32_t>(std::lround(c.multiply[i] * 256.0));
        out.add[i] = static_cast<std::int32_t>(std::lround(c.add[i]));
    }
    return out;
}

void FromPlacement(const Edit::Placement& p, HookCrashersPlacement& out) {
    out = HookCrashersPlacement {};
    out.depth = p.depth;
    out.characterId = p.characterId;
    out.hasMatrix = p.hasMatrix ? 1 : 0;
    out.move = (p.flags & 0x01) ? 1 : 0;
    out.matrix.scaleX = p.matrix.scaleX;
    out.matrix.scaleY = p.matrix.scaleY;
    out.matrix.rotate0 = p.matrix.rotate0;
    out.matrix.rotate1 = p.matrix.rotate1;
    out.matrix.translateX = p.matrix.translateX;
    out.matrix.translateY = p.matrix.translateY;
    out.hasColorTransform = p.hasColorTransform ? 1 : 0;
    for (int i = 0; i < 4; ++i) {
        out.colorTransform.multiply[i] = p.colorTransform.multiply[i] / 256.0;
        out.colorTransform.add[i] = p.colorTransform.add[i];
    }
    const size_t length = (std::min)(p.name.size(), sizeof(out.name) - 1);
    std::memcpy(out.name, p.name.data(), length);
    out.name[length] = '\0';
}

} // namespace

void RegisterBuiltin(const std::string& movie, const std::string& owner,
                     std::function<bool(Edit::Movie&, std::string&)> edit) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::string name = MovieName(movie);
    for (const Registration& r : g_patches) {
        if (r.builtin && r.movie == name && r.owner == owner) return;
    }
    Registration r;
    r.movie = name;
    r.owner = owner;
    r.builtin = std::move(edit);
    g_patches.push_back(std::move(r));
}

bool HasPatches() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return !g_patches.empty();
}

std::string MovieName(const std::string& path) {
    std::string name = Lower(path);
    const std::size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    const std::size_t dot = name.find('.');
    if (dot != std::string::npos) name = name.substr(0, dot);
    return name;
}

bool Apply(SWFScene* scene, const std::string& path, std::vector<std::unique_ptr<std::vector<std::uint8_t>>>& owned) {
    if (!scene || !scene->swfBuffer) return false;
    const std::string name = MovieName(path);
    std::vector<Registration> patches;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const Registration& r : g_patches) {
            if (r.movie == name) patches.push_back(r);
        }
    }
    if (patches.empty()) return false;

    const std::size_t length = Edit::Movie::MeasureLength(scene->swfBuffer, 256u * 1024u * 1024u);
    HookCrashersMovie handle;
    handle.name = name;
    std::string error;
    if (!length || !handle.movie.Parse(scene->swfBuffer, length, error)) {
        Core::Logger::Error("Movie API: cannot parse movie '%s' (%s); %u patch(es) skipped", name.c_str(),
                            length ? error.c_str() : "unsupported buffer", static_cast<unsigned>(patches.size()));
        return false;
    }
    int applied = 0;
    for (const Registration& r : patches) {
        const Edit::Movie before = handle.movie;
        const auto importedBefore = handle.imported;
        handle.error.clear();
        handle.modDirectory = r.directory;
        bool ok = false;
        try {
            ok = r.builtin ? r.builtin(handle.movie, handle.error) : r.patch(&handle, r.userData);
        } catch (...) {
            handle.error = "exception in the patch callback";
        }
        if (ok) {
            ++applied;
            Core::Logger::Info("Movie API: patch of '%s' by %s applied", name.c_str(), r.owner.c_str());
        } else {
            handle.movie = before;
            handle.imported = importedBefore;
            Core::Logger::Error("Movie API: patch of '%s' by %s failed, its edits were discarded: %s", name.c_str(),
                                r.owner.c_str(), handle.error.empty() ? "callback returned false" : handle.error.c_str());
        }
    }
    if (!applied) return false;
    // New definitions go to the frame that uses them, ids in ascending order.
    if (!Edit::FinalizeDefinitions(handle.movie, error)) {
        Core::Logger::Error("Movie API: '%s' not patched, its new definitions could not be placed: %s", name.c_str(),
                            error.c_str());
        return false;
    }
    // The texture tags must keep their address alignment: serialize for the
    // address of the final buffer (padding adds at most 33 bytes per tag).
    std::size_t textures = 0;
    for (const Edit::Tag& tag : handle.movie.tags) textures += tag.code == Edit::kAlignedTag ? 1 : 0;
    std::vector<std::uint8_t> serialized = handle.movie.Serialize(0);
    auto buffer = std::make_unique<std::vector<std::uint8_t>>(serialized.size() + 64 * textures);
    serialized = handle.movie.Serialize(reinterpret_cast<std::uintptr_t>(buffer->data()) % 32);
    if (serialized.size() > buffer->size()) {
        Core::Logger::Error("Movie API: '%s' grew while aligning its textures; patches skipped", name.c_str());
        return false;
    }
    std::memcpy(buffer->data(), serialized.data(), serialized.size());
    buffer->resize(serialized.size()); // shrinking keeps the address
    scene->swfBuffer = buffer->data();
    owned.push_back(std::move(buffer));
    return true;
}

} // namespace HookCrashers::SWF::MoviePatches

namespace Ops = HookCrashers::SWF::Edit;
using HookCrashers::SWF::MoviePatches::Fail;

#pragma comment(linker, "/EXPORT:HookCrashers_RegisterMoviePatch=_HookCrashers_RegisterMoviePatch@12")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieName=_HookCrashers_MovieName@4")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieLastError=_HookCrashers_MovieLastError@4")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieInsertCode=_HookCrashers_MovieInsertCode@24")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieReplaceCode=_HookCrashers_MovieReplaceCode@28")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieReplaceBetween=_HookCrashers_MovieReplaceBetween@24")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieAppendCode=_HookCrashers_MovieAppendCode@12")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieLogFunction=_HookCrashers_MovieLogFunction@8")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieFindSprite=_HookCrashers_MovieFindSprite@12")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieCloneSprite=_HookCrashers_MovieCloneSprite@8")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieFrameCount=_HookCrashers_MovieFrameCount@8")
#pragma comment(linker, "/EXPORT:HookCrashers_MoviePlacementCount=_HookCrashers_MoviePlacementCount@8")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieGetPlacement=_HookCrashers_MovieGetPlacement@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieFindPlacement=_HookCrashers_MovieFindPlacement@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieSetPlacementMatrix=_HookCrashers_MovieSetPlacementMatrix@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieSetPlacementName=_HookCrashers_MovieSetPlacementName@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MoviePlacementFrame=_HookCrashers_MoviePlacementFrame@12")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieSetPlacementCharacter=_HookCrashers_MovieSetPlacementCharacter@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieAddPlacement=_HookCrashers_MovieAddPlacement@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieRemoveAtFrame=_HookCrashers_MovieRemoveAtFrame@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieAddShape=_HookCrashers_MovieAddShape@12")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieImport=_HookCrashers_MovieImport@16")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieCreateSprite=_HookCrashers_MovieCreateSprite@8")
#pragma comment(linker, "/EXPORT:HookCrashers_MovieAddFrames=_HookCrashers_MovieAddFrames@12")

extern "C" {

__declspec(dllexport) bool __stdcall HookCrashers_RegisterMoviePatch(const char* movie, HookCrashersMoviePatch patch, void* userData) {
    using namespace HookCrashers::SWF::MoviePatches;
    if (!movie || !*movie || !patch) return false;
    Registration r;
    r.movie = MovieName(movie);
    r.patch = patch;
    r.userData = userData;
    r.owner = HookCrashers::Core::ModLoader::CurrentModName();
    r.directory = HookCrashers::Core::ModLoader::CurrentNativeModDirectory();
    if (r.owner.empty()) r.owner = "<unknown mod>";
    HookCrashers::Core::Logger::Info("Movie API: %s registered a patch for '%s'", r.owner.c_str(), r.movie.c_str());
    std::lock_guard<std::mutex> lock(g_mutex);
    g_patches.push_back(std::move(r));
    return true;
}

__declspec(dllexport) const char* __stdcall HookCrashers_MovieName(HookCrashersMovie* movie) { return movie ? movie->name.c_str() : ""; }
__declspec(dllexport) const char* __stdcall HookCrashers_MovieLastError(HookCrashersMovie* movie) { return movie ? movie->error.c_str() : ""; }

__declspec(dllexport) bool __stdcall HookCrashers_MovieInsertCode(HookCrashersMovie* m, const char* function, const char* pattern, int occurrence,
                                            int offset, const char* code) {
    if (!m || !function || !code) return Fail(m, "missing argument");
    return Ops::InsertCode(m->movie, function, pattern ? pattern : "", occurrence, offset, code, m->error);
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieReplaceCode(HookCrashersMovie* m, const char* function, const char* pattern, int occurrence,
                                             int offset, int count, const char* code) {
    if (!m || !function || !pattern || !code) return Fail(m, "missing argument");
    return Ops::ReplaceCode(m->movie, function, pattern, occurrence, offset, count, code, m->error);
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieReplaceBetween(HookCrashersMovie* m, const char* function, const char* startPattern,
                                                int occurrence, const char* endPattern, const char* code) {
    if (!m || !function || !startPattern || !endPattern || !code) return Fail(m, "missing argument");
    return Ops::ReplaceBetween(m->movie, function, startPattern, occurrence, endPattern, code, m->error);
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieAppendCode(HookCrashersMovie* m, const char* besideFunction, const char* code) {
    if (!m || !besideFunction || !code) return Fail(m, "missing argument");
    return Ops::AppendCode(m->movie, besideFunction, code, m->error);
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieLogFunction(HookCrashersMovie* m, const char* function) {
    if (!m || !function) return Fail(m, "missing argument");
    const auto lines = Ops::FunctionText(m->movie, function, m->error);
    for (const std::string& line : lines) {
        HookCrashers::Core::Logger::Info("Movie API: %s %s| %s", m->name.c_str(), function, line.c_str());
    }
    return !lines.empty();
}

__declspec(dllexport) std::uint16_t __stdcall HookCrashers_MovieFindSprite(HookCrashersMovie* m, const char* const* names, int count) {
    if (!m || !names || count <= 0) return Fail(m, "missing argument"), 0;
    std::vector<std::string> list;
    for (int i = 0; i < count; ++i) list.push_back(names[i] ? names[i] : "");
    const std::uint16_t id = m->movie.FindSpriteWithInstances(list);
    if (!id) m->error = "no sprite places all the given instances";
    return id;
}

__declspec(dllexport) std::uint16_t __stdcall HookCrashers_MovieCloneSprite(HookCrashersMovie* m, std::uint16_t spriteId) {
    if (!m) return 0;
    const std::uint16_t id = m->movie.CloneSprite(spriteId);
    if (!id) m->error = "sprite " + std::to_string(spriteId) + " not found";
    return id;
}

__declspec(dllexport) int __stdcall HookCrashers_MovieFrameCount(HookCrashersMovie* m, std::uint16_t spriteId) {
    return m ? m->movie.FrameCount(spriteId) : -1;
}

__declspec(dllexport) int __stdcall HookCrashers_MoviePlacementCount(HookCrashersMovie* m, std::uint16_t spriteId) {
    return m ? m->movie.PlacementCount(spriteId) : -1;
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieGetPlacement(HookCrashersMovie* m, std::uint16_t spriteId, int index, HookCrashersPlacement* out) {
    if (!m || !out) return Fail(m, "missing argument");
    Ops::Placement p;
    if (!m->movie.PlacementAt(spriteId, index, p)) return Fail(m, "placement not found");
    HookCrashers::SWF::MoviePatches::FromPlacement(p, *out);
    return true;
}

__declspec(dllexport) int __stdcall HookCrashers_MovieFindPlacement(HookCrashersMovie* m, std::uint16_t spriteId, const char* name,
                                             HookCrashersPlacement* out) {
    if (!m || !name) return Fail(m, "missing argument"), -1;
    const int count = m->movie.PlacementCount(spriteId);
    for (int i = 0; i < count; ++i) {
        Ops::Placement p;
        if (m->movie.PlacementAt(spriteId, i, p) && p.name == name) {
            if (out) HookCrashers::SWF::MoviePatches::FromPlacement(p, *out);
            return i;
        }
    }
    m->error = std::string("instance '") + name + "' not found";
    return -1;
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieSetPlacementMatrix(HookCrashersMovie* m, std::uint16_t spriteId, int index,
                                                    const HookCrashersMatrix* matrix) {
    if (!m || !matrix) return Fail(m, "missing argument");
    return m->movie.SetPlacementMatrixAt(spriteId, index, HookCrashers::SWF::MoviePatches::ToMatrix(*matrix)) ||
           Fail(m, "placement not found");
}

__declspec(dllexport) int __stdcall HookCrashers_MoviePlacementFrame(HookCrashersMovie* m, std::uint16_t spriteId, int index) {
    if (!m) return 0;
    const int frame = m->movie.PlacementFrameAt(spriteId, index);
    if (!frame) Fail(m, "placement not found");
    return frame;
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieSetPlacementName(HookCrashersMovie* m, std::uint16_t spriteId, int index,
                                                  const char* name) {
    if (!m || !name || !*name) return Fail(m, "missing argument");
    return m->movie.SetPlacementNameAt(spriteId, index, name) || Fail(m, "placement not found");
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieSetPlacementCharacter(HookCrashersMovie* m, std::uint16_t spriteId, int index,
                                                       std::uint16_t characterId) {
    if (!m || !characterId) return Fail(m, "missing argument");
    return m->movie.SetPlacementCharacterAt(spriteId, index, characterId) || Fail(m, "placement not found");
}

__declspec(dllexport) std::uint16_t __stdcall HookCrashers_MovieAddPlacement(HookCrashersMovie* m, std::uint16_t spriteId, int frame,
                                                      const HookCrashersPlacement* placement) {
    if (!m || !placement) return Fail(m, "missing argument"), 0;
    Ops::Placement p;
    p.depth = placement->depth ? placement->depth : m->movie.FreeDepth(spriteId);
    p.characterId = placement->characterId;
    p.hasMatrix = placement->hasMatrix != 0;
    p.matrix = HookCrashers::SWF::MoviePatches::ToMatrix(placement->matrix);
    p.hasColorTransform = placement->hasColorTransform != 0;
    p.colorTransform = HookCrashers::SWF::MoviePatches::ToColorTransform(placement->colorTransform);
    p.name.assign(placement->name, strnlen(placement->name, sizeof(placement->name)));
    if (!m->movie.AddPlacement(spriteId, frame, p)) return Fail(m, "sprite or frame not found"), 0;
    return p.depth;
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieRemoveAtFrame(HookCrashersMovie* m, std::uint16_t spriteId, int frame, std::uint16_t depth) {
    if (!m) return false;
    return m->movie.AddRemoval(spriteId, frame, depth) || Fail(m, "sprite or frame not found");
}

__declspec(dllexport) std::uint16_t __stdcall HookCrashers_MovieAddShape(HookCrashersMovie* m, const HookCrashersPolygon* polygons, int count) {
    if (!m || !polygons || count <= 0) return Fail(m, "missing argument"), 0;
    std::vector<Ops::Polygon> list;
    for (int i = 0; i < count; ++i) {
        Ops::Polygon p;
        p.rgba = polygons[i].rgba;
        for (std::uint32_t k = 0; k < polygons[i].pointCount * 2 && polygons[i].points; ++k) p.points.push_back(polygons[i].points[k]);
        list.push_back(std::move(p));
    }
    const std::uint16_t id = Ops::AddShape(m->movie, list);
    if (!id) m->error = "could not add the shape";
    return id;
}

__declspec(dllexport) std::uint16_t __stdcall HookCrashers_MovieImport(HookCrashersMovie* m, const char* file, const char* symbol,
                                                const char* exportAs) {
    using HookCrashers::SWF::Edit::Library;
    if (!m) return 0;
    if (!file || !*file || !symbol || !*symbol) {
        Fail(m, "missing argument");
        return 0;
    }
    const std::string name = file;
    if (name.find("..") != std::string::npos || name.find(':') != std::string::npos || name[0] == '/' || name[0] == '\\') {
        Fail(m, "graphics file must be a path inside the mod's graphics folder: " + name);
        return 0;
    }
    if (m->modDirectory.empty()) {
        Fail(m, "only native mods registered during HookCrashersModInit can import graphics");
        return 0;
    }
    const std::string path = m->modDirectory + "\\graphics\\" + name;

    // Libraries are read once per game session.
    static std::mutex cacheMutex;
    static std::map<std::string, std::shared_ptr<Library>> cache;
    std::shared_ptr<Library> library;
    {
        std::lock_guard<std::mutex> lock(cacheMutex);
        auto it = cache.find(path);
        if (it == cache.end()) {
            auto loaded = std::make_shared<Library>();
            std::string error;
            if (!loaded->LoadFile(path, error)) {
                Fail(m, error);
                return 0;
            }
            it = cache.emplace(path, loaded).first;
        }
        library = it->second;
    }
    const std::uint16_t id = library->Find(symbol);
    if (!id) {
        std::string names;
        for (const std::string& n : library->Symbols()) names += (names.empty() ? "" : ", ") + n;
        Fail(m, std::string("symbol '") + symbol + "' not found in " + name + " (linkage names: " +
                    (names.empty() ? "none" : names) + "; use #<id> for unnamed symbols)");
        return 0;
    }
    const std::uint16_t newId = HookCrashers::SWF::Edit::ImportSymbol(m->movie, *library, id, m->imported[path],
                                                                      exportAs ? exportAs : "", m->error);
    if (!newId) m->error = name + " '" + symbol + "': " + m->error;
    return newId;
}

__declspec(dllexport) std::uint16_t __stdcall HookCrashers_MovieCreateSprite(HookCrashersMovie* m, int frames) {
    if (!m) return 0;
    const std::uint16_t id = m->movie.CreateSprite(frames);
    if (!id) Fail(m, "cannot create a sprite with " + std::to_string(frames) + " frame(s)");
    return id;
}

__declspec(dllexport) bool __stdcall HookCrashers_MovieAddFrames(HookCrashersMovie* m, std::uint16_t sprite, int count) {
    if (!m) return false;
    return m->movie.AddFrames(sprite, count) || Fail(m, "cannot add frames to sprite " + std::to_string(sprite));
}

} // extern "C"
