"""
Renders the CoD2 font set "arial" (cl_fontStyle "arial") from the Windows Arial fonts, for every language with a single
byte code page: the western languages (cp1252), czech and polish (cp1250), russian (cp1251), turkish (cp1254).

The fonts have the same names, line heights and baselines as the fonts of the game, the size of Arial is chosen so its
capital letters are as high as the ones of the game font. boldFont is Arial Bold.

Font file and image: see fontfile.py (IWI version 5, DXT5, full mip chain, like images/gamefonts.iwi of the game).

Output (into the CoD2x language IWD, language/build_language_iwd.py):
  fonts/arial/<font>                          western languages (Language_GetFontFolder: no own font folder)
  fonts/arial/<language>/<font>               czech, polish, russian
  materials/fonts/gamefonts_arial[_cp125x]    one material and image per code page
  images/gamefonts_arial[_cp125x].iwi

Usage:
  python fonts/arial_fonts.py --out out [--cod2-main <CoD2>/main] [--arial C:/Windows/Fonts/arial.ttf]
"""

import argparse
import os
import sys

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "language"))
from languages import IWD_LANGUAGES  # noqa: E402
from fontfile import (FONTS, build, font_height, glyph_coords, make_iwi, pack_glyphs, read_from_iwds, read_glyphs,
                      rename_material, write)

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))

SET_NAME = "arial"
CAP_HEIGHT = 1467 / 2048  # Arial: height of the capital letters / em
PADDING = 2               # pixels between the glyphs in the image (mipmaps)

# code page -> (font folders of its languages: fonts/arial/<folder>/<font>, None = western: fonts/arial/<font>; suffix of
# the material and image): cp1252 western, cp1250 czech / polish, cp1251 russian, cp1254 the CoD2x text language turkish
CODE_PAGES = [(code_page,
               sorted({language.font_folder for language in IWD_LANGUAGES if language.code_page == code_page},
                      key=lambda folder: folder or ""),
               "" if code_page == "cp1252" else "_" + code_page)
              for code_page in ("cp1252", "cp1250", "cp1251", "cp1254")]


def game_font_metrics(data):
    """Line height, height of 'A' and the baseline (y of the bottom of 'A' from the text position) of a game font."""
    for letter, x0, y0, dx, w, h, *_ in read_glyphs(data):
        if letter == ord("A"):
            return font_height(data), h, y0 + h
    sys.exit("Game font without 'A'")


def code_page_chars(code_page):
    """[(byte, unicode character)] of the printable characters of a code page"""
    chars = []
    for b in range(0x20, 0x100):
        if b == 0x7f:
            continue
        try:
            ch = bytes([b]).decode(code_page)
        except UnicodeDecodeError:
            continue
        if ch.isprintable() or ch == "\xa0":
            chars.append((b, ch))
    return chars


def render_glyph(font, ch):
    """(image or None, x0, y_top from the baseline, advance)"""
    advance = int(round(font.getlength(ch)))
    if ch.isspace():
        return None, 0, 0, advance
    left, top, right, bottom = font.getbbox(ch, anchor="ls")
    w, h = right - left, bottom - top
    if w <= 0 or h <= 0:
        return None, 0, 0, advance
    img = Image.new("L", (w, h), 0)
    ImageDraw.Draw(img).text((-left, -top), ch, font=font, fill=255, anchor="ls")
    return img, left, top, advance


def pack(glyphs, width, height):
    """Shelf packing of the glyph images, sorted by height. Returns {key: (x, y)} or None if they do not fit."""
    order = sorted((k for k, g in glyphs.items() if g[0] is not None), key=lambda k: -glyphs[k][0].size[1])
    pos = {}
    x, y, shelf = PADDING, PADDING, 0
    for k in order:
        w, h = glyphs[k][0].size
        if x + w + PADDING > width:
            x, y, shelf = PADDING, y + shelf + PADDING, 0
        if y + h + PADDING > height:
            return None
        pos[k] = (x, y)
        x += w + PADDING
        shelf = max(shelf, h)
    return pos


def main():
    parser = argparse.ArgumentParser(description="Renders the CoD2 font set 'arial'.")
    parser.add_argument("--arial", default="C:/Windows/Fonts/arial.ttf")
    parser.add_argument("--arial-bold", default="C:/Windows/Fonts/arialbd.ttf")
    parser.add_argument("--cod2-main", default=os.path.join(REPO, "bin", "windows", "main"), help="main folder of CoD2")
    parser.add_argument("--out", required=True, help="output folder (the root of an IWD)")
    parser.add_argument("--preview", help="also save the atlases as PNG into this folder")
    args = parser.parse_args()

    print("Font set '%s' -> %s" % (SET_NAME, args.out))
    template = read_from_iwds(args.cod2_main, "materials/fonts/gamefonts")

    metrics = {}
    for name in FONTS:
        line, cap, baseline = game_font_metrics(read_from_iwds(args.cod2_main, "fonts/" + name))
        size = max(6, int(round(cap / CAP_HEIGHT)))
        ttf = args.arial_bold if name == "boldFont" else args.arial
        metrics[name] = (line, baseline, ImageFont.truetype(ttf, size))
        print("  %-12s line %2d, capitals %2d px -> Arial%s %d px" % (name, line, cap, " Bold" if name == "boldFont" else "", size))

    for code_page, languages, suffix in CODE_PAGES:
        material = "fonts/gamefonts_" + SET_NAME + suffix
        image = "gamefonts_" + SET_NAME + suffix
        chars = code_page_chars(code_page)

        glyphs = {}  # (font, byte) -> (image, x0, top, advance)
        for name in FONTS:
            font = metrics[name][2]
            for b, ch in chars:
                glyphs[(name, b)] = render_glyph(font, ch)

        for width, height in ((512, 1024), (1024, 1024), (1024, 2048)):
            pos = pack(glyphs, width, height)
            if pos is not None:
                break
        else:
            sys.exit("The glyphs do not fit into 1024x2048")
        atlas = Image.new("L", (width, height), 0)
        for k, (x, y) in pos.items():
            atlas.paste(glyphs[k][0], (x, y))
        empty = (width - 1, height - 1)  # a transparent pixel for the glyphs without an image (space)

        for name in FONTS:
            line, baseline, _ = metrics[name]
            entries = []
            for b, _ in chars:
                img, left, top, advance = glyphs[(name, b)]
                if img is None:
                    s0 = s1 = (empty[0] + 0.5) / width
                    t0 = t1 = (empty[1] + 0.5) / height
                    entries.append((b, 0, -line, min(advance, 255), 0, 0, s0, t0, s1, t1))  # like the space of the game
                    continue
                x, y = pos[(name, b)]
                w, h = img.size
                y0 = baseline + top
                entries.append((b, max(-128, min(127, left)), max(-128, min(127, y0)), min(advance, 255), w, h,
                                *glyph_coords(x, y, w, h, width, height)))
            for language in languages:
                path = "fonts/%s/%s" % (SET_NAME, name) if language is None else "fonts/%s/%s/%s" % (SET_NAME, language, name)
                write(args.out, path, build(path, material, line, pack_glyphs(entries)))

        write(args.out, "materials/" + material, rename_material(template, {"fonts/gamefonts": material, "gamefonts": image}))
        write(args.out, "images/%s.iwi" % image, make_iwi(atlas))
        print("  %s: %d characters, image %dx%d" % (code_page, len(chars), width, height))
        if args.preview:
            os.makedirs(args.preview, exist_ok=True)
            atlas.save(os.path.join(args.preview, image + ".png"))


if __name__ == "__main__":
    main()
