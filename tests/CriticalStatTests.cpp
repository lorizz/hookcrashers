// clang++ -std=c++17 -Wall -Isrc -Isdk/include -Imods/CriticalStat/src tests/CriticalStatTests.cpp src/SWF/Edit/*.cpp
// Needs HC_TEST_SWF_DIR=<folder with movie_main.cok6.swf and movie_map_new.cok6.swf> (never in CI).
#include "CriticalStatPatches.h"
#include "SWF/Edit/MovieOps.h"
#include "SWF/Edit/SwfImport.h"
#include "SWF/Edit/SwfRefs.h"

#include <map>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

using namespace HookCrashers::SWF;
using Bytes = std::vector<std::uint8_t>;

namespace {
// The engine needs top-level definitions in ascending id order.
bool AscendingIds(const Edit::Movie& movie) {
    int last = 0;
    for (const Edit::Tag& tag : movie.tags) {
        if (!Edit::IsDefinition(tag.code) || tag.payload.size() < 2) continue;
        const int id = tag.payload[0] | (tag.payload[1] << 8);
        if (id <= last) return false;
        last = id;
    }
    return true;
}

// Index of the top-level tag defining `id` and the root frame it is in.
int DefinitionIndex(const Edit::Movie& movie, std::uint16_t id, int* frame = nullptr) {
    int frames = 1;
    for (std::size_t i = 0; i < movie.tags.size(); ++i) {
        const Edit::Tag& tag = movie.tags[i];
        if (tag.code == Edit::TagShowFrame) ++frames;
        if (Edit::IsDefinition(tag.code) && tag.payload.size() >= 2 && (tag.payload[0] | (tag.payload[1] << 8)) == id) {
            if (frame) *frame = frames;
            return static_cast<int>(i);
        }
    }
    return -1;
}
}

namespace {
int g_checks = 0;
void Check(bool good, const std::string& message) {
    ++g_checks;
    if (!good) {
        std::printf("FAIL %s\n", message.c_str());
        std::exit(1);
    }
}

// Same behaviour as the Movie API exports (src/SWF/MoviePatches.cpp).
struct EditMovie {
    Edit::Movie movie;
    std::string error, failedStep;

