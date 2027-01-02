# Test mods

Small mods for testing CoD2x features in the game. Each folder is one mod. A mod is a zPAM gametype: it runs on top
of the zPAM and map pack IWDs in `main` and adds only its own gametype script.

| Mod | Tests |
|---|---|
| `test_gsc` | GSC functions without a client: values passed between the scripts and CoD2x, player methods on a bot, `bulletTrace` through a model at the start of the first map (automated, dedicated server) |
| `test_killfeed` | the killfeed: extended GSC `obituary` with icons, `cg_gameMessage*` cvars |
| `test_match` | the match system: `match create`, match data, logins, progress uploads, redownload, cancel / finish (automated, dedicated server) |
| `test_language` | translations per player (`.str` with all languages), GSC `getLanguage()`, font sets `cl_fontStyle`, localized messages with parameters (`scr_test_case p1`, `p3`, `p8`, `mixed`, `plain`, `unused`, `extra`, `bold`, `menu`), empty / undefined / array parameters (`empty_mid`, `empty_end`, `empty_all`, `undefined`, `array`, `array_mix`, `array_empty`), `localizedMessage` (`nested`, `many`, `nested_bold`, `deep`, `gap`), long game messages (`long`, `cut`), localized kick reasons (`kickbot`, `kickplain`, `kickplayer`, `kickplayerplain`), old mods (`objective`, `objective_score`: the scoreboard objective text as the stock gametypes set it), HUD `setText` with parameters (`hud`, `hud_all` one element for all players in their languages, `hud_timer` 300 changes keep one localized string, `hud_plain` setText / setValue / setTimer without parameters, `hud_overflow` 300 texts: sent 32 per second, then the error, `hud_reuse` new elements do not get the waiting text of destroyed ones, `hud_destroy`), hint strings of a trigger with the key of +activate or parameters (`hint_plant`, `hint_param`, ..., automated: `tests/test_language.py`), `cod2x`. Also used by `tests/test_iwd_replace.py`: the IWD files can be replaced while a game runs |
| `test_playercolors` | player colors set by the script (`setPlayerColor`): teammates' names over the head and compass arrows in their color, removed and kept over a restart; the teammates settings in a match and without one, `sv_matchActive` (automated) |
| `test_scoreboard` | the teams, the scoreboard and the context menu defined by the script: teams of zPAM with missing players and streamers (`match`, then `overflow`: texts over the empty cells, `objective`: an objective with too many lines), 4 teams (`four`, `fournone`, then `leader`, `alliance`, `nonemates`, `remove`), what the client gets as another player (`as_red`, `as_none`, `as_axis`, `as_spectator`, `as_follow`, `as_streamer`, ...), sections of the footer (`footer_off`, `footer_on`), different columns, footers and widths with TAB, in a menu and at the end of the map (`targets`), font sizes (`fonts_big`, `fonts_small`, `fonts_default`), columns in the place of another one (`cell`, then `cell_tab`, `cell_all`, `cell_hide`, `cell_empty`, `cell_wrong`), margins of columns and backgrounds of rows (`rows`, then `rows_wrong`), scoreboards of the previous maps in the menu (`snap_one`, `snap_two`, `snap_again`, `snap_many`, `snap_remove`), columns of texts and icons, hidden values, fields changed in the round, rows of players that left, progress of the match, scrolling, a menu with the items of the clicked player (submenus, states, long texts, a player that leaves), a demo, the original scoreboard without a definition, the scoreboard of zPAM with enemies marked as sniper / shotgun, very long names, unusual values and mistakes of the script, how the data are sent to the client: only the changes, a long text in more parts, nothing again for a demo, everything again after a new map, data of a hostile server (`hostile`: the debug command `clientdata <channel> <base> <version> <part> <parts> <delta>` is the same as the server command) (`scr_test_case sd`, `zpam`, `names`, `edge`, `huge`, `small`, `long`, `score`, `short`, `wide`, `many`, `dm`, `original`, `fields`, `menu`, `submenu`, `admin`, `nopraise`, `kick`, `leave`, `end`; automated) |
| `test_download` | downloads of missing files by a client that connects to a dedicated server: the server is asked first, zPAM iwds come from cod2x.me only when the server has no www download, refuses or its `sv_wwwBaseURL` is broken; both fail; a changed zPAM iwd on the server; a file that is not zPAM; `cl_wwwDownload 0`; the download screen of a 30 MB file sent slowly (http, https and cod2x.me): percent, time left and transfer rate, read from the console with the debug cvar `cl_downloadScreenPrint 1`, and a screenshot of each (automated: `tests/test_download.py` runs the server and the client in two copies of the game folder with two local web servers - nothing comes from the internet) |
| `test_fastreload` | the fast reload fix: time between two shots of the bolt action weapons, normal and with the reload + double weapon switch trick, with the fix and as vanilla (automated) - the model of a test mod on the base |
| `test_custom_binds` | the own binds of Options - Controls - Custom: add, edit, delete, a used key, `;` and quotes in a chat bind, echo / toggle / set, a long text in its field, the cheat keys of Interact (`give frag`, ...), key rows in the menu of the mod with its own commands, the binds after a restart (automated) |
| `test_config_editor` | the config editor of Options - Game - Config: which lines are marked for the removal, keep / remove, search, edit a value, clean the config with a copy, a read-only config, nothing marked in a config the game made itself (automated) |
| `test_filmtweak` | the warning of the film tweaks when the values turn most of the picture into one color: `ui_filmTweakWarning` for fine and bad values, the line in the console, the banner in the middle of the screen when a map starts with such values, own values of a map (save, another map and back, the sliders edit the selected row of the list, delete, the cvars `r_filmTweakMap_<map>` and `r_filmTweakDefault` of the config), the line of Options - Graphics - Filmtweaks (automated) |
| `test_devicelost` | the recovery of a lost Direct3D device (Alt+Tab in fullscreen) with static models in view: the debug command `debug_deviceLost` runs it in a window again and again, the game must not crash and the picture must be the same after it (automated) |
| `test_dedicated` | a running client changed to a dedicated server (`set dedicated 1` in the console, or Start New Server with Dedicated: LAN) starts its map - it crashed in the menus of the match; a listen server and a server started with `+set dedicated 1` work as before (automated: `tests/test_dedicated.py`, a few games one after the other) |
| `test_teammates_preview` | not a test: the screenshots of the preview of Options - Interface - Teammates - `python tests/test_teammates_preview.py` places the camera and a british bot behind the corner of a wall on mp_toujane without fog and effects (3/4 of it seen, `--measure` finds the place again), takes the x-ray variants in 5 grays right one after the other with the game time stopped (the preview interpolates each channel of the x-ray color between them, checked against other colors) and writes `ui_mp/cod2x_teammates_preview.bmp` and `src/mss32/ownerdraw_teammates_preview_scene.h` |

