"""
Gives every translated string the leading and trailing spaces of its English text (menu labels like "Game Type:  " are
aligned with them, and translations - or the tools that wrote them - often lose them). Rewrites the files in place,
only the LANG_<LANGUAGE> lines change.

Usage:
  python language/fix_spaces.py --english <folder with the English/merged .str files>
                                --translation <repo>/src/translations/<language> --language <language>
"""

import argparse
import os

from strfile import language_strings, scan


def spaces(s):
    return s[:len(s) - len(s.lstrip(" "))], s[len(s.rstrip(" ")):]


def main():
    parser = argparse.ArgumentParser(description="Copies the leading / trailing spaces of English to a translation.")
    parser.add_argument("--english", required=True)
    parser.add_argument("--translation", required=True)
    parser.add_argument("--language", required=True)
    args = parser.parse_args()
    keyword = args.language.upper()
    folder = os.path.join(args.translation, "localizedstrings")

    total = 0
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith(".str"):
            continue
        with open(os.path.join(args.english, name), encoding="utf-8-sig") as f:
            english = language_strings(f.read(), "ENGLISH")
        path = os.path.join(folder, name)
        with open(path, "rb") as f:
            raw = f.read().decode("utf-8")
        newline = "\r\n" if "\r\n" in raw else "\n"
        lines = raw.replace("\r\n", "\n").split("\n")
        changed = 0
        for i, (line, reference, m) in enumerate(scan(lines)):
            if not m or m.group("language").upper() != keyword or reference not in english:
                continue
            lead, trail = spaces(english[reference])
            value = lead + m.group("value").strip(" ") + trail
            if value != m.group("value"):
                lines[i] = m.group(1) + '"' + value + '"' + m.group(4)
                changed += 1
        if changed:
            with open(path, "wb") as f:
                f.write(newline.join(lines).encode("utf-8"))
            print("%s: %d strings" % (name, changed))
        total += changed
    print("%d strings fixed" % total)


if __name__ == "__main__":
    main()
