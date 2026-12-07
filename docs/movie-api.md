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

## Sprites and shapes

| Call | What it does |
|---|---|
| `FindSprite(names, count)` | The sprite whose timeline places instances with all these names. |
| `CloneSprite(id)` | Copies a sprite under a new id. |
| `FrameCount`, `PlacementCount`, `GetPlacement`, `FindPlacement` | Read a sprite's timeline (frame 1). |
| `SetPlacementMatrix(sprite, index, matrix)` | Moves, scales or rotates a placement. |
| `AddPlacement(sprite, frame, placement)` | Places a character on a free depth (returns it). |
| `RemoveAtFrame(sprite, frame, depth)` | Removes a depth in a frame. |
| `AddShape(polygons, count, beforeId)` | Adds a shape of solid-filled polygons (`0xRRGGBBAA`); returns its id. |

Coordinates are in pixels. `mods/CriticalStat` is a complete example.