    void Fail(const char* step) { failedStep = std::string(step) + ": " + error; }
    bool Insert(const char* f, const char* p, int o, int off, const char* c) { return Edit::InsertCode(movie, f, p, o, off, c, error); }
    bool Replace(const char* f, const char* p, int o, int off, int n, const char* c) {
        return Edit::ReplaceCode(movie, f, p, o, off, n, c, error);
    }
    bool ReplaceBetween(const char* f, const char* a, int o, const char* b, const char* c) {
        return Edit::ReplaceBetween(movie, f, a, o, b, c, error);
    }
    bool Append(const char* f, const char* c) { return Edit::AppendCode(movie, f, c, error); }
    std::uint16_t FindSprite(const char* const* names, int count) {
        return movie.FindSpriteWithInstances(std::vector<std::string>(names, names + count));
    }
    static void Convert(const Edit::Placement& p, HookCrashersPlacement& out) {
        out = HookCrashersPlacement {};
        out.depth = p.depth;
        out.characterId = p.characterId;
        out.hasMatrix = p.hasMatrix;
        out.move = p.flags & 1;
        out.matrix = {p.matrix.scaleX, p.matrix.scaleY, p.matrix.rotate0, p.matrix.rotate1, p.matrix.translateX, p.matrix.translateY};
        std::snprintf(out.name, sizeof(out.name), "%s", p.name.c_str());
        out.hasColorTransform = p.hasColorTransform;
        for (int i = 0; i < 4; ++i) {
            out.colorTransform.multiply[i] = p.colorTransform.multiply[i] / 256.0;
            out.colorTransform.add[i] = p.colorTransform.add[i];
        }
    }
    static Edit::Matrix Convert(const HookCrashersMatrix& m) {
        Edit::Matrix out;
        out.scaleX = m.scaleX; out.scaleY = m.scaleY; out.rotate0 = m.rotate0; out.rotate1 = m.rotate1;
        out.translateX = m.translateX; out.translateY = m.translateY;
        return out;
    }
    int PlacementCount(std::uint16_t s) { return movie.PlacementCount(s); }
    bool GetPlacement(std::uint16_t s, int i, HookCrashersPlacement& out) {
        Edit::Placement p;
        if (!movie.PlacementAt(s, i, p)) return false;
        Convert(p, out);
        return true;
    }
    int FindPlacement(std::uint16_t s, const char* name, HookCrashersPlacement& out) {
        for (int i = 0, n = movie.PlacementCount(s); i < n; ++i) {
            Edit::Placement p;
            if (movie.PlacementAt(s, i, p) && p.name == name) { Convert(p, out); return i; }
        }
        return -1;
    }
    bool SetPlacementMatrix(std::uint16_t s, int i, const HookCrashersMatrix& m) { return movie.SetPlacementMatrixAt(s, i, Convert(m)); }
    bool SetPlacementName(std::uint16_t s, int i, const char* name) { return movie.SetPlacementNameAt(s, i, name); }
    int PlacementFrame(std::uint16_t s, int i) { return movie.PlacementFrameAt(s, i); }
    bool SetPlacementCharacter(std::uint16_t s, int i, std::uint16_t id) { return movie.SetPlacementCharacterAt(s, i, id); }
    std::uint16_t AddPlacement(std::uint16_t s, int frame, const HookCrashersPlacement& in) {
        Edit::Placement p;
        p.depth = in.depth ? in.depth : movie.FreeDepth(s);
        p.characterId = in.characterId;
        p.hasMatrix = in.hasMatrix;
        p.matrix = Convert(in.matrix);
        p.hasColorTransform = in.hasColorTransform;
        for (int i = 0; i < 4; ++i) {
            p.colorTransform.multiply[i] = static_cast<std::int32_t>(std::lround(in.colorTransform.multiply[i] * 256));
            p.colorTransform.add[i] = static_cast<std::int32_t>(std::lround(in.colorTransform.add[i]));
        }
        p.name = in.name;
        return movie.AddPlacement(s, frame, p) ? p.depth : 0;
    }
    bool RemoveAtFrame(std::uint16_t s, int frame, std::uint16_t depth) { return movie.AddRemoval(s, frame, depth); }
    int FrameCount(std::uint16_t s) { return movie.FrameCount(s); }
    std::uint16_t CreateSprite(int frames) { return movie.CreateSprite(frames); }
    bool AddFrames(std::uint16_t s, int count) { return movie.AddFrames(s, count); }
    std::uint16_t CloneSprite(std::uint16_t id) { return movie.CloneSprite(id); }
    std::uint16_t AddShape(const HookCrashersPolygon* polygons, int count) {
        std::vector<Edit::Polygon> list;
        for (int i = 0; i < count; ++i) {
            Edit::Polygon p;
            p.rgba = polygons[i].rgba;
            p.points.assign(polygons[i].points, polygons[i].points + polygons[i].pointCount * 2);
            list.push_back(p);
        }
        return Edit::AddShape(movie, list);
    }
    std::map<std::string, Edit::Library> libraries;
    std::map<std::string, Edit::ImportMap> imported;
    std::uint16_t Import(const char* file, const char* symbol, const char* exportAs = nullptr) {
        auto it = libraries.find(file);
        if (it == libraries.end()) {
            Edit::Library library;
            if (!library.LoadFile(std::string("mods/CriticalStat/graphics/") + file, error)) return 0;
            it = libraries.emplace(file, std::move(library)).first;
        }
        const std::uint16_t id = it->second.Find(symbol);
        if (!id) { error = std::string("no symbol ") + symbol; return 0; }
        return Edit::ImportSymbol(movie, it->second, id, imported[file], exportAs ? exportAs : "", error);
    }
};

Bytes ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}

std::string Text(Edit::Movie& movie, const char* function) {
    std::string error, all;
    for (const std::string& line : Edit::FunctionText(movie, function, error)) all += line + "\n";
    return all;
}

