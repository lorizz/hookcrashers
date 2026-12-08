#pragma once

// Critical Stat: every patch of the mod, written against a "movie" object with
// the interface of HookCrashers::Movie (SDK). The mod passes the SDK wrapper;
// tests/CriticalStatTests.cpp passes an adapter over the editor and the
// game's real movies.
//
// Rules (the values live in f_HCCrit / f_HCStatPoints below):
//   - fifth stat "critical", 1..25 points like the other four (it starts at
//     1), saved in the character record (character field "critical", 1 byte,
//     after "agility"; 0 from older builds loads as 1);
//   - crit chance = 1.6% per point (25 points = 40%), melee hits of players;
//   - crit damage = x2, +12.5% every 3 points = x3 at 24;
//   - the vanilla weapon crit (1/weapon_critical, x4) is removed;
//   - skill points: 5 at level 1 (one per stat), +2 per level up to 23, then
//     +1 up to 99: 125 = 5 x 25.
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
    Push r2, 23
    Greater
    If late
    Push r2, 2
    Multiply
    Push 3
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

// f_HCAtLeast1(v): v when it is at least 1, else 1 (stats start at 1).
DefineFunction2 f_HCAtLeast1(v@r1) regs=2 flags=0x2A
    Push r1, 1
    Less2
    Not
    If at_least_1
    Push 1
    Return
at_least_1:
    Push r1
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
Push 1, 'f_HCAtLeast1'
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

// f_Exp: +2 points per level up to 23 (was 20), +1 up to 99 (was 78).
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
           Check(m, m.Replace("f_Exp", kExpLevel20, 0, 2, 1, "Push 23"), "f_Exp level 23") &&
           Check(m, m.Replace("f_Exp", kExpLevel79, 0, 2, 1, "Push 100"), "f_Exp level 99") &&
           // The kid copies the stats from the HUD player and back.
           Check(m, m.Insert("f_SpawnPlayer", "Push r2, 'agility', r3, 'agility'\nGetMember\nSetMember", 0, 3,
                             "Push r2, 'critical', r3, 'critical'\nGetMember\nSetMember"), "spawn copy") &&
           Check(m, m.Insert("f_SavePlayerInfoToHudForLevelChange", "Push r1, 'agility', r2, 'agility'\nGetMember\nSetMember",
                             0, 3, "Push r1, 'critical', r2, 'critical'\nGetMember\nSetMember"), "level change copy") &&
           Check(m, m.Insert("f_ResetPlayerInfoAndStats", "Push r1, 'agility', 1\nSetMember", 0, 2,
                             "Push r1, 'critical', 1\nSetMember"), "reset");
}

// ------------------------------------------------------------ map_new.swf

inline const char* kMapHelpers = R"(
// f_HCStat(v): v when it is at least 1, else 1 (stats start at 1).
DefineFunction2 f_HCStat(v@r1) regs=2 flags=0x2A
    Push r1, 1
    Less2
    Not
    If ok
    Push 1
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

inline const char* kBorderInit = "Push r12, 2\nEquals2\nNot\nIf";
inline const char* kBorderInitOr = "Equals2\nPush r12, 5\nEquals2\nOr";
inline const char* kBorderPos = "Push r2, 'pos'\nGetMember\nPush 2\nEquals2\nNot\nIf";
inline const char* kBorderPosOr = "Equals2\nPush r2, 'pos'\nGetMember\nPush 5\nEquals2\nOr";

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
           Check(m, m.Insert("f_StatScreen", kHighlightMove, 2, 0, kCriticalTexts), "texts down") &&
           // The points' border child: magic (2) and now critical (5).
           Check(m, m.Replace("f_InitStatScreen", kBorderInit, 1, 1, 1, kBorderInitOr), "border old") &&
           Check(m, m.Replace("f_InitStatScreen", kBorderInit, 1, 1, 1, kBorderInitOr), "border blank") &&
           Check(m, m.Replace("f_StatScreen", kBorderPos, 1, 3, 1, kBorderPosOr), "border blink") &&
           Check(m, m.Replace("f_StatScreen", kBorderPos, 1, 3, 1, kBorderPosOr), "border unblink");
}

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

// The screen keeps its four row slots: the rows are laid out as in the game
// with Critical as a fifth row below Agility, and the code shows four of them
// (1-4 or 2-5), scrolling when the cursor leaves the window.
//
// Every icon and marker of a row gets the name hc_row<r>_<k> so the code can
// move it with its row.
struct StatRows {
    double slotY[4] = {};   // y of the four visible rows
    double baseY[5] = {};   // y of each row as laid out
};