## Run

In VS Code: launch configuration `Win tests`. It builds `mss32.dll`, then asks in the terminal which test mod to run:

```
Test mods in tests/mods:
  *  1)  test_killfeed            Killfeed: obituary icons, cg_gameMessage* cvars - bots, auto-run cases

Number or name (Enter = test_killfeed):
```

and starts the game with the debugger: `CoD2MP_s.exe +set fs_game mods/test +exec test.cfg`.

Without VS Code (no debugger):

```
powershell tools/test/select_test_mod.ps1 -Run                     ask, then start the game
powershell tools/test/select_test_mod.ps1 -Mod test_killfeed -Run  no question
powershell tools/test/select_test_mod.ps1 -Mod test_killfeed -Run -Dedicated -GameArgs "+set scr_test_interval 1"
```

`select_test_mod.ps1` zips only the selected mod, each time it runs, into `bin/windows/mods/test/<name>.iwd`
(other IWDs there are deleted) and writes `bin/windows/mods/test/test.cfg` with `exec <name>.cfg`. Only one test mod
is loaded at a time, so test mods can replace the same files without affecting each other. The logs are in
`bin/windows/mods/test/`: `console_mp.log`, and `games_mp.log` with the test output.

Why `fs_game` and not a `zzz_` IWD in `main`: a listen server (a game client running `devmap`) loads from `main`
only the original IWDs and the latest zPAM and map pack (see `iwd.cpp`). Other IWDs in `main` are ignored.

## The base

`tests/mods/base` is not a test mod. Its files are zipped into the IWD of every selected test mod (a file of the mod
replaces the one of the base):

