# Critical Stat

A fifth character stat, **Critical**, on the level-up screen.

- **Crit rate:** 1.6% per point (25 points = 40%).
- **Crit damage:** ×2, +12.5% every 3 points, up to ×3 (8 red bars on the row).
- The vanilla weapon critical hit is replaced.
- Stat points go up to 125 (5 × 25): +2 per level up to level 24, then +1.
- Saved in each character record (`critical`, 1 byte after `agility`).

## Graphics

`graphics/critical_stat.swf` holds the artwork: `CritSegmentGlow` (the red glow
over every third segment, 25x67 px centred) and `CritIcon` (the row icon,
centred). Open it in JPEXS or Animate to redraw them; keep the linkage names
and save it uncompressed. `tools/MakeGraphics.cpp` recreates the original file.

Install: extract `CriticalStat-mod.zip` into the game's `mods` folder. Requires
HookCrashers 5.4.0 or later.

Online play: every player needs the mod. The value is not sent over the
network yet, so other players' critical hits are computed locally.
