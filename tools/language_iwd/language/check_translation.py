"""
Checks the translation of the game's .str files to a CoD2x text language (src/translations/<language> of the repository).

For every .str file of the translation (UTF-8, REFERENCE + LANG_<LANGUAGE> lines) against the English text of the same
file (a merged .str file of the CoD2x language IWD, or the game's):
  - every reference exists in the English file
  - English references without a translation are listed (they are shown in English)
  - the same placeholders and codes as the English text: &&1 (arguments), ^1 (colors), %s / %i, [{+attack}] (key
    bindings), \\n (new line), @REFERENCE (other strings)
  - every character exists in the code page of the fonts (cp1250 for hungarian, czech, polish, ...)
  - no plain quote inside the text (the parser ends the text there)
  - warnings: much longer than English (menu labels may not fit)

Usage:
  python language/check_translation.py --english <folder with the English/merged .str files>
                                       --translation <repo>/src/translations/hungarian --language hungarian
"""

import argparse
import collections
import os
import re
import sys

from languages import LANGUAGES
from strfile import language_strings

RE_TOKENS = re.compile(r"&&\d|\^\d|%[-+0-9.]*[sdif]|\[\{[^}]*\}\]|\\n|\\\"|@[A-Z][A-Z0-9_]+")

# Code page of the fonts of the CoD2x text languages
CODE_PAGES = {language.name: language.code_page for language in LANGUAGES if language.text}


def parse(path, keyword):
    """{reference: value} of the LANG_<keyword> lines"""
    with open(path, encoding="utf-8-sig", errors="strict") as f:
        text = f.read()

    def malformed(n, line):
        print("  %s:%d: malformed line: %s" % (os.path.basename(path), n, line.strip()))
    return language_strings(text, keyword, malformed)


def main():
    parser = argparse.ArgumentParser(description="Checks a translation of the .str files.")
    parser.add_argument("--english", required=True, help="folder with the English (or merged) .str files")
    parser.add_argument("--translation", required=True, help="folder of the translation (with localizedstrings/)")
    parser.add_argument("--language", required=True)
    parser.add_argument("--file", help="check only this file (e.g. menu.str)")
    args = parser.parse_args()
    language = args.language.lower()
    keyword = language.upper()
    code_page = CODE_PAGES.get(language)

    folder = os.path.join(args.translation, "localizedstrings")
    if not os.path.isdir(folder):
        folder = args.translation
    names = sorted(n for n in os.listdir(folder) if n.lower().endswith(".str"))
    if args.file:
        names = [n for n in names if n.lower() == args.file.lower()]

    errors = warnings = 0
    total = translated_total = 0
    for name in names:
        english_path = os.path.join(args.english, name)
        if not os.path.exists(english_path):
            print("%s: no English file" % name)
            errors += 1
            continue
        english = parse(english_path, "ENGLISH")
        translation = parse(os.path.join(folder, name), keyword)
        total += len(english)
        translated_total += len(translation)
        print("%s: %d of %d references" % (name, len(translation), len(english)))

        for ref, value in translation.items():
            if ref not in english:
                print("  ERROR %s: reference not in the English file" % ref)
                errors += 1
                continue
            en = english[ref]
            a, b = collections.Counter(RE_TOKENS.findall(en)), collections.Counter(RE_TOKENS.findall(value))
            if a != b:
                print("  ERROR %s: codes differ: english %s, %s %s" % (ref, sorted(a.elements()), language, sorted(b.elements())))
                errors += 1
            if re.search(r'(?<!\\)"', value):
                print("  ERROR %s: plain quote in the text" % ref)
                errors += 1
            if code_page:
                bad = sorted({c for c in value if c.encode(code_page, errors="replace") == b"?" and c != "?"})
                if bad:
                    print("  ERROR %s: characters not in %s: %s" % (ref, code_page, " ".join(bad)))
                    errors += 1
            if not value.strip() and en.strip():
                print("  ERROR %s: empty translation" % ref)
                errors += 1
            lead = lambda s: s[:len(s) - len(s.lstrip(" "))]
            trail = lambda s: s[len(s.rstrip(" ")):]
            if (lead(value), trail(value)) != (lead(en), trail(en)):
                print("  ERROR %s: leading / trailing spaces differ from English (labels are aligned with them)" % ref)
                errors += 1
            if len(value) > len(en) * 1.6 + 8:
                print("  warning %s: %d characters (english %d): %s" % (ref, len(value), len(en), value))
                warnings += 1

        missing = [ref for ref in english if ref not in translation]
        if missing:
            print("  missing (shown in English): %s" % ", ".join(missing[:40]) + (" ..." if len(missing) > 40 else ""))

    print("\n%d of %d references translated, %d errors, %d warnings" % (translated_total, total, errors, warnings))
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