| File | What it gives |
|---|---|
| `test_base.cfg` | the strict settings (`developer 2`, `developer_script 1`, `logfile 2`, `g_log`) - `exec test_base.cfg` |
| `maps/mp/gametypes/_test.gsc` | the gametype of a test in a few lines: you spawn at once at a defined place (the sd spawnpoint of the allies with the most free room, or `level.test_playerOrigin`), 2 bots are added and stand in a row in front of you (`level.test_bots`), killed players respawn at their place, then `level.test_onReady` starts the test. `testLog` writes a line to the console and `games_mp.log` as it is (the runner matches it); `READY`, `BOT` and `DAMAGE` lines are logged by the base. `waitCase()` waits for `scr_test_case <id>` of the runner |
| `maps/mp/mp_toujane.gsc`, `mp_toujane_fix.gsc`, `mp_burgundy.gsc` | the map script without the effects script of the map, the scripted fog, the ambient sound and the kill triggers - the same clear picture every run |

A new test mod starts from `test_fastreload` (gametype of 100 lines + `tests/test_fastreload.py`):

```
python tests/test_fastreload.py --verbose
PASS the player is spawned and the 2 bots stand
        SHOT kar98k_mp 2950 clip 4
        SHOT kar98k_mp 4350 clip 3
PASS g_cod2x 7 (fix) kar98k_mp              normal 1.40 s, trick 2.20 s - the trick is not faster
INFO g_cod2x 6 (vanilla) kar98k_mp              normal 1.40 s, trick 1.15 s (0.25 s faster)
```

Every test mod is built on the base, in one of two ways (the first line of its `main()`):

| Start | What the base does | Test mods |
|---|---|---|
| `init("<name>")` | you and the bots play: spawn, row of bots, damage, obituary, respawn - the mod sets options and hooks (`level.test_bots`, `level.test_onReady`, `level.test_onPlayerSpawned`, `level.test_onPlayerDamage`, `level.test_obituary`, ...) | `test_fastreload`, `test_killfeed`, `test_language`, `test_playercolors` |
| `initSpectators("<name>")` | only zPAM's systems: everyone who connects is a spectator, nobody is hurt, no bots. A mod with its own players replaces the callbacks it needs after it (`level.onAfterConnected = ::...`) | `test_gsc`, `test_match` (dedicated server), `test_teammates_preview` (own places and scenes) |

GSC names are case-insensitive and shared with the included files: a function of the mod must not have a name of
`_test.gsc` (`spawnPlayer`, `addBots`, `onStartGameType`, ...) - a compile error `function already defined`.

## Adding a test mod

```
tests/mods/<name>/<name>.cfg                        first line: // description shown in the selection, then: exec test_base.cfg
tests/mods/<name>/maps/mp/gametypes/<name>.gsc      the gametype: maps\mp\gametypes\_test::init("<name>") and its hooks
tests/mods/<name>/maps/mp/gametypes/<name>.txt      "Gametype name"
```

The cfg sets up the server and starts the map (`exec test_base.cfg`, `set g_gametype <name>`, `devmap mp_toujane`).
`test_base.cfg` has the strict settings: `developer 2`, `developer_script 1` (asserts, `/# #/` blocks, debug prints - a
script error stops the server with its call stack), `logfile 2`.

The gametype uses zPAM's systems through the base (`_test.gsc`):

- `initTestSystems()` is zPAM's `InitSystems()` without `rules::Init()` (it knows only zPAM's gametypes and asserts
  for others) and without the installation check (it fails for a `main` folder with old zPAM IWDs and spawns
  everyone outside the map)
- `addEventListener(...)` for zPAM events (the listeners of the mod run after the ones of the base),
  `level.onAfterConnected`, `level.onAfterPlayerDamaged`, `level.onAfterPlayerKilled`, `level.spawnSpectator` for the
  code callbacks
- only the zPAM modules the callbacks need: `_bots` (adding bots), `_weapons` and `_damagefeedback` (used by zPAM's
  damage callback) - not `InitModules()` (readyup, menus, ...)

`println` prints only with `developer_script 1`; `logPrint` writes to `games_mp.log` always.

## Automated runners

A test mod that checks itself gets a runner `tests/test_<name>.py` (not inside the mod folder - everything there is
zipped into the IWD). It uses `tests/testlib.py`: `Session` selects the mod, backs up the profile config, optionally
starts the local match server, starts the debug game (or a dedicated server) and talks to it through the control pipe
(`tools/game_pipe.py`), and at the end quits the game and restores the config; `check`, `request`, `wait_log`,
`screenshot` and `match_control` do the rest. Model: `tests/test_match.py`.

