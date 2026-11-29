# CoD2x language IWD

Scripts that generate the content of the CoD2x language IWD `main/localized_CoD2x_01.iwd` (the `.str` files of the game with all languages, the fonts of the languages, the CoD4 and Arial font styles, the unified fonts of the UTF-8 texts).

The generated content is committed in `src/embedded/localized_CoD2x_01/`, so the IWD is rebuilt from the repository alone:

```
make zip_iwd IWD_PREFIX=localized_CoD2x_ IWD_NUM=01
```

The scripts are needed only when the content changes. They read sources that are not in the repository.

## Content of the IWD

| Folder | Files | Made by |
|---|---|---|
| `localizedstrings/*.str` | 64 | `language/merge_str.py`: the English `.str` files of CoD2 1.3 with the `LANG_` lines of the localized versions of the game and of the CoD2x translations (`src/translations/<language>`), UTF-8 |
| `localizedstrings/cod2x.str` | 1 | written by hand: the strings of the CoD2x menus. The generator keeps it |
| `fonts/czech`, `polish`, `russian` | 3 x 6 | `fonts/language_fonts.py`: the fonts of the localized versions, `fonts/glyph_fix.py` and `fonts/respace.py` add the letters they do not have |
| `fonts/turkish` | 6 | `fonts/glyph_fix.py`: the western fonts of the game with the Turkish letters |
| `fonts/cod4` | 6 | `fonts/cod4_fonts.py`: the fonts of CoD4 |
| `fonts/arial`, `fonts/arial/<czech, polish, russian, turkish>` | 5 x 6 | `fonts/arial_fonts.py`: Arial of Windows, one set per code page |
| `fonts/unicode`, `fonts/cod4/unicode`, `fonts/arial/unicode` | 3 x 6 | `fonts/unicode_fonts.py`: one font with the letters of every language per font style (`src/mss32/charset_extra.h`) |
| `images/gamefonts_*.iwi`, `materials/fonts/gamefonts_*` | 12 + 12 | the image and the material of each font set, written with its fonts |

## Generating the content

Needs Windows, Python 3 with Pillow, and 7-Zip installed (for the `.rar` sources).

```
python tools/language_iwd/language/build_language_iwd.py
```

It replaces everything in `src/embedded/localized_CoD2x_01/` except `localizedstrings/cod2x.str` and zips the folder into `src/embedded/localized_CoD2x_01.iwd`. With the same sources the output is the same, byte for byte.

Sources (the defaults are local paths, every source has an argument, see `--help`):

| Source | Used for |
|---|---|
| `bin/windows/main` (CoD2 1.3 English) | the English texts, the fonts of the game |
| the official French, German, Italian, Spanish, Russian and Polish versions of CoD2 | their texts, the Russian and Polish fonts |
| the Czech version of CoD2 1.0 | the Czech texts and fonts |
| `src/translations/<language>` | the CoD2x translations (Hungarian, Portuguese, Croatian, Turkish, Dutch, Slovenian, Danish) |
| CoD4 and the CoD4 mod tools | the CoD4 fonts |
| `C:/Windows/Fonts` (Arial, Segoe UI Symbol, Segoe UI Emoji) | the Arial fonts, symbols and emoji |

The languages must match `language_games` and `language_texts` of `src/mss32/language.cpp` (`language/languages.py`).

A released `localized_CoD2x_NN.iwd` is never edited, like the `iw_CoD2x_NN.iwd` files: new content of the next release goes into the next number.

## Other scripts

- `language/check_translation.py`: checks a translation in `src/translations/<language>` (references, placeholders, characters of the code page).
- `language/fix_spaces.py`: gives the translated strings the leading and trailing spaces of the English text.
- `language/localized_textures.py`: generates `src/mss32/language_textures.h` (the world textures of the official localized IWDs with their CRC32).
- `fonts/check_fonts.py`: checks that the fonts draw every character of the texts, writes contact sheets.
