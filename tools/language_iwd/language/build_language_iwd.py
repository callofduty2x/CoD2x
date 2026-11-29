"""
Generates the content of the CoD2x language IWD into <repo>/src/embedded/localized_CoD2x_01 and zips it into
<repo>/src/embedded/localized_CoD2x_01.iwd, embedded into mss32.dll and extracted into the main folder (iwd.cpp). With it
every player can switch the game to any of its languages (loc_textLanguage).

The generated content is committed, so the IWD can be rebuilt from the repository alone ("make zip_iwd
IWD_PREFIX=localized_CoD2x_ IWD_NUM=01"). This script is needed only when the content changes (a translation in
<repo>/src/translations, the fonts, a new language) - it needs the sources below, which are not in the repository (the
localized versions of the game, CoD4, the fonts of Windows). Everything in the folder is replaced except
localizedstrings/cod2x.str, which is written by hand.

Content:
  localizedstrings/*.str     the .str files of the game with all languages (merge_str.py), UTF-8, with the CoD2x text
                             languages (languages.py, <repo>/src/translations/<language>)
  fonts/<language>/*         fonts of the languages with own fonts (language_fonts.py) + their materials and images,
                             the czech ones with ő ű Ő Ű ć Ć đ, fonts/turkish from the western fonts (glyph_fix.py)
  fonts/cod4/*               the CoD4 font set, cl_fontStyle "cod4" (cod4_fonts.py) + its material and image
  fonts/arial/*              the Arial font set, cl_fontStyle "arial" (arial_fonts.py, from C:/Windows/Fonts) + its
                             materials and images (western, cp1250 czech / polish, cp1251 russian, cp1254 turkish)
  fonts/unicode/*, fonts/cod4/unicode/*, fonts/arial/unicode/*
                             the unified fonts of the UTF-8 texts of the non-asian languages: the letters of every
                             language in one font, one per font style (unicode_fonts.py, from the fonts above) + their
                             materials and images gamefonts_unicode, gamefonts_cod4_unicode, gamefonts_arial_unicode
  localizedstrings/cod2x.str the strings of the CoD2x menus, written by hand (kept by this script)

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

Sources (defaults are the installs this was built from; every source can be changed by an argument):
  english, base      bin/windows/main                           CoD2 1.3 English
  french ... spanish "D:/Call of Duty 2 MS/main/<language>"      the official localized versions
  italian (more)     S:/Downloads/localized_italian_iw10, iw12
  russian            S:/Downloads/localized_russian_iw09, iw12   the official russian version (cp1251)
  polish             S:/Downloads/localizedstrings_pl.7z         the .str files of the official polish version (cp1250)
  polish (fonts)     S:/Downloads/Fonts.rar (Fonts/polish/*) + S:/Downloads/pl.rar (gamefonts_pc_loc.iwi, the image of
                                                                 the polish letters; its material is not in the sources,
                                                                 the one of the game is the template)
  czech              "D:/Call of Duty 2 - 1.0/main"              English version with the texts and western fonts
                                                                 replaced by czech ones (cp1250)
  russian (fonts)    "S:/Downloads/fonts (1).iwd" + gamefonts.iwi
  cod4 fonts         see cod4_fonts.py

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

from languages import TEXT_LANGUAGES  # CoD2x text languages: translations in <repo>/src/translations/<language>

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # tools/language_iwd (fonts/, language/)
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
    parser.add_argument("--english", default=os.path.join(ROOT, "bin", "windows", "main"))
    parser.add_argument("--ms", default="D:/Call of Duty 2 MS/main", help="folder with french, german, italian, spanish")
    parser.add_argument("--czech", default="D:/Call of Duty 2 - 1.0/main")
    parser.add_argument("--russian", nargs="+", default=["S:/Downloads/localized_russian_iw09.iwd", "S:/Downloads/localized_russian_iw12.iwd"],
                        help="IWDs (or folder) of the russian version, the later one wins")
    parser.add_argument("--italian-extra", nargs="*", default=["S:/Downloads/localized_italian_iw10.iwd", "S:/Downloads/localized_italian_iw12.iwd"],
                        help="more IWDs of the italian version, added after --ms/italian")
    parser.add_argument("--polish", default="S:/Downloads/localizedstrings_pl.7z",
                        help=".7z / folder with the .str files of the polish version, or a localized_polish IWD")
    parser.add_argument("--polish-fonts", default="S:/Downloads/Fonts.rar",
                        help=".rar / .7z / folder with Fonts/polish/<font> of the polish version")
    parser.add_argument("--polish-image", default="S:/Downloads/pl.rar",
                        help="gamefonts_pc_loc.iwi of the polish version, or a .rar / .7z with it")
    parser.add_argument("--russian-fonts", default="S:/Downloads/fonts (1).iwd")
    parser.add_argument("--russian-image", default="S:/Downloads/gamefonts.iwi")
    parser.add_argument("--cod4-raw", default="D:/Call of Duty 4 - Modern Warfare - Modtools/raw")
    parser.add_argument("--cod4-main", default="D:/Call of Duty 4 - Modern Warfare/main")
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

    tools = TOOLS
    zip_exe = os.path.join(ROOT, "tools", "7zip", "7za.exe")
    temp = tempfile.mkdtemp(prefix="cod2x_language_")

    # Archives are extracted first (merge_str.py and language_fonts.py read folders and IWDs). The 7za of the repository
    # has no RAR, the installed 7-Zip has.
    def extract(path, name):
        if not path.lower().endswith((".7z", ".rar")):
            return path
        exe = zip_exe
        if path.lower().endswith(".rar"):
            exe = next((p for p in ("C:/Program Files/7-Zip/7z.exe", "C:/Program Files (x86)/7-Zip/7z.exe") if os.path.exists(p)), None)
            if exe is None:
                sys.exit("7-Zip (7z.exe) is needed to extract " + path)
        folder = os.path.join(temp, name)
        subprocess.run([exe, "x", "-y", "-o" + folder, path], check=True, stdout=subprocess.DEVNULL)
        return folder

    polish = extract(args.polish, "polish")
    polish_fonts = extract(args.polish_fonts, "polish_fonts")
    polish_image = extract(args.polish_image, "polish_image")
    if os.path.isdir(polish_image):
        polish_image = os.path.join(polish_image, "gamefonts_pc_loc.iwi")

    run(os.path.join(tools, "language", "merge_str.py"), "--english", args.english, "--out", out,
        "--source", "french=" + args.ms + "/french",
        "--source", "german=" + args.ms + "/german",
        "--source", "italian=" + args.ms + "/italian",
        *[a for path in args.italian_extra for a in ("--source", "italian=" + path)],
        "--source", "spanish=" + args.ms + "/spanish",
        "--source", "czech=" + args.czech + ":english",
        *[a for path in args.russian for a in ("--source", "russian=" + path)],
        "--source", "polish=" + polish,
        # CoD2x text languages, translated for CoD2x (UTF-8 sources in the repository)
        *[a for language in TEXT_LANGUAGES
          for a in ("--source", language + "=" + os.path.join(ROOT, "src", "translations", language))])

    run(os.path.join(tools, "fonts", "language_fonts.py"), "--language", "czech",
        "--src", os.path.join(args.czech, "localized_english_iw11.iwd"), "--fonts-path", "fonts",
        "--cod2-main", args.english, "--out", out)

    # The letters of the text languages the fonts of the game do not have: the czech fonts (hungarian, croatian,
    # slovenian) get ő ű Ő Ű ć Ć đ, the turkish fonts are made of the western ones with ğ Ğ ı İ ş Ş
    run(os.path.join(tools, "fonts", "glyph_fix.py"), "--language", "czech", "--out", out)
    run(os.path.join(tools, "fonts", "respace.py"), "--language", "czech", "--out", out)  # spacing of the accented letters
    run(os.path.join(tools, "fonts", "glyph_fix.py"), "--language", "turkish", "--cod2-main", args.english, "--out", out)

    run(os.path.join(tools, "fonts", "language_fonts.py"), "--language", "russian",
        "--src", args.russian_fonts, "--image", args.russian_image,
        "--cod2-main", args.english, "--out", out)
    run(os.path.join(tools, "fonts", "glyph_fix.py"), "--language", "russian", "--out", out)  # №

    run(os.path.join(tools, "fonts", "language_fonts.py"), "--language", "polish",
        "--src", polish_fonts, "--fonts-path", "Fonts/polish", "--image", polish_image,
        "--material-template", "fonts/gamefonts", "--cod2-main", args.english, "--out", out)
    shutil.rmtree(temp, ignore_errors=True)

    run(os.path.join(tools, "fonts", "cod4_fonts.py"), "--cod4-raw", args.cod4_raw, "--cod4-main", args.cod4_main,
        "--cod2-main", args.english, "--out", out)
    run(os.path.join(tools, "fonts", "glyph_fix.py"), "--language", "cod4", "--out", out)  # ‘ ’ “ ” … – ™ œ

    run(os.path.join(tools, "fonts", "arial_fonts.py"), "--cod2-main", args.english, "--out", out)

    # The unified fonts of the UTF-8 texts (every language in one font), one set per font style - made of the fonts
    # above, so it runs after them
    run(os.path.join(tools, "fonts", "unicode_fonts.py"), "--style", "all", "--cod2-main", args.english, "--out", out)

    # Zip it, like "make zip_iwd IWD_PREFIX=localized_CoD2x_ IWD_NUM=01" (stored paths relative to the folder)
    if os.path.exists(iwd):
        os.remove(iwd)
    subprocess.run([zip_exe, "a", "-tzip", iwd, "*"], cwd=out, check=True, stdout=subprocess.DEVNULL)
    print("Done: %s (%d KB)" % (os.path.relpath(iwd, ROOT), os.path.getsize(iwd) // 1024))


if __name__ == "__main__":
    main()