// f_HCStatMove(c, d, v): c._y = (its laid-out y) + d; c._visible = v.
// f_HCStatRow(z, r, d, v): the same for row r of screen z and its items.
inline const char* kScrollHelpers = R"(
// f_HCStatArrows(z, d): the scroll arrows of screen z (root clip
// 'hc_arrows_<screen name>', above the screen border): d 1 = down, 2 = up, 0 = none.
DefineFunction2 f_HCStatArrows(z@r1, d@r2) regs=4 flags=0x2A
    Push r1, '_parent'
    GetMember
    Push 'hc_arrows_', r1, '_name'
    GetMember
    Add2
    GetMember
    StoreRegister r3
    Pop
    Push r3, 'down'
    GetMember
    Push '_visible', r2, 1
    Equals2
    SetMember
    Push r3, 'up'
    GetMember
    Push '_visible', r2, 2
    Equals2
    SetMember
EndFunction
DefineFunction2 f_HCStatMove(c@r1, d@r2, v@r3) regs=4 flags=0x2A
    Push r1, 'hcy'
    GetMember
    Push undefined
    Equals2
    Not
    If has
    Push r1, 'hcy', r1, '_y'
    GetMember
    SetMember
has:
    Push r1, '_y', r1, 'hcy'
    GetMember
    Push r2
    Add2
    SetMember
    Push r1, '_visible', r3
    SetMember
EndFunction
DefineFunction2 f_HCStatRow(z@r1, r@r2, d@r3, v@r4) regs=7 flags=0x2A
    Push r4, r3, r1, 'stat', r2
    Add2
    GetMember
    Push 3, 'f_HCStatMove'
    CallFunction
    Pop
    Push 0
    StoreRegister r6
    Pop
next:
    Push r1, 'hc_row', r2
    Add2
    Push '_'
    Add2
    Push r6
    Add2
    GetMember
    StoreRegister r5
    Pop
    Push r5, undefined
    Equals2
    If end
    Push r4, r3, r5, 3, 'f_HCStatMove'
    CallFunction
    Pop
    Push r6
    Increment
    StoreRegister r6
    Pop
    Jump next
end:
EndFunction
)";

// f_HCStatRows(z): picks the window for z.pos (z.hcfirst: first row shown)
// and puts the rows in their slots.
inline std::string StatRowsFunction(const StatRows& rows) {
    auto window = [&](int first) {
        std::string code;
        char line[160];
        for (int r = 1; r <= 5; ++r) {
            const bool visible = r >= first && r <= first + 3;
            const double delta = visible ? rows.slotY[r - first] - rows.baseY[r - 1] : 0;
            std::snprintf(line, sizeof(line), "    Push %s, %.2f, %d, r1, 4, 'f_HCStatRow'\n    CallFunction\n    Pop\n",
                          visible ? "true" : "false", delta, r);
            code += line;
        }
        code += first == 1 ? "    Push 1, r1, 2, 'f_HCStatArrows'\n    CallFunction\n    Pop\n"
                           : "    Push 2, r1, 2, 'f_HCStatArrows'\n    CallFunction\n    Pop\n";
        return code;
    };
    return std::string(R"(
DefineFunction2 f_HCStatRows(z@r1) regs=2 flags=0x2A
    Push r1, 'pos'
    GetMember
    Push 4
    Greater
    If second
    Push r1, 'pos'
    GetMember
    Push 2
    Less2
    If first
    Push r1, 'hcfirst'
    GetMember
    Push 2
    Equals2
    If second
first:
    Push r1, 'hcfirst', 1
    SetMember
)") + window(1) + R"(    Jump done
second:
    Push r1, 'hcfirst', 2
    SetMember
)" + window(2) + R"(done:
EndFunction
)";
}

inline const char* kScrollInit =
    "Push r2, 'hcfirst', 1\nSetMember\nPush r2, 1, 'f_HCStatRows'\nCallFunction\nPop\n"
    // The red row frame.
    "Push 3, 1, r2, 'critical'\nGetMember\nPush 'icon'\nGetMember\nPush 'gotoAndStop'\nCallMethod\nPop";
