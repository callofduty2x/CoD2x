"""
Generates the content of the CoD2x language IWD into <repo>/src/embedded/localized_CoD2x_01 and zips it into
<repo>/src/embedded/localized_CoD2x_01.iwd, embedded into mss32.dll and extracted into the main folder (iwd.cpp). With it
every player can switch the game to any of its languages (loc_textLanguage).

The generated content is committed, so the IWD can be rebuilt from the repository alone ("make zip_iwd
IWD_PREFIX=localized_CoD2x_ IWD_NUM=01"). This script is needed only when the content changes (a translation in
<repo>/src/translations, the fonts, a new language). Everything in the folder is replaced except
localizedstrings/cod2x.str, which is written by hand.

Content:
  localizedstrings/*.str     the .str files of the game with all languages (merge_str.py), UTF-8: the English files of
                             the game with the translations of <repo>/src/translations/<language> (languages.py)
  localizedstrings/cod2x.str the strings of the CoD2x menus, written by hand (kept by this script)
  fonts/original/*, fonts/cod4/*, fonts/arial/*
                             the unified fonts of the UTF-8 texts of the non-asian languages: the letters of every
                             language in one font, one per font style cl_fontStyle "original", "cod4", "arial"
                             (unicode_fonts.py) + their materials and images gamefonts_original, gamefonts_cod4,
                             gamefonts_arial
The game draws the texts of every language of the IWD with the unified fonts, so the IWD has no other fonts.

The unified fonts are made of font sets that are built into a temporary folder and not kept:
  fonts/czech, polish, russian  the fonts of the localized versions (language_fonts.py), the czech ones with ő ű Ő Ű ć Ć đ
                                and the spacing of the accented letters (glyph_fix.py, respace.py), the russian with №
  fonts/turkish                 the western fonts of the game with ğ Ğ ı İ ş Ş (glyph_fix.py)
  fonts/cod4                    the CoD4 fonts (cod4_fonts.py) with ‘ ’ “ ” … – ™ œ (glyph_fix.py)

Why "localized_CoD2x_01":
  - localized IWDs are not checked by pure servers (FS_ReferencedIwdPureChecksums skips them) - the IWD works on every
    server, vanilla or older CoD2x, and the protocol does not change
  - CoD2x accepts "localized_CoD2x_NN" as an official file in FS_iwIwd (iwd.cpp: not a mod, never downloaded, loaded by
    the CoD2x IWD filter)
  - "CoD2x" is not a language - vanilla and older CoD2x ignore the IWD; CoD2x loads it as English localized assets, the
    fallback of every language, in front of the English IWDs of the game (language.cpp), so its .str files win, also in
    installs that replaced the English texts with a translation (the czech version)
The languages it provides must match language_games (inCoD2xIwd) and language_texts in src/mss32/language.cpp
(languages.py).

Sources:
  in the repository
    <repo>/src/translations/<language>     the texts of all languages but English, UTF-8 (languages.py): the texts of
                                           the official localized versions (french, german, italian, spanish, russian,
                                           polish, czech) with corrections, and the CoD2x translations
    <repo>/tools/language_iwd/sources      the original font files of the localized versions and of CoD4 (its README)
  not in the repository
    --english   bin/windows/main           CoD2 1.3 English: the English texts, the western fonts
    C:/Windows/Fonts                       Arial, Segoe UI Symbol, Segoe UI Emoji (unicode_fonts.py)

Usage:
  python tools/language_iwd/language/build_language_iwd.py      (needs Python 3 with Pillow; COD2X_REPO = another CoD2x
                                                                 repository than this one)
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

from languages import TRANSLATION_LANGUAGES  # translations in <repo>/src/translations/<language>

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # tools/language_iwd (fonts/, language/, sources/)
# The CoD2x repository (bin/windows/main, src/embedded, tools/7zip)
ROOT = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(TOOLS, "..", "..")))
NAME = "localized_CoD2x_01"
OWN_FILES = ["localizedstrings/cod2x.str"]  # written by hand, not generated


def run(*args):
    print(">", " ".join(os.path.basename(a) if i == 1 else a for i, a in enumerate(args)))
    # The scripts print letters of all languages, a redirected output has the code page of Windows
    subprocess.run([sys.executable, *args], check=True, env={**os.environ, "PYTHONIOENCODING": "utf-8"})


def main():
    parser = argparse.ArgumentParser(description="Builds the CoD2x language IWD.")
    parser.add_argument("--english", default=os.path.join(ROOT, "bin", "windows", "main"), help="main folder of CoD2 1.3")
    args = parser.parse_args()

    out = os.path.join(ROOT, "src", "embedded", NAME)  # the content of the IWD
    iwd = os.path.join(ROOT, "src", "embedded", NAME + ".iwd")

    # The generated content is replaced, CoD2x's own files stay
    own = {os.path.normcase(os.path.join(out, *name.split("/"))) for name in OWN_FILES}
    for folder, _, names in os.walk(out, topdown=False):
        for name in names:
            path = os.path.join(folder, name)
            if os.path.normcase(path) not in own:
                os.remove(path)
        if folder != out and not os.listdir(folder):
            os.rmdir(folder)

    fonts = os.path.join(TOOLS, "fonts")
    sources = os.path.join(TOOLS, "sources")
    zip_exe = os.path.join(ROOT, "tools", "7zip", "7za.exe")

    run(os.path.join(TOOLS, "language", "merge_str.py"), "--english", args.english, "--out", out,
        # The translations of all languages: UTF-8 sources in the repository
        *[a for language in TRANSLATION_LANGUAGES
          for a in ("--source", language + "=" + os.path.join(ROOT, "src", "translations", language))])

    # The font sets the unified fonts are made of, not a part of the IWD
    sets = tempfile.mkdtemp(prefix="cod2x_language_")

    run(os.path.join(fonts, "language_fonts.py"), "--language", "czech",
        "--src", os.path.join(sources, "czech"), "--fonts-path", "fonts", "--cod2-main", args.english, "--out", sets)

    # The letters of the text languages the fonts of the game do not have: the czech fonts (hungarian, croatian,
    # slovenian) get ő ű Ő Ű ć Ć đ, the turkish fonts are made of the western ones with ğ Ğ ı İ ş Ş
    run(os.path.join(fonts, "glyph_fix.py"), "--language", "czech", "--out", sets)
    run(os.path.join(fonts, "respace.py"), "--language", "czech", "--out", sets)  # spacing of the accented letters
    run(os.path.join(fonts, "glyph_fix.py"), "--language", "turkish", "--cod2-main", args.english, "--out", sets)

    run(os.path.join(fonts, "language_fonts.py"), "--language", "russian",
        "--src", os.path.join(sources, "russian"), "--cod2-main", args.english, "--out", sets)
    run(os.path.join(fonts, "glyph_fix.py"), "--language", "russian", "--out", sets)  # №

    # The material of the polish fonts (fonts/gamefonts_pc_loc) is not in the sources, the one of the game is the template
    run(os.path.join(fonts, "language_fonts.py"), "--language", "polish",
        "--src", os.path.join(sources, "polish"), "--image", os.path.join(sources, "polish", "images", "gamefonts_pc_loc.iwi"),
        "--material-template", "fonts/gamefonts", "--cod2-main", args.english, "--out", sets)

    run(os.path.join(fonts, "cod4_fonts.py"), "--src", os.path.join(sources, "cod4"), "--cod2-main", args.english, "--out", sets)
    run(os.path.join(fonts, "glyph_fix.py"), "--language", "cod4", "--out", sets)  # ‘ ’ “ ” … – ™ œ

    # The unified fonts of the UTF-8 texts (every language in one font), one set per font style
    run(os.path.join(fonts, "unicode_fonts.py"), "--style", "all", "--cod2-main", args.english, "--fonts", sets, "--out", out)
    shutil.rmtree(sets, ignore_errors=True)

    # Zip it, like "make zip_iwd IWD_PREFIX=localized_CoD2x_ IWD_NUM=01" (stored paths relative to the folder)
    if os.path.exists(iwd):
        os.remove(iwd)
    subprocess.run([zip_exe, "a", "-tzip", iwd, "*"], cwd=out, check=True, stdout=subprocess.DEVNULL)
    print("Done: %s (%d KB)" % (os.path.relpath(iwd, ROOT), os.path.getsize(iwd) // 1024))


if __name__ == "__main__":
    main()
