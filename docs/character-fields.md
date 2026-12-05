# Character fields

Every character record of the save (32 base, the addon characters and the 10
workshop characters) is `0x30` bytes in vanilla. Mods can add their own fields
to it: the record grows by the size of each field, with no upper limit other
than 64 KiB per field. The data stays inside the save (same file, same
encryption, same Steam Cloud sync), in the record of each character, so the game
keeps reading and writing it the vanilla way.

## Registering a field

Fields must be registered while the mod loads (from the Lua script or from
`HookCrashers_ModInit` of a native mod). After the game patches are applied the
record size is frozen and later registrations fail.

Lua:

```lua
-- name, size in bytes (default 1), field it follows (default: end), default value (default 0)
RegisterCharacterField("critical", 1, "agility", 1)
```

C++ (`sdk/include/HookCrashers.h`):

```cpp
HookCrashers::RegisterCharacterField("critical", 1, "agility", 1);
```

- `name`: 1–48 characters, `a-z`, `0-9` and `_`, starting with a letter. Must be
  unique across all mods (prefix it with your mod name if it is generic).
- `size`: 1 to 65536 bytes.
- `after`: a vanilla field or a field of another mod. It sets the **logical**
  order (how the field is listed and documented). In the file every mod field
  is appended after the vanilla `0x30` bytes, so vanilla offsets never move.
- `default`: little-endian value of the first `min(size, 8)` bytes, written into
  every record when the field is added (new game, new slot, or a slot loaded for
  the first time with the mod).

The field belongs to the mod that registered it. A mod with fields counts as a
save mod for [save slots](save-slots.md): a slot is locked while that mod is
missing, and updating the mod does not lock it.

### Vanilla fields

| Name | Offset | Size |
|---|---|---|
| `unlocked` | `0x00` | 1 |
| `level` | `0x01` | 1 |
| `experience` | `0x02` | 4 |
| `weapon` | `0x06` | 1 |
| `animal` | `0x07` | 1 |
| `strength` | `0x08` | 1 |
| `defense` | `0x09` | 1 |
| `magic` | `0x0A` | 1 |
| `agility` | `0x0B` | 1 |
| `normal_levels` | `0x0C` | 3 |
| `potions` | `0x0F` | 1 |
| `bombs` | `0x10` | 1 |
| `beefies` | `0x11` | 1 |
| `relics` | `0x12` | 1 |
| `gold` | `0x13` | 4 |
| `insane_mode` | `0x17` | 1 |
| `insane_levels` | `0x18` | 3 |
| `skull` | `0x1B` | 1 |
| `shovel_items` | `0x1C` | 1 |
| `princess_kisses` | `0x1D` | 1 |
| `arena_wins` | `0x1E` | 8 |
| `arena_losses` | `0x26` | 4 |
| `arena_points` | `0x2A` | 4 |

## Reading and writing

Values are the whole field as an unsigned little-endian integer (at most the
first 8 bytes). `port` is the local player (0–3); `record` is the character
record index (0–31 base, then addons, then workshop).

ActionScript (the game's `ReadStorage`/`WriteStorage` natives, with a field
name instead of the byte offset):

```actionscript
var crit = ReadStorage(playerPort, "critical");        // character the port is using
WriteStorage(playerPort, "critical", crit + 1);
var gold = ReadStorage(playerPort, "gold", record);     // explicit record
WriteStorage(playerPort, "gold", 1000, record);
```

The numeric forms keep their vanilla behaviour. Without `record`, the
character is the one whose record the port last accessed through a numeric
`ReadStorage`/`WriteStorage` (the game always seeks to the character's record
before reading its stats).

Lua:

```lua
local record = GetCharacterRecord(0)            -- nil if none yet
local crit = ReadCharacterField(0, record, "critical")   -- nil on error
WriteCharacterField(0, record, "critical", crit + 1)
GetCharacterRecordSize()                        -- 0x30 + mod fields
```

C++:

```cpp
int record = HookCrashers::GetCharacterRecord(0);
std::uint64_t crit = 0;
if (record >= 0 && HookCrashers::ReadCharacterField(0, record, "critical", &crit))
    HookCrashers::WriteCharacterField(0, record, "critical", crit + 1);
```

Writes go to the in-memory save; the game writes the file at its usual save
points.

## Save slots

The slot metadata stores the record format (`field=<name>\t<size>` lines, in
file order). When a slot is loaded with other fields, every record (base,
addon, workshop and stashed characters) is converted: fields that still exist
keep their value (cut or zero-extended when the size changed), new fields get
their default, removed fields are dropped. The vanilla bytes are never touched.
`cc_save.dat` is never written; importing it adds the defaults.

## How it works

The game computes a record address as `0x40 + index * 0x30` in about 20 places
(`lea r,[i+2*i] ; shl r,4` and a few other forms), plus two loops and three
absolute offsets. HookCrashers rewrites them in memory to use the new record
size (`src/Characters/CharacterStridePatch.cpp`); every site is checked against
the supported build first and nothing is written on a mismatch. The save
system bytecode reports the new size to ActionScript (`save_data_info.char_size`).
