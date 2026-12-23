"""
Checks that the texts of the game that zPAM shows in its menus are translated in every language of loc_textLanguage
(src/translations/<language>, the CoD2x language IWD src/embedded/localized_CoD2x_01). Runs without the game.

A text that is the same as the English one is not in the translation: merge_str.py leaves it out and the game shows the
English line. Such texts are listed in SAME_AS_ENGLISH, so a text that is only missing is found. For every language
and every key of KEYS:
  - the key is in the English text of the game
  - it is translated, or listed in SAME_AS_ENGLISH (and then not translated)
  - the language IWD has the same text as the translation (else run build_language_iwd.py)
The names of the game modes (GAMETYPE_NAMES) are English in every language: the language IWD has no translation of them.

Not checked:
  - the names of weapons (WEAPON_*, MPUI_<n>_<weapon>): most are the same in every language
  - MP_AMERICAN, MP_BRITISH, MP_RUSSIAN, WEAPON_UNKNOWNWEAPON: the scripts of the game use them, but no .str file of the
    game has them, not even in English. The first three are only precached (the teams are MPUI_AMERICAN, ...), the last
    one is the name of a weapon the script does not know.

Usage (from the repo root):
  python tests/test_translations.py
Exit code 0 = all checks passed, 1 = a check failed.
"""

import os
import sys

sys.dont_write_bytecode = True
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools", "language_iwd", "language"))
from languages import GAMETYPE_NAMES, TRANSLATION_LANGUAGES  # noqa: E402
from strfile import parse  # noqa: E402

TRANSLATIONS = os.path.join(ROOT, "src", "translations")
IWD_STRINGS = os.path.join(ROOT, "src", "embedded", "localized_CoD2x_01", "localizedstrings")

# {file: references}
KEYS = {
    "pc_patch_1_1": ["UNEXPECTEDDOWNLOADMESSAGE", "DOWNLOADDISCONNECTED", "SD_OBJECTIVES"],
    "mpui": GAMETYPE_NAMES + ["TEAMS", "2_NO", "AMERICAN", "BRITISH", "RUSSIAN", "GERMAN", "2_KAR98K"],
    "menu": GAMETYPE_NAMES + ["MULTIPLAYER", "SYSTEM", "OPTIONS", "SOUND"],
    "mp": ["KILLCAM", "SLASH"],
    "quickmessage": ["SORRY"],
}

# Texts that are the same as the English one on purpose: {language: {file: references}}, "all" = every language
SAME_AS_ENGLISH = {
    "all": {"mp": ["SLASH"], "mpui": ["2_KAR98K"]},     # "/", "2. Kar98k"
    "french": {"menu": ["OPTIONS"], "mp": ["KILLCAM"]},
    "german": {"mpui": ["TEAMS"], "menu": ["SYSTEM", "SOUND"]},
    "italian": {"mpui": ["2_NO"]},
    "spanish": {"mpui": ["2_NO"]},
    "polish": {"menu": ["SYSTEM"]},
    "czech": {"mp": ["KILLCAM"]},
    # The terms of GLOSSARY.md of the language
    "hungarian": {"mp": ["KILLCAM"]},
    "portuguese": {"mp": ["KILLCAM"]},
    "croatian": {"mp": ["KILLCAM"]},
    "slovenian": {"mp": ["KILLCAM"]},
    "dutch": {"mpui": ["TEAMS"], "menu": ["MULTIPLAYER"], "mp": ["KILLCAM"], "quickmessage": ["SORRY"]},
    "danish": {"menu": ["MULTIPLAYER", "SYSTEM"], "mp": ["KILLCAM"]},
}


def read(path):
    """{reference: {LANGUAGE: text}} of a .str file, empty if there is none."""
    if not os.path.exists(path):
        return {}
    with open(path, encoding="utf-8-sig") as f:
        return parse(f.read())


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    checks = 0
    errors = []

    for file, references in KEYS.items():
        merged = read(os.path.join(IWD_STRINGS, file + ".str"))
        for reference in references:
            checks += 1
            if "ENGLISH" not in merged.get(reference, {}):
                errors.append("%s.str %s: no English text" % (file, reference))

        for language in TRANSLATION_LANGUAGES:
            strings = read(os.path.join(TRANSLATIONS, language, "localizedstrings", file + ".str"))
            same = [r for name in ("all", language) for r in SAME_AS_ENGLISH.get(name, {}).get(file, [])]
            for reference in references:
                checks += 1
                name = "%s %s.str %s" % (language, file, reference)
                text = strings.get(reference, {}).get(language.upper())
                in_iwd = merged.get(reference, {}).get(language.upper())
                if reference in GAMETYPE_NAMES:
                    if in_iwd is not None:
                        errors.append("%s: the name of a game mode is translated: %r" % (name, in_iwd))
                elif text is None and reference not in same:
                    errors.append(name + ": not translated")
                elif text is not None and reference in same:
                    errors.append(name + ": translated, but listed in SAME_AS_ENGLISH")
                elif text != in_iwd:
                    errors.append("%s: the language IWD has %r, not %r - run build_language_iwd.py" % (name, in_iwd, text))

    for error in errors:
        print("FAIL " + error)
    print("%d checks, %d failed (%d languages)" % (checks, len(errors), len(TRANSLATION_LANGUAGES)))
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