inline const char* kScrollMove = "Push r2, 1, 'f_HCStatRows'\nCallFunction\nPop";
// First thing in f_InitStatScreen: no arrows (a screen without a player stays blank).
inline const char* kArrowsHidden = "Push 0, r2, 2, 'f_HCStatArrows'\nCallFunction\nPop";

template <class M>
bool PatchStatScreenScroll(M& m, const StatRows& rows) {
    return Check(m, m.Append("f_InitStatScreen", kScrollHelpers), "scroll helpers") &&
           Check(m, m.Append("f_InitStatScreen", StatRowsFunction(rows).c_str()), "scroll function") &&
           // Before each highlight move: the highlight then follows the moved row.
           Check(m, m.Insert("f_InitStatScreen", "", 0, 0, kArrowsHidden), "arrows hidden") &&
           Check(m, m.Insert("f_InitStatScreen", kHighlightMove, 1, 0, kScrollInit), "scroll init") &&
           Check(m, m.Insert("f_StatScreen", kHighlightMove, 1, 0, kScrollMove), "scroll up") &&
           Check(m, m.Insert("f_StatScreen", kHighlightMove, 2, 0, kScrollMove), "scroll down");
}

// Shapes cannot be reached from code: puts `shape` in a new one-frame sprite.
template <class M>
std::uint16_t WrapShape(M& m, std::uint16_t shape) {
    const std::uint16_t sprite = m.CreateSprite(1);
    if (!sprite) return 0;
    HookCrashersPlacement p;
    p.characterId = shape;
    p.hasMatrix = 1;
    return m.AddPlacement(sprite, 1, p) ? sprite : 0;
}

// The screen border (the ornaments of the map movie) is drawn by the root
// timeline over the stat screens, so the arrows live there too: on each root
// frame that shows a stat screen, `arrows` is placed with the screen's matrix
// as 'hc_arrows_<screen name>', on a free depth just below the "are you sure"
// box; the next root frame removes it (a screen placed again gets a new one).
template <class M>
bool PlaceRootArrows(M& m, std::uint16_t screen, std::uint16_t arrows) {
    struct Shown { int frame; HookCrashersPlacement p; };
    std::vector<Shown> shown;
    std::vector<std::uint16_t> used;
    int lastFrame = 0;
    for (int i = 0, n = m.PlacementCount(0); i < n; ++i) {
        HookCrashersPlacement p;
        if (!m.GetPlacement(0, i, p)) continue;
        used.push_back(p.depth);
        const int frame = m.PlacementFrame(0, i);
        lastFrame = (std::max)(lastFrame, frame);
        if (p.characterId == screen && p.name[0] && p.hasMatrix) shown.push_back({frame, p});
    }
    HookCrashersPlacement dialog;
    if (!Check(m, !shown.empty() && m.FindPlacement(0, "areyousure", dialog) >= 0, "root stat screens")) return false;
    // A depth per screen name, the highest free ones below the dialog.
    std::vector<std::string> names;
    for (const Shown& s : shown)
        if (std::find(names.begin(), names.end(), s.p.name) == names.end()) names.push_back(s.p.name);
    std::vector<std::uint16_t> depths;
    for (std::uint16_t d = static_cast<std::uint16_t>(dialog.depth - 1); d > 2 && depths.size() < names.size(); --d)
        if (std::find(used.begin(), used.end(), d) == used.end()) depths.push_back(d);
    if (!Check(m, depths.size() == names.size(), "free root depths")) return false;
    std::vector<std::uint16_t> alive;
    for (int frame = 1; frame <= lastFrame + 1 && frame <= m.FrameCount(0); ++frame) {
        bool any = false;
        for (const Shown& s : shown) any = any || s.frame == frame;
        if (!any && alive.empty()) continue;
        for (std::uint16_t d : alive)
            if (!Check(m, m.RemoveAtFrame(0, frame, d), "root arrows removal")) return false;
        alive.clear();
        for (const Shown& s : shown) {
            if (s.frame != frame) continue;
            HookCrashersPlacement a;
            a.depth = depths[std::find(names.begin(), names.end(), s.p.name) - names.begin()];
            a.characterId = arrows;
            a.hasMatrix = 1;
            a.matrix = s.p.matrix;
            std::snprintf(a.name, sizeof(a.name), "hc_arrows_%s", s.p.name);
            if (!Check(m, m.AddPlacement(0, frame, a) != 0, "root arrows")) return false;
            alive.push_back(a.depth);
        }
    }
    return true;
}

