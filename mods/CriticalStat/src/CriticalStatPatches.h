#pragma once

// Critical Stat: every patch of the mod, written against a "movie" object with
// the interface of HookCrashers::Movie (SDK). The mod passes the SDK wrapper;
// tests/CriticalStatTests.cpp passes an adapter over the editor and the
// game's real movies.
//
// Rules (the values live in f_HCCrit / f_HCStatPoints below):
//   - fifth stat "critical", 0..25 points, saved in the character record
//     (character field "critical", 1 byte, after "agility");
//   - crit chance = 1.6% per point (25 points = 40%), melee hits of players;
//   - crit damage = x2, +12.5% every 3 points = x3 at 24;
//   - the vanilla weapon crit (1/weapon_critical, x4) is removed;
//   - skill points: +2 per level up to 24, then +1 up to 99: 125 = 5 x 25.
#include "HookCrashersMovieTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace CriticalStat {

constexpr int kMaxPoints = 125;

// ---------------------------------------------------------------- main.swf

// Helper functions, appended to the block that defines f_Damage.
inline const char* kMainHelpers = R"(
// f_HCCrit(attacker): damage multiplier, 1 = no critical hit.
DefineFunction2 f_HCCrit(p@r1) regs=3 flags=0x2A
    Push r1, 'critical'
    GetMember
    StoreRegister r2
    Pop
    Push r2, 0
    Greater
    If roll
    Push 1
    Return
roll:
    Push 1000
    RandomNumber
    Push r2, 16
    Multiply
    Less2
    If crit
    Push 1
    Return
crit:
    Push r2, 3
    Divide
    Push 1, 'Math'
    GetVariable
    Push 'floor'
    CallMethod
    Push 0.125
    Multiply
    Push 2
    Add2
    Return
EndFunction

// f_HCStatPoints(player): skill points earned at the player's level.
DefineFunction2 f_HCStatPoints(p@r1) regs=3 flags=0x2A
    Push r1, 'level'
    GetMember
    StoreRegister r2
    Pop
    Push r2, 24
    Greater
    If late
    Push r2, 2
    Multiply
    Push 2
    Add2
    Return
late:
    Push r2, 26
    Add2
    StoreRegister r2
    Pop
    Push r2, 125
    Greater
    Not
    If ok
    Push 125
    Return
ok:
    Push r2
    Return
EndFunction

// f_HCStatsSpent(player): points in the five stats (capped).
DefineFunction2 f_HCStatsSpent(p@r1) regs=3 flags=0x2A
    Push r1, 'strength'
    GetMember
    Push r1, 'defense'
    GetMember
    Add2
    Push r1, 'magic'
    GetMember
    Add2
    Push r1, 'agility'
    GetMember
    Add2
    StoreRegister r2
    Pop
    Push r1, 'critical'
    GetMember
    Push 0
    Greater
    Not
    If spent_total
    Push r2, r1, 'critical'
    GetMember
    Add2
    StoreRegister r2
    Pop
spent_total:
    Push r2, 125
    Greater
    Not
    If spent_ok
    Push 125
    Return
spent_ok:
    Push r2
    Return
EndFunction
)";

// f_Damage: the weapon crit test (r13 = critical, r12 = damage) becomes ours.
inline const char* kVanillaCrit = R"(
Push r3, 'hitby'
GetMember
Push 'weapon_critical'
GetMember
Push 0
Greater
Not
If
Push r3, 'hitby'
GetMember
Push 'weapon_critical'
GetMember
RandomNumber
Push 0
Equals2
Not
If
Push true
StoreRegister r13
Pop
Push r12, 4
Multiply
StoreRegister r12
Pop
)";
inline const char* kOurCrit = R"(
Push r3, 'hitby'
GetMember
Push 1, 'f_HCCrit'
CallFunction
StoreRegister r13
Pop
Push r12, r13
Multiply
StoreRegister r12
Pop
Push r13, 1
Greater
StoreRegister r13
Pop
)";