// Reloads the serialized movie and checks every action block decodes.
Edit::Movie Reload(EditMovie& m, const char* name) {
    const Bytes bytes = m.movie.Serialize();
    Edit::Movie again;
    std::string error;
    Check(again.Parse(bytes.data(), bytes.size(), error, 0), std::string(name) + " re-parses: " + error);
    again.EditCode([](As2::Code&, bool&) { return false; }, error);
    Check(again.UndecodableBlocks() == 0, std::string(name) + " every block decodes: " + again.LastDecodeError());
    return again;
}
} // namespace

int main() {
    const char* dir = std::getenv("HC_TEST_SWF_DIR");
    if (!dir) {
        std::printf("SKIP critical stat (HC_TEST_SWF_DIR not set)\n");
        return 0;
    }
    {
        EditMovie m;
        const Bytes raw = ReadFile(std::string(dir) + "/movie_main.cok6.swf");
        std::string error;
        Check(m.movie.Parse(raw.data(), raw.size(), error, 0), "main parses");
        const bool ok = CriticalStat::PatchMain(m);
        if (!ok) std::printf("main step failed: %s\n", m.failedStep.c_str());
        Check(ok, "main patched");
        Check(Edit::FinalizeDefinitions(m.movie, error), "main finalized: " + error);
        Edit::Movie again = Reload(m, "main");
        Check(AscendingIds(again), "main keeps ascending ids");
        const std::string damage = Text(again, "f_Damage");
        Check(damage.find("'weapon_critical'") == std::string::npos, "vanilla crit gone");
        Check(damage.find("Push 1, 'f_HCCrit'") != std::string::npos, "f_HCCrit called");
        Check(!Text(again, "f_HCCrit").empty() && !Text(again, "f_HCStatPoints").empty(), "helpers defined");
        const std::string load = Text(again, "f_LoadCharacterData");
        Check(load.find("'critical', 'critical', r4, 2, 'ReadStorage'") != std::string::npos, "critical loaded");
        Check(load.find("'f_HCAtLeast1'") != std::string::npos, "critical loads as at least 1");
        Check(Text(again, "f_ResetPlayerInfoAndStats").find("Push r1, 'critical', 1") != std::string::npos, "critical starts at 1");
        Check(load.find("Push 42") == std::string::npos && load.find("'f_HCStatsSpent'") != std::string::npos, "points recomputed");
        Check(Text(again, "f_FlushSaveData").find("Push 'critical', r3, 3, 'WriteStorage'") != std::string::npos, "critical saved");
        const std::string exp = Text(again, "f_Exp");
        Check(exp.find("Push 23") != std::string::npos && exp.find("Push 100") != std::string::npos &&
              exp.find("Push 79") == std::string::npos, "level thresholds");
        std::printf("--- f_Damage (patched, around the crit)\n");
        const std::size_t at = damage.find("'f_HCCrit'");
        std::printf("%s\n", damage.substr(damage.rfind('\n', damage.rfind('\n', at - 200)), 900).c_str());
    }
    {
        EditMovie m;
        const Bytes raw = ReadFile(std::string(dir) + "/movie_map_new.cok6.swf");
        std::string error;
        Check(m.movie.Parse(raw.data(), raw.size(), error, 0), "map parses");
        const bool ok = CriticalStat::PatchMap(m);
        if (!ok) std::printf("map step failed: %s\n", m.failedStep.c_str());
        Check(ok, "map patched");
        Check(Edit::FinalizeDefinitions(m.movie, error), "map finalized: " + error);
        Edit::Movie again = Reload(m, "map_new");
        Check(AscendingIds(again), "map_new keeps ascending ids");
        // The engine reads texture tags (148) 32-byte aligned by address: the
        // patched movie must keep each one's alignment for any buffer address.
        std::vector<const Edit::Tag*> original;
        Edit::Movie pristine;
        Check(pristine.Parse(raw.data(), raw.size(), error, 0), "map re-parses");
        for (const Edit::Tag& t : pristine.tags) if (t.code == Edit::kAlignedTag) original.push_back(&t);
        Check(original.size() == 4, "map_new has 4 texture tags");
        for (std::size_t base : {0u, 5u, 16u, 31u}) {
            const Bytes out = m.movie.Serialize(base);
            Edit::Movie loaded;
            Check(loaded.Parse(out.data(), out.size(), error, static_cast<int>(base)), "aligned map parses");
            std::size_t n = 0;
            for (const Edit::Tag& t : loaded.tags) {
                if (t.code != Edit::kAlignedTag) continue;
                Check(n < original.size() && t.alignment == original[n]->alignment && t.payload == original[n]->payload,
                      "texture " + std::to_string(n) + " aligned at base " + std::to_string(base));
                ++n;
            }
            Check(n == original.size(), "all textures kept");
        }
        const std::string stat = Text(again, "f_StatScreen");
        Check(stat.find("'critical_stat.title'") != std::string::npos, "critical texts");
        Check(stat.find("Push r2, 'pos', 5") != std::string::npos, "wrap to 5");
        const char* names[] = {"strength", "magic", "defense", "agility", "critical"};
        const std::uint16_t screen = again.FindSpriteWithInstances({names, names + 5});
        Check(screen != 0, "screen has the critical row");
        // The new characters must be defined in the root frame that shows the
        // screen ("stats", frame 3), before the screen sprite that uses them.
        Edit::Placement p;
        Check(again.FindPlacement(screen, "critical", p), "critical placement");
        int screenFrame = 0, rowFrame = 0, iconFrame = 0;
        const int screenAt = DefinitionIndex(again, screen, &screenFrame);
        const int rowAt = DefinitionIndex(again, p.characterId, &rowFrame);
        Edit::Placement icon;
        Check(again.FindPlacement(screen, "hc_row5_0", icon), "critical icon named for the scroll");
        const int iconId = icon.characterId;
        // Every other row has named items (icons, magic markers) that scroll with it.
        for (const char* item : {"hc_row1_0", "hc_row2_0", "hc_row2_1", "hc_row3_0", "hc_row4_0"}) {
            Edit::Placement q;
            Check(again.FindPlacement(screen, item, q), std::string("row item ") + item);
        }
        Check(stat.find("'f_HCStatRows'") != std::string::npos, "scroll calls");
        {
            // The arrows: in the root, above the screen border, one per stat screen.
            int arrowSets = 0;
            for (int i = 0, n = again.PlacementCount(0); i < n; ++i) {
                Edit::Placement q;
                if (!again.PlacementAt(0, i, q) || q.name.rfind("hc_arrows_stats", 0) != 0) continue;
                ++arrowSets;
                std::printf("arrows %s depth=%u frame=%d x=%.2f\n", q.name.c_str(), q.depth, again.PlacementFrameAt(0, i), q.matrix.translateX);
                Edit::Placement down, up, dialog;
                Check(again.FindPlacement(q.characterId, "down", down) && again.FindPlacement(q.characterId, "up", up),
                      "arrow set has down and up");
                Check(again.FindPlacement(0, "areyousure", dialog) && q.depth < dialog.depth && q.depth > 1941,
                      "arrows above the border, below the dialog (" + std::to_string(q.depth) + ")");
            }
            Check(arrowSets == 6, "arrows for stats, stats2 and the four group screens (" + std::to_string(arrowSets) + ")");
            Check(Text(again, "f_HCStatArrows").find("'hc_arrows_'") != std::string::npos, "arrows helper");
        }
        for (const char* item : {"hc_row1_0", "hc_row3_0", "hc_row4_0", "hc_row5_0"}) {
            Edit::Placement q;
            Check(again.FindPlacement(screen, item, q) && again.FrameCount(q.characterId) >= 1,
                  std::string(item) + " is a sprite (code can move it)");
        }
        {
            Edit::Placement agility, frame;
            Check(again.FindPlacement(screen, "agility", agility) && again.FindPlacement(agility.characterId, "icon", frame) &&
                      again.FrameCount(frame.characterId) == 3,
                  "row frame has the red frame 3");
        }
        const std::string rows = Text(again, "f_HCStatRows");
        std::printf("--- f_HCStatRows\n%s", rows.c_str());
        const int iconAt = DefinitionIndex(again, static_cast<std::uint16_t>(iconId), &iconFrame);
        std::printf("screen id=%u frame %d, critical row id=%u frame %d, icon id=%d frame %d\n", screen, screenFrame,
                    p.characterId, rowFrame, iconId, iconFrame);
        Check(screenFrame == 3 && rowFrame == 3 && iconFrame == 3, "new characters in the stats frame");
        Check(rowAt >= 0 && rowAt < screenAt && iconAt >= 0 && iconAt < screenAt, "defined before the screen");
        for (const char* player : {"stats1", "stats2", "stats3", "stats4"}) {
            Edit::Placement s;
            Check(again.FindPlacement(0, player, s) && s.characterId == screen, std::string(player) + " uses the renumbered screen");
        }
        // The magic markers (sparkle + glow) on every second segment, tinted red.
        const Edit::Tag* row = again.FindSprite(p.characterId);
        Check(row != nullptr, "critical row sprite");
        int markers = 0;
        for (const Edit::Tag& child : row->children) {
            Edit::Placement g;
            if (child.code != Edit::TagPlaceObject2 || !Edit::ParsePlacement(child.payload, g) || !g.characterId) continue;
            if (!g.hasColorTransform) continue;
            ++markers;
            Check(g.colorTransform.multiply[1] < 100 && g.colorTransform.multiply[2] < 100, "red marker");
            Check(DefinitionIndex(again, g.characterId) < rowAt, "marker defined before the row");
        }
        Check(markers == 24, "24 markers in the critical row (" + std::to_string(markers) + ")");
        {
            // Red points: their own point sprite with a red border child; the AS drives it for stat 5 too.
            Edit::Placement crit, agility, magicRow, critPoint, point, border, critBorder;
            Check(again.FindPlacement(screen, "critical", crit) && again.FindPlacement(screen, "agility", agility) &&
                      again.FindPlacement(crit.characterId, "s25", critPoint) &&
                      again.FindPlacement(agility.characterId, "s25", point) &&
                      again.FindPlacement(point.characterId, "magic", border) &&
                      again.FindPlacement(critPoint.characterId, "magic", critBorder),
                  "point borders");
            Check(critPoint.characterId != point.characterId && critBorder.characterId != border.characterId &&
                      again.FrameCount(critBorder.characterId) == again.FrameCount(border.characterId),
                  "critical points have their own red border");
            Check(DefinitionIndex(again, critPoint.characterId) < rowAt, "red point defined before the row");
            // Without the "N: " line numbers.
            auto plain = [](const std::string& text) {
                std::string out;
                for (std::size_t at = 0; at < text.size();) {
                    std::size_t end = text.find('\n', at);
                    if (end == std::string::npos) end = text.size();
                    const std::size_t colon = text.find(": ", at);
                    const std::size_t from = colon < end ? colon + 2 : at;
                    out += text.substr(from, end - from) + "\n";
                    at = end + 1;
                }
                return out;
            };
            const std::string init = plain(Text(again, "f_InitStatScreen"));
            const std::string screenCode = plain(stat);
            std::size_t ors = 0;
            for (std::size_t at = 0; (at = init.find("Push r12, 5\nEquals2\nOr", at)) != std::string::npos; ++at) ++ors;
            Check(ors == 2, "init drives the critical borders (" + std::to_string(ors) + ")");
            Check(init.find("Push r12, 2\nEquals2\nNot") == std::string::npos, "no magic-only border left in init");
            std::size_t posOrs = 0;
            for (std::size_t at = 0; (at = screenCode.find("Push 5\nEquals2\nOr", at)) != std::string::npos; ++at) ++posOrs;
            Check(posOrs == 2, "blink drives the critical borders");
        }
        for (const char* n : names) {
            Check(again.FindPlacement(screen, n, p), n);
            std::printf("row %-9s y=%7.2f x=%7.2f scale=%.2f id=%u depth=%u\n", n, p.matrix.translateY, p.matrix.translateX,
                        p.matrix.scaleY, p.characterId, p.depth);
        }
        for (int i = 0; i < again.PlacementCount(screen); ++i) {
            again.PlacementAt(screen, i, p);
            if (p.hasMatrix && p.name.empty() && p.matrix.translateX > -120 && p.matrix.translateX < 310)
                std::printf("  item id=%u depth=%u x=%7.2f y=%7.2f s=%.2f\n", p.characterId, p.depth, p.matrix.translateX,
                            p.matrix.translateY, p.matrix.scaleY);
        }
    }
    std::printf("PASS critical stat (%d checks)\n", g_checks);
    return 0;
}
