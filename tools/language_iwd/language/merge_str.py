"""
Merges the .str files (localizedstrings/*.str) of the localized CoD2 versions into one set of files with all languages.

The game loads the .str files of the current language only (the localized IWDs of other languages are hidden), and
vanilla CoD2 would load the last LANG_ line of a reference for everybody. CoD2x keeps the LANG_ line of the language
of the player (LANG_ENGLISH if the reference has no translation) and converts a UTF-8 file to the code page of his
fonts, so one file can have all languages. The merged files go into the CoD2x language IWD localized_CoD2x_01
(build_language_iwd.py: why that name), which CoD2x loads in front of the English IWDs of the game, so they replace
the .str files of every install.

Base: the English files of CoD2 1.3 (every reference of the game). For each reference the translations are added
before the LANG_ENGLISH line - a vanilla client would load the last line, english. Translations that are "#same" or
the same as the english text are left out (the english line is used for them anyway).

Sources: --source <language>=<folder or IWD>[:<keyword>]   (more sources of one language: the later one wins)
  language  name of the game language (french, german, czech, ...), the keyword of the written line LANG_<LANGUAGE>
  folder    folder with the localized IWDs of that version (localized_*.iwd, in alphabetical order), one IWD, or a
            folder with loose .str files; a later IWD replaces the translations it has, reference by reference
  keyword   the LANG_ keyword the translation has in the source files, default the language. Some versions are
            the english version with the text replaced - e.g. the czech one has the czech text in LANG_ENGLISH lines.
The text of a source is read in the code page of its language (cp1252 western, cp1250 czech / polish, ...).

Usage:
  python language/merge_str.py --english bin/windows/main --out out
      --source "french=D:/Call of Duty 2 MS/main/french"
      --source "czech=D:/Call of Duty 2 - 1.0/main:english"
"""

import argparse
import os
import re
import sys
import zipfile

from languages import LANGUAGES, NAMES
from strfile import parse, scan

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))  # the CoD2x repository (bin/windows/main, src/embedded, tools/7zip)

# Code page of the sources of a language: the one of its fonts, UTF-8 for the CoD2x text languages
CODE_PAGES = {language.name: "utf-8" if language.text else language.code_page for language in LANGUAGES}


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
    parser = argparse.ArgumentParser(description="Merges the .str files of the localized CoD2 versions.")
    parser.add_argument("--english", default=os.path.join(root, "bin", "windows", "main"),
                        help="folder with the localized_english IWDs of CoD2 1.3 (the base)")
    parser.add_argument("--source", action="append", default=[], help="<language>=<folder>[:<keyword>]")
    parser.add_argument("--out", required=True, help="output folder (the root of an IWD)")
    args = parser.parse_args()

    base = {name: data.decode("cp1252") for name, data in read_str_files(args.english).items()}

    # Translations: {language: {file: {reference: value}}}
    translations = {}
    for source in args.source:
        language, _, rest = source.partition("=")
        language = language.strip().lower()
        if language not in CODE_PAGES or language == "english":
            sys.exit("Unknown language '%s' (one of %s)" % (language, ", ".join(NAMES[1:])))
        folder, keyword = rest, language
        m = re.match(r"^(.*):([a-z]+)$", rest)
        if m and not re.match(r"^[a-zA-Z]$", m.group(1)):  # not the drive letter "D:"
            folder, keyword = m.group(1), m.group(2)
        keyword = keyword.upper()

        # Per reference: a later IWD (or --source) replaces only the translations it has - patches often have
        # some files with the english text only
        files = translations.setdefault(language, {})
        for iwd in read_str_iwds(folder):
            for name, data in iwd.items():
                strings = parse(data.decode(CODE_PAGES[language]))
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
                    if value is None or value == "#same" or value == english_value:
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