// f_LoadCharacterData: read the stat after agility, recompute free points.
inline const char* kLoadAgility = R"(
Push r2, 'agility', r4, 1, 'ReadStorage'
CallFunction
SetMember
)";
inline const char* kLoadCritical = R"(
Push r2, 'critical', 'critical', r4, 2, 'ReadStorage'
CallFunction
SetMember
)";
inline const char* kPointsStart = R"(
Push r2, 'level'
GetMember
Push 20
Greater
Not
If
Push 42, r2, 'level'
)";
inline const char* kPointsEnd = "Push r2, 'xpgained', r9, r10";
inline const char* kPoints = R"(
Push r2, 1, 'f_HCStatPoints'
CallFunction
StoreRegister r9
Pop
Push r2, 1, 'f_HCStatsSpent'
CallFunction
StoreRegister r10
Pop
)";

// f_FlushSaveData: write it after agility (named WriteStorage: no stream move).
inline const char* kSaveAgility = R"(
Push r2, 'agility'
GetMember
Push r3, 2, 'WriteStorage'
CallFunction
Pop
)";
inline const char* kSaveCritical = R"(
Push r2, 'critical'
GetMember
Push 'critical', r3, 3, 'WriteStorage'
CallFunction
Pop
)";

// f_Exp: +2 points per level up to 24 (was 20), +1 up to 99 (was 78).
inline const char* kExpLevel20 = R"(
Push r2, 'level'
GetMember
Push 20
Greater
Op70
Not
If
Push r2, 'xpgained', r2, 'xpgained'
)";
inline const char* kExpLevel79 = R"(
Push r2, 'level'
GetMember
Push 79
Less2
Not
If
Push r2, 'xpgained', r2, 'xpgained'
)";

template <class M>
bool Check(M& movie, bool ok, const char* step) {
    if (!ok) movie.Fail(step);
    return ok;
}

template <class M>
bool PatchMain(M& m) {
    return Check(m, m.Append("f_Damage", kMainHelpers), "helpers") &&
           Check(m, m.Replace("f_Damage", kVanillaCrit, 0, 0, -1, kOurCrit), "f_Damage crit") &&
           Check(m, m.Insert("f_LoadCharacterData", kLoadAgility, 0, 3, kLoadCritical), "load") &&
           Check(m, m.ReplaceBetween("f_LoadCharacterData", kPointsStart, 0, kPointsEnd, kPoints), "points") &&
           Check(m, m.Insert("f_FlushSaveData", kSaveAgility, 0, 5, kSaveCritical), "save") &&
           Check(m, m.Replace("f_Exp", kExpLevel20, 0, 2, 1, "Push 24"), "f_Exp level 24") &&
           Check(m, m.Replace("f_Exp", kExpLevel79, 0, 2, 1, "Push 100"), "f_Exp level 99") &&
           // The kid copies the stats from the HUD player and back.
           Check(m, m.Insert("f_SpawnPlayer", "Push r2, 'agility', r3, 'agility'\nGetMember\nSetMember", 0, 3,
                             "Push r2, 'critical', r3, 'critical'\nGetMember\nSetMember"), "spawn copy") &&
           Check(m, m.Insert("f_SavePlayerInfoToHudForLevelChange", "Push r1, 'agility', r2, 'agility'\nGetMember\nSetMember",
                             0, 3, "Push r1, 'critical', r2, 'critical'\nGetMember\nSetMember"), "level change copy") &&
           Check(m, m.Insert("f_ResetPlayerInfoAndStats", "Push r1, 'agility', 1\nSetMember", 0, 2,
                             "Push r1, 'critical', 0\nSetMember"), "reset");
}

// ------------------------------------------------------------ map_new.swf

inline const char* kMapHelpers = R"(
// f_HCStat(v): v when it is a positive number, else 0.
DefineFunction2 f_HCStat(v@r1) regs=2 flags=0x2A
    Push r1, 0
    Greater
    If ok
    Push 0
    Return