template <class M>
bool PatchStatScreenLayout(M& m, StatRows& out) {
    const char* rows[] = {"strength", "magic", "defense", "agility"};
    const char* names[] = {"strength", "magic", "defense", "agility", "highlight"};
    const std::uint16_t screen = m.FindSprite(names, 5);
    if (!Check(m, screen != 0, "stat screen sprite")) return false;

    HookCrashersPlacement row[4];
    for (int i = 0; i < 4; ++i) {
        if (!Check(m, m.FindPlacement(screen, rows[i], row[i]) >= 0 && row[i].hasMatrix, rows[i])) return false;
        out.slotY[i] = out.baseY[i] = row[i].matrix.translateY;
    }
    const double spacing = out.slotY[3] - out.slotY[2];
    const double rowX = row[3].matrix.translateX;
    const double criticalY = out.slotY[3] + spacing;
    out.baseY[4] = criticalY;

    // The critical row (before the names: the markers are found unnamed): a copy of the row sprite with the magic row's
    // particle markers, tinted red, on every second segment.
    const std::uint16_t critRow = m.CloneSprite(row[3].characterId);
    if (!Check(m, critRow != 0, "row clone")) return false;
    if (!AddCriticalMarkers(m, screen, row[1].matrix.translateY, row[1].matrix, critRow)) return false;

    // Name the icons and markers of each row (unnamed placements between the
    // stat icons and the right end of the rows, nearest a row's y).
    int items[5] = {};
    const int count = m.PlacementCount(screen);
    for (int i = 0; i < count; ++i) {
        HookCrashersPlacement p;
        if (!m.GetPlacement(screen, i, p) || !p.hasMatrix || !p.characterId || p.name[0]) continue;
        const double x = p.matrix.translateX, y = p.matrix.translateY;
        if (x < rowX - 220 || x > rowX + 200) continue;
        int nearest = -1;
        for (int r = 0; r < 4; ++r) {
            if (std::fabs(y - out.slotY[r]) < spacing / 2 &&
                (nearest < 0 || std::fabs(y - out.slotY[r]) < std::fabs(y - out.slotY[nearest]))) nearest = r;
        }
        if (nearest < 0) continue;
        char name[32];
        std::snprintf(name, sizeof(name), "hc_row%d_%d", nearest + 1, items[nearest]++);
        if (!Check(m, m.SetPlacementName(screen, i, name), "row item name")) return false;
        if (m.FrameCount(p.characterId) < 0) {
            const std::uint16_t wrapper = WrapShape(m, p.characterId);
            if (!Check(m, wrapper && m.SetPlacementCharacter(screen, i, wrapper), "row item sprite")) return false;
        }
    }

    // The row frame: frame 1 brown, 2 blue (magic); a red frame 3 for Critical.
    HookCrashersPlacement icon;
    if (!Check(m, m.FindPlacement(row[3].characterId, "icon", icon) >= 0 && m.FrameCount(icon.characterId) == 2, "row frame")) return false;
    const std::uint16_t redFrame = m.Import(kGraphics, "CritFrame");
    if (!Check(m, redFrame != 0 && m.AddFrames(icon.characterId, 1), "red frame")) return false;
    {
        HookCrashersPlacement f;
        f.depth = 1;
        f.characterId = redFrame;
        f.hasMatrix = 1;
        if (!Check(m, m.RemoveAtFrame(icon.characterId, 3, 1) && m.AddPlacement(icon.characterId, 3, f), "red frame 3")) return false;
    }

    // The points of the critical row: a copy of the point sprite whose border
    // child ('magic', the blue border of the magic row) shows red shapes.
    {
        HookCrashersPlacement point, border;
        if (!Check(m, m.FindPlacement(critRow, "s1", point) >= 0 && m.FindPlacement(point.characterId, "magic", border) >= 0,
                   "point border")) return false;
        const std::uint16_t redBorder = m.CloneSprite(border.characterId);
        const std::uint16_t redPoint = m.CloneSprite(point.characterId);
        const std::uint16_t shapes[2] = {m.Import(kGraphics, "CritSegBlank"), m.Import(kGraphics, "CritSegOld")};
        if (!Check(m, redBorder && redPoint && shapes[0] && shapes[1], "red point")) return false;
        int replaced = 0;
        for (int i = 0, n = m.PlacementCount(redBorder); i < n; ++i) {
            HookCrashersPlacement p;
            if (!m.GetPlacement(redBorder, i, p) || !p.characterId) continue;
            if (!Check(m, replaced < 2 && m.SetPlacementCharacter(redBorder, i, shapes[replaced++]), "red border shape")) return false;
        }
        const int borderIndex = m.FindPlacement(redPoint, "magic", border);
        if (!Check(m, replaced == 2 && borderIndex >= 0 && m.SetPlacementCharacter(redPoint, borderIndex, redBorder), "red border"))
            return false;
        int points = 0;
        for (int i = 0, n = m.PlacementCount(critRow); i < n; ++i) {
            HookCrashersPlacement p;
            if (!m.GetPlacement(critRow, i, p) || p.characterId != point.characterId) continue;
            if (!Check(m, m.SetPlacementCharacter(critRow, i, redPoint), "red point placement")) return false;
            ++points;
        }
        if (!Check(m, points == 25, "red points")) return false;
    }

    const std::uint16_t iconShape = WrapShape(m, m.Import(kGraphics, "CritIcon"));
    if (!Check(m, iconShape != 0, "icon graphic")) return false;

    HookCrashersPlacement critical;
    critical.characterId = critRow;
    critical.hasMatrix = 1;
    critical.matrix = row[3].matrix;
    critical.matrix.translateY = criticalY;
    std::memcpy(critical.name, "critical", sizeof("critical"));
    const std::uint16_t rowDepth = m.AddPlacement(screen, 1, critical);
    HookCrashersPlacement iconPlacement;
    iconPlacement.characterId = iconShape;
    iconPlacement.hasMatrix = 1;
    iconPlacement.matrix.scaleX = iconPlacement.matrix.scaleY = 0.92;
    iconPlacement.matrix.translateX = rowX - 150;
    iconPlacement.matrix.translateY = criticalY;
    std::memcpy(iconPlacement.name, "hc_row5_0", sizeof("hc_row5_0"));
    const std::uint16_t iconDepth = m.AddPlacement(screen, 1, iconPlacement);
    if (!Check(m, rowDepth && iconDepth, "critical row")) return false;

    // Scroll arrows (the character select's arrow, which points left):
    // down below the last slot, up above the first; the code shows one.
    const std::uint16_t arrow = m.Import(kGraphics, "CritArrow");
    if (!Check(m, arrow != 0, "arrow graphic")) return false;
    // Centered on the row: from the left edge of its frame ('icon', about 70
    // units each side at its scale 1) to the right edge of the last point.
    HookCrashersPlacement last;
    if (!Check(m, m.FindPlacement(critRow, "s25", last) >= 0 && last.hasMatrix, "last point")) return false;
    const double rowLeft = icon.matrix.translateX - 70 * icon.matrix.scaleX;
    const double rowRight = last.matrix.translateX + 8 * last.matrix.scaleX;
    const double arrowX = rowX + (rowLeft + rowRight) / 2 * row[3].matrix.scaleX;
    // One sprite with both arrows ('down', 'up') in screen coordinates.
    const std::uint16_t arrows = m.CreateSprite(1);
    if (!Check(m, arrows != 0, "arrows sprite")) return false;
    for (int up = 0; up < 2; ++up) {
        HookCrashersPlacement a;
        a.characterId = arrow;
        a.hasMatrix = 1;
        a.matrix.scaleX = a.matrix.scaleY = 0;
        a.matrix.rotate0 = up ? 0.29 : -0.29;  // local left -> up / down
        a.matrix.rotate1 = 0.485;
        a.matrix.translateX = arrowX;
        // Past the highlight's text, over the screen border.
        a.matrix.translateY = up ? out.slotY[0] - spacing * 0.62 : out.slotY[3] + spacing * 0.62;
        std::memcpy(a.name, up ? "up" : "down", up ? sizeof("up") : sizeof("down"));
        if (!Check(m, m.AddPlacement(arrows, 1, a) != 0, "arrow")) return false;
    }
    if (!PlaceRootArrows(m, screen, arrows)) return false;
    // Frame 2 ("blank") removes every object of the screen.
    if (m.FrameCount(screen) >= 2) {
        for (std::uint16_t depth : {rowDepth, iconDepth}) {
            if (!Check(m, m.RemoveAtFrame(screen, 2, depth), "blank frame")) return false;
        }
    }
    return true;
}

template <class M>
bool PatchMap(M& m) {
    StatRows rows;
    return PatchStatScreenCode(m) && PatchStatScreenLayout(m, rows) && PatchStatScreenScroll(m, rows);
}

} // namespace CriticalStat
