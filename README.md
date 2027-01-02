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
- 2026-12-30 - 1.4.7.1-test.3 - *current testing*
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
A short list of what CoD2x changes. The details of each version are in its release notes, linked in the [version history](#version-history).

With CoD2x you can join CoD2x servers and original 1.3 servers. Features that change the gameplay or what other players see work only on CoD2x servers; on original servers the game plays like the original.

### Compatibility and updates
- One game for original 1.3 servers and CoD2x 1.4 servers, with a clear error when the versions do not match
  - ![alt text](images/cod2-different-version-error.png)
  - the console says which changes are active on the server:
  - ![alt text](images/cod2-changes-console.png)
- Automatic updates of the game and of the Linux server, downloaded in the background over HTTPS
- No administrator rights needed when the game is outside of Program Files - see [Administrator rights](#administrator-rights)
- The dialogs "Run in safe mode?" and "Set Optimal Settings?" are removed
- No intro videos on the first start of the game or with a new player profile
- PunkBuster is never loaded - it is dead and crashed the game
- The game can be started from web links: `cod2x://`
- Fixed black screen on startup without a microphone or a sound device

### Gameplay
- Reworked player animations - [video](https://www.youtube.com/watch?v=oQkTuwQnI-8)
  - fixed peeking while changing the stance (crouch-prone, crouch-stand, prone-crouch)
  - no leg swing, no weapon "waving", no diagonal bug - the body turns with the view
  - ![alt text](images/cod2-stance-fix.gif)
  - ![alt text](images/cod2-clip-fix.gif)
- Fixed "+smoke" bug
- Shotgun with the same pellet spread for every shot - `g_shotgun_spread_fix`
  - ![alt text](images/pellet_spread.png)
- Higher tickrate: `sv_fps 40`, `snaps 40`, `cl_maxpackets 125`
  - ![alt text](images/cod2-tick-wireshark.png)
- Bullets going through walls (wallbang), off by default - `sv_wallbang 1`, settings `sv_wallbang_*`
- Fixed missing sounds of players that are out of view
- Competitive settings for mods like zPAM (`g_competitive 1`): FPS limited to 125 - 250, the same network settings for everybody
- Third person camera that rotates around the player - `cg_thirdPersonMode 1`

### Mouse and performance
- Raw mouse input - `m_rinput 1` or `2`, the refresh rate of the mouse is in `m_rinput_hz` and `m_rinput_hz_max`
  - ![alt text](images/cod2-rinput-hz.png)
- Separate sensitivity for aiming down the sights (ADS) and for a scope - `sensitivity_ads`, `sensitivity_scope`
- Default `com_maxfps` is 250 (was 85)
- More stable FPS: precise FPS limiter (`com_frameSleepType`), 0.5 ms timer (`com_timerResolution`), process priority (`com_priority`) and processors (`com_affinity`)
- `fpstune` (button Find Best Settings) - measures these settings on your computer and keeps the best ones: for stable FPS, max FPS or both, in a short, normal or long test (1 to 5 minutes; the long one finds the timer resolution to 0.001 ms). Advanced chooses which settings are tested and shows the total time
  - ![alt text](images/cod2-options-performance.jpg)
- Lagometer (`cg_drawLagometer 1`) that names the cause of a lag: network, server or an FPS drop and the program that caused it; `lagometer` records a report

### Graphics and window
- Windowed mode (`r_fullscreen 0`) and borderless mode (`r_fullscreen 0` and `r_mode` of the screen resolution)
- Color settings of the game like in CoD4 (film tweaks): contrast, brightness, gamma, saturation, tints - `r_filmTweak*`, also own values per map
  - ![alt text](images/cod2-options-filmtweaks.jpg)
- Better model detail in distance - `r_lodScale`
- `r_gamma` works in windowed mode too and no longer changes the colors of the desktop
- The window position is kept right - a minimized window or a window outside of the monitors

### Menus
- New Options menu: tabs Game, Controls, Interface, Graphics and Audio, with a preview, a description and a reset button for every setting; the number next to a slider can be typed exactly - click on it (Enter sets it, ESC cancels)
  - ![alt text](images/cod2-options-hud.jpg)
- Own key binds in Options - Controls - Custom: a key sends a chat message (`Rush B; go go`), prints a text only for you (`FOV is $(cg_fov)`), switches a cvar between values (`cg_fov`: `80 95`), sets a cvar or runs any console command (`+scores ; r_gamma 1`), without editing `config_mp.cfg`
- Config editor in Options - Game - Config: the lines of `config_mp.cfg` as they are in the file, with search. Lines of cvars the game does not know (old mods, old versions, typing errors) are red, `Clean config` removes them and keeps a copy of the old config. Your own scripts stay: cvars that a key or another line runs by `vstr`. Every line can be edited as text (cvars, binds, comments), cvars missing in the config are listed too. `Open Folder` shows the file in the Explorer
- Keys for the cheats of `devmap` in Options - Controls - Interact: noclip, god, demigod, give everything, ammo (all weapons or the current one), grenades, smoke grenades
- Demos menu: list of your recorded demos with search, play, rename and delete. Demos are played in a player in the web browser - any time, free camera, all players, export to video
  - ![alt text](images/cod2-demos.jpg)
- Server browser: search field, whole server names, bots counted separately (`8 (12) / 64`), up to 32 LAN servers
- Main menu: CoD2x announcements and events, release notes of all versions and a list to install another one (older, newer or a test version), language selection, music with its own volume (`snd_volumeMainMenu`)
- The main menu is always the one of CoD2x - a mod can not replace it
- Menu cursor has the precision of a pixel and moves the same in fullscreen and in a window (speed `m_menuSensitivity`, 1 = original), in a window the cursor of Windows takes over at the border (`m_useDesktopCursor 1` = the menu cursor follows the cursor of Windows like before); the view does not turn after a menu is closed (raw input in a window); edit fields work like in Windows (insert mode, click to place the cursor)

### HUD and players
- New text codes for names and chat: dark, light and deep colors (`$1`, `&1`, `@1`), rainbow, bold, background - all shown in Options - Game - Player Name
  - ![alt text](images/cod2-options-player-name.jpg)
- Player names are colored only on the scoreboard
- The new text codes work on servers with CoD2x 1.4.7 and newer; on older servers only the original colors (`^1`) work and everybody sees the new codes as plain characters (`$3Name`) - the Player Name menu shows a warning there
- X-ray and head info for spectators and dead players: teammates glow through walls, with name, weapon and health - `cg_xray*`, `cg_head*`
  - ![alt text](images/cod2-options-teammates.jpg)
- Options - Interface - X-ray has five pages: General (x-ray colors and sizes, the same everywhere), In Match (by default the name and the weapon icon through walls instead of the nation icon, and the x-ray when dead), used while an official match (`match create`) is running on the server, In Public (by default only the nation icon like in the original game, so a public server with many players stays clear), In Spectator (what a spectator sees of all players) and In Demo (the same for demo playback, with its own settings). A green dot marks the page whose settings are used right now, the button X-ray opens it. All of them are saved to the config
- Player colors set by the mod (`setPlayerColor`): a teammate has his own color over the head and on the compass, your own color is the arrow in the middle of the compass. The server sends them only to the mates, a mod can change who they are - see [Teams](#teams)
  - ![alt text](images/cod2-player-colors.jpg)
- Own team colors - `cg_teamColorCustom 1`, `cg_teamColorAllies`, `cg_teamColorAxis`
- Crosshair color - `cg_crosshairColor`
- FPS counter: just the number (`cg_drawFPS Number`), position and size - `cg_drawFPSPositionX`, `cg_drawFPSPositionY`, `cg_drawFPSScale`
- Killfeed and game messages: position and size - `cg_gameMessageOffsetX`, `cg_gameMessageOffsetY`, `cg_gameMessageScale`
- Radar for spectators and demos - `cg_drawRadar`
- HUD settings (compass, chat, game messages) are saved to the config

### Languages and chat
- Game texts in English, French, German, Italian, Spanish, Russian, Polish, Czech, Hungarian, Portuguese, Croatian, Turkish, Dutch, Slovenian and Danish - for every version of the game (`loc_textLanguage`)
- Font styles: original, CoD4 or Arial (`cl_fontStyle`), with the letters of all these languages
- Chat and names in every language (`příšera`, `привет`) on CoD2x servers
- Emoji in the chat on CoD2x servers - type the shortcode, `:fire:` is sent as 🔥

  <details>
    <summary>List of the emoji shortcodes</summary>

  | | | | |
  |-|-|-|-|
  | 😀 `:grinning:` | 😁 `:grin:` | 😂 `:joy:` | 🤣 `:rofl:` |
  | 😃 `:smiley:` | 😄 `:smile:` | 😅 `:sweat_smile:` | 😆 `:laughing:` |
  | 😉 `:wink:` | 😊 `:blush:` | 😋 `:yum:` | 😍 `:heart_eyes:` |
  | 😎 `:sunglasses:` | 😐 `:neutral_face:` | 😒 `:unamused:` | 😔 `:pensive:` |
  | 😘 `:kissing_heart:` | 😛 `:tongue:` | 😜 `:tongue_wink:` | 🙂 `:slight_smile:` |
  | 🙃 `:upside_down:` | 🙄 `:roll_eyes:` | 🤔 `:thinking:` | ☺ `:relaxed:` |
  | 😠 `:angry:` | 😡 `:rage:` | 🤬 `:cursing:` | 😤 `:triumph:` |
  | 😢 `:cry:` | 😭 `:sob:` | 😮 `:open_mouth:` | 😱 `:scream:` |
  | 😴 `:sleeping:` | 😵 `:dizzy_face:` | ☹ `:frowning:` | 🤡 `:clown:` |
  | 👍 `:thumbsup:` | 👎 `:thumbsdown:` | 👏 `:clap:` | 👋 `:wave:` |
  | 👌 `:ok_hand:` | ✌ `:v:` | 🙏 `:pray:` | 🤝 `:handshake:` |
  | 💪 `:muscle:` | 👀 `:eyes:` | ❤ `:heart:` | 💯 `:100:` |
  | 🔥 `:fire:` | 💥 `:boom:` | 💣 `:bomb:` | 🔫 `:gun:` |
  | 💀 `:skull:` | ☠ `:skull_crossbones:` | ⚔ `:crossed_swords:` | 🎯 `:dart:` |
  | 🏆 `:trophy:` | 🎉 `:tada:` | 🍺 `:beer:` | 🍻 `:beers:` |
  | ⚡ `:zap:` | ☀ `:sunny:` | ❄ `:snowflake:` | 💤 `:zzz:` |
  | ✅ `:white_check_mark:` | ❌ `:x:` | ✓ `:check:` | ★ `:star:` |
  | 💩 `:poop:` | | | |

  </details>
- On original servers the name looks the same as in the game
- Typed letters follow the keyboard layout

### Streaming
- `cl_hideServerIp 1` hides the server IP on the scoreboard and masks IP addresses on the screen; a server can force it with `sv_hideServerIp 1`
- X-ray and head info of all players for spectators
- vMix support

### Console and commands
- `/increase` and `/decrease` change the value of a cvar; `/echo <text>` prints a text, also with the value of a cvar: `echo FOV is $(cg_fov)`
- `/fs_processedList` shows the loaded and ignored IWD files
- A cvar changed by a menu or the server is printed into the console as `set <cvar> <value>`
- More cvars visible in the console hints, long values are not cut, cvar limit raised from 1280 to 4096, fewer useless prints
- Numpad 2 and 8 type digits instead of browsing the history
- `com_writeConfig 0` - changes are not saved to the config
- Demos can be played without `devmap` (cheats are enabled for them automatically)
- Bullet trace debugging - `cg_debugBullets`

### Servers
- Linux and Windows server, Docker image - see the install sections below
- Protection against DDoS: rate limiter of incoming packets
- Bans by hardware ID (HWID) in place of the PunkBuster GUID: `/banClient <id>`, `/unbanAll`; the player sees theirs in `cl_hwid`
  - ![alt text](images/cod2-hwid.png)
- Master servers: `cod2master.activision.com`, `master.cod2x.me` and your own in `sv_master3`
- `sv_cracked 1` accepts players with an invalid CD key
- Automatic zPAM updates (`sv_updateZpam 0` turns them off), installed into `main` of the game folder, or of `fs_homepath` if the game folder is read-only (`fs_cod2xInstallPath`)
- `https://` in `sv_wwwBaseURL`; players download missing files from the server first, zPAM files come from cod2x.me only when the server has no www download or its `sv_wwwBaseURL` does not work
- Fixed an endless loop of the players' download when `sv_wwwBaseURL` does not work and more than one file is missing
- Match system and automatic demo uploading
- Listen server (started from the menu): zPAM maps and gametypes work
- `showPacketStrings 1` shows the network communication

### Mods and scripting
- New GSC functions - see [GSC functions](#gsc-functions)
- Teams defined by the script: any number of teams with own names, colors, icons and scores, alliances, groups of spectators; used by the scoreboard, the context menu and the player colors - see [Teams](#teams)
- Scoreboard defined by the script: own columns of texts and icons, progress of the match, text under the players; mods that do not use it keep the original one - see [Scoreboard](#scoreboard)
- Context menu of a player clicked in the scoreboard, with icons and submenus - see [Context menu](#context-menu)
- Extra killfeed icons (wallbang, headshot, ...) via the extended GSC function `obituary`
- Translations: one `.str` file can have all languages (also in UTF-8), each player gets theirs; every parameter of a localized message fills its own `&&N` (also an empty one; `undefined` is left out, an array gives its elements); messages inside messages with `localizedMessage(&"KEY", ...)`; HUD texts with parameters `hud setText(&"KEY", ...)` (only the key precached); localized `kick` reasons; game messages up to 1023 bytes; menu cvars set by `setClientCvar(cvar, &"KEY", ...)` are translated; `@` + digit in a menu text is a color code; the language of a player: `player getLanguage()` - see [Translations in mods](#translations-in-mods)
- Menu files:
  - `ownerdraw 501` - markdown text with links
  - `ownerdraw 502` - picture from the web (url in a cvar)
  - `ownerdraw 503` - color box with a color picker
  - `ownerdraw 505` - reset button of a cvar
  - `ownerdraw 506` - the scoreboard with clickable players, see [Scoreboard](#scoreboard)
  - sliders work with integer cvars, one number of a cvar (`"name[1]"`), a divided (`"name/1000"`) and a reversed value (`"1-name"`)
  - `soundloopdvar "<alias>", "<cvar>"` - menu music with the volume of a cvar
  - up to 512 loaded menus instead of 128
  - key rows (`type ITEM_TYPE_BIND`) with any command, like `dvar "openscriptmenu ingame mymenu"` - vanilla has only its own 56 commands, the row of another one shows no key and can not be changed. Use `uiScript loadControls` in `onOpen` to show the current keys
- CoD2x has its own IWD files (`iw_CoD2x_*.iwd`, `localized_CoD2x_*.iwd`), extracted automatically and loaded on every server
- Test mods as examples: [tests/mods](tests/mods/README.md)

### Stability and fixes
- Crash reporter: a crash is caught, shown in a dialog and the report is sent to the CoD2x developers (also from Linux servers)
  - ![alt text](images/cod2-crash-error.png)
- Freeze detection (`com_freezeWatch 0` turns it off)
  - ![alt text](images/cod2-freeze-error.png)
- Detection of programs that crash the game (Xfire) and of known cheats
- Custom IWD files in `main` are ignored at the game start, so they can not break the game; fixed "iwd/sum name mismatch" with too many IWD files
- Clear error instead of `1280 dvars already exist` when the config has too many cvars
  - ![alt text](images/cod2-error-dvars-1280.png)
- Fixed black screen after downloading files when the round restarted during the download
- Fixed the download screen: wrong percent (`11%`, `0%`, `-10%`) for files over 21 MB, a jumping transfer rate and a wrong time left at the start of a download
- Fixed the player name set back to an old one after joining a server with a mod
- Fixed "Illegible server message" with the character `’` in the name
- Fixed freeze with OBS game capture
- Fixed crash "Out of effects memory!"
- Fixed crash on the first map after the start of the game or server when the gametype script uses `bulletTrace` (retrieval of zPAM on mp_toujane)


# Cvars and commands
New cvars and commands of CoD2x, and the original ones it changed. `(saved)` = saved to the config.

### Game and menus
```markdown
- `loc_language` - Language of the game (`auto` = as installed, `english`, `czech`, ...). (saved)
- `loc_textLanguage` - Language of the texts only (`english`, `german`, `hungarian`, ...). (saved)
- `cl_fontStyle` - Font style: `original`, `cod4`, `arial`. (saved)
- `cl_language` - Language of the player, sent to the server (read only).
- `cl_hideServerIp` - 1 = hides the server IP on the scoreboard and masks IP addresses on the screen. (saved)
- `com_writeConfig` - 0 = changes are not saved to the config.
- `snd_volumeMainMenu` - Volume of the main menu music, 0 - 1 (0 = no music). (saved)
- `ui_browserFilterText` - Search text of the server browser.
- `cl_hwid` - Hardware ID of the computer (read only).
```

### Mouse
```markdown
- `m_rinput` - Raw mouse input: 0 = off, 1 = own thread, 2 = inside the game. (saved)
- `m_rinput_hz` - Current refresh rate of the mouse (read only).
- `m_rinput_hz_max` - Highest measured refresh rate of the mouse (read only).
- `m_menuSensitivity` - Speed of the menu cursor, 1 = original. (saved)
- `m_useDesktopCursor` - Menu cursor of a windowed game: 0 = moved by the mouse like in fullscreen, 1 = the cursor of the desktop (speed and acceleration of Windows). (saved)
- `sensitivity_ads` - Multiplier of the sensitivity while aiming down the sights (ADS) of a weapon without a scope, 1 = original. It follows the zoom of the view: pistols do not zoom, their sensitivity does not change. (saved)
- `sensitivity_scope` - Multiplier of the sensitivity in a zoomed scope, 1 = original. (saved)
- `sensitivity_MG` - Multiplier of the sensitivity on a machine gun, 1 = original. (saved)
```

### Performance
```markdown
- `com_maxfps` - Original cvar, default is 250 instead of 85.
- `com_frameSleepType` - FPS limiter: 0 = original, 1 = precise, 2 = precise with sleep. (saved)
- `com_timerResolution` - 1 = CoD2x asks Windows for a finer timer (default), 0 = no request (1 ms of the original game, or what a tool like ISLC sets). (saved)
- `com_timerResolutionValue` - The timer resolution in ms, 0.5 - 16 (default 0.5), like `0.54`. `fpstune` finds the best value from 0.5 to 1, `fpstune stable long` to 0.001. Above 1 ms Windows uses it only when no other program asks for a finer timer. (saved)
- `com_priority` - Priority of the process: 0 = normal, 1 = above normal, 2 = high. (saved)
- `com_affinity` - Processors: 0 = all, 1 = performance cores, 2 = no hyper-threading, 3 = both. (saved)
- `com_freezeWatch` - 0 = turns off the freeze detection.
- `snaps` - Original cvar, max 40 instead of 30.
- `cl_maxpackets` - Original cvar, max 125 instead of 100.
- `cg_drawLagometer` - 1 = shows the lagometer. (saved)
- `cg_drawLagometerInfo` - 1 = the cause of a lag is written under the lagometer. (saved)
```

### Graphics and window
```markdown
- `r_fullscreen` - 0 = windowed mode; with `r_mode` of the screen resolution it is borderless. (saved)
- `vid_xpos`, `vid_ypos` - Position of the window. (saved)
- `r_gamma` - Original cvar, works also in windowed mode.
- `r_lodScale` - Model detail in distance: 1 = original, 0 = best. (saved)
- `r_filmTweakEnable` - 1 = the film tweaks below are used. (saved)
- `r_filmTweakContrast`, `r_filmTweakBrightness`, `r_filmTweakGamma` - Contrast (0 - 4), brightness (-1 - 1), gamma (0.5 - 2). (saved)
- `r_filmTweakSaturation`, `r_filmTweakSkySaturation` - Saturation of the world and of the sky (0 - 2). (saved)
- `r_filmTweakColor`, `r_filmTweakDarkTint`, `r_filmTweakLightTint` - Color multipliers "r g b" (0 - 2). (saved)
- Values that turn most of the picture into one color (a white or black screen) give a warning in the options, the console and the game.
- A map can have its own values (Options - Graphics - Filmtweaks, Save for this map): the cvars have the values of the map the player is on, other maps use the default ones. The options change the selected row of the list of the maps and say which one it is. Saved in the config, one cvar per map with named values: `seta r_filmTweakMap_mp_toujane "contrast 1.4 brightness 0.05 gamma 1 saturation 1 skySaturation 1 color 1 1 1 darkTint 1 1 1 lightTint 1 1 1"`; `r_filmTweakDefault` has the default values in the same form while a map has its own ones.
```

### HUD
```markdown
- `cg_drawFPS` - New modes `Number` (just the FPS) and `NumberMin` (FPS and the lowest FPS).
- `cg_drawFPSPositionX`, `cg_drawFPSPositionY`, `cg_drawFPSScale` - Position and size of the FPS counter. (saved)
- `cg_crosshairColor` - Color of the crosshair "r g b" (0 - 1). (saved)
- `cg_cursorHints` - Animation of the "Press F to ..." icon. (saved)
- `cg_teamColorCustom` - 1 = own team colors are used in place of the colors of the server. (saved)
- `cg_teamColorAllies`, `cg_teamColorAxis` - Own team colors "r g b" (0 - 1). (saved)
- `cg_gameMessageOffsetX`, `cg_gameMessageOffsetY`, `cg_gameMessageScale` - Position and size of the killfeed and game messages. (saved)
- `cg_drawCompass`, `cg_hudCompassSize`, `cg_hudCompassOffsetX`, `cg_hudCompassOffsetY` - Original compass cvars, now saved. (saved)
- `cg_hudChatPosition`, `cg_chatTime`, `con_gamemessagetime` - Original chat and message cvars, now saved. (saved)
- `con_printCvars` - 1 = every changed cvar is printed into the console as `set <name> <value>` (by the game, a menu, the server or a script), to see what sets what. (saved)
- `cg_drawSpectatedPlayerName` - 0 = hides the name of the followed player.
- `cg_thirdPersonMode` - 1 = third person camera rotates around the player.
- `cg_debugBullets` - Shows the traces of bullets (cheat).
```

### X-ray and head info
`<state>` is `Spectator`, `Demo` (demo playback), `Dead` or `Alive`; while a match is running on the server it is `DeadMatch` or `AliveMatch` instead of `Dead` or `Alive`. The cvars of the states, the colors and the sizes are saved to the config and are in Options - Interface - X-ray.
```markdown
- `cg_xraySpectator`, `cg_xrayDemo`, `cg_xrayDead`, `cg_xrayDeadMatch` - X-ray of players through walls: 0 = none, 1 = outline, 2 = glow.
- `cg_xrayVisibleSpectator`, `cg_xrayVisibleDemo`, `cg_xrayVisibleDead`, `cg_xrayVisibleDeadMatch` - 1 = x-ray also around the visible parts of players.
- `cg_xrayColorAllies`, `cg_xrayColorAxis` - X-ray colors, empty = the team color.
- `cg_xrayHealth`, `cg_xrayHealthColor`, `cg_xrayHealthAlpha` - Hurt players are filled up to their health.
- `cg_xrayCenterFadeRadius`, `cg_xrayCenterFadeAlpha` - X-ray fades near the center of the screen.
- `cg_xrayOutlineWidth`, `cg_xrayGlowIntensity`, `cg_xrayGlowCoreIntensity`, `cg_xrayHiddenThreshold` - Look of the x-ray.
- `cg_headNationIcon<state>`, `cg_headName<state>`, `cg_headWeaponIcon<state>`, `cg_headWeaponName<state>` - Info over the head: 0 = off, 1 = when visible, 2 = through walls.
- `cg_headNameScale`, `cg_headWeaponIconScale`, `cg_headIconScale` - Sizes of the head info.
- `cg_headOffset`, `cg_headMaxDistance` - Height over the head and the max distance (0 = no limit).
- `cg_drawRadar`, `cg_hudRadarScale`, `cg_hudRadarMapImage` - Radar for spectators and demos.
```

### Server
```markdown
- `sv_fps` - Original cvar, max 40 instead of 30.
- `g_competitive` - 1 = competitive settings on clients (FPS 125 - 250, same network settings), for mods like zPAM.
- `g_shotgun_spread_fix` - 1 = shotgun has the same pellet spread for every shot.
- `sv_wallbang` - 1 = rifle bullets go through walls (default 0).
- `sv_wallbang_depth`, `sv_wallbang_damage`, `sv_wallbang_maxWalls`, `sv_wallbang_debug` - Settings of the wallbang.
- `sv_hideServerIp` - 1 = the server IP is hidden for all players.
- `sv_matchActive` - 1 = a match (`match create`) is running, read only.
- `sv_cracked` - 1 = players with an invalid CD key are accepted.
- `sv_master1`, `sv_master2`, `sv_master3` - Master servers; the first two are fixed, the third is yours.
- `sv_update` - 0 = turns off the auto-update of the Linux server.
- `sv_updateZpam` - 0 = turns off the automatic zPAM updates. A new version is installed into the folder of `fs_cod2xInstallPath`. The newest version of the game folder and of `fs_homepath` is loaded.
- `fs_cod2xInstallPath` - The `main` folder CoD2x installs its files into (zPAM updates of the server, CoD2x iwd files of the client). 0 = chosen by the game (default): `main` of the game folder, `main` of `fs_homepath` if the game folder can not be written. 1 = the game folder (`fs_basepath`). 2 = `fs_homepath`. With 1 or 2 the game does not start if the folder can not be written.
- `sv_rateLimiter` - 0 = turns off the rate limiter of incoming packets (DDoS protection).
- `sv_playerBroadcastLimit` - With more players than this, only visible players are sent to the clients (default 15).
- `sv_wwwBaseURL` - Original cvar, `https://` works too.
- `showPacketStrings` - 1 = prints the network communication.
```

### Commands
```markdown
- `increase <cvar>`, `decrease <cvar>` - Increases or decreases the value of a cvar.
- `echo <text>` - Prints the text to the console and the game messages, `$(name)` is the value of a cvar.
- `give frag`, `give smoke` - Cheats (`devmap`): fills your grenades or smoke grenades.
- `fpstune` - Measures the performance settings and keeps the best; `fpstune [stable / max / both / timer] [short / normal / long]` chooses the goal (`timer` = only the timer resolution) and the length (`long` finds the timer resolution to 0.001 ms), alone it is `both normal`; `fpstune advanced` (the test set in Find Best Settings - Advanced), `fpstune restore`, `fpstune reset`.
- `lagometer` - Starts or stops the recording of FPS drops into a report.
- `fs_processedList` - Prints the loaded and ignored IWD files.
- `banClient <id>`, `unbanAll` - Server: bans a player by the hardware ID, removes all bans (`main/ban.txt`).
- `match` - Server: commands of the match system.
- `cmdLine` - Prints the command line of the game.
```


# GSC functions
### Level
```markdown
- `stripColorCodes` - Returns the text without color and style codes (`^1`, `^^11`, `$1`, `&1`, `$*`, `@+`, `&_`, ...), e.g. `stripColorCodes(player.name)`.

- `obituary` - Extended original function, up to 4 extra killfeed icons can be added after the weapon icon: `obituary(victim, attacker, sWeapon, sMeansOfDeath [, icon1, icon2, icon3, icon4])`. Icons are shaders precached by `precacheShader`, `undefined` and `""` are skipped, e.g. `obituary(self, attacker, sWeapon, sMeansOfDeath, "killiconheadshot", "killiconwallbang")`. With at least one icon the CoD2x client shows the weapon icon followed by the icons - also for `MOD_HEAD_SHOT` and `MOD_MELEE`, where vanilla shows only the headshot / melee icon (pass `"killiconheadshot"` / `"killiconmelee"` to keep it). Without icons the killfeed stays vanilla. Vanilla clients always see the vanilla killfeed.

- `kick(<entity number>, <reason>)` - Original function extended with optional reason. With reason, the reason is shown in the kicked player's disconnect dialog and to all players as "<name> <reason>", and no temporary ban (sv_kickBanTime) is applied. Without reason it works as before. Older CoD2x versions ignore the reason.
- `kick(<entity number>, &"KEY" [, params...])` - The reason can be a localized string with parameters (like `iprintln`, at most 511 bytes): the kicked player reads it in their own language, e.g. `kick(player getEntityNumber(), &"MYMOD_KICK_AFK", 60)`. Protocol 7.

- `localizedMessage(&"KEY" [, params...])` - Returns a localized message as one value: pass it as a parameter of `iprintln`, `iprintlnbold`, `setClientCvar`, `announcement`, `setHintString`, `kick`, a HUD element's `setText` or another `localizedMessage`, or use it in place of `&"KEY"` in the [teams](#teams), the [scoreboard](#scoreboard) (values, headings, footer) and the texts of the [context menu](#context-menu). Each player sees it translated in their own language, with its own placeholders `&&1` - `&&9`. At most 4 nested levels and 1023 bytes. Protocol 7 (`getCvarInt("g_cod2x") >= 7`).

- `http_fetch` - Fetches data from an HTTP endpoint asynchronously. Allows specifying HTTP method, data, headers, and callbacks for success or error handling. A response longer than 65530 bytes is an error (the limit of a script string). After a map change the callbacks are not called.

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
- `getPing` - Ping of the player, -1 while connecting. A bot has 999, like in the original scoreboard.

- `setPlayerColor((r, g, b))` - Color of the player, 0 - 1, `undefined` = none (the color of his team), e.g. `self setPlayerColor((1, 0.1, 0.2))`. His mates (see [Teams](#teams)) see it as his name over the head and his arrow on the compass, he sees it as his arrow in the middle of the compass. The colors of enemies are not sent. It stays until it is set again, the player leaves or the map changes; `map_restart(true)` keeps it. Without a call nobody has a color, also in a match. Protocol 7 (`getCvarInt("g_cod2x") >= 7`).
- `getPlayerColor()` - The color set by `setPlayerColor`, `undefined` = none.

- `matchPlayerGetData` - Retrieves match-related data for a player using a specified key.
- `matchPlayerSetData` - Sets match-related data for a player using key-value pairs.
- `matchPlayerIsAllowed` - Checks if a player is allowed to join the match based on their credentials.
```

### HUD element
```markdown
- `setText(&"KEY" [, params...])` - Original method extended with parameters, like `iprintln`: `hud setText(&"MYMOD_SCORE", &"MYMOD_ALLIES", 3, 5)`. Each player sees the text in their own language. Only `&"KEY"` must be precached, the text can be set at any time of the map. Without parameters it works as before. Protocol 7 (`getCvarInt("g_cod2x") >= 7`), older servers ignore the parameters.
```

### Teams
A mod can divide the players into its own teams. They are used by the [scoreboard](#scoreboard), the [context menu](#context-menu) and the player colors (`setPlayerColor`). The team in the game (`self.sessionteam`: damage, compass, spawns, chat) is not changed. Protocol 7 (`getCvarInt("g_cod2x") >= 7`).

`allies`, `axis`, `spectator` and `none` (players without a team) are always there, as in the game. Without a definition every player is in the one of his game team. Set the teams in the gametype start of every map and round.

A mod with 4 teams, the script sets the scores and puts the players into them:
```c
level.red = teamsAdd("red");
level.red.heading = "Red team";
level.red.icon = "my_icon_red";
level.red.color = (1, 0.3, 0.3);
level.red.score = 0;
// blue, green, yellow in the same way ...

self teamsSetTeam("red");                        // a player, for example after he spawns
level.red.score++;                               // a field can be changed at any time
```
Two against two, the allied teams see the hidden columns and player colors of each other:
```c
level.red.group = "a";
level.blue.group = "a";
level.green.group = "b";
level.yellow.group = "b";
```
A group of rows made by the script, always under the playing teams:
```c
missing = teamsAdd("missing");
missing.heading = "Missing players";
missing.order = 1;
row = scoreboardAddRow("missing");
scoreboardSetRowValue(row, level.sbName, "Karel");       // level.sbName = scoreboardAddColumnNick();
```
Streamers: spectators with their own group under the spectators, they see everything:
```c
streamer = teamsAdd("streamer");
streamer.heading = "Streamers";
streamer.order = 3;
streamer.seesAll = true;
```

Fields of a team (a wrong one is printed into the console):

| Field | Value |
|---|---|
| `heading` | string or `&"KEY"`; default the name of the team, the teams of the game have the ones of the game |
| `icon` | round icon in front of the heading, name of a precached shader; default none, `allies` and `axis` have the one of the nation |
| `color` | `(r, g, b)` 0 - 1 of the heading and of the won rounds in the progress of the match; default white, `allies` and `axis` have the team colors |
| `score` | number behind the heading; default none, `allies` and `axis` have the score of the game (`setTeamScore`). `""` = none also for them |
| `order` | the lower ones are higher in the scoreboard; default 0, `none` 1, `spectator` 2. The teams with the same number are ordered by `scoreboardSetTeamOrder` |
| `showEmpty` | `true` = the heading is there also without players. By default `allies` and `axis` are there when one of them has a player, the others when they have a player or a row |
| `group` | the teams with the same group are mates of each other, all others are enemies (except the ones with `seesAll`); default the name of the team |
| `solo` | `true` = the players of the team are not mates of each other, everybody has only himself; default only `none` (deathmatch) |
| `seesAll` | `true` = the players of the team see the columns of everybody, also the ones hidden for enemies, and are nobody's enemies (spectators, streamers); default only `spectator` |

```markdown
- `teamsAdd(name)` - Adds a team and returns its structure. The name has letters, digits and `_`. At most 64 teams (one for every player) and the 4 ones of the game.
- `teamsGet(name)` - The structure of a team, also of `"allies"`, `"axis"`, `"spectator"` and `"none"`: `teamsGet("allies").heading = "eSuba"`.
- `teamsRemove(name)` - Removes a team of `teamsAdd`. Its players are in their game teams again, the rows of the scoreboard in `"none"`.
- `teamsReset()` - Removes all teams and changes, as after the start of the scripts.
- `player teamsSetTeam(name)` - Moves the player, `undefined` = back to the one of his game team. It stays until he leaves or the scripts start again.
```
The players do not get the relations of the teams, only what they may see: the values of the scoreboard, items of the context menu and player colors. Every player gets the colors of his mates and his own one. A spectator who follows a player gets what the followed player has.

### Scoreboard
The first column replaces the scoreboard of the game (TAB, end of the map) with one defined by the script. A mod that does not add any keeps the original. Protocol 7 (`getCvarInt("g_cod2x") >= 7`); older clients see the original scoreboard.

CoD2x fills in the names and pings of the players, everything else is what the script gives it, also the players that left. Add the columns from left to right in the gametype start of every map and round, and set their fields:
```c
scoreboardReset();

level.sbMark = scoreboardAddColumnIcon("mark");

scoreboardAddColumnNick();                       // left, over the rest of the scoreboard

level.sbKills = scoreboardAddColumnText("kills");
level.sbKills.heading = "Kills";
level.sbKills.width = 32;

level.sbNades = scoreboardAddColumnText("grenades");
level.sbNades.heading = "Nades";
level.sbNades.visibility = "team";               // enemies see "-"

column = scoreboardAddColumnPing();
column.heading = &"CGAME_SB_PING";

scoreboardSetSort("kills desc, name asc");
```
Then set the values of the players whenever they change:
```c
self scoreboardSetColumnValue(level.sbKills, self.pers["kills"]);
self scoreboardSetColumnValue(level.sbMark, "^1my_icon_sniper");
```
A value can have its own color, visibility and size, for example a status column: a dead player has the skull for everybody, a living one a smaller arrow in his player color only for his mates, the cell is empty for the enemies:
```c
level.sbStatus = scoreboardAddColumnIcon("status");      // with the other columns

if(self.sessionstate == "dead")
	self scoreboardSetColumnValue(level.sbStatus, "hud_status_dead");
else
	self scoreboardSetColumnValue(level.sbStatus, "compass_friendly_w", self getPlayerColor(), "team", 0.7);
```
Two columns can share one place, for example the mark of an enemy and the arrow of a teammate. In every row the player sees the first value he may see, in the order the columns were added:
```c
level.sbMark = scoreboardAddColumnIcon("mark");
level.sbMark.visibility = "enemy";
level.sbColor = scoreboardAddColumnIcon("color");
level.sbColor.cell = level.sbMark;                       // drawn in the place of the marks

self scoreboardSetColumnValue(level.sbMark, "^1my_icon_sniper");
self scoreboardSetColumnValue(level.sbColor, "compass_friendly_w", self getPlayerColor(), "team");
```
The scoreboard opened with TAB, in a menu and at the end of the map can have different columns and texts, for example a short one for TAB and everything in the menu:
```c
level.sbNades.showTab = false;                   // only in the menu and at the end of the map

footer = scoreboardSetFooter("click", "Click a player for more.");
footer.showTab = false;
footer.showIntermission = false;                 // only in the menu

scoreboardSetWidth(382, "tab");
scoreboardSetWidth(540, "intermission");
```
A player without any value set by the script is not in the table, a player that leaves disappears. The table is sent once per second when something has changed, right away after a click in a context menu or a changed icon.

Fields of a column (they can be changed at any time, a wrong one is printed into the console):

| Field | Value |
|---|---|
| `width` | number (382 = the whole original scoreboard) or `"auto"`; default 40, icon 13 |
| `align` | `"left"`, `"center"` (default), `"right"` |
| `margin` | space between the edge of the column and its content on the side of the `align`, 0 - 20, default 4 (the screen is 640x480). It moves the values, the heading and the `line`, also in icon columns; with `"center"` it does nothing |
| `heading` | string or `&"KEY"` |
| `headingRow` | 1 (default) or 2 - lower, for wide headings of narrow columns |
| `headingFontSize` | font size of the heading, 0.05 - 1; default: `"headings"` of `scoreboardSetFontSize` |
| `fontSize` | font size of the values of a text column, 0.05 - 1; default: `"players"` of `scoreboardSetFontSize` |
| `line` | `true` = vertical line from the heading to the first player |
| `visibility` | `"all"` (default), `"team"` = only for mates, `"enemy"` = only for enemies, see [Teams](#teams). It hides information from the enemies during the game: spectators (`seesAll`) and everyone at the end of the map see the column of all players. For a value that is only for somebody use the `visibility` of `scoreboardSetColumnValue` |
| `autohide` | `true` = the column is not there while nobody has a value in it |
| `showTab`, `showMenu`, `showIntermission` | `false` = the column is not in the scoreboard opened with TAB, in a menu, at the end of the map; default `true`. With all three `false` its values are only for the texts of the [context menu](#context-menu) |
| `cell` | another column (its structure) in whose place this one is drawn. That column has to be added before, be of the same kind (text or icon) and have no `cell` itself; a wrong one is printed into the console and the column keeps its own place. More columns can have the same `cell`. A row shows the first value the player may see: of the column with the place, then of the others in the order they were added. So somebody who may see more of them (`seesAll`, the end of the map) sees only the first one. The `-` of a hidden text is shown only when there is no other value. The place looks as its column says: `width`, `align`, `margin`, `heading`, `headingRow`, `headingFontSize`, `fontSize` and `line` of the others are not used. Every column keeps its own `visibility`, `autohide` and `showTab`, `showMenu`, `showIntermission`, the place is there while at least one of its columns is. Sorting and the context menu work with each column separately |

```markdown
- `scoreboardReset()` - Removes the columns, values, rows and settings. The progress of the match is kept.
- `scoreboardAddColumnText(name)`, `scoreboardAddColumnIcon(name)` - Adds a column behind the last one and returns its structure. `name` is for `scoreboardSetSort` and for the texts of the context menu.
- `scoreboardAddColumnNick([name])`, `scoreboardAddColumnPing([name])` - Text columns CoD2x fills in for the players: their names (default `width` `"auto"`, `align` `"left"`) and pings (empty while connecting). `name` is `"name"` and `"ping"` when it is left out. A value set by the script goes first; the rows of `scoreboardAddRow` have only the values of the script.
- `player scoreboardSetColumnValue(column, value [, color [, visibility [, size]]])` - Value of the player, `undefined` = empty. Text: string (with color codes), `&"KEY"`, `localizedMessage(&"KEY", ...)` with parameters, number (whole as it is, others with one decimal). Icon: name of a precached shader, `"^1name"` = in the color of the code. The client draws only icons with a name of at most 53 characters and 256 different ones on a map (all icons of the scoreboard, teams and context menus together). A call sets all of it, a left out or `undefined` parameter is the default:
  - `color` - `(r, g, b)` 0 - 1 of an icon, it goes before the color code of the name; default none
  - `visibility` - for whom the value is: `"all"` (default), `"team"` = only the mates of the player and himself, `"enemy"` = only his enemies. The others see an empty cell and the value is not sent to them. It is the same at the end of the map and in the saved scoreboards. A spectator sees what the player he follows does. A spectator who follows nobody and the other teams with `seesAll` (streamers) see only the values for all. The `visibility` of the column must allow the value too
  - `size` - 0.1 - 1 of the size of an icon in the column, default 1. The icon stays in the middle of its cell, the column and the row do not change

- `scoreboardAddRow(team)` - Row that is not a connected player (somebody who left, ...), returns its structure with the field `team`, the name of any [team](#teams). Its background is set with `scoreboardSetRowBackground`, see [Backgrounds of rows](#backgrounds-of-rows).
- `scoreboardSetRowValue(row, column, value [, color [, visibility [, size]]])` - Value of the row, the same as the one of a player.
- `scoreboardRemoveRow(row)`

- `scoreboardAddBackground(name)` - Adds a background of the rows over the ones added before and returns its structure, see [Backgrounds of rows](#backgrounds-of-rows). At most 4.
- `player scoreboardSetBackground(background, color [, visibility [, alpha]])` - Color of the background in the row of the player, `(r, g, b)` 0 - 1, `undefined` = none. `visibility` is the same as in `scoreboardSetColumnValue`, `alpha` 0 - 1 is used in place of the one of the background.
- `scoreboardSetRowBackground(row, background, color [, visibility [, alpha]])` - The same for a row of `scoreboardAddRow`.

- `scoreboardSetSort("kills desc, name asc")` - Order of the rows by the names of the columns: numbers by their value (also in a text with a color code, `"^310.5"`), other texts by the alphabet, rows without a value are the last. Default: by the client number.
- `scoreboardSetTeamOrder(order)` - Order of the [teams](#teams) with the same field `order`: `"score"` (default) the leading team first, the ones without a score behind them; `"own"` the team of the player first, the others by their score; `"fixed"` as they were added, the team that started the match as allies stays first after the half time.
- `scoreboardSetWidth(width [, target])` - Width of the scoreboard, 300 - 620, 382 = as the original. `target`: `"tab"` or `"intermission"` = only this one, both when it is left out. In a menu the scoreboard is as wide as the `rect` of the menu item. The columns keep their widths, the `"auto"` ones get the rest. The other columns get at most three quarters of the scoreboard, wider ones are made narrower.
- `scoreboardSetFontSize(part, size)` - Font size of a part of the scoreboard, 0.05 - 1: `"players"` (default 0.22), `"headings"` of the columns (0.21), `"teams"` = headings of the teams (0.31), `"footer"` (0.2). The rows and the icons in them grow and shrink with the largest font of the columns, so a smaller one shows more players without scrolling, e.g. `scoreboardSetFontSize("players", 0.18)`. An icon is never wider than its column. A text wider than its column is made smaller to fit, so set also a larger `width` with a larger font. A text aligned to the left first goes on over the cells to its right that are empty in its row, up to the next value (also a hidden one, `-`) or the edge of the scoreboard: a row of `scoreboardAddRow` with only a name can have a long text there.
- `scoreboardSetFooter(name, text)` - Section of the text under the players: markdown with links, a string or `&"KEY"`. The sections are in the order they were set for the first time and divided by lines, at most 16. `undefined` removes the text, a new one is at the same place. Returns its structure with the fields `showTab`, `showMenu` and `showIntermission`, as a column has. All sections together take at most a half of the scoreboard, the players are scrolled in the rest.
- `scoreboardSetContextMenu(menu)` - The context menu of a player clicked in a menu with the scoreboard, see [Context menu](#context-menu).

- `scoreboardShowProgress(rounds [, team, team])` - Shows the row with the played rounds, `rounds` = rounds of a half (0 = the row grows). The two teams are `"allies"` and `"axis"` when they are left out; only these two swap at the half time.
- `scoreboardAddProgress("win", team [, icon])` - A played round, `team` is one of the two or `"draw"`. `icon` = material of the mod (a bomb, a defuse, ...), drawn dark on the color of the team. CoD2x has no icons of its own, precache them.
- `scoreboardAddProgress("timeout", team [, icon])` - A time-out, the icon is drawn in the color of the team (use a white one), without it there is a thin bar.
- `scoreboardAddProgress("halftime")`, `scoreboardAddProgress("overtime", rounds)`
- `scoreboardClearProgress()` - The match starts again.

- `scoreboardSaveSnapshot(name, label)` - Saves the scoreboard as it is now, see [Previous maps](#previous-maps). `label` = text of its button, a string or `&"KEY"`. The same `name` replaces the old one, which keeps its place. At most 10, then the oldest one is removed.
- `scoreboardRemoveSnapshots()` - Removes all of them.
```

The scoreboard in a menu is an item with `ownerdraw 506`:
```c
itemDef
{
	name "scoreboard"
	rect 129 60 382 380
	ownerdraw 506
	forecolor 1 1 1 1
	visible 1
	decoration
}
```
The item can also be in a submenu (`open` in a menu script), another open menu can have the focus.

#### Backgrounds of rows
The rows can be marked by their background, for each viewer a different one. A background is defined with the columns, its values are drawn behind the row:
```c
level.sbLeft = scoreboardAddBackground("left");          // full, for everyone

level.sbMarkBg = scoreboardAddBackground("mark");
level.sbMarkBg.style = "gradient";
level.sbMarkBg.length = 0.4;
level.sbMarkBg.alpha = 0.35;
level.sbMarkBg.visibility = "enemy";                     // the mates do not see it
level.sbMarkBg.showTab = false;                          // only in the menu and at the end of the map

self scoreboardSetBackground(level.sbMarkBg, (1, 0.2, 0.2));
self scoreboardSetBackground(level.sbMarkBg, undefined); // removed

row = scoreboardAddRow("allies");                        // a player who left
scoreboardSetRowBackground(row, level.sbLeft, (1, 0.2, 0.2));
```

| Field | Value |
|---|---|
| `style` | `"full"` (default) = the whole row, `"gradient"` = from the left edge of the row, where it has its full `alpha`, evenly down to nothing |
| `length` | part of the row the gradient fades out over, 0.1 - 1, default 0.5 |
| `alpha` | 0 - 1, default 0.3 |
| `visibility` | `"all"` (default), `"team"`, `"enemy"`, the same as the field of a column |
| `showTab`, `showMenu`, `showIntermission` | `false` = not drawn there, the same as the fields of a column |

- The backgrounds are drawn in the order they were added, a later one over the earlier ones.
- The light bar of the player's own row is drawn over them.
- Who sees a value is decided as for the values of the columns: the `visibility` of the background must allow the value too, a spectator sees what the player he follows does, a spectator who follows nobody and the teams with `seesAll` see only the values for all. It is the same at the end of the map and in the saved scoreboards.
- A wrong field is printed into the console and the default is used. A fifth background is printed too and `scoreboardAddBackground` returns `undefined`.

#### Previous maps
In a match over more maps the script can save the scoreboard at the end of each map. The scoreboard in a menu then has a line of buttons at the bottom, `[Toujane 13:7] [Burgundy 10:13] [Carentan]`: the saved maps and the one that is played now. A click shows the old scoreboard.
```c
// End of the map, after the last change of the statistics
scoreboardSaveSnapshot("map" + mapNumber, "Toujane 13:7");

// Start of a map: another match is played
if(matchId != getCvar("my_last_match_id"))
{
	scoreboardRemoveSnapshots();
	setCvar("my_last_match_id", matchId);
}
```
- Saved are the columns, players, teams with their scores and colors, progress and footer, also the columns that are hidden for enemies. Later changes of the script do not change it.
- A value with the `visibility` `"team"` or `"enemy"` is shown only to the players it was for when the scoreboard was saved, also after they start the game again. Who was not there sees only the values for all.
- The columns and sections of the footer with `showMenu = false` are not shown. Change a text like "Click a player for more." before saving, there is no context menu in an old scoreboard.
- The scoreboard opened with TAB and at the end of the map is always the current one, a menu starts with it too.
- The server keeps the snapshots over changes and restarts of the map and gives them also to the players that connect later. They are lost when the server is stopped.
- The labels should be short, all buttons are made narrower when they do not fit.

### Context menu
Items the player gets after a click on a player in the scoreboard: with icons, submenus and texts that only inform. Set it in the gametype start of every map and round:
```c
contextMenuReset();

item = contextMenuAddItem("player", "title");
item.text = "^3{name}";                          // value of the column "name" of the clicked player
item.state = "info";                             // only a text, a long one is wrapped
contextMenuAddItem("player", "-");               // separator

item = contextMenuAddItem("player", "sniper");
item.text = "Mark as sniper";
item.icon = "my_icon_sniper";
item.who = "enemy";                              // only when he clicked an enemy

item = contextMenuAddItem("player", "admin");
item.text = "Admin";
item.state = "hidden";
item = contextMenuAddItem("player", "admin/kick");   // an item of the submenu "admin"
item.text = "Kick {name}";

scoreboardSetContextMenu("player");
```

```markdown
- `contextMenuAddItem(menu, item)` - Adds an item under the last one and returns its structure with the fields `text` (string or `&"KEY"`), `icon` (name of a precached shader, `"^1name"` = in the color of the code), `who` (`"all"` default, `"team"` / `"enemy"` = on mates / enemies - a spectator or a streamer is neither, `"spectator"` = shown to spectators and other [teams](#teams) with `seesAll`; none of these on himself) and `state` (`"enabled"` default, `"disabled"` = gray, `"hidden"`, `"info"` = only a text).
- `contextMenuReset([menu])` - Removes the items of the menu, or of all menus.
- `player contextMenuSetState(menu, item, state [, target])` - The state of the item only for this player, `undefined` = as the item has it. With `target` (a player or an entity number) only when he clicks this player. The states are removed by `contextMenuReset` and a restart of the scripts. After `map_restart(true)` with the same menus the players keep the old states for 1 second, so set them again in that time and an open menu does not blink.
```

A clicked item comes as the menu response `contextmenu:<menu>:<item>:<entity number>`, e.g. `contextmenu:player:admin/kick:5`. When the clicked player left meanwhile, the response is dropped. The states only say what is shown and a client can send any response, so the script has to check the rights of the player again. Recognize the item by the response alone: the name of the menu is `-1` when the scoreboard is in a submenu, because the game knows only the precached menus.
```c
player contextMenuSetState("player", "admin", "enabled");     // after he logged in as an admin

self waittill("menuresponse", menu, response);
parts = strTok(response, ":");
if(parts.size == 4 && parts[0] == "contextmenu" && parts[2] == "admin/kick" && isAdmin(self))
	kick(int(parts[3]));
```

# Translations in mods
A mod can show every text in each player's own language. The server sends only a key and its parameters, and the
game of each player translates it with its own `.str` files. Two players on one server see the same message in two
languages.

### How the game does it (vanilla 1.3)
- Translations are in `.str` files in the folder `localizedstrings` of an IWD. The file name is the prefix of the
  key: `REFERENCE SCORE` in `localizedstrings/mymod.str` is `&"MYMOD_SCORE"` in GSC.
- A localized string `&"..."` in GSC is sent as the key, and the client looks it up. Placeholders `&&1`, `&&2`, ...
  are filled with the parameters of the message: `iprintln(&"MYMOD_KILLED", attacker, victim)`.
- Menus: `text "@MYMOD_TITLE"` in a `.menu` file, or a cvar shown by a menu item whose value is `"@MYMOD_TITLE"`.
- HUD elements: `setText(&"...")` (no parameters), or `label = &"..."` with `setValue` / `setTimer` (the label,
  then the number).

Limits of vanilla:
- A `.str` file can have only one language. Every `LANG_` line overwrites the text, so the last one wins for
  everybody. Mods therefore shipped English only.
- Plain parameters in a row fill **one** placeholder: `iprintln(&"MYMOD_SCORE", team, 3, 5)` with
  `"&&1 lead &&2:&&3"` shows `Allies lead 35:&&3`. The game's own `hq.gsc` has this bug (the maximum hold time
  message).
- A cvar shown by a menu item and set by `setClientCvar("ui_x", &"MYMOD_TEXT", value)` is drawn untranslated
  (`MYMOD_TEXT.value`).
- A placeholder that gets no parameter is shown as text (`&&3`).

### What CoD2x adds
| | Vanilla | CoD2x |
|---|---|---|
| Languages in one `.str` file | the last `LANG_` line for everybody | the line of the player's language, `LANG_ENGLISH` when it has none |
| File encoding | the code page of the install | also UTF-8, converted to the font of the player |
| `iprintln(&"KEY", team, 3, 5)` | `3` and `5` fill one placeholder | every parameter fills its own placeholder |
| `&&3` without a parameter | shown as text | not shown |
| An empty parameter `""` | lost, the next parameter takes its placeholder | fills its placeholder with nothing |
| An `undefined` parameter | script error | left out |
| An array parameter | script error | its elements `[0]` ... `[size - 1]` are the parameters, in order |
| A message inside a message | not possible | `localizedMessage(&"KEY", ...)`, with its own `&&1` - `&&9` |
| More than 9 parameters | not possible | nested messages, see below |
| Menu cvar set by `setClientCvar("ui_x", &"KEY", value)` | drawn untranslated | translated, also in `autowrapped` items |
| Menu cvar set by `setClientCvar("ui_x", &"KEY")` | shows `KEY` | translated |
| Menu text `"@7Red text"` | `UNLOCALIZED` warning | a color code (`@` + digit) |
| `kick(player, &"KEY", ...)` | not possible | the reason in the kicked player's language |
| `hud setText(&"KEY", ...)` | no parameters, a precached string for every text | parameters like `iprintln`, only the key precached |
| A game message (`iprintln`) | cut at 149 bytes | up to 1023 bytes |
| The language of a player on the server | unknown | `player getLanguage()` |

Players choose the language of the texts in Options (`loc_textLanguage`): English, French, German, Italian,
Spanish, Russian, Polish, Czech, Hungarian, Portuguese, Croatian, Turkish, Dutch, Slovenian, Danish.

### Example
`localizedstrings/mymod.str` (UTF-8):
```
VERSION             "1"
CONFIG              "C:\trees\cod2\bin\StringEd.cfg"
FILENOTES           ""

REFERENCE           SCORE
LANG_ENGLISH        "&&1 lead &&2:&&3"
LANG_GERMAN         "&&1 führen &&2:&&3"
LANG_CZECH          "&&1 vedou &&2:&&3"

REFERENCE           KILLED
LANG_ENGLISH        "&&1 killed &&2"
LANG_GERMAN         "&&2 wurde von &&1 getötet"

REFERENCE           ALLIES
LANG_ENGLISH        "Allies"
LANG_GERMAN         "Alliierte"

REFERENCE           WAITING
LANG_ENGLISH        "Waiting for &&1 players"
LANG_GERMAN         "Warte auf &&1 Spieler"

REFERENCE           PLAYERS
LANG_ENGLISH        "Players: "
LANG_GERMAN         "Spieler: "

REFERENCE           TIME_LEFT
LANG_ENGLISH        "Time left: &&1"
LANG_GERMAN         "Verbleibende Zeit: &&1"

REFERENCE           TITLE
LANG_ENGLISH        "Match settings"
LANG_GERMAN         "Matcheinstellungen"

ENDMARKER
```

GSC:
```c
// Messages - every parameter fills one placeholder, in number order
iprintln(&"MYMOD_SCORE", &"MYMOD_ALLIES", 3, 5);   // Allies lead 3:5 / Alliierte führen 3:5
iprintln(&"MYMOD_KILLED", attacker, self);           // a player entity gives his name

// A value made of more parts is one parameter: join it in the script
iprintln(&"MYMOD_TIME_LEFT", minutes + ":" + seconds);

// A variable number of parameters: undefined is left out, an array gives its elements
iprintln(&"MYMOD_SCORE", &"MYMOD_ALLIES", scores);                  // scores = [3, 5]
iprintln(&"MYMOD_KILLED", attacker, undefined);                      // like iprintln(&"MYMOD_KILLED", attacker)

// A message inside a message - translated part by part, each with its own &&1 - &&9
time = localizedMessage(&"MYMOD_TIME_LEFT", "1:30");
iprintln(&"MYMOD_SCORE", &"MYMOD_ALLIES", 3, time);                  // Allies lead 3:Time left: 1:30

// Kick with a reason in the player's own language
kick(player getEntityNumber(), &"MYMOD_KICKED_AFK", 60);

// Menu items that show a cvar (dvar "ui_mymod_status")
self setClientCvar("ui_mymod_title", "@MYMOD_TITLE");                // without parameters
self setClientCvar("ui_mymod_status", &"MYMOD_WAITING", 4);          // with parameters (CoD2x)

// HUD elements (precacheString first)
hud setText(&"MYMOD_TITLE");
hud.label = &"MYMOD_PLAYERS";                                         // "Players: " and the number after it
hud setValue(4);
hud setText(&"MYMOD_SCORE", &"MYMOD_ALLIES", 3, 5);                   // with parameters (CoD2x), only the key precached

// Text built on the server (not from a .str file); undefined for bots and clients without CoD2x
language = self getLanguage();
if (isDefined(language) && language == "german")
    self iprintln("Willkommen");
```

Menu file:
```
itemDef
{
    text        "@MYMOD_TITLE"
    ...
}
itemDef
{
    dvar        "ui_mymod_status"
    autowrapped
    ...
}
```

### Rules
- Placeholders are `&&1` - `&&9`, numbered from 1 without gaps. A translation may use them in any order
  (`"&&2 wurde von &&1 getötet"`).
- **Each `&&N` may appear only once in a `.str` string**, and `&&` must be followed by a digit. The game's `.str`
  parser rejects any other string ("Illegal string format") and **stops reading the file there**: every later
  string of the file is missing. To show a value twice, pass it twice.
- A parameter can be a localized string, a `localizedMessage`, a string, a number, a vector, a player (their name
  without colors), `undefined` (left out) or an array of these (no arrays in arrays). Plain strings are not
  translated: use localized strings for words.
- A localized string as a parameter is translated and shares the numbering of the message (as in vanilla): with
  `iprintln(&"A", &"B", x)`, `&&2` means `x` both in `A` and in `B`. A `localizedMessage` is translated on its own,
  with its own `&&1` - `&&9`, and fills exactly one placeholder - use it to compose a message from parts.
- Limits: 9 placeholders per message level (up to 32 parameters, the others are added at the end), 4 nested
  levels, 1023 bytes of
  the message on the server (with the markers) and of the translated text on the client. A kick reason has at most
  511 bytes.
- More parameters than placeholders: the others are added at the end of the text.
- A cvar set with a localized string contains marker bytes - use it only to show text, not in menu logic or
  scripts.
- A game message (`iprintln`, `iprintlnbold`) is shown up to 1023 bytes after the translation, cut at a whole
  letter. Chat messages stay at 149 bytes. A HUD element shows at most 255 bytes.
- HUD elements: the key of `setText` and of `label` must be precached (`precacheString`). With parameters (CoD2x),
  each different text takes one of the 255 localized strings of the map, shared with `precacheString`. The same
  text shares one, and a text that no HUD element shows any more is reused, so a timer that changes every second
  keeps using one. All texts with parameters in use have at most 64 KB; a HUD element shows at most 255 bytes.
  When none is left, the server prints an error and the HUD element shows the key without the parameters.
- Each change of a HUD text with parameters is sent to every player. At most 32 new texts are sent at once, then 32
  per second, so that no player is disconnected. A text over this limit is hidden until it is sent, a fraction of a
  second later. Use `label` + `setValue` for numbers that change very often.

### Compatibility
- A CoD2x server accepts only CoD2x clients with the same or a newer protocol, so on a server with
  `getCvarInt("g_cod2x") >= 7` the server and all players support all of the above.
- On older CoD2x and vanilla servers the parameters behave as in vanilla and the menu cvars are not translated.
  `localizedMessage`, a localized `kick` reason and `setText` with parameters need protocol 7 - check
  `getCvarInt("g_cod2x") >= 7` first.
- Demos recorded on a protocol 7 server need a CoD2x 1.4.7 client to show composed messages; older players show
  the marker bytes as text.
  The `.str` files with all languages work there for CoD2x players; vanilla players see the last `LANG_` line, so
  put `LANG_ENGLISH` last if the mod is also played without CoD2x.
- A working example of everything above: the test mod `tests/mods/test_language` (`scr_test_case p3`, `mixed`,
  `empty_mid`, `array`, `nested`, `many`, `long`, `kickplayer`, `menu`, ...).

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
8. Folders the server writes into:
    - `libCoD2x.so` is updated in the Call of Duty 2 folder, the auto-update needs that folder writable. With a read-only folder set `sv_update "0"` and replace the file yourself.
    - zPAM updates are installed into `main` of the Call of Duty 2 folder. If that folder is read-only (rented server, read-only image, files of another user), they are installed into `~/.callofduty2/main` of the user who runs the server (`fs_homepath`). Nothing has to be set, the console says where: `zPAM: Automatic updates are installed into ...`
    - To choose the folder yourself, add `+set fs_cod2xInstallPath 1` (Call of Duty 2 folder) or `+set fs_cod2xInstallPath 2` (`fs_homepath`) to the command line. The server does not start if the chosen folder can not be written.
    - More in [How to run zPAM on a server](#how-to-run-zpam-on-a-server) and [Where CoD2x installs its files](#where-cod2x-installs-its-files).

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

# How to run zPAM on a server
[zPAM](https://github.com/eyza-cod2/zpam3) is two files in a `main` folder: the mod `zpamNNN.iwd` and the map pack `zpam_maps_vN.iwd`. You install it once, the server then keeps it up to date.
1. Put both files into the `main` folder of the server:
    - 📁 Call of Duty 2
        - 📁 main
            - 📄 iw_00.iwd ... iw_15.iwd
            - 📄 **zpam412.iwd**
            - 📄 **zpam_maps_v7.iwd**
            - 📄 server.cfg
2. Start the server without `fs_game` (zPAM is not a mod folder).
3. Let the players download the files, in `server.cfg`:
    ```
    set sv_wwwDownload 1
    set sv_wwwBaseURL "https://your-web.com/cod2"
    ```
    Players get all files from your web, also the zPAM files (`https://your-web.com/cod2/main/zpam413.iwd`). Players with CoD2x get the zPAM files from cod2x.me when your web does not have them or does not answer, and when the server has no www download. Without `sv_wwwDownload 1` and `sv_wwwBaseURL` zPAM is not updated.
4. That is all. The server asks for a new version when it starts and then every 30 minutes (outgoing HTTPS, TCP port 443):
    - A new version is downloaded next to the old one and loaded with the next map, or after a minute when the server is empty. A match of the match system keeps its version until it ends.
    - The server loads one zPAM and one map pack, the newest ones. Old versions are deleted after 7 days.
    - `zpam.json` in the folder belongs to the updater, do not edit it.

Other setups:
- **The updates are installed into the game folder**, also when your zPAM is in `main` of `fs_homepath`. The console says where: `zPAM: Automatic updates are installed into ...`.
- **A game folder the server can not write** (a rented server with only your own folder, a read-only image, files of another user): put the two files into `main` of `fs_homepath`, or use the ones of the game folder. The updates are installed into `main` of `fs_homepath`. If that folder can not be written either, zPAM is not updated (`zPAM: The folder ... is read-only, automatic update skipped`), update the files yourself.
- **More servers from one game folder**: they share the zPAM files, each server switches to the new version on its own. For another version on each server start them with `+set fs_cod2xInstallPath 2` and a `fs_homepath` each.
- **You want to choose the folder yourself**: `+set fs_cod2xInstallPath 1` (game folder) or `+set fs_cod2xInstallPath 2` (`fs_homepath`) on the command line, see [Where CoD2x installs its files](#where-cod2x-installs-its-files).
- **Docker** (the image of this repository): `main` is your folder next to `compose.yaml`, zPAM in it is updated.
- **You want to stay on a version**: `set sv_updateZpam 0`. Keep only that one `zpamNNN.iwd` and one map pack in `main`, the server then loads all the files it finds.

# Where CoD2x installs its files
CoD2x writes some files by itself: the zPAM updates on a server (`zpamNNN.iwd`, `zpam_maps_vN.iwd`, `zpam.json`) and its own iwd files on a client (`iw_CoD2x_NN.iwd`, `localized_CoD2x_NN.iwd`).

The game loads iwd files from two `main` folders, so the files can be installed into one of them:

| Folder | Cvar | Default |
| --- | --- | --- |
| Game folder | `fs_basepath` | The folder of `CoD2MP_s.exe` / `cod2_lnxded` |
| Home folder | `fs_homepath` | Windows: the game folder. Linux: `~/.callofduty2` of the user who runs the server |

The cvar `fs_cod2xInstallPath` chooses the folder:

| `fs_cod2xInstallPath` | Files are installed into |
| --- | --- |
| `0` (default) | `main` of the game folder. If it can not be written: `main` of the home folder |
| `1` | `main` of the game folder |
| `2` | `main` of the home folder |

- With `0` nothing has to be set. A server that owns its game folder gets the files there. A server with a read-only game folder (rented server, read-only image, files of another user) gets them into its home folder.
- With `1` or `2` the folder has to be writable, otherwise the game does not start: `fs_cod2xInstallPath 1: the folder ... can not be written`.
- Set it on the command line, it is read when the game starts:
    ```
    LD_PRELOAD=./libCoD2x.so ./cod2_lnxded +set dedicated 2 +set fs_cod2xInstallPath 2 +exec server.cfg
    ```
- Files in the other folder are still loaded. The server loads the newest zPAM of both folders, so a zPAM you installed in one folder and an update in the other work together.
- A server tells the folder in its console: `zPAM: Automatic updates are installed into /home/cod2/.callofduty2/main`. If no folder can be written, zPAM is not updated: `zPAM: The folder ... is read-only, automatic update skipped`.
- On Windows both folders are the same one unless `fs_homepath` is set, there is nothing to choose then.
- `libCoD2x.so` and `mss32.dll` are not part of this. They are always next to the game, their auto-update needs a writable game folder.

Example, two servers of one read-only game folder, each with its own zPAM version:
```
/opt/cod2/                      game folder, read-only, shared
    main/iw_00.iwd ... iw_15.iwd
/home/server1/.callofduty2/     home folder of server 1
    main/zpam412.iwd, zpam_maps_v7.iwd, zpam.json
/home/server2/.callofduty2/     home folder of server 2
    main/zpam413.iwd, zpam_maps_v7.iwd, zpam.json
```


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
    - 📁 **unit** - *unit tests in C++, no game is needed*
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