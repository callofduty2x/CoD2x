# Original font files

The original files of the localized versions of CoD2 and of CoD4 that the build of the CoD2x language IWD needs (`language/build_language_iwd.py`). They are copied unchanged; everything made of them is generated. The fonts of every set are `smallFont`, `normalFont`, `bigFont`, `extraBigFont`, `boldFont`, `consoleFont`.

| Folder | Files | From |
|---|---|---|
| `czech/` | `fonts/<font>`, `images/gamefonts.iwi` | the Czech version of CoD2 1.0, `main/localized_english_iw11.iwd` (it replaces the western fonts of the English version) |
| `russian/` | `fonts/russian/<font>`, `images/gamefonts.iwi` | the official Russian version of CoD2 |
| `polish/` | `fonts/polish/<font>`, `images/gamefonts_pc_loc.iwi` | the official Polish version of CoD2 |
| `cod4/` | `fonts/<font>`, `images/gamefonts_pc.iwi` | CoD4: `raw/english/fonts` of the mod tools, `main/localized_english_iw00.iwd` of the game |

The other sources of the fonts are not in the repository: the western fonts of the game (CoD2 1.3 in `bin/windows/main`) and the fonts of Windows (Arial, Segoe UI Symbol, Segoe UI Emoji in `C:/Windows/Fonts`).
