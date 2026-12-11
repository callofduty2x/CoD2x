"""
Adds letters that the fonts of the game draw wrong (or do not have) for the CoD2x text languages. The new glyphs are made
from the font's own letters and accents, so they have the style of the font, and they are added into the free space of
the font image (below the glyphs of the fonts); the font files point to them.

  --language czech     the czech fonts (cp1250, the fonts of hungarian, croatian, slovenian), in place:
                       ő ű Ő Ű (double acute - the fonts have õ û Õ Û), ć Ć (the fonts have æ Æ), đ (the fonts have ð)
  --language turkish   creates the turkish fonts (cp1254) from the western fonts of the game:
                       fonts/turkish/<font>, materials/fonts/gamefonts_turkish, images/gamefonts_turkish.iwi
                       with ğ Ğ (breve), ı (dotless i), İ (dotted I), ş Ş (cedilla) - the western fonts have ð Ð ý Ý þ Þ
  --language cod4      the CoD4 fonts (cp1252), in place: ‘ ’ “ ” … – ™ œ (the CoD4 fonts have no 0x80 - 0x9F)
  --language russian   the russian fonts (cp1251), in place: № (the fonts have a superscript 1)
A character the font has no glyph for gets a new one. check_fonts.py checks the unified fonts made of the result.

Works on the folder of the font sets the unified fonts are made of (language/build_language_iwd.py), after
language_fonts.py and cod4_fonts.py.

Usage:
  python fonts/glyph_fix.py --language czech|cod4|russian --out <the folder of the font sets>
  python fonts/glyph_fix.py --language turkish --cod2-main <CoD2>/main --out <the folder of the font sets>
"""

import argparse
import os
import sys

from PIL import Image, ImageChops, ImageFile

from fontfile import (FONTS, glyph_coords, glyph_image, glyph_position, make_iwi, read_from_iwds, read_glyphs, read_iwi,
                      rename_font, rename_material, replace_glyphs, write)

ImageFile.LOAD_TRUNCATED_IMAGES = True

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))
PADDING = 2

# Letters per language: (target, operation, arguments) - the letters are characters of the code page of the fonts
FIXES = {
    "czech": ("cp1250", [
        ("ő", "double", ("ó", "o")), ("ű", "double", ("ú", "u")), ("Ő", "double", ("Ó", "O")), ("Ű", "double", ("Ú", "U")),
        ("ć", "above", ("c", "é", "e")), ("Ć", "above", ("C", "É", "E")),
        ("đ", "stroke", ("d", "n")),
    ]),
    "turkish": ("cp1254", [
        ("ı", "dotless", ("i", "n")), ("İ", "above", ("I", "i", "n")),
        ("ş", "below", ("s", "ç", "c")), ("Ş", "below", ("S", "Ç", "C")),
        ("ğ", "breve", ("g", "é", "e", "u")), ("Ğ", "breve", ("G", "É", "E", "u")),
    ]),
    # The CoD4 fonts have no cp1252 characters 0x80 - 0x9F (they are drawn as the replacement glyph)
    "cod4": ("cp1252", [
        ("‘", "copy", ("'",)), ("’", "copy", ("'",)), ("“", "copy", ('"',)), ("”", "copy", ('"',)),
        ("…", "repeat", (".", 3)), ("–", "dash", ("-", "n")), ("™", "superscript", ("T", "M")), ("œ", "pair", ("o", "e")),
    ]),
    # The russian fonts draw № as a superscript 1
    "russian": ("cp1251", [
        ("№", "numero", ("N", "o")),
    ]),
}


class Glyph:
    """A glyph as an alpha image with its position: x0 (from the pen), y0 (top from the text position), dx (advance)"""
    def __init__(self, img, x0, y0, dx):
        self.img, self.x0, self.y0, self.dx = img, x0, y0, dx

    @property
    def bottom(self):
        return self.y0 + self.img.size[1]


def get_glyph(atlas, g):
    return Glyph(glyph_image(atlas, g), g[1], g[2], g[3])


