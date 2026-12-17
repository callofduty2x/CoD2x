"""
The .str files of the game (localizedstrings/*.str): REFERENCE lines, each followed by LANG_<LANGUAGE> "text" lines.

  REFERENCE           GAME_TYPE
  LANG_ENGLISH        "Game Type:  "
  LANG_CZECH          "Typ hry:  "
"""

import re

RE_REFERENCE = re.compile(r"^\s*REFERENCE\s+(\S+)")
# Groups: 1 the text before the quote, language (2), value (3: the text without the quotes, escapes as in the file),
# 4 the text after the quote
RE_LANG = re.compile(r"^(\s*LANG_(?P<language>\w+)\s+)\"(?P<value>.*)\"(\s*)$")


def scan(lines):
    """(line, reference, RE_LANG match or None) of every line; reference is the one of the last REFERENCE line (on a
    REFERENCE line the new one), None before the first. Comment lines (//) match neither of the regexes."""
    reference = None
    for line in lines:
        m = RE_REFERENCE.match(line)
        if m:
            reference = m.group(1)
            yield line, reference, None
            continue
        yield line, reference, RE_LANG.match(line)


def parse(text, malformed=None):
    """{reference: {LANGUAGE: value}} of a .str file (the value without the quotes, escapes as in the file).
    malformed(line number, line) is called for the LANG_ lines that do not match RE_LANG."""
    strings = {}
    for n, (line, reference, m) in enumerate(scan(text.splitlines()), 1):
        if m is None:
            if RE_REFERENCE.match(line):
                strings.setdefault(reference, {})
            elif malformed and line.strip().startswith("LANG_"):
                malformed(n, line)
        elif reference is not None:
            strings[reference][m.group("language").upper()] = m.group("value")
    return strings


def language_strings(text, language, malformed=None):
    """{reference: value} of the LANG_<language> lines of a .str file"""
    language = language.upper()
    return {ref: langs[language] for ref, langs in parse(text, malformed).items() if language in langs}
