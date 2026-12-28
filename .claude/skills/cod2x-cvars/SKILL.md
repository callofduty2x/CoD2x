---
name: cod2x-cvars
description: Keeps the config cleaner (Options - Game - Config) right when cvars change - it deletes the lines of cvars it does not know from the player's config. Use whenever adding, renaming or removing a cvar (Dvar_Register*), patching or disabling engine code that registers one (its flags, a nop / ret / jmp over it, a replaced function), or changing src/mss32/config_editor_cvars.cpp.
---

# Cvars and the config cleaner

Options - Game - Config marks the `set` / `seta` lines of cvars nobody uses in red and `Clean config` deletes them.
A cvar that is wrongly unknown = **the player loses the setting**. A cvar that is wrongly known = junk stays in the config.

A line is known when its cvar (`config_editor_getCvarType`, `src/mss32/config_editor_file.cpp`):
1. is registered at the moment, or
2. is in `config_editor_originalCvars[]` - every cvar the original game can register, or
3. is in `config_editor_modCvars[]` - logins of jump mods.

Both lists are in `src/mss32/config_editor_cvars.cpp`. The menu is mostly opened in the main menu, where the cvars that are
registered when a map is loaded do not exist yet - that is why the list is needed.

## What to do

| Change | Config cleaner |
| --- | --- |
| New CoD2x cvar registered in `<module>_init()` | Nothing, it is always registered. **Do it this way.** |
| New CoD2x cvar registered later (map load, connect, first use, a condition) | Move it to `_init()`. If that is not possible, add it to `config_editor_originalCvars[]` in its own group with the comment `// CoD2x, registered later: <where>` |
| New cvar only saved by a menu or a script (`seta` in a `.menu` / `.cfg`), never registered | Register it in `_init()` of the module it belongs to |
| CoD2x registers an original cvar itself (other type, limits, flags) | Leave it in the list |
| Patch of flags, default or limits of an original cvar | Nothing |
| Original cvar replaced or removed for good (its registration is patched out) | Delete it from the list and add it to the comment "Not listed" above it, with the reason. Example: `loc_forceEnglish` |
| Original cvar not registered only for now (a disabled feature that will come back) | Leave it in the list with a comment. Example: `winvoice_*`, the voice chat |
| CoD2x cvar removed | Nothing (check that it is not in the list), its line becomes red |
| CoD2x cvar renamed | The old line becomes red and the value is lost - read the old value once in `_init()` before the new cvar is registered if players set it |
| Mod that keeps data of the player in the config | `config_editor_modCvars[]`, `*` = any end |

## Patches that disable code

A `patch_nop`, a `ret` (`0xC3`), a `jmp` or a `patch_jump` over a function can stop a registration without a word about cvars:
`patch_byte(0x004b8dd0, 0xC3)` was a fix of a slow start and it removed four `winvoice_*` cvars. When a patch skips or
replaces engine code, look in Binary Ninja for `Dvar_Register*` in the skipped code **and in the functions it calls**.

## The list of the original game

It has the names of all the calls of `Dvar_Register*` in `CoD2MP_s.exe` 1.3 (`0x00438040` - `0x00438410`) and in
`gfx_d3d_mp_x86_s.dll` (through the table of imports at `0x101d4a40`). It is complete and the files do not change: do not add
a name because it "looks like" a cvar of the game or because it is in somebody's config. A name that is missing needs its
register call as a proof.

- `Dvar_RegisterInt` is mostly inlined: `Dvar_GetDvarByName` + `Dvar_Reregister` (`0x00437cd0`) or `Dvar_CreateDvar`
  (`0x00437de0`), so the callers of `Dvar_RegisterInt` alone are not all of them.
- Calls with the flag `0x4000` (`DVAR_EXTERNAL`) are not registrations: `set`, `setcvar()`, a cvar of a config.

## Check

```powershell
python tests/test_config_editor.py      # debug build, ~40 s
```
It lets the game write its own config on a map and checks that no line is red there and in the main menu. "nothing is marked
in the main menu" failing = a saved cvar is registered only on a map and is not in the list; the screenshot
`31_main_menu.png` shows its name. The test does not see a cvar that is registered even later (in a match, by a command) -
check these by hand.

A new or changed cvar also belongs into "Cvars and commands" of `README.md`.
