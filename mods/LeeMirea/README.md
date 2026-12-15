# Lee Mirea

Folder mod that adds one addon character, `lee_mirea`, in Fresh only.

- `manifest.yaml`, `localizations.json`, `scripts/register_character.lua`:
  registration (Thin Sword, no pet, unlocked, Fresh only) and names.
- `characters/lee_mirea/character.swf`: Lee Mirea's own art, drawn for the
  mod, which HookCrashers injects into the game movies: every Fresh body part
  (`new_slot01`..`new_slot39`, `new_helmet`, `new_belt`), HUD (`hud_fresh`,
  `hud_bg`, `hud_itembg`), select, map and menu portraits (`portrait_fresh`,
  `map_fresh`, `menu_fresh`, `menu_icon`). See
  `docs/character-sprite-injections.md`.
- `art/portrait.svg`, `tools/svg2swf.py`, `tools/MakeCharacter.cpp`: the
  earlier placeholder (the Green Knight turned purple with an SVG portrait).
  `MakeCharacter` can still build such a placeholder for another character;
  it does not produce the current `character.swf`.

Install: copy the folder (or extract `LeeMirea-mod.zip`) into the game's
`mods` folder. Only `manifest.yaml`, `localizations.json`, `scripts` and
`characters` are needed in game.
