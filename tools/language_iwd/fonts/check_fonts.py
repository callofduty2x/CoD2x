"""
Checks that the fonts of the CoD2x language IWD can draw every character of the texts of every language, in every font
style.

For each language (the game languages and the CoD2x text languages): the characters of its texts - the LANG_<LANGUAGE>
lines of all .str files of the CoD2x language IWD (cod2x.str too) - must be characters of its code page.

Unified fonts (unicode_fonts.py, fonts/original, fonts/cod4, fonts/arial - one font per style with the
letters of every language, for the UTF-8 texts):
  - every character of cp1250, cp1251, cp1252, cp1254 and of charset_extra.h must have a glyph with an image (a space
    without) by every letter of it: ASCII, its cp1252 byte, its 2 byte UTF-8 letter, its charset_extra.h letter
  - ASCII at the index letter - 32, the other glyphs sorted by the letter (binary search)
  - contact sheets unicode_<style>_<page>.png: every non-ASCII character of the fonts between H and o of the four
    biggest fonts with their baselines, so wrong glyphs, sizes and baselines can be seen

Usage:
  python fonts/check_fonts.py --iwd <repo>/src/embedded/localized_CoD2x_01.iwd --cod2-main <CoD2>/main --sheets <folder>
  (--iwd can also be the folder of the IWD, <repo>/src/embedded/localized_CoD2x_01)
"""

import argparse
import collections
import os
import sys
import zipfile

from PIL import Image, ImageDraw, ImageFont

from fontfile import (FONTS, font_height, font_material, glyph_position, material_image, read_from_iwds, read_glyphs,
                      read_iwi)

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "language"))
from languages import IWD_LANGUAGES  # noqa: E402  (the language table and the .str files, ../language)
from strfile import scan  # noqa: E402

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))

class Source:
    """Files of the CoD2x language IWD (or its folder), then the IWDs of the game"""
    def __init__(self, iwd, main):
        self.folder = iwd if os.path.isdir(iwd) else None
        if self.folder:
            self.names = {}
            for root, _, files in os.walk(iwd):
                for f in files:
                    full = os.path.join(root, f)
                    self.names[os.path.relpath(full, iwd).replace("\\", "/").lower()] = full
        else:
            self.iwd = zipfile.ZipFile(iwd)
            self.names = {n.replace("\\", "/").lower(): n for n in self.iwd.namelist()}
        self.main = main

    def read_own(self, path):
        """A file of the CoD2x language IWD, or None"""
        name = self.names.get(path.lower())
        if name is None:
            return None
        if self.folder:
            with open(name, "rb") as f:
                return f.read()
        return self.iwd.read(name)

    def read(self, path):
        data = self.read_own(path)
        if data is not None:
            return data
        return read_from_iwds(self.main, path)


def language_chars(source):
    """{LANGUAGE: set of the characters of its texts} of the .str files of the CoD2x language IWD"""
    chars = collections.defaultdict(set)
    for name in source.names:
        if name.startswith("localizedstrings/") and name.endswith(".str"):
            text = source.read_own(name).decode("utf-8", "replace")
            for _, _, m in scan(text.splitlines()):
                if m:
                    # CoD2x loads the no-break space as a space (Language_ConvertUtf8StrFile)
                    chars[m.group("language").upper()].update(
                        m.group("value").replace("\\n", "").replace('\\"', '"').replace("\xa0", " "))
    return chars


# ------------------------------------------------------------------------------------------------------------------
# Unified fonts (unicode_fonts.py): one font per style with the letters of every language
# ------------------------------------------------------------------------------------------------------------------

UNIFIED = [("original", "fonts/original/"), ("cod4", "fonts/cod4/"), ("arial", "fonts/arial/")]
UNIFIED_CODE_PAGES = ["cp1252", "cp1250", "cp1251", "cp1254"]


def unified_required():
    """{character: [letters]} the unified fonts must draw: every character of the code pages of the texts (a byte that
    is not UTF-8 is read in the player's code page) and the extra characters, by every letter it can have: ASCII, its
    cp1252 byte, its 2 byte UTF-8 letter, its charset_extra.h letter. Also returns the extras {character: (letter,
    kind)}."""
    from unicode_fonts import EXTRA_LETTER, extra_chars
    extras = {chr(code): (EXTRA_LETTER + i, kind) for i, (code, kind) in enumerate(extra_chars())}
    chars = set()
    for code_page in UNIFIED_CODE_PAGES:
        for b in range(0x20, 0x100):
            if b == 0x7F:
                continue
            try:
                ch = bytes([b]).decode(code_page)
            except UnicodeDecodeError:
                continue
            if ch.isprintable() or ch in "\xa0\xad":
                chars.add(ch)
    chars.update(ch for ch, (_, kind) in extras.items() if kind != "EMPTY")
    required = {}
    for ch in sorted(chars):
        code = ord(ch)
        letters = []
        if code < 0x80:
            letters.append(code)
        else:
            try:
                letters.append(ch.encode("cp1252")[0])
            except UnicodeEncodeError:
                pass
            if code <= 0x7FF:
                letters.append(int.from_bytes(ch.encode("utf-8"), "big"))
            elif ch in extras:
                letters.append(extras[ch][0])
        required[ch] = letters
    return required, extras


