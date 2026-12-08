# Lee Mirea

Folder mod that adds one addon character, `lee_mirea`, in Fresh only.

- `manifest.yaml`, `localizations.json`, `scripts/register_character.lua`:
  registration (Thin Sword, no pet, unlocked, Fresh only) and names.
- `characters/lee_mirea/character.swf`: the graphics HookCrashers injects
  into the game movies (see `docs/character-sprite-injections.md`).
- `art/portrait.svg`: the portrait (select, map and menu cards).
- `tools/svg2swf.py` and `tools/MakeCharacter.cpp` rebuild `character.swf`;
  the commands are at the top of `MakeCharacter.cpp`.

Install: copy the folder (or extract `LeeMirea-mod.zip`) into the game's
`mods` folder. Only `manifest.yaml`, `localizations.json`, `scripts` and
`characters` are needed in game.