def combine(parts, dx):
    """One glyph of parts [(alpha image, x0, y0)] (the brightest pixel wins)"""
    left = min(x for _, x, _ in parts)
    top = min(y for _, _, y in parts)
    right = max(x + img.size[0] for img, x, _ in parts)
    bottom = max(y + img.size[1] for img, _, y in parts)
    out = Image.new("L", (right - left, bottom - top), 0)
    for img, x, y in parts:
        layer = Image.new("L", out.size, 0)
        layer.paste(img, (x - left, y - top))
        out = ImageChops.lighter(out, layer)
    return Glyph(out, left, top, dx)


def accent_above(marked, plain):
    """The accent of a letter (rows above the top of the letter without it), its x0 and y0, or None"""
    rows = plain.y0 - marked.y0
    if rows <= 0 or rows >= marked.img.size[1]:
        return None
    accent = marked.img.crop((0, 0, marked.img.size[0], rows))
    box = accent.getbbox()
    if box is None:
        return None
    return accent.crop(box), marked.x0 + box[0], marked.y0 + box[1]


def accent_below(marked, plain):
    """The accent below a letter (rows below the bottom of the letter without it), its x0 and y0, or None"""
    rows = marked.bottom - plain.bottom
    if rows <= 0:
        return None
    h = marked.img.size[1]
    accent = marked.img.crop((0, h - rows, marked.img.size[0], h))
    box = accent.getbbox()
    if box is None:
        return None
    return accent.crop(box), marked.x0 + box[0], marked.bottom - rows + box[1]


def stem_width(img):
    """Width of the left stem of a letter (the first run of solid pixels in its middle row)"""
    row = img.size[1] // 2
    px = [img.getpixel((x, row)) for x in range(img.size[0])]
    start = next((i for i, a in enumerate(px) if a >= 128), None)
    if start is None:
        return 1
    end = next((i for i in range(start, len(px)) if px[i] < 128), len(px))
    return max(1, end - start)


