"""
Spacing of the accented letters of a language's fonts: their ink gets the same space on the left and on the right as
the ink of the letter without the accent (ř like r, á like a). The czech fonts of the game (a fan localization) draw
most accented letters 1 - 2 pixels more to the left and with 2 - 3 pixels more advance - visible gaps in the words
("Přidat se ke hře"). Only the position (x0) and the advance (dx) of the glyphs change, not the images.

Letters whose ink is more than MAX_INK_DIFFERENCE pixels wider or narrower than the base letter are left as they are:
those are not the letter (a glyph of another code page or a box the font has for a letter it does not have).
A letter with a wider ink (the caron of ď ť ľ beside the letter) keeps the left space of the base letter and gets the
advance of the base letter + half of the difference (the caron overhangs the next letter a little, like in other fonts).
The consoleFont is monospaced: its letters keep the advance of the base letter.

Works on the folder of the font sets the unified fonts are made of (language/build_language_iwd.py), after
language_fonts.py and glyph_fix.py.

Usage:
  python fonts/respace.py --language czech --out <the folder of the font sets> [--dry-run]
"""

import argparse
import os
import unicodedata

from fontfile import FONTS, glyph_position, read_glyphs, read_iwi, replace_glyphs

# Only the czech fonts need it (checked: the polish, russian and turkish letters are spaced like their base letters)
CODE_PAGES = {"czech": "cp1250"}
MAX_INK_DIFFERENCE = 2
MAX_INK_DIFFERENCE_CARON = 6  # ď ť ľ: the caron beside the letter makes the ink wider
CARON_BESIDE = "ďťľĎŤĽ"
INK_ALPHA = 40  # pixels with more alpha are ink


def ink(alpha, W, H, g):
    """(left, right) columns of the ink in the glyph image (right exclusive), None if it has none"""
    x, y = glyph_position(g, W, H)
    box = alpha.crop((x, y, x + g[4], y + g[5])).point(lambda a: 255 if a > INK_ALPHA else 0).getbbox()
    return (box[0], box[2]) if box else None


def base_byte(b, code_page):
    """The byte of the letter without the accent, None if the byte is not an accented letter of the code page"""
    try:
        ch = bytes([b]).decode(code_page)
    except UnicodeDecodeError:
        return None
    base = unicodedata.normalize("NFD", ch)[0]
    if base == ch or not base.isalpha():
        return None
    try:
        return base.encode(code_page)[0]
    except UnicodeEncodeError:
        return None


def respace(glyphs, alpha, W, H, code_page, monospace=False):
    """Changes x0 and dx of the accented letters in glyphs, returns [(character, old x0, old dx, x0, dx)].
    monospace: the advance stays the one of the base letter (consoleFont)"""
    by_byte = {g[0]: g for g in glyphs}
    changes = []
    for b in range(0x80, 0x100):
        bb = base_byte(b, code_page)
        g, gb = by_byte.get(b), by_byte.get(bb)
        if bb is None or g is None or gb is None:
            continue
        i, ib = ink(alpha, W, H, g), ink(alpha, W, H, gb)
        ch = bytes([b]).decode(code_page)
        limit = MAX_INK_DIFFERENCE_CARON if ch in CARON_BESIDE else MAX_INK_DIFFERENCE
        if not i or not ib or abs((i[1] - i[0]) - (ib[1] - ib[0])) > limit:
            continue
        x0 = gb[1] + ib[0] - i[0]                                     # the left space of the base letter
        dx = gb[3] + (0 if monospace else max(0, (i[1] - i[0]) - (ib[1] - ib[0])) // 2)  # its advance, wider by half of a wider ink
        x0, dx = max(-128, min(127, x0)), max(0, min(255, dx))
        if (x0, dx) != (g[1], g[3]):
            changes.append((ch, g[1], g[3], x0, dx))
            g[1], g[3] = x0, dx
    return changes


def main():
    parser = argparse.ArgumentParser(description="Spacing of the accented letters like their base letters.")
    parser.add_argument("--language", required=True, choices=sorted(CODE_PAGES))
    parser.add_argument("--out", required=True, help="the folder of the font sets")
    parser.add_argument("--dry-run", action="store_true", help="only print the changes")
    args = parser.parse_args()
    code_page = CODE_PAGES[args.language]

    with open(os.path.join(args.out, "images", "gamefonts_%s.iwi" % args.language), "rb") as f:
        atlas = read_iwi(f.read())
    W, H = atlas.size
    alpha = atlas.split()[3]
    total = 0
    for name in FONTS:
        path = os.path.join(args.out, "fonts", args.language, name)
        with open(path, "rb") as f:
            data = f.read()
        glyphs = read_glyphs(data)
        changes = respace(glyphs, alpha, W, H, code_page, monospace=(name == "consoleFont"))
        total += len(changes)
        print("  %-13s %s" % (name, " ".join("%s(%+d,%+d)" % (ch, x0 - ox, dx - odx) for ch, ox, odx, x0, dx in changes) or "-"))
        if not args.dry_run:
            with open(path, "wb") as f:
                f.write(replace_glyphs(data, glyphs))
    print("Spacing of '%s': %d letters changed%s" % (args.language, total, " (dry run)" if args.dry_run else ""))


if __name__ == "__main__":
    main()
