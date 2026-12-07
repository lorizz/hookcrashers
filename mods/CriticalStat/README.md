# Critical Stat

A fifth character stat, **Critical**, on the level-up screen. The screen keeps
its four row slots and scrolls: moving down from Agility shows Magic to
Critical, moving up from Magic shows Strength again.

- **Crit rate:** 1.6% per point (25 points = 40%).
- **Crit damage:** ×2, +12.5% every 3 points, up to ×3.
- The vanilla weapon critical hit is replaced.
- Critical starts at 1 point like the other four stats (one green point on the
  stat screen; 0 from earlier builds loads as 1).
- Stat points go up to 125 (5 × 25): 5 at level 1, +2 per level up to level 23,
  then +1 up to level 99.
- Saved in each character record (`critical`, 1 byte after `agility`).

## Graphics

`graphics/critical_stat.swf` holds the artwork, taken from the game:
`CritIcon` (the weapons' critical skull), `CritFrame` (the row frame of the
magic row, made red: shown as frame 3 of the row frame), `CritSegBlank` and
`CritSegOld` (the blue borders of the magic row's points, made red) and `CritArrow` (the
character select arrow, used to show that the rows scroll). Open it in JPEXS
or Animate to redraw them; keep the linkage names and save it uncompressed.
`tools/MakeGraphics.cpp` recreates the original file from dumps of the pause,
map_new and lobby movies. The red particle markers on every second segment
are the magic row's own, copied with a red tint.

Install: extract `CriticalStat-mod.zip` into the game's `mods` folder. Requires
HookCrashers 5.4.0 or later.

Online play: every player needs the mod. The value is not sent over the
network yet, so other players' critical hits are computed locally.
