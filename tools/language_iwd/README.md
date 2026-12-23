# CoD2x language IWD

Scripts that generate the content of the CoD2x language IWD `main/localized_CoD2x_01.iwd`: the `.str` files of the game with all languages, and the unified fonts that draw them (one font with the letters of every language per font style).

The generated content is committed in `src/embedded/localized_CoD2x_01/`, so the IWD is rebuilt from the repository alone:

```
make zip_iwd IWD_PREFIX=localized_CoD2x_ IWD_NUM=01
```

The scripts are needed only when the content changes.

## Content of the IWD

| Folder | Files | Made by |
|---|---|---|
| `localizedstrings/*.str` | 64 | `language/merge_str.py`: the English `.str` files of CoD2 1.3 with the `LANG_` lines of the translations in `src/translations/<language>`, UTF-8 |
| `localizedstrings/cod2x.str` | 1 | written by hand: the strings of the CoD2x menus. The generator keeps it |
| `fonts/original`, `fonts/cod4`, `fonts/arial` | 3 x 6 | `fonts/unicode_fonts.py`: one font with the letters of every language per font style (`cl_fontStyle` original, cod4, arial; the characters of `src/mss32/charset_extra.h`) |
| `images/gamefonts_<style>.iwi`, `materials/fonts/gamefonts_<style>` | 3 + 3 | the image and the material of each font style, written with its fonts |

The game draws the texts of every language of the IWD with the unified fonts, so the IWD has no fonts of single languages.

The names of the game modes (Deathmatch, Team Deathmatch, Capture the Flag, Headquarters, Search and Destroy) are English in every language, players everywhere use them. The translations in `src/translations` and its glossaries may have them, the generator leaves them out (`GAMETYPE_NAMES` in `language/languages.py`).

## Generating the content

Needs Windows and Python 3 with Pillow.

```
python tools/language_iwd/language/build_language_iwd.py
```

It replaces everything in `src/embedded/localized_CoD2x_01/` except `localizedstrings/cod2x.str` and zips the folder into `src/embedded/localized_CoD2x_01.iwd`. With the same sources the output is the same, byte for byte.

Sources:

| Source | In the repository | Used for |
|---|---|---|
| `src/translations/<language>` | yes | the texts of all languages but English, UTF-8 `.str` files with `REFERENCE` + `LANG_<LANGUAGE>` lines: the texts of the official versions of CoD2 (French, German, Italian, Spanish, Russian, Polish, Czech) with corrections, and the CoD2x translations (Hungarian, Portuguese, Croatian, Turkish, Dutch, Slovenian, Danish). A reference without a line is shown in English |
| `tools/language_iwd/sources` | yes | the original font files of the Czech, Russian and Polish versions of CoD2 and of CoD4 (see its `README.md`) |
| `bin/windows/main` (CoD2 1.3 English, `--english`) | no | the English texts, the western fonts of the game |
| `C:/Windows/Fonts` (Arial, Segoe UI Symbol, Segoe UI Emoji) | no | the Arial font style, the letters the other fonts do not have, symbols and emoji |

The unified fonts are made of font sets that the build writes into a temporary folder and does not keep:

| Font set | Made by |
|---|---|
| `fonts/czech`, `polish`, `russian` | `fonts/language_fonts.py`: the fonts of the localized versions; `fonts/glyph_fix.py` and `fonts/respace.py` add the letters they do not have and fix the spacing |
| `fonts/turkish` | `fonts/glyph_fix.py`: the western fonts of the game with the Turkish letters |
| `fonts/cod4` | `fonts/cod4_fonts.py`: the fonts of CoD4, `fonts/glyph_fix.py` adds the punctuation they do not have |

The languages must match `language_games` and `language_texts` of `src/mss32/language.cpp` (`language/languages.py`).

A released `localized_CoD2x_NN.iwd` is never edited, like the `iw_CoD2x_NN.iwd` files: new content of the next release goes into the next number.

## Other scripts

- `language/check_translation.py`: checks a translation in `src/translations/<language>` (references, placeholders, characters of the code page).
- `tests/test_translations.py`: checks that the texts zPAM shows in its menus are translated in every language and are in the language IWD. A text that is the same as the English one on purpose is listed there.
- `language/fix_spaces.py`: gives the translated strings the leading and trailing spaces of the English text.
- `language/localized_textures.py`: generates `src/mss32/language_textures.h` (the world textures of the official localized IWDs with their CRC32).
- `fonts/check_fonts.py`: checks that the unified fonts draw every character of the texts, writes contact sheets.