The environment variable `COD2X_GAME_DIR` runs the tests in another game folder than `bin/windows`, for example while another game runs
from it: a copy with its own `mss32.dll`, without the `*_CoD2x_*.iwd` files (the DLL writes them).

`tests/test_sensitivity.py` uses the mod `test_fastreload` for its weapons: the sensitivity while aiming down the iron sights
and in a scope.

`tests/test_zpam.py` is a test without a test mod: the automatic zPAM updates are off on a server with `fs_game`.
It runs the same 11 cases on the Linux server and on the Windows server (debug builds), and on Linux a 12th one:
the CoD2x update of `libCoD2x.so` from the fake master server, with a read-only and a writable game folder:

```
# Linux, not as root; GAME_DIR = game folder with cod2_lnxded and main/ on a Linux file system (not /mnt/c of WSL)
GAME_DIR=/home/cod2 python3 tests/test_zpam.py
# Windows, the game folder is bin/windows
python tests/test_zpam.py
```

It runs one or two dedicated servers in a copy of the game folder with small zip files as zPAM and a fake master
server, which the servers ask instead of `master.cod2x.me`. It checks the request of a server, a failing master
server, the folder a new version is installed into (game folder or home path - on Linux the usual `~/.callofduty2`),
a read-only game folder (the home path is used; with a CoD2x iwd file the server can not delete), no writable
folder, `fs_cod2xInstallPath`, a file with another content, two servers with a shared game folder (read-only with a home
path each, and writable), the block list and an empty server restarting its map to load the new version.

`tools/fake_master.py` is the fake master server, for any test of something the game sends to the master server:
`fake_master.FakeMaster` records every request, answers a path with the status and body the test sets and has files
to download. A debug server asks it with `+set sv_updateUrl http://127.0.0.1:<port>/api/updater/check` (the command
`sv_updateCheck` asks again); the other urls of the master server are constants of the source code. With
`by_path=True` it is a plain web server of a folder: the `sv_wwwBaseURL` of a test server, or cod2x.me for a debug
client (`+set cl_zpamUrl http://127.0.0.1:<port>/zpam` in place of `https://cod2x.me/zpam`); `tls=(cert, key)`
makes it an https server and `master.rate = 3 * 1024 * 1024` sends the answers slowly (bytes per second), for the
download screen. It also runs
standalone for manual testing: `python tools/fake_master.py` (port 8080), every request is printed.

A test with a match uses the local match server `tools/match_server/match_server.py` (port 28999): the predefined
match data are `tools/match_server/matches/<id>.json` (`5v5`: two maps, two teams of 5 + 1 substitute with the logins
`tc-a1` .. `tc-a6`, `tc-b1` .. `tc-b6`), created with `match create "http://127.0.0.1:28999/match/<id>"`. Its control
API lets a test serve other match data, answer with errors or late, and read what the game uploaded (`match_control`).
The same server works for manual testing; the uploads of the game are printed and saved (see its `--help`).

## Unit tests (no game)

Code without the engine is tested directly in C++, `tests/unit/test_<name>.cpp`. The runner builds it with the sources it
tests and runs it, in a few seconds, on Windows and Linux:

```
python tests/test_data_delta.py    exit 0 = passed, 1 = a check failed, 2 = not built or crashed
```

`test_data_delta` - the changes of the texts the server sends to the clients (`src/shared/data_delta.cpp`, used by the
scoreboard and the context menu) and their escaping: exact deltas, all lengths, names with UTF-8 letters and colors, random
edits, wrong deltas. What can be changed after a release, so older clients, servers and demos still work, is in `src/shared/server_data.cpp`.
`tests/data/scoreboard_format_<version>.json` are the texts of the released formats, read by the scene `format` of
`tests/test_scoreboard.py`; a new format gets a new file: `python tests/test_scoreboard.py --save-format <version>`.

## test_gsc

The GSC functions of CoD2x that need no client, on a dedicated server, run automatically:

```
python tests/test_gsc.py           exit 0 = passed, 1 = a check failed, 2 = the server crashed
```

The gametype runs its checks once the map starts and writes `CHECK PASS|FAIL <text>` and `TESTS DONE ...`; the runner
reports them. It checks that values pass between the scripts and CoD2x unchanged (the debug functions `test_return*`
for each type, `test_getAll` with every parameter type and a function that CoD2x runs), `stripColorCodes`, and the
player methods on a bot (`test_playerGetName`, `getIp`, `getHWID`, `getCDKeyHash`, `getAuthorizationStatus`,
`getViewOrigin`, `getStance`, `isUsingTurret`). Logs: `bin/windows/mods/test/gsc_results/`.

