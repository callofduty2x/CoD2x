"""
Merges the translations of the .str files (localizedstrings/*.str) of the game into one set of files with all languages.

The game loads the .str files of the current language only (the localized IWDs of other languages are hidden), and
vanilla CoD2 would load the last LANG_ line of a reference for everybody. CoD2x keeps the LANG_ line of the language
of the player (LANG_ENGLISH if the reference has no translation) and converts a UTF-8 file to the code page of his
fonts, so one file can have all languages. The merged files go into the CoD2x language IWD localized_CoD2x_01
(build_language_iwd.py: why that name), which CoD2x loads in front of the English IWDs of the game, so they replace
the .str files of every install.

Base: the English files of CoD2 1.3 (every reference of the game). For each reference the translations are added
before the LANG_ENGLISH line - a vanilla client would load the last line, english. Translations that are "#same" or
the same as the english text are left out (the english line is used for them anyway).

The names of the game modes ("Search and Destroy") stay english in every language, players everywhere use them: their
translations in the sources are left out (GAMETYPE_NAMES in languages.py). Sentences with them are translated.

Sources: --source <language>=<folder>   (more sources of one language: the later one wins, reference by reference)
  language  name of the language (french, german, czech, hungarian, ...), the keyword of its lines LANG_<LANGUAGE>
  folder    folder with the UTF-8 .str files of the translation (directly in it or in localizedstrings/):
            <repo>/src/translations/<language>

Usage:
  python language/merge_str.py --english bin/windows/main --out out
      --source french=src/translations/french --source czech=src/translations/czech
"""

import argparse
import os
import sys
import zipfile

from languages import NAMES, is_gametype_name
from strfile import parse, scan

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))  # the CoD2x repository (bin/windows/main, src/embedded, tools/7zip)


def read_str_iwds(path):
    """The .str files of localized IWDs, per IWD in the order the game loads them: [{lowercase file name: bytes}].
    path is an IWD, a folder with localized IWDs (localized_*.iwd, the last one in alphabetical order wins), or a folder
    with loose .str files (directly in it or in localizedstrings/)."""
    if os.path.isdir(path):
        # Loose .str files
        for folder in (path, os.path.join(path, "localizedstrings")):
            names = [n for n in os.listdir(folder) if n.lower().endswith(".str")] if os.path.isdir(folder) else []
            if names:
                files = {}
                for n in names:
                    with open(os.path.join(folder, n), "rb") as f:
                        files["localizedstrings/" + n.lower()] = f.read()
                return [files]

        # Not the CoD2x language IWD (the output of this script, extracted into main)
        iwds = sorted((n for n in os.listdir(path) if n.lower().startswith("localized_") and n.lower().endswith(".iwd")
                       and "cod2x" not in n.lower()), key=str.lower)
        iwds = [os.path.join(path, n) for n in iwds]
    else:
        iwds = [path]
    if not iwds:
        sys.exit("No localized IWDs in %s" % path)
    result = []
    for name in iwds:
        files = {}
        with zipfile.ZipFile(name) as iwd:
            for info in iwd.infolist():
                file = info.filename.replace("\\", "/").lower()
                if file.startswith("localizedstrings/") and file.endswith(".str"):
                    files[file] = iwd.read(info)
        result.append(files)
    return result


def read_str_files(path):
    """The .str files of localized IWDs, the last IWD with a file wins: {lowercase file name: bytes}."""
    files = {}
    for iwd in read_str_iwds(path):
        files.update(iwd)
    return files


def lang_line(language, value):
    return ("LANG_" + language.upper()).ljust(20) + '"' + value + '"'


def main():
    root = REPO
    parser = argparse.ArgumentParser(description="Merges the translations of the .str files of the game.")
    parser.add_argument("--english", default=os.path.join(root, "bin", "windows", "main"),
                        help="folder with the localized_english IWDs of CoD2 1.3 (the base)")
    parser.add_argument("--source", action="append", default=[], help="<language>=<folder with UTF-8 .str files>")
    parser.add_argument("--out", required=True, help="output folder (the root of an IWD)")
    args = parser.parse_args()

    base = {name: data.decode("cp1252") for name, data in read_str_files(args.english).items()}

    # Translations: {language: {file: {reference: value}}}
    translations = {}
    for source in args.source:
        language, _, folder = source.partition("=")
        language = language.strip().lower()
        if language not in NAMES or language == "english":
            sys.exit("Unknown language '%s' (one of %s)" % (language, ", ".join(NAMES[1:])))
        keyword = language.upper()

        # Per reference: a later --source replaces only the translations it has
        files = translations.setdefault(language, {})
        for iwd in read_str_iwds(folder):
            for name, data in iwd.items():
                strings = parse(data.decode("utf-8-sig"))
                refs = files.setdefault(name, {})
                for ref, langs in strings.items():
                    if keyword in langs:
                        refs[ref] = langs[keyword]

    languages = sorted(translations, key=NAMES.index)
    print("Languages: english (base), %s -> %s" % (", ".join(languages), args.out))

    stats = {language: [0, 0] for language in languages}  # translated, missing
    for name in sorted(base):
        english = parse(base[name])
        out = []
        for line, reference, m in scan(base[name].splitlines()):
            if m and m.group("language").upper() == "ENGLISH" and reference is not None:
                english_value = english[reference].get("ENGLISH")
                for language in languages:
                    value = translations[language].get(name, {}).get(reference)
                    if value is None or value == "#same" or value == english_value or is_gametype_name(name, reference):
                        stats[language][1] += 1
                        continue
                    stats[language][0] += 1
                    out.append(lang_line(language, value))
                out.append(lang_line("english", english_value))
                continue
            out.append(line)

        path = os.path.join(args.out, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\r\n") as f:
            f.write("\n".join(out) + "\n")

    for language in languages:
        translated, missing = stats[language]
        print("  %-10s %5d translated, %5d english (the same text or missing)" % (language, translated, missing))
    print("  %d files" % len(base))


if __name__ == "__main__":
    main()