def draw_breve(w, h, stem):
    """Alpha image of a breve (the lower half of an ellipse) w x h, the line about as thick as the stem of the font"""
    from PIL import ImageDraw
    scale = 8
    big = Image.new("L", (w * scale, h * scale), 0)
    thick = max(1, min(round(stem * 0.7), round(h * 0.4))) * scale  # thin enough to stay a curve in the bold font
    ImageDraw.Draw(big).arc((thick // 2, -h * scale + thick // 2, w * scale - 1 - thick // 2, h * scale - 1 - thick // 2),
                            0, 180, fill=255, width=thick)
    return big.resize((w, h), Image.LANCZOS)


def center_x(glyph):
    box = glyph.img.getbbox() or (0, 0, glyph.img.size[0], 0)
    return glyph.x0 + (box[0] + box[2]) / 2


def fix(op, args, letters):
    """New glyph for an operation (letters: character -> Glyph), or None"""
    if op == "double":  # the acute of the letter twice
        marked, plain = letters[args[0]], letters[args[1]]
        found = accent_above(marked, plain)
        if not found:
            return None
        accent, ax, ay = found
        width = accent.size[0]
        shift = max(2, round(width * 0.6)) if width >= 4 else width + 1
        body = marked.img.crop((0, plain.y0 - marked.y0, marked.img.size[0], marked.img.size[1]))
        return combine([(body, marked.x0, plain.y0), (accent, ax - shift // 2, ay), (accent, ax - shift // 2 + shift, ay)],
                       marked.dx)

    if op == "above":  # the accent of another letter above the body (ć = c + the acute of é, İ = I + the dot of i)
        body, marked, plain = letters[args[0]], letters[args[1]], letters[args[2]]
        found = accent_above(marked, plain)
        if not found:
            return None
        accent, ax, ay = found
        x = round(center_x(body) - accent.size[0] / 2)
        y = body.y0 - (plain.y0 - ay)  # the same distance above the body as above the plain letter
        return combine([(body.img, body.x0, body.y0), (accent, x, y)], body.dx)

    if op == "below":  # the accent of another letter below the body (ş = s + the cedilla of ç)
        body, marked, plain = letters[args[0]], letters[args[1]], letters[args[2]]
        found = accent_below(marked, plain)
        if not found:
            return None
        accent, ax, ay = found
        x = round(center_x(body) - accent.size[0] / 2)
        y = body.bottom + (ay - plain.bottom)
        return combine([(body.img, body.x0, body.y0), (accent, x, y)], body.dx)

    if op == "dotless":  # ı = i without the rows above the top of n
        body, plain = letters[args[0]], letters[args[1]]
        rows = plain.y0 - body.y0
        if rows <= 0:
            return None
        img = body.img.crop((0, rows, body.img.size[0], body.img.size[1]))
        return Glyph(img, body.x0, plain.y0, body.dx)

    if op == "breve":  # ğ = g + a breve (an arc as wide as the acute of é, as thick as the stem of u) where the acute is
        body, marked, plain, u = letters[args[0]], letters[args[1]], letters[args[2]], letters[args[3]]
        found = accent_above(marked, plain)
        if not found:
            return None
        accent, ax, ay = found
        w = max(3, accent.size[0] + 2)
        h = max(2, accent.size[1] - 1)
        breve = draw_breve(w, h, stem_width(u.img))
        x = round(center_x(body) - w / 2)
        y = body.y0 - (plain.y0 - ay)
        return combine([(body.img, body.x0, body.y0), (breve, x, y)], body.dx)

    if op == "stroke":  # đ = d + a bar across the stem above the x-height (the top of n)
        body, plain = letters[args[0]], letters[args[1]]
        rows = plain.y0 - body.y0
        if rows <= 1:
            return None
        ascender = body.img.crop((0, 0, body.img.size[0], rows))
        box = ascender.getbbox()
        if box is None:
            return None
        stem = box[2] - box[0]
        thick = max(1, round(stem * 0.5))
        reach = max(2, stem)
        bar = Image.new("L", (stem + 2 * reach, thick), 255)
        bar_y = body.y0 + rows // 2 - thick // 2
        return combine([(body.img, body.x0, body.y0), (bar, body.x0 + box[0] - reach, bar_y)], body.dx)

    if op == "copy":  # the glyph of another character (‘ ’ = ', “ ” = ")
        src = letters[args[0]]
        return Glyph(src.img.copy(), src.x0, src.y0, src.dx)

    if op == "repeat":  # the glyph n times, by its advance (… = ...)
        src, count = letters[args[0]], args[1]
        return combine([(src.img, src.x0 + i * src.dx, src.y0) for i in range(count)], src.dx * count)

    if op == "dash":  # – = the hyphen stretched to the width of n
        src, wide = letters[args[0]], letters[args[1]]
        w = max(src.img.size[0] + 1, wide.img.size[0])
        img = src.img.resize((w, src.img.size[1]), Image.LANCZOS)
        return Glyph(img, src.x0, src.y0, src.dx - src.img.size[0] + w)

    if op == "pair":  # œ = o and e joined (overlapping by a stem)
        a, b = letters[args[0]], letters[args[1]]
        overlap = stem_width(b.img)
        x_b = a.x0 + a.img.size[0] - overlap
        return combine([(a.img, a.x0, a.y0), (b.img, x_b, b.y0)], x_b + b.img.size[0] + max(1, b.dx - b.x0 - b.img.size[0]))

    if op == "superscript":  # ™ = T and M at 55 %, at the top of the capitals
        a, b = letters[args[0]], letters[args[1]]
        parts, x = [], a.x0
        for g in (a, b):
            w = max(1, round(g.img.size[0] * 0.55))
            h = max(1, round(g.img.size[1] * 0.55))
            parts.append((g.img.resize((w, h), Image.LANCZOS), x, a.y0))
            x += w + 1
        return combine(parts, x - a.x0 + max(1, a.x0) + 1)

    if op == "numero":  # № = N and a small raised o
        n, o = letters[args[0]], letters[args[1]]
        w = max(2, round(o.img.size[0] * 0.6))
        h = max(2, round(o.img.size[1] * 0.6))
        small = o.img.resize((w, h), Image.LANCZOS)
        x = n.x0 + n.img.size[0] + 1
        return combine([(n.img, n.x0, n.y0), (small, x, n.y0)], x + w + 1)

    sys.exit("Unknown operation " + op)


def main():
    parser = argparse.ArgumentParser(description="Adds letters for the CoD2x text languages to fonts.")
    parser.add_argument("--language", required=True, choices=sorted(FIXES))
    parser.add_argument("--cod2-main", default=os.path.join(REPO, "bin", "windows", "main"), help="main folder of CoD2")
    parser.add_argument("--out", required=True, help="the folder of the font sets")
    args = parser.parse_args()
    code_page, fixes = FIXES[args.language]

    image_path = os.path.join(args.out, "images", "gamefonts_%s.iwi" % args.language)
    fonts = {}
    if args.language == "turkish":
        # The turkish fonts: copies of the western fonts of the game with their own material and image
        material = "fonts/gamefonts_turkish"
        for name in FONTS:
            data = read_from_iwds(args.cod2_main, "fonts/" + name)
            fonts[name] = (os.path.join(args.out, "fonts", "turkish", name), rename_font(data, "fonts/turkish/" + name, material))
        template = read_from_iwds(args.cod2_main, "materials/fonts/gamefonts")
        write(args.out, "materials/" + material, rename_material(template, {"fonts/gamefonts": material, "gamefonts": "gamefonts_turkish"}))
        atlas = read_iwi(read_from_iwds(args.cod2_main, "images/gamefonts.iwi"))
    else:
        for name in FONTS:
            path = os.path.join(args.out, "fonts", args.language, name)
            with open(path, "rb") as f:
                fonts[name] = (path, f.read())
        with open(image_path, "rb") as f:
            atlas = read_iwi(f.read())

    W, H = atlas.size
    alpha = atlas.split()[3]
    parsed = {name: read_glyphs(data) for name, (path, data) in fonts.items()}
    bottom = max(glyph_position(g, W, H)[1] + g[5] for glyphs in parsed.values() for g in glyphs)

    x, y, shelf, added = PADDING, bottom + PADDING, 0, 0
    for name in FONTS:
        path, data = fonts[name]
        glyphs = parsed[name]
        by_byte = {g[0]: g for g in glyphs}
        letters = {}
        for ch_byte, g in by_byte.items():
            try:
                ch = bytes([ch_byte]).decode(code_page) if ch_byte < 256 else None
            except UnicodeDecodeError:
                continue
            if ch and g[4] > 0 and g[5] > 0:
                letters[ch] = get_glyph(atlas, g)
        for target, op, op_args in fixes:
            byte = target.encode(code_page)[0]
            if any(isinstance(a, str) and a not in letters for a in op_args):
                print("  %s: %s - missing letters" % (name, target))
                continue
            new = fix(op, op_args, letters)
            if new is None:
                print("  %s: %s - no accent found" % (name, target))
                continue
            if byte not in by_byte:  # a character the font does not have: a new glyph
                by_byte[byte] = [byte, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0.0]
                glyphs.append(by_byte[byte])
            w, h = new.img.size
            if x + w + PADDING > W:
                x, y, shelf = PADDING, y + shelf + PADDING, 0
            if y + h + PADDING > H:
                sys.exit("No free space in the font image")
            alpha.paste(new.img, (x, y))
            g = by_byte[byte]
            g[1:6] = [max(-128, min(127, new.x0)), max(-128, min(127, new.y0)), max(0, min(255, new.dx)), w, h]
            g[6:10] = glyph_coords(x, y, w, h, W, H)
            x += w + PADDING
            shelf = max(shelf, h)
            added += 1
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(replace_glyphs(data, glyphs))

    os.makedirs(os.path.dirname(image_path), exist_ok=True)
    with open(image_path, "wb") as f:
        f.write(make_iwi(alpha))
    print("Letters of '%s': %d glyphs added (rows %d - %d of the image)" % (args.language, added, bottom, y + shelf))


if __name__ == "__main__":
    main()