## test_killfeed

Gametype `test_killfeed`. You spawn right away with a scoped kar98k, M1 Garand and grenades. Six bots are added
and lined up in front of you. Every 3 seconds the next test case runs: a bot kills another bot (or itself, or falls)
and the case calls `obituary` with its own arguments. The case and the expected killfeed line are printed in the
center of the screen, to the console and to `games_mp.log`.

```
e4 4 icons
[springfield] [wallbang] [noscope] [headshot] [extra]
```

The game has no wallbang / no-scope icons, stock materials stand in for them (a real mod has its own):
`wallbang` = `hint_mantle`, `noscope` = `stance_stand`, `extra` = `objpoint_star`, `extra2` = `headicon_dead`.

Cases (`scr_test_list 1` prints them):

- `v1` - `v8` vanilla: no icons, the killfeed must look like with an old mod, also `MOD_HEAD_SHOT` shows only the
  headshot icon
- `e1` - `e18` extended: icons with the weapon, 4 icons, more than 4, undefined / empty icons, the weapon icon passed
  again, the same icon twice, melee, square icons, weapon without a kill icon, suicide, falling, you as the attacker,
  between normal game messages, all bots at once
- manual only (`scr_test_case <id>`): `m1` a bot kills you, `x1` / `x2` script errors (icon not precached, number
  instead of a shader name) - with `developer_script 1` the error stops the server, as it should

Your own kills use the real kill, as a mod would do it: wallbang (`sv_wallbang 1` in the cfg, flag 64 in `iDFlags`),
no-scope (sniper rifle with `playerADS() < 1`), headshot. `scr_test_real_icons 0` calls `obituary` without icons, as
an old mod.

Server cvars:

```
scr_test_auto 0              stop the cases (1 runs them)
scr_test_interval 3          seconds between the cases
scr_test_case e4             run one case now
scr_test_list 1              print the cases to the console
scr_test_bots 6              number of bots
scr_test_lineup 1            line up the bots in front of you again (after you moved, e.g. behind a wall)
scr_test_lineup_distance 256 distance of the bots
scr_test_real_icons 1        icons for your own kills
scr_test_onehit 1            your hits kill with one shot
scr_test_hint 0              no case text in the center of the screen
```

Client things to try while the cases run:

```
cg_gameMessageScale 1.5
cg_gameMessageOffsetX 200
cg_gameMessageOffsetY -100
cg_gameMessageWidth 20                          the victim goes to the next line
name "^1Very^2Long^3Player^4Name^5With^6Colors"  long names with "e16" (scr_test_case e16)
```

`python tests/test_noprint.py` runs this mod with `+set cl_noprint 1`: the game starts and nothing is printed, with
`cl_noprint 0` the game messages and the killfeed show again (automated).

## test_match

The match system (`src/shared/match.cpp`, GSC functions in `gsc_match.cpp`) on a dedicated server, run automatically:

```
python tests/test_match.py           exit 0 = passed, 1 = a check failed, 2 = the server crashed
python tests/test_match.py --keep    the server stays running at the end
```

The runner starts the local match server with a token and a dedicated server with the mod (no map: the first
`match create` loads it), then creates matches through the control pipe and checks the console, the GSC results and
what the match server received:

- `match create` errors: unknown match (404), missing token (401), invalid match data (the error is uploaded), no
  match server, a match server slower than the 5 s timeout
- the match `5v5`: first map, `sv_hideServerIp` from the data, `matchGetData` of every value, a second create refused
- bots with match logins (`test_playerSetUserinfo`): `matchPlayerIsAllowed`, `matchPlayerGetData` in team 1, team 2,
  with an unknown login and without one
- `matchSetData` / `matchPlayerSetData` / `matchUploadData` (the uploaded JSON, the error callback when the match server
  answers 500), `matchClearData`
- `matchRedownloadData`: a player added to the match data, a changed match id / map rotation refused
- a map change keeps the match and its data; `matchCancel(reason)`, `match cancel` and `matchFinish`
- then a client (a window): `match create` in the startup config with maps of `zpam_maps_vX.iwd` in `main`, which is not
  loaded in the menu; a map that is really missing is still refused