ok:
    Push r1
    Return
EndFunction
)";

inline const char* kInitAgilityOld = R"(
Push r2, 'agility'
GetMember
Push 'oldstat', r2, 'player'
GetMember
Push 'agility'
GetMember
SetMember
)";
inline const char* kInitCriticalOld = R"(
Push r2, 'critical'
GetMember
Push 'oldstat', r2, 'player'
GetMember
Push 'critical'
GetMember
Push 1, 'f_HCStat'
CallFunction
SetMember
)";
inline const char* kInitStat4 = "Push r2, 'stat4', r2, 'agility'\nGetMember\nSetMember";
inline const char* kInitStat5 = "Push r2, 'stat5', r2, 'critical'\nGetMember\nSetMember";
inline const char* kInitLoop = "Push r12, 4\nGreater\nOp70\nNot\nIf";

inline const char* kConfirmAgility = R"(
Push r2, 'player'
GetMember
Push 'agility', r2, 'stat4'
GetMember
Push 'oldstat'
GetMember
Push r2, 'stat4'
GetMember
Push 'newstat'
GetMember
Add2
SetMember
)";
inline const char* kConfirmCritical = R"(
Push r2, 'player'
GetMember
Push 'critical', r2, 'stat5'
GetMember
Push 'oldstat'
GetMember
Push r2, 'stat5'
GetMember
Push 'newstat'
GetMember
Add2
SetMember
)";
inline const char* kWrapUp = "Push r2, 'pos', 4\nSetMember";
inline const char* kWrapDown = "Push r2, 'pos'\nGetMember\nPush 4\nGreater\nNot\nIf\nPush r2, 'pos', 1";
inline const char* kHighlightMove = "Push r2, 'highlight'\nGetMember\nPush '_y', r2, 'stat', r2, 'pos'";
inline const char* kCriticalTexts = R"(
Push r2, 'pos'
GetMember
Push 5
Equals2
Not
If done
Push r2, 'highlight'
GetMember
Push 'text1'
GetMember
Push 'ntext', 'critical_stat.title', 1, 'GetLocalization'
CallFunction
SetMember
Push r2, 'highlight'
GetMember
Push 'text2'
GetMember
Push 'ntext', 'critical_stat.description', 1, 'GetLocalization'
CallFunction
SetMember
done:
)";

template <class M>
bool PatchStatScreenCode(M& m) {
    return Check(m, m.Append("f_InitStatScreen", kMapHelpers), "map helpers") &&
           Check(m, m.Insert("f_InitStatScreen", kInitAgilityOld, 0, 7, kInitCriticalOld), "init oldstat") &&
           Check(m, m.Insert("f_InitStatScreen", kInitStat4, 0, 3, kInitStat5), "init stat5") &&
           Check(m, m.Replace("f_InitStatScreen", kInitLoop, 0, 0, 1, "Push r12, 5"), "init loop") &&
           Check(m, m.Insert("f_StatScreen", kConfirmAgility, 0, 12, kConfirmCritical), "confirm") &&
           Check(m, m.Replace("f_StatScreen", kWrapUp, 0, 0, 1, "Push r2, 'pos', 5"), "wrap up") &&
           Check(m, m.Replace("f_StatScreen", kWrapDown, 0, 2, 1, "Push 5"), "wrap down") &&
           // Both highlight moves (up, down); the second index shifts after the first insert.
           Check(m, m.Insert("f_StatScreen", kHighlightMove, 1, 0, kCriticalTexts), "texts up") &&
           Check(m, m.Insert("f_StatScreen", kHighlightMove, 2, 0, kCriticalTexts), "texts down");
}

// Layout: five rows where there were four, a new row with red particle
// markers on every second segment and the weapons' critical skull icon.
struct Layout {
    double firstRowY = -150, rowSpacing = 77;
};

// Graphics: mods/CriticalStat/graphics/critical_stat.swf (editable in JPEXS or Animate).
inline const char* kGraphics = "critical_stat.swf";

