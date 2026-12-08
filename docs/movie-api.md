# Movie API (native mods)

Native mods can edit the game's Flash movies (`main`, `map_new`, `map`, …) in
memory while they load: change ActionScript 2 functions, add shapes, clone
sprites and place or move instances. Nothing on disk is modified.

```cpp
#include <HookCrashers.h>

bool __stdcall PatchMain(HookCrashersMovie* raw, void*) {
    HookCrashers::Movie m(raw);
    if (!m.Insert("f_ResetPlayerInfoAndStats", "", 0, -1,
                  "Push r1, 'critical', 0\nSetMember")) {
        HookCrashers::LogError(m.LastError());
        return false;
    }
    return true;
}

HOOKCRASHERS_MOD_EXPORT bool __stdcall HookCrashersModInit() {
    return HookCrashers::RegisterMoviePatch("main", PatchMain);
}
```

`RegisterMoviePatch(movie, patch, user)` registers a callback for a movie name:
the file name in lower case up to the first dot (`main`, `map_new`, `lobby`).
Callbacks run in registration order, each on a copy of the movie. When one
returns `false` its changes are dropped, the error is logged and the other
patches still apply.

## Code

Functions are found by name (`f_Damage`), wherever they are defined. Code is
written in a small assembler, one action per line:

```text
Push r3, 'hitby'          // registers r0..r255, strings, numbers, true/false/null/undefined
GetMember
Push 1, 'f_HCCrit'
CallFunction
StoreRegister r13
Pop
Push r13, 1
Greater
If is_crit                // labels: name: on their own line, unique per snippet
Jump done
is_crit:
...
done:
DefineFunction2 f_Name(a@r1, b) regs=4 flags=0x2A
...
EndFunction
```

| Call | What it does |
|---|---|
| `Insert(fn, pattern, occurrence, offset, code)` | Inserts `code` at the match of `pattern` plus `offset` actions. An empty pattern means the body: offset `0` is the start, `-1` the end. |
| `Replace(fn, pattern, occurrence, offset, count, code)` | Replaces `count` actions starting at the match plus `offset`. |
| `ReplaceBetween(fn, start, occurrence, end, code)` | Replaces from the start match up to (not including) the end match. |
| `Append(besideFunction, code)` | Adds code (usually new functions) to the block that defines `besideFunction`. |
| `LogFunction(fn)` | Writes the function's actions to `HookCrashers.log`, in the pattern syntax. |

Patterns are actions, one per line
(`"Push r2, 'agility', r4, 1, 'ReadStorage'\nCallFunction\nSetMember"`), written
as `LogFunction` prints them; a `*` line matches any single action. `occurrence` is 1-based; `0` requires the match
to be unique. Replacements that split a nested function or that a branch from
outside jumps into are refused. Branch offsets and function sizes are
recomputed.

Engine notes: opcodes `0xA0`–`0xA3` are compact `Push` records and decode as
`Push`; `0x70` (`Op70`) is a boolean not (`a <= b` compiles to
`Greater`, `Op70`, `Not`, `If`).

## Graphics from the mod folder

Put your graphics in `mods/<YourMod>/graphics/` as SWF files made with Adobe
Animate or JPEXS, and import them by linkage name:

```text
mods/MyMod/
  manifest.yaml
  MyMod.asi
  graphics/
    icons.swf        <- symbols "StarIcon", "Badge", ...
```

```cpp
const std::uint16_t badge = m.Import("icons.swf", "Badge");          // new id in the game movie
const std::uint16_t star  = m.Import("icons.swf", "StarIcon", "HCStar");    // also linkage "HCStar"
```

`Import(file, symbol, exportAs = nullptr)` copies the symbol and
everything it uses: shapes (solid, gradient and bitmap fills), sprites with all
their frames, placements, frame labels and code, bitmaps, fonts, static and
dynamic texts, sounds. Each symbol gets a free id of the game movie; importing
it again (or another symbol that uses the same shape) reuses the copy.
`symbol` is the linkage name (Animate: Library > Properties > Export for
ActionScript; JPEXS: the export name) or `#<id>` for the character id in the file.
With `exportAs` the copy gets a linkage name in the game movie, for
`attachMovie`.

Rules for the files:

- **Uncompressed SWF** (Animate: Publish Settings, uncheck *Compress movie*;
  JPEXS: save without compression). Compressed files are rejected with an error.
- Not supported: old JPEG bitmaps with shared tables (`DefineBits`) and
  buttons with filters or sounds.
- Paths are relative to `graphics/` (subfolders are fine, `..` is not).
- Files are read once per game session, when the first movie that imports
  from them loads.

| Call | What it does |
|---|---|
| `Import(file, symbol, exportAs)` | Imports a symbol from `graphics/<file>`; returns its new id or 0. |
| `CreateSprite(frames)` | A new empty sprite (movie clip) with `frames` frames. |
| `AddFrames(sprite, count)` | Appends empty frames to a sprite. |

How new definitions are stored (the engine depends on both):

- **Frames and ascending ids.** The engine adds a root frame's definitions
  when the timeline reaches that frame (`map_new` has one frame per screen),
  and needs ids in ascending order. After all patches ran, HookCrashers moves
  every new definition (import, `AddShape`, `CreateSprite`, `CloneSprite`)
  right before the first tag that uses it, then renumbers the characters in
  file order and updates every reference. Ids returned during a patch are
  valid only inside that patch.
- **Texture alignment.** The engine reads its texture tags (148) 32-byte
  aligned by address. When a patched movie is rebuilt, padding tags (code
  255, which the engine skips) keep every texture at its original alignment.

Typical use: import a shape, place it in a game sprite with `AddPlacement`,
or build a new sprite with `CreateSprite` + `AddPlacement` on each frame.

## Sprites and shapes

| Call | What it does |
|---|---|
| `FindSprite(names, count)` | The sprite whose timeline places instances with all these names. |
| `CloneSprite(id)` | Copies a sprite under a new id. |
| `FrameCount`, `PlacementCount`, `GetPlacement`, `FindPlacement` | Read a sprite's timeline (frame 1). |
| `SetPlacementMatrix(sprite, index, matrix)` | Moves, scales or rotates a placement. |
| `SetPlacementCharacter(sprite, index, id)` | Shows another character at a placement (e.g. a shape wrapped in a sprite, which code can then move). |
| `PlacementFrame(sprite, index)` | The frame (from 1) of a placement; sprite `0` is the root timeline. |
| `SetPlacementName(sprite, index, name)` | Names (or renames) a placement, so code can reach it as a member of the sprite. |
| `AddPlacement(sprite, frame, placement)` | Places a character on a free depth (returns it). Set `hasColorTransform` and `colorTransform` (multiply/add per r, g, b, a) to tint it. |
| `RemoveAtFrame(sprite, frame, depth)` | Removes a depth in a frame. |
| `AddShape(polygons, count)` | Adds a shape of solid-filled polygons (`0xRRGGBBAA`) built in code; returns its id. Prefer `Import` for real artwork. |

Coordinates are in pixels. `mods/CriticalStat` is a complete example: it imports
`graphics/critical_stat.swf` (`CritIcon`) into the level-up screen and copies the
magic row's particle markers onto the new row, tinted red with a color transform.