The gametype runs the GSC match functions on command: the runner sets `scr_test_cmd` to `<seq> <command> <args>`, the
gametype writes `RESULT <seq> <key>=<value>` lines and `DONE <seq>` (commands: see `test_match.gsc`). It also logs zPAM's events, e.g. CoD2x's `CodeCallback_StopGameType`
before a map change (`EVENT onStopGameType ... source=fast_restart activated=1`). Logs and uploads:
`bin/windows/mods/test/match_results/`.

## test_language

Hud elements and messages with localized strings from `localizedstrings/test_language.str` (english, french, german,
czech, polish, russian in one file), plain strings chosen on the server with `getLanguage()`, font samples.

- The `.str` file is UTF-8. CoD2x converts it to the code page of the fonts of the player when it is loaded (cp1252
  western, cp1250 czech / polish, cp1251 russian, ...), the game itself has no Unicode.
- `loc_language` (the engine language) needs the localized IWDs of the language in `main` (`localized_<language>_iw*.iwd`),
  a language without them falls back to the language of the install.
- The texts of the languages and the CoD4 fonts are in the CoD2x language IWD (`main/localized_CoD2x_01.iwd`). Run it with
  `+set loc_textLanguage czech`, `french`, `russian`, `hungarian`, ... In the game `F5` = `cl_fontStyle cod4`, `F6` = fonts of the game, `F7` = `cl_fontStyle arial`.
- Two languages at once: a listen server in english (`+set developer 1` logs every game message as
  `game message (<bytes>): <text>`) and a second game with `+set loc_textLanguage german` connected to it. The cases
  run for the host only; `kickplayer` / `kickplayerplain` kick the second player (its disconnect dialog shows the
  reason in german). `set g_cod2x 6` on the listen server shows the vanilla behaviour on both games.
- Each `&&N` may appear only once in a `.str` string: the game rejects the string and stops reading the rest of the
  file (the `FILL` / `CUT` strings are built for this rule).
- `python tests/test_language.py` runs these cases and compares the texts the debug build logs. Screenshots and logs:
  `bin/windows/mods/test/language_results/`.
  - `hint_*` with g_cod2x 7 and 6 (`hint string: <text>`): a stock hint shows the key of +activate ("Hold USE [F] to
    plant explosives"), a hint with parameters shows the parameters.
  - `name_*` in English and Czech (`game message (<bytes>): <text>`): the name of a player with text codes, given as a
    string (`self.name`) and as the player entity, is the same: `Hráč Reaper^7 se připojil k Ose`.
  - `style_*`: the CoD2x text codes of a parameter end behind it, the vanilla `^N` colors the rest like before.
  - old mods in Czech, only screenshots to look at: `objective_scoreboard` (the wrapped objective text has no word twice),
    `menu_names` (player names in an edit field with `decoration`, like the weapon menu of zPAM: in their colors, one per
    line).
- `python tests/test_demo.py` records two demos with this mod (within one round, over a `fast_restart`) and plays them:
  `g_cod2x` is the one of the server from the start of the demo to its end and the messages are translated the same way.

## test_playercolors

Gametype `test_playercolors`, run automatically by the debug game's control pipe (`tools/game_pipe.py`):

```
python tests/test_playercolors.py           exit 0 = passed, 1 = a check failed, 2 = the game crashed
python tests/test_playercolors.py --keep    the game stays open at the end
```

The runner starts the local match server (`tools/match_server`, match `5v5`), the game creates
the match (`match create`, mp_toujane) and logs you in as the first player of team 1. You stand on a spawnpoint of the allies,
8 bots in a row in front of you, each with another weapon: six allies (five logged in, one not) and two axis, their
`match_login` is set with the debug GSC method `test_playerSetUserinfo`.

The gametype gives the players of a match their colors (`setPlayerColor`) and writes the expected color of every bot
(`EXPECT <name> <color>`), the runner compares it with what the client received (the `color` column of the pipe command
`players`, `rrggbb` or `-`; the two axis have `-`, the colors of enemies are not sent): while you play, when you follow a teammate
(`scr_test_case dead`), without the colors of you and a teammate (`remove`), after `map_restart(true)`, when CoD2x keeps the colors
(`restart`), and after `match cancel`, when nobody has a color. It also checks the default teammates settings and
`sv_matchActive`. Two screenshots (playing, following) and the logs: `bin/windows/mods/test/playercolors_results/`.