// The magic row shows particle markers (a sparkle shape and a glow sprite)
// over some of its segments. Copies the first group of them, in row
// coordinates, onto every second segment of `critRow`, tinted red.
template <class M>
bool AddCriticalMarkers(M& m, std::uint16_t screen, double magicY, const HookCrashersMatrix& magicRow, std::uint16_t critRow) {
    std::vector<HookCrashersPlacement> markers;
    const int count = m.PlacementCount(screen);
    for (int i = 0; i < count; ++i) {
        HookCrashersPlacement p;
        if (!m.GetPlacement(screen, i, p) || !p.hasMatrix || p.name[0] || !p.characterId) continue;
        if (std::fabs(p.matrix.translateY - magicY) > 20 || p.matrix.translateX < magicRow.translateX - 120) continue;
        markers.push_back(p);
    }
    if (!Check(m, !markers.empty(), "magic markers")) return false;
    double first = markers[0].matrix.translateX;
    for (const auto& p : markers) first = (std::min)(first, p.matrix.translateX);
    std::vector<HookCrashersPlacement> group;
    for (auto p : markers) {
        if (p.matrix.translateX > first + 6) continue;
        // Screen -> row coordinates (the rows are not rotated).
        p.matrix.translateX = (p.matrix.translateX - magicRow.translateX) / magicRow.scaleX;
        p.matrix.translateY = (p.matrix.translateY - magicRow.translateY) / magicRow.scaleY;
        p.matrix.scaleX /= magicRow.scaleX;
        p.matrix.scaleY /= magicRow.scaleY;
        group.push_back(p);
    }
    // The segment the group sits on.
    HookCrashersPlacement anchor;
    double best = 1e9;
    for (int i = 0, n = m.PlacementCount(critRow); i < n; ++i) {
        HookCrashersPlacement s;
        if (!m.GetPlacement(critRow, i, s) || s.name[0] != 's' || !s.hasMatrix) continue;
        const double d = std::fabs(s.matrix.translateX - group[0].matrix.translateX);
        if (d < best) best = d, anchor = s;
    }
    if (!Check(m, best < 10, "marker segment")) return false;
    for (int point = 2; point <= 24; point += 2) {
        char segment[8];
        std::snprintf(segment, sizeof(segment), "s%d", point);
        HookCrashersPlacement s;
        if (!Check(m, m.FindPlacement(critRow, segment, s) >= 0 && s.hasMatrix, "segment")) return false;
        for (HookCrashersPlacement p : group) {
            p.depth = 0;
            p.move = 0;
            p.matrix.translateX += s.matrix.translateX - anchor.matrix.translateX;
            // Red instead of the magic tint (white art -> 255, 64, 64); alpha kept.
            p.hasColorTransform = 1;
            const double rgb[3] = {1, 0.25, 0.25};
            for (int c = 0; c < 3; ++c) {
                p.colorTransform.multiply[c] = rgb[c];
                p.colorTransform.add[c] = 0;
            }
            if (!Check(m, m.AddPlacement(critRow, 1, p) != 0, "marker")) return false;
        }
    }
    return true;
}

