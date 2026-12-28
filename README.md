# CoD2x
![alt text](images/cod2-window.png)

CoD2x is a modification of Call of Duty 2. It is build on top of 1.3 version.
It focuses on fixing bugs and adding new features to the game.

⚠️ Disclaimer
- The CoD2x patch is a community-made, unofficial modification for Call of Duty 2.
- It is provided free of charge, “as is”, without any warranty of functionality or support.
- You use it entirely at your own risk. The authors are not affiliated with Activision or Infinity Ward and take no responsibility for any issues or damages resulting from its use.
- To use this patch, you must own a legitimate, original copy of Call of Duty 2 purchased from an official distributor.
- This software may be terminated or withdrawn at any time

# Version history
- 2026-11-12 - 1.4.7.1-test.1 - *current testing*
- 2026-04-07 - **[1.4.6.8](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.8)** - **current**

<details>
  <summary>Older versions</summary>

- 2026-03-27: **[1.4.6.7](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.7)**
- 2026-03-25: **[1.4.6.6](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.6)**
- 2026-03-24: **[1.4.6.5](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.5)**
- 2026-02-22: **[1.4.6.4](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.4)**
- 2025-11-18: **[1.4.6.3](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.3)**
- 2025-11-06: **[1.4.6.2](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.2)**
- 2025-11-04: **[1.4.6.1](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.6.1)**
- 2025-07-25: **[1.4.4.6](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.4.6)**
- 2025-07-12: **[1.4.4.5](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.4.5)**
- 2025-07-04: **[1.4.4.4](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.4.4)**
- 2025-06-27: **[1.4.4.3](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.4.3)**
- 2025-06-23: **[1.4.4.2](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.4.2)**
- 2025-06-20: **[1.4.4.1](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.4.1)**
- 2025-06-08: **[1.4.3.5](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.3.5)**
- 2025-06-06: **[1.4.3.4](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.3.4)**
- 2025-06-06: **[1.4.3.3](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.3.3)**
- 2025-06-02: **[1.4.3.2](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.3.2)**
- 2025-05-25: **[1.4.3.1](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.3.1)**
- 2025-03-06: **[1.4.2.3](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.2.3)**
- 2025-03-02: **[1.4.2.2](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.2.2)**
- 2025-01-23: **[1.4.2.1](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.2.1)**
- 2025-01-23: **[1.4.1.1](https://github.com/callofduty2x/CoD2x/releases/tag/v1.4.1.1)**

</details>


# Features

#### Changes
- Dialog "Run in safe mode?" is removed
- Dialog "Set Optimal Settings?" and "Recommended Settings Update" is removed
- New text in the console to indicate that CoD2x is loaded
- Changed auto-update server with ability to download the latest version of CoD2x
  - ![alt text](images/cod2-auto-update.png)
  - the update check and the download go over HTTPS (UDP is used only as a fallback for the check), the download runs in the background and a failed install is reported; game instances sharing one folder update safely
- Ability to connect both original 1.3 servers and new 1.4 servers
- New server errors descriptions when non-compatible clients tried to connect to the server
  - ![alt text](images/cod2-different-version-error.png)
- Fixed black screen on startup - caused by missing microphone / sound device
- Added requirement to run the game as administrator to fix problems with VirtualStore folder and the need to have write access into Program Files folder (as it was possible in Windows XP)
  - ![alt text](images/cod2-run-as-admin.png)
- Fixed "+smoke" bug
- Animations - https://www.youtube.com/watch?v=oQkTuwQnI-8
  - Reworked the player character animations
    - Stance animation
      - crouch-prone peak
      - crouch-stand peak
      - prone-crouch peak
        - ![alt text](images/cod2-stance-fix.gif)
        - ![alt text](images/cod2-clip-fix.gif)
    - No leg swing
    - Nade throwing animation is canceled imidiately when the player crouches / prones
    - Head movement on ladder - head is rotated according to player's yaw angle
    - Prone high body fixed
    - Weapon stabilization
      - Torso rotation now match the player's yaw angle
      - It fixes weapon "waving"
      - It fixes diagonal bug
- Fixed "iwd/sum name mismatch" error caused by too many iwd files
- Fixed negative protocol number when formating IP and port
- Disabled console prints:
  - localized string warning
  - Bot warning prints
  - "==== ShutdownGame ===="
  - "gamename: Call of Duty 2"
  - "gamedate: Jun 23 2006"
- Smaller font size of text
  - When downloading IWD file
  - Text "RECORDING" in the left bottom corner when recording demo
- Behavior tweaks: automatically set `developer 2` and `sv_cheats 1` when playing demos
- Increased number of visible cvars in console
- Increased dvar limit from 1280 to 4096
- DDoS protection via rate limiter for incoming UDP packets
- Shogun consistent pellet spread
  - ![alt text](images/pellet_spread.png)
  - changeable via new cvar `g_shotgun_spread_fix`
- Volumetric smoke grenades (Windows DX7 and DX9), off by default
  - enable with `set sv_v_smoke 1` in the server config and keep the mod's smoke type
  - `sv_v_smoke_width` scales the horizontal radius (default 1.8), `sv_v_smoke_height` adjusts height (default 1.5) and `sv_v_smoke_bloom_time` sets expansion time in seconds (0 uses `sv_v_smoke_bloom_rate`)
  - adjust overall brightness with `sv_v_smoke_brightness` and darkening at the base with `sv_v_smoke_height_gradient`
  - the client includes the renderer and assets in `mss32.dll`. Older servers can opt in with `sets sv_v_smoke_policy "v1"`
  - the client defaults to `/v_smoke_resolution auto`. Each cloud group renders at half resolution until its estimated screen coverage reaches 55%, then at quarter resolution until coverage drops below 40%. The weapon mask stays at full resolution.
  - saved `half`, `quarter` and `full` settings still apply. Use `/v_smoke_resolution auto` to enable adaptive resolution on an existing profile.
  - smoke expands downward by half the dome height as it blooms. The cloud grows independently of walls and impacts. Stock and custom maps need no baking.
  - overlapping clouds share one volume pass in groups of up to four. Additional groups draw separately.
  - during smoke, `/v_smoke_status` shows the selected mode and the last pass's view size, depth texture size, MSAA type, weapon mask, cloud count and actual resolution (`rendered=`). `mask=per-sample` indicates that the weapon edges use the game's AA sample coverage.
  - clients without a compatible renderer keep the original smoke effect
- Bullet penetration through walls (wallbang), off by default - `sv_wallbang 1`
  - only rifle bullets (weapons with `MOD_RIFLE_BULLET`: rifles, BAR, Bren, MP44, FG42, MG turrets)
  - each wall uses `thickness / max thickness` of the bullet's penetration power, the bullet stops when it is used up; damage behind the wall is `sv_wallbang_damage * remaining power` (falls linearly to 0)
  - `sv_wallbang_depth` (24) - max wall thickness in units, multiplied by `sv_wallbang_surface_<type>` per surface type, defaults are relative to wood by real-world bullet protection of the material (`cloth`/`paper`/`foliage` 4, `wood` 1, `plaster` 0.8, `dirt` 0.6, `sand` 0.4, `brick` 0.25, `concrete` 0.15, `metal`/`rock` 0.1, ...), `none` 10 (caulk / nodraw faces without material - as if not there), weapon clip and sky are never penetrable
  - `sv_wallbang_damage` (0.6), `sv_wallbang_maxWalls` (2), `sv_wallbang_debug` (prints the results to the shooter)
  - bullet impact effect is spawned on both sides of the wall
  - damage of a penetrated bullet has flag `64` in `iDFlags` of `CodeCallback_PlayerDamage` (e.g. to skip the hit indicator)

#### Improvements
- Added windowed and borderless window mode:
    - windowed mode: `r_fullscreen 0`
    - borderless mode: `r_fullscreen 0` and `r_mode [screen resolution]`
    - fullscreen mode: `r_fullscreen 1` (default)
- Added support for rinput (raw input for mouse movement) 
    - ![alt text](images/cod2-rinput.png)
    - `m_rinput 0` - turned off, uses Windows cursor possition to get movement (default)
    - `m_rinput 1` - raw mouse movement, dedicated thread, as external Rinput application
    - `m_rinput 2` - raw mouse movement, integrated directly into the game
    - The game is also measuring the refresh rate of the mouse:
        - ![alt text](images/cod2-rinput-hz.png)
        - `m_rinput_hz` - shows the current refresh rate of your mouse in real time
        - `m_rinput_max` - shows the maximum measured refresh rate
    - If the external Rinput application is used, the internal `m_rinput` is automatically turned off
- Added possibility to restrict FPS via mod (like zPAM) into range 125 - 250 using new cvar `com_maxfps_limit` (the cvar is cheat protected and can be set only by the server)
  - ![alt text](images/cod2-com-max-fps.png)
- Ignoring custom IWD mods on game start to avoid runtime errors (only files starting with 'iw_' or 'localized_' are loaded)
- Set sv_cheats 1 on disconnect to allow to play demo without the need to do devmap
- Improved error message `recursive error after: Can´t create Dvar 'xxx': 1280 dvars already exist`:
    - ![alt text](images/cod2-error-dvars-1280.png)
- Added informative texts into console with changes that has been applied when connected to the server:
    - ![alt text](images/cod2-changes-console.png)
- Added crash reporter
  - ![alt text](images/cod2-crash-error.png)
  - crashes and fatal errors on Windows and the Linux server are caught and a report (stack with function names, registers, system info, GPU and driver) is sent over HTTPS to the CoD2x server for analysis; a report that can not be sent is sent again on the next start
  - the crash dialog can restart the game or show the crash details; its buttons are blocked for the first 3 seconds, so a key or a click from the game does not close it
- Added process freeze detection
  - ![alt text](images/cod2-freeze-error.png)
  - It can be disabled by setting `/com_freezeWatch 0`
- Detection of incompatible programs and known cheats loaded into the game - incompatible software that crashes the game (Xfire) is named with an advice how to fix it, known cheat DLLs stop the game with an error
- PunkBuster is never loaded (client, listen server and Linux server) - it is dead and `pbcl.dll` crashed the game; `cl_punkbuster` / `sv_punkbuster` are always 0 and "Join server" on a server with PunkBuster connects directly
- Tickrate
  - ![alt text](images/cod2-tick-wireshark.png)
  - Server FPS maximum increased from 30 to 40 (`sv_fps 40`)
  - Client max snaps increased from 30 to 40 (`snaps 40`)
  - Client max packet value increased from 100 to 125 (`cl_maxpackets 125`)
    - This allows to send exactly 125 packets at 250FPS (instead of ~83.3)
- HWID
  - An unique hardware ID is generated for each computer
  - The HWID is used to ban cheaters on the server via commands `/banClient <clientId>` and `/unbanAll` (bans are saved in file `main\ban.txt`)
  - The HWID is replacing GUID that was generated by PunkBuster, which is no longer supported
  - The HWID is an non-zero unsigned 32-bit integer, like `560978975`
  - You can see your HWID in the game by checking cvar `/cl_hwid`
  - ![alt text](images/cod2-hwid.png)
- Added possibility to change the master via cvars
  - client: `cl_masterServer`, `cl_masterPort`
  - server: `sv_master1`, `sv_master2`, `sv_master3`
    - `sv_master1` is forced to be `cod2master.activision.com`
    - `sv_master2` is forced to be `master.cod2x.me`
    - `sv_master3` is customizable
- New cvar `sv_cracked` to make the server accept players with invalid CDKEY
- New cvar `showPacketStrings` to show network communication data
- New cvar `sv_hideServerIp` to hide the server IP address at the bottom of the scoreboard (hostname stays visible), preventing the server address from leaking on streams
  - automatically enabled when the match data contains `"hideServerIp": true`, restored when the match ends
- New client cvar `cl_hideServerIp` for streaming - hides the server IP address on the scoreboard on any server and masks IP addresses in all texts on screen (console, menus, `/connect` while typing) - `connect 94.199.215.103:10405; password abc` is shown as `connect **.***.***.***:*****; password abc`
  - the server enforces the same with `sv_hideServerIp` while the client is connected, no matter the client setting
- Search field in the server browser (menu Join Server) - shows only servers with the text in the hostname or the map name (`mp_farmhouse` or `Beltot`), the list updates while typing, upper / lower case and color codes are ignored
  - cvar `ui_browserFilterText` holds the search text
- Server names in the server browser are shown whole, as much as fits into the column (vanilla cuts them to 19 bytes, color codes included), in the right letters for UTF-8, Cyrillic and Central European names
- Bots are counted separately in the server browser, like on [master.cod2x.me](https://master.cod2x.me/): `8 (12) / 64` is 8 players and 12 bots; the list is sorted by the players without the bots
- Menu Demos in the main menu - list of the recorded demos from `main/demos` and from the folders of mods, also in subfolders, the newest first: name, map, player who recorded it, server, date and length
  - a click on a column sorts the list, the search field looks in all the names; the details show also the picture of the map, game type, number of players, IWD files, mod and size
  - Play (also double click or Enter), Rename, Delete (to the Recycle Bin), Open Folder, Refresh
  - the demo is played in the web browser, in the demo player that is part of CoD2x: go to any time, free camera, all players, movie editor with export to video, list of all your demos to choose another one. It works offline with the files of your game (also of the mod), nothing is downloaded or uploaded. It plays on when the game is closed. The player opens as a window of its own, maximized on the monitor of the game: in the default browser if it is Chrome, Edge, Brave or Vivaldi, else in Edge of Windows (Firefox can not open such a window); without Edge it is a new tab of the default browser. `/demo <name>` still plays a demo in the game
- New commands `/increase` and `/decrease` to increase or decrease the value of a cvar
- Reversed function for third person, added new cvar `cg_thirdPersonMode 1` that rotates directly around player without collision with the world
- Stable FPS - settings of the game process (saved in the config, also in the menu Graphics -> Performance)
  - `com_affinity` - processors the game runs on: `0` all (default), `1` performance cores (without the efficiency cores), `2` no hyper-threading (one logical processor per core), `3` both; a mode the computer does not have means all processors. `com_affinity` of 1.4.6.8 and older (number of processors) is reset to all processors once
  - `com_priority` - priority of the process: `0` as the game was started (default), `1` above normal, `2` high; it replaces `r_autopriority` (the game does not drop to idle priority in the background any more)
  - `com_frameSleepType` - how the FPS limit (`com_maxfps`) waits for the next frame: `0` original (`Sleep(0)`, default), `1` precise clock and busy wait, `2` precise clock, sleep on a high resolution timer, then busy wait - the original clock moves only once per Windows timer tick, so frames are uneven
  - `com_timerResolution 1` (default) - requests 0.5 ms timer resolution from Windows (`0` = 1 ms) and opts out of the Windows 11 power throttling that ignores it - no need for tools like ISLC; can be changed in game
  - `fpstune` command (button Find Best Settings in the menu) - loads `mp_toujane` with bots, measures every combination of timer, frame sleep type, priority and processors for about 2 minutes, with and without the FPS limit, and keeps the one that holds the FPS most evenly; `fpstune restore` puts the previous settings back, `fpstune reset` sets the defaults, `fpstune` while measuring stops it
- Fixed sounds of invisible players caused by PVS
- Changeable LODs (Level of Detail) for models, also the players
  - `r_lodScale <value>` (0 - 1, saved in the config), in the menu Graphics -> Quality -> Model Detail
    - `r_lodScale 1` (default) - original LODs
    - `r_lodScale 0.5` - better model detail in distance
    - `r_lodScale 0` - best model detail in distance
- Color adjustment of the 3D scene (film tweaks, like in CoD4), the same in DX7 and DX9, HUD and menus are not changed
  - all values are saved and applied immediately, the defaults change nothing
  - `r_filmTweakEnable 1` (default) - master switch
  - `r_filmTweakContrast 1` (0 - 4), `r_filmTweakBrightness 0` (-1 - 1), `r_filmTweakGamma 1` (0.5 - 2)
  - `r_filmTweakSaturation 1` and `r_filmTweakSkySaturation 1` (0 - 2) - separate saturation of the world and the sky
  - `r_filmTweakColor "1 1 1"` - red, green and blue multipliers (0 - 2)
  - `r_filmTweakDarkTint "1 1 1"` and `r_filmTweakLightTint "1 1 1"` - color of the dark and bright parts (0 - 2)
- `r_gamma` works in windowed and borderless mode too - applied to the whole frame by the game itself, the monitor gamma is not changed anymore (no wrong colors on the desktop after alt-tab or a crash)
- Translations for mods: a `.str` file can have all languages, each player gets the `LANG_` line of his game language (`LANG_ENGLISH` when there is no translation) - vanilla loaded the last `LANG_` line for everybody
  - works for localized strings in hud elements (`setText(&"...")`, `label`), `iprintln(&"...", ...)` / `iprintlnbold` and menus
  - a `.str` file of a mod, of zPAM or of the install that replaces a file of the game (`menu.str`, `mp.str`, ...) and does not have the language of the player: the strings whose English text it did not change are translated from the CoD2x language IWD, the changed ones stay as the mod has them
  - Options -> Game -> General -> Language (shown always, vanilla shows it only with `developer 1`; only the languages of the localized IWDs of the install - grey with the language of the install when it has one language or with other texts; "As installed" = `loc_language auto`), Text Language (`loc_textLanguage`: Same as language / English / the game languages of the CoD2x IWD / the CoD2x translations) and Font Style (Original / CoD4 / Arial = `cl_fontStyle`, grey for the asian languages and thai, which keep the fonts of the game), applied by "Apply language change"
  - `loc_language` is an enum with the names of the languages: `loc_language czech` (a number like `14` still works), applied by `vid_restart` or the next game start; `loc_language` and `loc_textLanguage` from the config are applied at game start (vanilla waited for a `vid_restart`)
  - `loc_language auto` (`0`, the default and the value of the vanilla configs) - the language of the localized IWDs of the install, as in vanilla (a polish install stays polish, a chinese one chinese); any other value is the language chosen by the player on an install with more languages (a language without its localized IWDs is `auto`); English texts on a localized install: `loc_textLanguage english` (replaces `loc_forceEnglish`, which is not registered any more - a `loc_forceEnglish 1` of an old config becomes `loc_textLanguage english`; the fonts of the install are kept like in vanilla); `+set loc_language` on the command line wins
  - texts in another language: `loc_textLanguage english`, `french`, `german`, `italian`, `spanish`, `russian`, `polish`, `czech` (the texts of the game from the CoD2x IWD) and the CoD2x translations of the languages the game does not have: `loc_textLanguage hungarian`, `portuguese` (Brazil), `croatian` (also for Bosnian and Serbian Latin), `turkish`, `dutch`, `slovenian`, `danish` (the menu row Text Language) - only the texts and the fonts (one font with the letters of every language, also the ones the game fonts do not have), `loc_language` stays the language of the game (its voices and localized assets); the menus and the multiplayer texts are translated, the rest is English
  - the server knows the language of the player: client cvar `cl_language` (read-only, sent in the userinfo, the text language of `loc_textLanguage`, else the game language), GSC `player getLanguage()`
  - `.str` files can be UTF-8 (with or without BOM) - converted to the code page of the fonts of the player when loaded (cp1252 western, cp1250 czech / polish, cp1251 russian, ...), characters his fonts do not have are shown as `?`
  - example mod: `tests/mods/test_language`
- Font styles: `cl_fontStyle original` (default) - the look of the fonts of the game, `cl_fontStyle cod4` - CoD4 fonts, `cl_fontStyle arial` - Arial; applied by an automatic `vid_restart`
  - one font per style with the letters of every language but the asian ones and thai (`fonts/<style>/<font>` of the CoD2x language IWD); a missing font falls back to the original style, then to the font of the game
  - the asian languages and thai keep the fonts of the game (`fonts/<language>/<font>`)
  - the console font is the one of the language too (vanilla used the western console font for the czech game)
- Game languages for everybody: CoD2x has the texts of the game in English, French, German, Italian, Spanish, Russian, Polish, Czech, and the CoD2x translations to Hungarian, Portuguese, Croatian, Turkish, Dutch, Slovenian and Danish, and fonts with the letters of all these languages (`main/localized_CoD2x_01.iwd`, extracted automatically) - every player can switch in the options menu (Text Language) or with `loc_textLanguage`, also with the English version of the game
  - a localized IWD - not checked by pure servers, works on every server; vanilla ignores it (`CoD2x` is not a language)
  - the English localized assets (menu texts, sounds) are the fallback of everything a language does not have
  - any IWD named `localized_<language>_*.iwd` makes a language selectable too (the localized versions of the game)
  - world textures that exist only in the localized IWDs of the game (barrels, crates, flags, ...) are used only in their official version - a localized IWD or a loose file in a localized folder (`main/<language>/`) can not replace them, also on pure servers
  - built from the localized versions of the game (`tools/language_iwd`, its content is in `src/embedded/localized_CoD2x_01`)
  - sharing of language files, to add more languages: once per game start the client lists the language files of its localized IWDs (`.str` texts, fonts, font materials and images - name, CRC32 and size, read from the zip directory) and sends the list to the master server, which asks only for the files it does not have yet; a list that did not change is not sent again
- Disabled VirtualStore folder redirection by checking for privileges
- New GSC functions - list in [GSC functions](#gsc-functions)
- Match system
- Automatic demo uploading
- Detection of uninitialized sound system
- Radar
- vMIX support
- URL protocol to launch the game from web links: `cod2x://`
- Player names are colored only on the scoreboard - everywhere else (killfeed, chat, name under the crosshair, "You killed ...", "Following ...", "Fragged by ...", rename, disconnect and `iprintln` messages) the name is shown without color codes, double colors (`^^11`) included. For HUD texts made by mods use the new GSC function `stripColorCodes`.
- Game messages and killfeed
  - position and size of the game messages (`iprintln` and the killfeed) via `cg_gameMessageOffsetX`, `cg_gameMessageOffsetY` (offset in 640x480 units, default 0) and `cg_gameMessageScale` (0.5 - 3, default 1)
  - the killfeed line is wrapped by the vanilla cvar `cg_gameMessageWidth` (characters, default 70) like other game messages
  - extra killfeed icons after the weapon icon (wallbang, no-scope, headshot, ...) - only when the mod turns them on via the extended GSC function `obituary` (see [GSC functions](#gsc-functions)), mods that do not use it have the vanilla killfeed; on servers older than 1.4.7 the killfeed is vanilla
- Bullet trace debugging (`cg_debugBullets`);
- Automatic zPAM updates on servers that already have zPAM in `main`, run without `fs_game` and have `sv_wwwDownload` and `sv_wwwBaseURL` set - new version is downloaded in background on server start and regularly while the server is running, and loaded on the next map change or full `map_restart` unless a match is running (an empty server restarts the map on its own). Disable with `sv_updateZpam 0`. Versions are tracked in `main/zpam.json`. A folder can be shared by more servers, each one switches on its own. When CoD2x is rolled back, the zPAM versions the older CoD2x can't run are blocked before the older CoD2x is installed, so they are not loaded after the restart.
- Added support for `https://` in `sv_wwwBaseURL` (certificates are not verified), `http://` works the same as before.
- Missing zPAM iwds are downloaded directly from `https://cod2x.me/zpam`, even if the server has `sv_wwwDownload` disabled. If the file is not there, the client asks the server for it as usual. Requires `cl_allowDownload 1` and `cl_wwwDownload 1`.
- Smarter IWD handling and configs: always use `main/config_mp.cfg`; improved filtering to prevent sum/name mismatch; for demos only IWDs used at record-time are loaded; for listen servers only the latest zPAM files are loaded; assets in `movie` are included for demo playback.
- CoD2x IWDs (`iw_CoD2x_01.iwd`, `iw_CoD2x_02.iwd`, ..., `localized_CoD2x_01.iwd`) are extracted automatically into `main` and loaded on every server (CoD2x, older CoD2x, vanilla) - they are outside the pure check. A released IWD is never changed, new assets go into the next number. Files with a CoD2x IWD name that are not of the running version are deleted. A Windows dedicated server does not write, delete or load them, so it can share the folder with a client.
- New command `/fs_processedList` (Windows) - prints the IWD files the game loaded and ignored, for the current and the previous file system session (e.g. before the last disconnect)
- Listen server (server started from the game menu): zPAM maps and gametypes work on the first map (`+set g_gametype strat +devmap mp_carentan_fix` failed with "Can't find map"), loose `.gsc` scripts are found after every map change
- The cursor of the menus moves by real pixels (vanilla: by 640x480 units - 2.5 pixels of a 1600 wide screen): in fullscreen one step of the mouse is one pixel like the cursor of Windows, windowed it follows the cursor of Windows exactly; the color picker and a click in an edit field use the exact place
- Menu files: up to 512 loaded menus instead of 128 (the game stopped with "UI_AddMenu: Maximum number of menus 128 exceeded." - the menus of the game, CoD2x and a mod in a match together reach it)
- Menu files: `ownerdraw 503` is a box with the color of the cvar of the item (`dvar "con_inputBoxColor"`; a cvar of 3 or 4 numbers 0 - 1 or a text `"r g b"`; a cvar of numbers registered with a max over 1, like the tints `r_filmTweakDarkTint` 0 - 2, goes up to its max - the brightness of the picker goes over 1, a line marks 1; `forecolor` is shown while the cvar is empty). A click opens a color picker popup (square with the saturation and the brightness, a bar with the hue and, for a color of 4 numbers, a bar with the opacity, the color over a checkerboard and the value of the cvar); the cvar changes at once, OK keeps it, Cancel and ESC put back the value it had
- Menu files: a slider (`ITEM_TYPE_SLIDER`) and its value (`ITEM_TYPE_DECIMALFIELD`) work also with one number of a cvar with more numbers (`dvarfloat "cg_hudChatPosition[1]" 150 20 480`), with a divided value (`dvarfloat "cg_chatTime/1000" 12 1 30`, milliseconds as seconds), with a reversed value (`dvarfloat "1-r_lodScale" 0 0 1` shows `1 - r_lodScale`, the slider goes the other way) and with integer, bool and enum cvars (a slider of an integer cvar crashed the game)
  - `dvarfloat "<name>" <default> <min> <max>` - the default, min and max are in the numbers the slider shows
  - the forms can be combined: `"1-name[index]/divisor"` shows `(1 - the number) / divisor`; the offset starts with a digit or `.` (`1-`, `0.5-`, `100-`)
  - a plain float cvar works like in vanilla; a cvar or a number that does not exist shows 0 and is not set
- Options of the multiplayer: one menu in place of Options and Multiplayer Options (Game Settings), with the tabs Game, Controls, Interface, Graphics and Audio in the top bar and the sections of a tab under them. The right side shows the preview (the HUD, the console, the player name) and the information about the row under the cursor: a description of the setting (all settings, in all languages), why a grayed out row does nothing, how a change is applied (at once, by Apply with a restart of the renderer or the sound, by Apply Language Change, after a restart of the game) and the cvar it changes; a black gradient over the screen keeps the rows readable; Back and Apply are in the bottom bar; the texts are 10 % smaller than in the vanilla options; with `com_writeConfig 0` a warning says that the changes are not saved. The menus are in `ui_mp/` only - single player has its vanilla options again. The rows are written with the macros of `ui_mp/cod2x_options.h` (one line a row)
  - Game - General: Language, Text Language, Font Style, Enable Console, Allow Downloading, Hide Server IP (`cl_hideServerIp`) in place of the PunkBuster row, Save Changes to Config (`com_writeConfig`), Enter Key Code
  - Game - Player Name: the name and the text codes a name can have; the right side shows the name as the scoreboard shows it. The codes (`^0`-`^9`, `$0`-`$9`, `&0`-`&9`, `@0`-`@9`, rainbow, bold and console font, background) are each shown in its color on a transparent black box
  - Controls: Look (also Machine Gun Sensitivity `sensitivity_MG`, Scope Sensitivity `sensitivity_scope`, Raw Mouse Input `m_rinput`), Move, Shoot, Interact (also the keys of the multiplayer: chat, team chat, quick chat, weapon menu, votes; the voice chat key is grayed out). Set Default Controls is not there
  - Interface - HUD (with a preview): Draw HUD, Enable Crosshair, Crosshair Color (color picker), Cursor Hints (`cg_cursorHints`: the animation of the "Press F to ..." icon - off, pulse, pulse one way, fade, static), Show FPS (No / Detailed = `cg_drawFPS Simple` / Number only = `cg_drawFPS Number`), Show Lagometer (`cg_drawLagometer`), Lagometer Details (`cg_drawLagometerInfo`: the cause of a lag under the graph, grayed out without the lagometer; the preview shows an example). The preview is a small screen with an example compass, killfeed, chat, FPS, lagometer, the crosshair of a rifle (in its color) and cursor hint (with its animation) at the place and in the size of the settings
  - Interface - Layout (with the preview): FPS Size and Position X / Y, compass (`cg_hudCompassSize`, `cg_hudCompassOffsetX`, `cg_hudCompassOffsetY`), game messages (`cg_gameMessageScale`, `cg_gameMessageOffsetX`, `cg_gameMessageOffsetY`, time `con_gamemessagetime`), chat (position `cg_hudChatPosition`, time `cg_chatTime`); every slider shows its value
  - Interface - Colors: Team Colors (Original / Own Colors) with the colors of the teams, Bomb Color (two color pickers, the dark and the bright color `r_objectiveColorDx7Min` and `r_objectiveColorDx7Max` - the glow of the bomb and the other objectives pulses between them; only the DirectX 7 renderer has these cvars, DirectX 9 has its colors in its shader `objective_base.hlsl`, so the row is grayed out without DirectX 7; they are saved to the config now), the colors of the console `con_inputBoxColor`, `con_inputHintBoxColor`, `con_outputWindowColor`, `con_outputBarColor`, `con_outputSliderColor` (the preview shows the console then; its hint list starts where the typed text starts, like in the console)
  - Interface - Teammates: what a playing player (When Alive) and a dead player following teammates (When Dead) see of their teammates, with a preview of a teammate half behind a wall - When Alive: Nation Icon, Player Name, Weapon Icon, Weapon Name (`cg_headNationIconAlive`, `cg_headNameAlive`, `cg_headWeaponIconAlive`, `cg_headWeaponNameAlive`: Off / When Visible / Through Walls); When Dead: X-ray (`cg_xrayDead`: None / Outline / Glow), Allies X-ray Color and Axis X-ray Color (`cg_xrayColorAllies`, `cg_xrayColorAxis`, empty = the team color; the preview shows the x-ray in the color), Visible Parts Too (`cg_xrayVisibleDead`, grayed out without x-ray) and the same four as alive (`cg_head*Dead`); Sizes: Name Size, Weapon Icon Size, Head Icons Size (`cg_headNameScale`, `cg_headWeaponIconScale`, `cg_headIconScale`). Only on servers with CoD2x 1.4.7 and newer (Head Icons Size on every server). These cvars are saved to the config now; the spectator ones (`cg_xraySpectator`, `cg_head*Spectator`) are not in the menu and not saved - they are meant for the streamer mode
  - Graphics - the rows keep the order of the vanilla menu; a row that does nothing with the current settings is grayed out and can not be clicked, it is never hidden
    - Display: Video Mode, Display Mode (Fullscreen / Windowed = `r_fullscreen`), Refresh Rate, Aspect Ratio, Antialiasing, Transparency Antialiasing (`r_aaAlpha`: off / dither / supersample - antialiasing of foliage and fences, grayed out without antialiasing), Rendering Method, Brightness (with its value)
    - Filmtweaks (with the preview of a map with the settings): Enabled (`r_filmTweakEnable`, the other rows are grayed out without it), contrast, brightness, gamma, saturation, sky saturation, the color and the dark / light tint (`r_filmTweakColor`, `r_filmTweakDarkTint`, `r_filmTweakLightTint`: color pickers, R, G and B 0 - 2 - 1 is no change)
    - Quality: Texture Filter, Anisotropy Level (`r_anisotropy` 2x - 16x, grayed out without the anisotropic filter), Shadows, Dynamic Lights, Soften Smoke Edges, Model Detail (a slider 0 - 1, more detail to the right = `r_lodScale` 1 - 0), Glow (`r_glow`), Heat Distortion (`r_distortion`), Sun (`r_drawSun`), Polygon Offset Scale and Bias (`r_polygonOffsetScale` -4 - 4, `r_polygonOffsetBias` -16 - 16, sliders with their value - against flickering bullet holes and marks); with DirectX 7 Shadows, Dynamic Lights, Soften Smoke Edges, Glow, Heat Distortion and Sun are grayed out (the renderer does not have them)
    - Textures: Texture Quality, the texture, normal map and specular map resolutions (grayed out with Automatic)
    - Performance: Max FPS (`com_maxfps`: 60 - 1000 or Unlimited, a competitive server limits it to 125 - 250; its default is 250 now, vanilla 85), the game process - Frame Sleep Type (`com_frameSleepType`: Sleep(0) (original) / Precise / Precise + Sleep), Timer Resolution (`com_timerResolution`: 1 ms / 0.5 ms), Process Priority (`com_priority`: Normal / Above Normal / High), Processors (`com_affinity`: All / Performance Cores / No Hyper-Threading / both - a choice the computer does not have means all processors), Sync Every Frame, Optimize for SLI (`r_multiGpu`), CPU / GPU Sync (`r_gpuSync`: Adaptive / Frame start / Before present / Off - how far the CPU can be ahead of the GPU, input lag against FPS; grayed out with SLI, the renderer turns it off then), Ejecting Brass (`cg_brass`), Wall Marks (`cg_marks`), Show Blood (`cg_blood`), button Find Best Settings (yellow; runs `fpstune` after a confirmation: it loads `mp_toujane` with bots, measures the FPS with every combination of the game process settings for about 2 minutes and keeps the best values; a bar of buttons under its table has the cursor over the game: Cancel while it measures (`fpstune cancel`, also leaves the map), with the result Save / Close, Restore and Run Again (`fpstune again`); grayed out with a mod, `fs_game`)
    - Apply (`vid_restart`) is shown after a change on any section of Graphics and applies also the texture resolutions (vanilla: Apply of the Texture Settings page without `vid_restart`); the other rows change their cvar at once
    - `r_gpuSync` and `r_multiGpu` are saved to the config now
  - Audio: Master Volume, Main Menu Music (`snd_volumeMainMenu`), Sound Quality, Sound Provider (Apply restarts the sound); the voice chat rows are grayed out - it crashes the game in CoD2x
  - A row of a setting has a reset button in front of its value (a circular arrow, shown while the setting is not its default; a click sets the default) - in place of the Reset buttons of the pages. Menu files: `ownerdraw 505` with `dvar "<cvar>"` is this button (also `"name[1]"` - one number of a cvar, `"1-name"`); not for `ui_*` cvars
  - Show Game (the bottom bar, only in a match): turns off the background picture and its darkening behind the Options and hides the preview of the section, so a change (the filmtweaks, the brightness) is seen on the game; Show Background turns them on again. The Options always open with the background
- Bottom bar of the main menu, also under Options and Start New Server (where vanilla showed the version): the language button at the bottom left (the code of the text language, a click opens the list of the languages - a click sets `loc_textLanguage`) and the version at the bottom right (a click opens the release notes of the versions); on a wide screen they are at the edges of the screen
- Edit fields of the menus: always in insert mode (cursor `|`) - vanilla switched to overwrite mode at every click; a click puts the cursor at the clicked place, ENTER at the end of the text (vanilla: at the start); the keys of the numeric keypad do not move the cursor with NumLock on or Alt held (Alt codes like Alt+94 = `^`); held left / right arrow and Delete repeat (in vanilla menus only up, down, page up and page down repeated); the arrows move by one character, also over a color code (vanilla jumped over `^1` at once); the cursor of an edit field (menus, console, chat) is drawn at its place also behind letters of 2 bytes like `č` (it was drawn one place further for each); the value is shown as it is typed, its color codes as characters (the Player Name page shows the colored name under it)
- Typed letters of a keyboard layout of another language than the input language (Czech keyboard with the input language English: "č" was typed as "è") are read in the code page of the keyboard layout
- A cvar changed by a menu, the game, the server or a script is printed into the console as `set <cvar> <value>`, so the player sees what a setting did (vanilla wrote `dvar set` lines only into `console_mp.log`)
  - only a real change, once per frame; changes from the console (typed commands, configs, `exec` of menus) and the `ui_*` state of the menus are not printed; the `ui_` copies of cvars the graphics menu edits until Apply (`ui_r_swapinterval`, `ui_r_mode`, ...) are printed
- Music of the main menu with its volume `snd_volumeMainMenu` (Options - Audio, 0 - 1, `1` = the volume of the game, default `0` - no music, saved in the config); changes apply at once
- New menuDef keyword `soundloopdvar "<alias>", "<cvar>"`: the `soundloop` of the menu with the volume of the cvar (its value times the volume of the sound alias, `0` = not played, a cvar that does not exist = full volume)
- Color of the crosshair of the weapons: `cg_crosshairColor "r g b"` (0 - 1, default `"1 1 1"` - the white of vanilla, saved in the config); the opacity stays `cg_crosshairAlpha`, the green crosshair of the game stays green
- Own team colors: with `cg_teamColorCustom 1` the colors `cg_teamColorAllies` and `cg_teamColorAxis` (`"r g b"`, 0 - 1, saved in the config) replace the colors of the server on the screen of the player - the text colors `^8` and `^9` (also of zPAM streamer mode), names and icons in the color of a team, x-ray and the radar. The server sends its `g_TeamColor_*` (the colors of the nations of the map) at every map start and they overwrote the ones a player set, so players bound `set g_TeamColor_*` to keys
- FPS counter (`cg_drawFPS`): new modes `cg_drawFPS Number` (4) with just the number of frames per second (`Simple` is `125fps(118-131,2)`) and `cg_drawFPS NumberMin` (5) with the number and the lowest number of the last second (`125fps(98)`), position of the right top corner of the text `cg_drawFPSPositionX` / `cg_drawFPSPositionY` in 640x480 units (default `640 0`, the right top corner of the screen) and size `cg_drawFPSScale` (0.25 - 4, default 1) - for the modes `Simple`, `Number` and `NumberMin`; drawn over the HUD, menus and console, not on the loading screen of a map
- HUD cvars: `cg_drawCompass`, `cg_hudCompassOffsetX`, `cg_hudCompassOffsetY` and `con_gamemessagetime` are saved to the config now; `cg_hudCompassSize`, `cg_hudChatPosition` and `cg_chatTime` are registered at the game start like cgame does, so they are numbers also out of a match; the background of the chat lines moves with the chat (`cg_hudChatPosition`) - vanilla drew it from the left side of the screen also when the chat was moved
- Cvar to disable saving changes to config via cvar `com_writeConfig`
- Allow scanning 32 LAN servers instead of 4
- Text codes - colors, rainbow, fonts and background in player names and other texts (chat, menus, HUD texts of mods); a digit after a prefix is a color, a symbol picks a style
  - `^0` - `^9` vanilla colors (`^8` allies, `^9` axis team color), `$0` - `$9` dark, `&0` - `&9` light and `@0` - `@9` deep shades of the color families 0 brown, 1 red, 2 green, 3 yellow, 4 blue, 5 cyan, 6 pink, 7 grey, 8 orange, 9 violet
  - `$*` / `$-` rainbow on / off, `@+` bold, `@=` console (mono) font, `@-` default font, `&_` / `&-` background bar on / off (in the current color), `^7` ends all of them
  - to show a code as text, put another code between its characters: `$^75` shows `$5`
  - `%` can be used in the player name and in the chat on servers since 1.4.7 - the game turned it into `.`; it is sent as the fullwidth percent sign `％` (3 bytes of the name) and drawn as `%`
  - a player name can not have `&&` followed by a digit (`&&1` is a parameter of the game messages, a name could break them) - the server removes one `&`; a name made of codes only (`$1`) shows nothing and becomes `UnnamedPlayer`
  - only on servers since 1.4.7 (and in the menus) - on older and vanilla servers only `^0` - `^9` are codes and names look like in vanilla, so their texts stay as they were made ("Rank #1", "$5 per map")
  - Options -> Game -> Player Name shows all codes with a preview of the name
- X-ray and head info for spectators (also in demo playback) and dead players (teammates only) - players are outlined or glow through walls and have their name and weapon over the head; only on servers since 1.4.7. X-ray is never shown to a playing player, head info can be (`cg_head*Alive`, teammates only). The dead and alive settings are in Options -> Interface -> Teammates and saved in the config, the spectator ones are not (streamer mode)
  - `cg_xraySpectator`, `cg_xrayDead` - `0` none, `1` outline, `2` glow (default); `cg_xrayVisibleSpectator`, `cg_xrayVisibleDead` - also around the visible parts of players
  - x-ray fades near the center of the screen: `cg_xrayCenterFadeRadius` (80, 0 = off), `cg_xrayCenterFadeAlpha` (0.15)
  - look: `cg_xrayOutlineWidth`, `cg_xrayGlowIntensity`, `cg_xrayGlowCoreIntensity`, `cg_xrayHiddenThreshold`, `cg_xrayColorAllies`, `cg_xrayColorAxis` (empty = team color)
  - health fill: a hurt player is filled red from the feet up to its health - `cg_xrayHealth` (1), `cg_xrayHealthColor`, `cg_xrayHealthAlpha` (0.8); 1.4.7 servers send the health, weapons and grenades of all players
  - head info, each for `Spectator`, `Dead` and `Alive` (`0` off, `1` only when the player is visible, `2` also through walls): `cg_headNationIcon<state>`, `cg_headName<state>`, `cg_headWeaponIcon<state>`, `cg_headWeaponName<state>`; size and place `cg_headNameScale`, `cg_headWeaponIconScale`, `cg_headIconScale`, `cg_headOffset`, `cg_headMaxDistance` (0 = no limit)
- Player colors in a match: every player of a team gets a color by their position in the team of the match data, the same on every map of the match - teammates' names over the head and their arrows on the compass are drawn in it (servers since 1.4.7 with the match system)
- Lagometer (`cg_drawLagometer 1`) reworked
  - the graph has a time axis - frames and snapshots in the same column are the same moment, also with 250 FPS
  - the cause of a lag is written under the graph (`cg_drawLagometerInfo 1`, default): "Network: packet loss", "Network: jitter", "Network: upload lag", "Server: lag", "Settings: rate too low", "Connection: no data", "PC: FPS drop 80 ms (chrome)" - for an FPS drop also whether the game, the graphics or another program took the time, and which program
  - command `lagometer` starts a recording of every frame (a bar at the bottom of the screen explains small FPS drops in plain words), `lagometer` again stops it and saves a report `lagometer_<date>_<time>.txt`
- Scope sensitivity: `sensitivity_scope` (default 1 = vanilla, saved in the config) multiplies the sensitivity of a zoomed scope (snipers, binoculars, not the MG), like `zoom_sensitivity_ratio` of CS - it changes linearly while the scope zooms in
- Window: the position of a minimized window is not saved into `vid_xpos` / `vid_ypos`, a window outside all monitors is moved to the primary monitor
- Console: numpad 2 and 8 type digits instead of browsing the history
- Main menu: a panel with the announcements and events of CoD2x, the update dialog shows the changes of the new version, the release notes of all versions are under the version in the bottom bar
- Menu files of mods: markdown text and pictures from the web
  - `ownerdraw 501` - markdown text with clickable links (opened in the web browser) and scrolling, from `text` or from a cvar in `dvar` (a mod can set it via `setClientCvar`); a menu file can not have `//` in a string, write the slashes of a link as `\47\47`
  - `ownerdraw 502` - a picture (uncompressed 24 / 32 bit BMP) downloaded from the url in the cvar of the item; only public http(s) urls that a web browser would load (not the computer or the local network of the player), redirects are followed
    ```
    itemDef {
        ownerdraw   502
        dvar        "ui_my_picture"   // self setClientCvar("ui_my_picture", "https://example.com/picture.bmp");
        rect        20 20 128 64
        visible     1
        decoration
    }
    ```


# GSC functions
### Level
```markdown
- `stripColorCodes` - Returns the text without color and style codes (`^1`, `^^11`, `$1`, `&1`, `$*`, `@+`, `&_`, ...), e.g. `stripColorCodes(player.name)`.

- `obituary` - Extended original function, up to 4 extra killfeed icons can be added after the weapon icon: `obituary(victim, attacker, sWeapon, sMeansOfDeath [, icon1, icon2, icon3, icon4])`. Icons are shaders precached by `precacheShader`, `undefined` and `""` are skipped, e.g. `obituary(self, attacker, sWeapon, sMeansOfDeath, "killiconheadshot", "killiconwallbang")`. With at least one icon the CoD2x client shows the weapon icon followed by the icons - also for `MOD_HEAD_SHOT` and `MOD_MELEE`, where vanilla shows only the headshot / melee icon (pass `"killiconheadshot"` / `"killiconmelee"` to keep it). Without icons the killfeed stays vanilla. Vanilla clients always see the vanilla killfeed.

- `kick(<entity number>, <reason>)` - Original function extended with optional reason. With reason, the reason is shown in the kicked player's disconnect dialog and to all players as "<name> <reason>", and no temporary ban (sv_kickBanTime) is applied. Without reason it works as before. Older CoD2x versions ignore the reason.

- `http_fetch` - Fetches data from an HTTP endpoint asynchronously. Allows specifying HTTP method, data, headers, and callbacks for success or error handling.

- `websocket_connect` - Establishes a WebSocket connection to a specified URL with optional headers and callbacks for connection, message, close, and error events.
- `websocket_sendText` - Sends a text message over an active WebSocket connection.
- `websocket_close` - Closes an active WebSocket connection by its connection ID.

- `matchUploadData` - Uploads match-related data to the server with optional callbacks for success or error handling.
- `matchSetData` - Sets global match data using key-value pairs.
- `matchGetData` - Retrieves global match data for a specified key.
- `matchRedownloadData` - Redownloads match-related data from the server.
- `matchClearData` - Clears all match-related progress data.
- `matchIsActivated` - Checks if the match system is currently activated.
- `matchCancel` - Cancels the ongoing match with an optional reason.
- `matchFinish` - Marks the match as finished, kicking all players and performing a fast restart.
```

### Player
```markdown
- `getIp` - Retrieves the IP address of the player.
- `getHWID` - Retrieves the hardware ID (HWID2) of the player, used for unique identification.
- `getCDKeyHash` - Retrieves the MD5 hash of the player's CD key, which is sent during connection.
- `getAuthorizationStatus` - Retrieves the authorization status of the player's CD key, such as validity or ban status.
- `getLanguage` - Retrieves the game language of the player (`english`, `french`, `german`, `czech`, ...), undefined for bots and clients without CoD2x. For plain strings built on the server; localized strings `&"..."` are translated by the client itself.

- `getViewOrigin` - Retrieves the player's current view origin as a 3D vector.
- `getStance` - Retrieves the player's current stance (e.g., stand, crouch, prone).
- `isUsingTurret` - Checks if the player is currently using a turret.

- `matchPlayerGetData` - Retrieves match-related data for a player using a specified key.
- `matchPlayerSetData` - Sets match-related data for a player using key-value pairs.
- `matchPlayerIsAllowed` - Checks if a player is allowed to join the match based on their credentials.
```

# How to install (client on Windows)
1. You need original Call of Duty 2 with version [1.3](https://www.moddb.com/games/call-of-duty-2/downloads/call-of-duty-2-pc-patch-v-13) installed.
2. Download latest version of CoD2x - [CoD2x_1.4.6.8_windows.zip](https://github.com/eyza-cod2/CoD2x/releases/download/v1.4.6.8/CoD2x_1.4.6.8_windows.zip)
3. Extract these files from the archive to the Call of Duty 2 folder, replacing any existing file:
    - 📄 mss32.dll
    - 📄 mss32_original.dll
4. Final structure should look like this:
    - 📁 Call of Duty 2
        - 📁 Docs
        - 📁 main
        - 📁 miles
        - 📁 pb
        - 📄 CoD2MP_s.exe
        - 📄 CoD2SP_s.exe
        - 📄 gfx_d3d_mp_x86_s.dll
        - 📄 gfx_d3d_x86_s.dll
        - 📄 **mss32.dll**
        - 📄 **mss32_original.dll**
        - 📄 ... (other files)
5. The archive also contains additional files that are not required to be installed:
    - 📄 CoD2x Installation and uninstallation manual.txt


# How to uninstall (client on Windows)
1. Delete the following files:
    - 📄 mss32.dll
2. Rename following file:
    - 📄 mss32_original.dll  ->  📄 mss32.dll


# How to install (server on Linux)
1. Download latest version of CoD2x - [CoD2x_1.4.6.8_linux.zip](https://github.com/eyza-cod2/CoD2x/releases/download/v1.4.6.8/CoD2x_1.4.6.8_linux.zip)
2. Extract this file from the archive to the Call of Duty 2 folder:
    - 📄 libCoD2x.so
3. Final structure should look like this:
    - 📁 Call of Duty 2
        - 📁 main
        - 📁 pb
        - 📄 cod2_lnxded
        - 📄 libCoD2x.so
4. The archive also contains additional files that are not required to be installed:
    - 📄 CoD2x Installation and uninstallation manual.txt
    - 📄 cod2_lnxded    (official 1.3 game version)
5. Update chmod for the libCoD2x.so file to be executable:
    - `chmod +x libCoD2x.so`
6. Run the game with LD_PRELOAD, for example:
    - `LD_PRELOAD=./libCoD2x.so ./cod2_lnxded +set dedicated 2 +exec server.cfg`
    - 🛈 Its not common that server providers support adding this, only server administrators can do that.
7. Auto-update is enabled by default, it needs outgoing HTTPS (TCP port 443) and HTTP (TCP port 80), with UDP port 20720 as a fallback for the update check. If you want to disable auto-update, set `sv_update "0"`. Everything about installing an update is written to `libCoD2x.so.log`. On server start, the server will check for the latest version of CoD2x and download it if available. File libCoD2x.so will be replaced with the latest version. Process restart is needed to apply the update. 

# How to run server in Docker (Linux)
The image is built from the source in this repository (`libCoD2x.so` + original `cod2_lnxded` 1.3).
1. Put the original Call of Duty 2 game files (`iw_*.iwd`, `localized_*.iwd`) and your `server.cfg` into a `main` folder next to `compose.yaml`
2. Optionally put mods into a `mods` folder next to `compose.yaml` and load them with `+set fs_game mods/<name>` in `command` of `compose.yaml`
3. Build the image and start the server:
    ```
    docker compose up -d --build
    ```
4. Only UDP port `28960` is needed. The server log is printed to the container output (`docker logs -f cod2x`).
5. Auto-update is disabled (`sv_update 0`) because the image is rebuilt instead. To update CoD2x, pull the latest version of this repository and rebuild the image (step 3).

# How to run server
## On Windows
1. Create a shortcut of CoD2MP_s.exe
2. Right click on the shortcut, select "Properties"
3. In the "Target" field, add following parameters at the end of the path:
    - `+set dedicated 2 +exec server.cfg`
4. Click "OK"
5. Run the shortcut to start the server
## On Linux
1. Open terminal
2. Navigate to the Call of Duty 2 folder
3. Run the server with following command:
    - `LD_PRELOAD=./libCoD2x.so ./cod2_lnxded +set dedicated 2 +exec server.cfg`


# Administrator rights
Since version 1.4.4.6, the game does not require administrator rights to run if the game is located in folder outside of Program Files.

If the game is located in Program Files, you need to run the game as administrator to avoid problems with VirtualStore folder.

The VirtualStore folder is a feature introduced in Windows Vista and later to provide compatibility for legacy applications that try to write files to protected system locations, such as `C:\Program Files`. When a program without administrator rights attempts to write to these folders, Windows silently redirects the write operations to a user-specific location.

This allows older applications to run without errors, but it can cause confusion because files may not be where the application or user expects them to be. For example, config files and IWD files might end up in the VirtualStore folder instead of the actual game directory.

Possible locations for the game:
- `C:\Program Files\Activision\Call of Duty 2`
- `C:\Program Files (x86)\Activision\Call of Duty 2`
- `C:\Users\<username>\AppData\Local\VirtualStore\Program Files\Activision\Call of Duty 2`
- `C:\Users\<username>\AppData\Local\VirtualStore\Program Files (x86)\Activision\Call of Duty 2`

Possible locations for the game in registry:
- `HKEY_LOCAL_MACHINE\SOFTWARE\Activision\Call of Duty 2`
- `HKEY_LOCAL_MACHINE\SOFTWARE\Wow6432Node\Activision\Call of Duty 2`
- `HKEY_CURRENT_USER\SOFTWARE\Classes\VirtualStore\MACHINE\SOFTWARE\Activision\Call of Duty 2`
- `HKEY_CURRENT_USER\SOFTWARE\Classes\VirtualStore\MACHINE\SOFTWARE\Wow6432Node\Activision\Call of Duty 2`

In CoD2x, we check for write access to the game folder on startup. If the game is located in Program Files and the user does not have write access, we show a error message box:
![cod2-write-access-error](images/cod2-write-access-error.png)

Running the game as administrator will fix this problem, but **it decreases the security of the system**. Thats why we recommend to move the game to a different folder, such as `C:\Games\Call of Duty 2` and uncheck the "Run as administrator" option and compatibility mode in the properties of the game executable, if possible.

Why its recommended to uncheck also compatibility mode?
Compatibility mode also runs the game with administrator rights.

Try to run the game without administrator and compatibility mode first, and if it works without problems, you can leave it that way. If you encounter problems with the game, you can try to run the game with compatibility mode, but you decrease the security of your system.

In registry, when the game runs with administrator rights, we are moving old values from VirtualStore to the original location, so the game always uses the latest saved values.



# How to install for developers
1. Clone this repository.
2. Copy .iwd files from original Call of Duty 2 1.3 main folder to `./bin/windows/main` folder in this repository (iw_01..iw_15 and localized_english_iw00..localized_english_iw11)
3. Instal MinGW-w64 by Brecht Sanders [winlibs-i686-posix-dwarf-gcc-14.2.0-mingw-w64msvcrt-12.0.0-r2](https://github.com/brechtsanders/winlibs_mingw/releases/download/14.2.0posix-19.1.1-12.0.0-msvcrt-r2/winlibs-i686-posix-dwarf-gcc-14.2.0-mingw-w64msvcrt-12.0.0-r2.zip) into `./tools/mingw`

4. Install WSL (Windows Subsystem for Linux)
  - `wsl --install Ubuntu-18.04`


5. Run these commands in WSL:
    - `wsl --install` (should install 'Ubuntu' instance name)
    - `sudo apt update`
    - `sudo dpkg --add-architecture i386`
    - `sudo apt update`
    - `sudo apt install -y make ninja-build gcc gdb gdbserver:i386 build-essential`
    - `sudo apt install -y libc6:i386 libstdc++5:i386 libgcc1:i386` (runtime libraries to run original CoD2) 
    - `sudo apt install -y libssl-dev:i386` (development libraries for OpenSSL)
    - `sudo apt install -y gcc-multilib libc6-dev:i386` (development libraries to compile new code)
    - `sudo apt-get install gcc-multilib g++-multilib` (some dependencies for compiling)
    - Install cmake >=3.25.2 (on Ubuntu 18.04 cmake version is 3.10, we need that for new options):
    - `sudo apt install -y software-properties-common lsb-release ca-certificates gnupg wget`
    - `wget -O - https://apt.kitware.com/keys/kitware-archive-latest.asc 2>/dev/null | sudo apt-key add -`
    - `sudo apt-add-repository "deb https://apt.kitware.com/ubuntu/ $(lsb_release -cs) main"`
    - `sudo apt update`
    - `sudo apt install -y cmake`
    - `exit`
    - `wsl --set-default Ubuntu-18.04`
    - |
    - Setup tmux: (enable mouse scrolling)
    - `nano ~/.tmux.conf`
      - write `set -g mouse on`
      - Ctrl+X, Y, Enter
    - `tmux source-file ~/.tmux.conf`
    - |
    - How to get IP of WSL virtual machine to connect from Windows to Linux CoD2x server: 
    - `ip addr show eth0 | grep inet | awk '{ print $2; }' | sed 's/\/.*$//'`
6. Run VSCode as administrator (:warning: needed to be able to run CoD2 also as administrator while debugging)
7. Use VSCode to compile, run and debug

# Repository layout
- 📁 **bin**
    - 📁 **linux** - *Linux server binaries*
    - 📁 **windows** - *Windows game binaries from original CD with 1.3 patch applied*
- 📁 **src**
    - 📁 **linux** - *code related only for Linux server*
    - 📁 **mss32** - *code related for Windows, mimicking mss32.dll*
    - 📁 **shared** - *code shared for both Linux server and Windows version*
    - 📁 **other** - *reversed / testing code*
- 📁 **tests**
    - 📁 **mods** - *test mods for testing features in the game, see [tests/mods/README.md](tests/mods/README.md)*
- 📁 **tools** - *contains external tools for coding, compiling, etc..*
- 📁 **zip** - *zip files are generated here*

To avoid source code duplication, the code that is used for both Linux and Windows is placed in `📁src / 📁shared` folder. Its primarily a server side code. 

The code that is related only for Windows version or Linux server is placed in particular folders `📁src / 📁mss32` or `📁src / 📁linux`, both sharing the shared folder.



# How the Windows mss32.dll works
CoD2MP_s.exe has following dynamic libraries:
- WINMM.dll       
- WSOCK32.dll     
- mss32.dll       <-- *hooking this library*
- d3d9.dll        
- DSOUND.dll      
- KERNEL32.dll    
- USER32.dll      
- GDI32.dll       
- ADVAPI32.dll    
- SHELL32.dll     

These libraries are loaded at runtime when the CoD2MP_s.exe is started.

File mss32.dll is a Miles Sound System dynamic link library used for audio playback.
This file is replaced with our custom mss32.dll, which exports the same functions as the original mss32.dll.

The CoD2MP_s.exe imports 364 functions from original mss32.dll:
- _AIL_set_sample_adpcm_block_size@8
- _AIL_enumerate_3D_providers@12
- _AIL_end_sample@4
- _AIL_set_3D_position@16
- ...

Our version of mss32.dll has the same exported functions as original.
These functions act as a proxy to the original functions in the original mss32.dll.
    
    [CoD2MP_s.exe]
        ↓
    [mss32.dll]            <- this file
        ↓
    [mss32_original.dll]   <- original mss32.dll

When our mss32.dll is loaded, it loads mss32_original.dll and redirect all exported functions.
It also runs patching process that modifies the game memory to fix some bugs and add new features.

# References
- [CoD2rev_Server](https://github.com/voron00/CoD2rev_Server)
- [CoD4x_Server](https://github.com/callofduty4x/CoD4x_Server)
- [zk_libcod](https://github.com/ibuddieat/zk_libcod)
- [Enemy-Territory](https://github.com/id-Software/Enemy-Territory)


# Logo
![alt text](images/logo.png)