def draw_glyphs(sheet, atlas, table, letters, x, y):
    """Draws the letters with their glyphs (in the colors of the atlas, the emoji in color) at the text position x, y"""
    W, H = atlas.size
    for letter in letters:
        g = table.get(letter)
        if g is None:
            continue
        if g[4] > 0:
            gx, gy = glyph_position(g, W, H)
            img = atlas.crop((gx, gy, gx + g[4], gy + g[5]))
            sheet.alpha_composite(img, (max(0, x + g[1]), max(0, y + g[2])))
        x += g[3]
    return x


def check_unified(source, style, prefix, args):
    """Checks the unified fonts of a style and writes their contact sheets. Returns (errors, warnings)."""
    if source.read_own(prefix + "normalFont") is None:
        print("%-22s ERROR the unified fonts of the style '%s' are missing" % (prefix, style))
        return 1, 0
    required, extras = unified_required()
    data = {name: source.read(prefix + name) for name in FONTS}
    material = font_material(data["normalFont"])
    atlas = read_iwi(source.read("images/%s.iwi" % material_image(source.read("materials/" + material))))
    problems = []
    tables = {}
    for name in FONTS:
        ordered = read_glyphs(data[name])
        if font_material(data[name]) != material:
            problems.append("ERROR %s: another material %s" % (name, font_material(data[name])))
        wrong = [c for c in range(32, 128) if c - 32 >= len(ordered) or ordered[c - 32][0] != c]
        if wrong:
            problems.append("ERROR %s: the ASCII glyphs are not at the index letter - 32 (first %r)" % (name, chr(wrong[0])))
        rest = [g[0] for g in ordered[96:]]
        if rest != sorted(set(rest)) or any(c < 128 for c in rest):
            problems.append("ERROR %s: the glyphs after ASCII are not sorted by the letter (binary search)" % name)
        table = {g[0]: g for g in ordered}
        tables[name] = table
        for ch, letters in required.items():
            if not letters:
                problems.append("ERROR %s: U+%04X %s has no letter" % (name, ord(ch), ch))
            for letter in letters:
                g = table.get(letter)
                if g is None:
                    problems.append("ERROR %s: no glyph for U+%04X %s (letter 0x%04X)" % (name, ord(ch), ch, letter))
                elif g[4] == 0 and not (ch.isspace() or ch == "\xa0"):
                    problems.append("ERROR %s: empty glyph for U+%04X %s (letter 0x%04X)" % (name, ord(ch), ch, letter))
    errors = sum(p.startswith("ERROR") for p in problems)
    print("%-22s %d characters of %s + extras, %d letters, image %dx%d - %s" % (
        prefix, len(required), "/".join(UNIFIED_CODE_PAGES), len(tables["normalFont"]), atlas.size[0], atlas.size[1],
        "ok" if not problems else "%d problems" % len(problems)))
    for p in problems[:40]:
        print("    " + p)
    if len(problems) > 40:
        print("    ... %d more" % (len(problems) - 40))

    # Contact sheets: every non-ASCII character of the fonts (by its 2 byte UTF-8 / extra letter, else its cp1252
    # byte) between H and o of each font, the baseline of the font as a line, an Arial reference; 100 per page
    letter_extras = {letter: c for c, (letter, kind) in extras.items() if kind != "EMPTY"}
    chars = {}
    for letter in sorted(tables["normalFont"]):
        if letter < 0x80:
            continue
        if letter >= 0xE000:
            ch = letter_extras.get(letter)
        elif letter > 0xFF:
            ch = letter.to_bytes(2, "big").decode("utf-8", "replace")
        else:
            ch = bytes([letter]).decode("cp1252", "replace")
        if ch and ch not in chars:
            chars[ch] = letter
    reference = ImageFont.truetype(args.arial, 24)
    emoji = ImageFont.truetype("C:/Windows/Fonts/seguiemj.ttf", 20) if os.path.exists("C:/Windows/Fonts/seguiemj.ttf") else reference
    title = ImageFont.truetype(args.arial, 16)
    small = ImageFont.truetype(args.arial, 10)
    columns, per_page = 8, 64
    fonts = [("extraBigFont", 1), ("bigFont", 1), ("normalFont", 2), ("smallFont", 2)]  # (font, zoom)
    rows_of = {}  # font -> (top, bottom) of its glyphs from the text position (not the emoji)
    for name, _ in fonts:
        boxes = [(g[2], g[2] + g[5]) for g in tables[name].values() if g[4] > 0 and g[0] < 0xE000]
        rows_of[name] = (min(b[0] for b in boxes) - 1, max(b[1] for b in boxes) + 1)
    baselines = {name: tables[name][ord("A")][2] + tables[name][ord("A")][5] for name, _ in fonts}
    cell_h = 8 + sum((rows_of[name][1] - rows_of[name][0]) * zoom + 4 for name, zoom in fonts)
    cell_w = 44 + max(zoom * 3 * font_height(data[name]) for name, zoom in fonts)
    items = sorted(chars.items(), key=lambda item: ord(item[0]))
    pages = (len(items) + per_page - 1) // per_page
    for page in range(pages):
        part = items[page * per_page:(page + 1) * per_page]
        rows = (len(part) + columns - 1) // columns
        sheet = Image.new("RGBA", (columns * cell_w + 10, rows * cell_h + 34), (40, 40, 40, 255))
        draw = ImageDraw.Draw(sheet)
        draw.text((5, 5), "%s (%s) %d/%d: Arial, then H<glyph>o in %s, the baseline in blue" % (
            prefix, style, page + 1, pages, ", ".join("%s x%d" % f for f in fonts)), fill=(255, 220, 0), font=title)
        for i, (ch, letter) in enumerate(part):
            x = 5 + (i % columns) * cell_w
            y = 34 + (i // columns) * cell_h
            draw.rectangle((x, y, x + cell_w - 4, y + cell_h - 4), outline=(75, 75, 75))
            draw.text((x + 4, y + 2), ch, fill=(120, 200, 255), font=emoji if ord(ch) > 0x2000 else reference,
                      embedded_color=True)
            draw.text((x + 4, y + 30), "%04X" % ord(ch), fill=(150, 150, 150), font=small)
            ty = y + 4
            for name, zoom in fonts:
                top, bottom = rows_of[name]
                row = Image.new("RGBA", ((cell_w - 50) // zoom, bottom - top), (40, 40, 40, 255))
                ImageDraw.Draw(row).line((0, baselines[name] - top, row.size[0], baselines[name] - top), fill=(50, 90, 180))
                draw_glyphs(row, atlas, tables[name], [ord("H"), letter, ord("o")], 2, -top)
                if zoom > 1:
                    row = row.resize((row.size[0] * zoom, row.size[1] * zoom), Image.NEAREST)
                sheet.alpha_composite(row, (x + 42, ty))
                ty += row.size[1] + 4
        sheet.save(os.path.join(args.sheets, "unicode_%s_%d.png" % (style, page + 1)))
    print("    contact sheets: %s" % os.path.join(args.sheets, "unicode_%s_1..%d.png" % (style, pages)))
    return errors, len(problems) - errors


def main():
    parser = argparse.ArgumentParser(description="Checks the fonts of all languages and font styles.")
    parser.add_argument("--iwd", default=os.path.join(REPO, "src", "embedded", "localized_CoD2x_01.iwd"))
    parser.add_argument("--cod2-main", default=os.path.join(REPO, "bin", "windows", "main"))
    parser.add_argument("--arial", default="C:/Windows/Fonts/arial.ttf")
    parser.add_argument("--sheets", required=True, help="folder for the contact sheets")
    args = parser.parse_args()
    source = Source(args.iwd, args.cod2_main)
    os.makedirs(args.sheets, exist_ok=True)

    # The texts of a language must be characters of its code page: the unified fonts have every character of the code
    # pages (checked below), and the players without UTF-8 texts read them in the code page
    errors = warnings = 0
    texts = language_chars(source)
    for language, code_page, _, _ in IWD_LANGUAGES:
        chars = texts.get(language.upper(), set())
        if not chars:
            print("%-10s no texts" % language)
            continue
        bad = sorted(c for c in chars if c.encode(code_page, errors="replace") == b"?" and c != "?")
        if bad:
            print("%-10s ERROR characters not in %s: %s" % (language, code_page, " ".join(bad)))
            errors += 1
        else:
            print("%-10s %3d characters, all in %s" % (language, len(chars), code_page))

    for style, prefix in UNIFIED:
        e, w = check_unified(source, style, prefix, args)
        errors += e
        warnings += w

    print("\n%d errors, %d warnings" % (errors, warnings))
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
