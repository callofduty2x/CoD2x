"""
Rendering of the letters of a Windows font (Arial, Segoe UI) for the unified fonts (unicode_fonts.py): the size of the
font that matches a font of the game, the image and the metrics of a letter, the packing of the images into the font
image.

The size of Arial is chosen so its capital letters are as high as the ones of the game font.
"""

import sys

from PIL import Image, ImageDraw

from fontfile import font_height, read_glyphs

CAP_HEIGHT = 1467 / 2048  # Arial: height of the capital letters / em
PADDING = 2               # pixels between the glyphs in the image (mipmaps)


def game_font_metrics(data):
    """Line height, height of 'A' and the baseline (y of the bottom of 'A' from the text position) of a game font."""
    for letter, x0, y0, dx, w, h, *_ in read_glyphs(data):
        if letter == ord("A"):
            return font_height(data), h, y0 + h
    sys.exit("Game font without 'A'")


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