template <class M>
bool PatchStatScreenLayout(M& m, const Layout& layout = {}) {
    const char* rows[] = {"strength", "magic", "defense", "agility"};
    const char* names[] = {"strength", "magic", "defense", "agility", "highlight"};
    const std::uint16_t screen = m.FindSprite(names, 5);
    if (!Check(m, screen != 0, "stat screen sprite")) return false;

    HookCrashersPlacement row[4];
    double oldY[4];
    for (int i = 0; i < 4; ++i) {
        if (!Check(m, m.FindPlacement(screen, rows[i], row[i]) >= 0 && row[i].hasMatrix, rows[i])) return false;
        oldY[i] = row[i].matrix.translateY;
    }
    const double oldSpacing = (oldY[3] - oldY[0]) / 3;
    const double scale = layout.rowSpacing / oldSpacing;
    const double rowX = row[3].matrix.translateX;

    // Move every row element (rows, icons, magic markers): x between the
    // stat icons and the right edge of the rows, near a row's y.
    const int count = m.PlacementCount(screen);
    for (int i = 0; i < count; ++i) {
        HookCrashersPlacement p;
        if (!m.GetPlacement(screen, i, p) || !p.hasMatrix || std::strcmp(p.name, "highlight") == 0) continue;
        const double x = p.matrix.translateX, y = p.matrix.translateY;
        if (x < rowX - 220 || x > rowX + 200) continue;
        int nearest = -1;
        for (int r = 0; r < 4; ++r) {
            if (std::fabs(y - oldY[r]) < oldSpacing / 2 && (nearest < 0 || std::fabs(y - oldY[r]) < std::fabs(y - oldY[nearest]))) nearest = r;
        }
        if (nearest < 0) continue;
        HookCrashersMatrix matrix = p.matrix;
        matrix.translateY = layout.firstRowY + nearest * layout.rowSpacing + (y - oldY[nearest]) * scale;
        if (std::strcmp(p.name, rows[nearest]) != 0) {
            // Icons and markers shrink with the spacing; the rows keep their size.
            matrix.scaleX *= scale;
            matrix.scaleY *= scale;
            matrix.translateX = x;
        }
        if (!Check(m, m.SetPlacementMatrix(screen, i, matrix), "move")) return false;
    }
    HookCrashersPlacement highlight;
    const int highlightIndex = m.FindPlacement(screen, "highlight", highlight);
    if (!Check(m, highlightIndex >= 0, "highlight")) return false;
    highlight.matrix.scaleY *= scale;
    highlight.matrix.translateY = layout.firstRowY;
    if (!Check(m, m.SetPlacementMatrix(screen, highlightIndex, highlight.matrix), "highlight scale")) return false;

    // The critical row: a copy of the row sprite with the magic row's
    // particle markers, tinted red, on every second segment.
    const std::uint16_t rowSprite = row[3].characterId;
    const std::uint16_t critRow = m.CloneSprite(rowSprite);
    if (!Check(m, critRow != 0, "row clone")) return false;
    HookCrashersPlacement magic;
    if (!Check(m, m.FindPlacement(screen, "magic", magic) >= 0, "magic row")) return false;
    if (!AddCriticalMarkers(m, screen, magic.matrix.translateY, magic.matrix, critRow)) return false;

    const std::uint16_t iconShape = m.Import(kGraphics, "CritIcon");
    if (!Check(m, iconShape != 0, "icon graphic")) return false;

    const double y = layout.firstRowY + 4 * layout.rowSpacing;
    HookCrashersPlacement critical;
    critical.characterId = critRow;
    critical.hasMatrix = 1;
    critical.matrix = row[3].matrix;
    critical.matrix.translateY = y;
    std::memcpy(critical.name, "critical", sizeof("critical"));
    const std::uint16_t rowDepth = m.AddPlacement(screen, 1, critical);
    HookCrashersPlacement iconPlacement;
    iconPlacement.characterId = iconShape;
    iconPlacement.hasMatrix = 1;
    iconPlacement.matrix.scaleX = iconPlacement.matrix.scaleY = 0.92 * scale;
    iconPlacement.matrix.translateX = rowX - 150;
    iconPlacement.matrix.translateY = y;
    const std::uint16_t iconDepth = m.AddPlacement(screen, 1, iconPlacement);
    if (!Check(m, rowDepth && iconDepth, "critical row")) return false;
    // Frame 2 ("blank") removes every object of the screen.
    if (m.FrameCount(screen) >= 2) {
        if (!Check(m, m.RemoveAtFrame(screen, 2, rowDepth) && m.RemoveAtFrame(screen, 2, iconDepth), "blank frame")) return false;
    }
    return true;
}

template <class M>
bool PatchMap(M& m) {
    return PatchStatScreenCode(m) && PatchStatScreenLayout(m);
}

} // namespace CriticalStat
