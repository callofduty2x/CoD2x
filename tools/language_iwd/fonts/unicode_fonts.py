"""
Builds the unified CoD2 fonts - one font with the letters of every language - for CoD2x, which draws the texts of every
language with a single byte code page as UTF-8 (src/mss32/charset.cpp). One set per font style (cl_fontStyle), each
keeps the look of its style: the glyphs of the style's own fonts where they have the character, then letters composed
of the style's own letters and accents, then Arial.

The renderer finds a glyph by its 16 bit letter: index letter - 32 for ASCII (the first 96 glyphs, 32 - 127), else a
binary search over the glyphs after them (sorted by the letter). CoD2x reads a 2 byte UTF-8 character as the letter of
its 2 bytes ((b0 << 8) + b1, like the double-byte characters of the asian languages), so the fonts have:
  - ASCII 32 - 127 (127 an empty glyph, so the other glyphs start at index 96)
  - the bytes 0x80 - 0xFF of cp1252: the punctuation above U+07FF (3 byte UTF-8 is read as its cp1252 byte) and the
    texts that are not UTF-8 (vanilla players, older mods)
  - the 2 byte UTF-8 letters: Latin-1, Latin Extended-A, Romanian, Greek, Cyrillic, and every other character of the
    code pages cp1250, cp1251, cp1252, cp1254 below U+0800 (ƒ ˆ ˇ ˘ ˙ ˛ ˜ ˝) - a byte of a text that is not UTF-8 is
    read in the code page of the player's texts, so the font must have every character of these code pages
  - the 3 and 4 byte characters of src/mss32/charset_extra.h (symbols, emoji) with the letters 0xE000 + their index:
    symbols from the style's fonts (№), else Arial, else Segoe UI Symbol, in white; emoji from Segoe UI Emoji in color;
    joiners empty
A character has one image in the atlas, also if two letters point to it (é is the byte 0xE9 and the letter 0xC3A9).
The atlas is RGBA: white letters (drawn in the color of the text) and the colored emoji.

Styles (the line heights and baselines are the ones of the fonts of the style; the first source with a good glyph wins):
  original  the western fonts of the game (fonts/<font>, cp1252), then the language fonts of the CoD2x language IWD
            (fonts/czech, polish, turkish, russian - without the characters they draw wrong, LANGUAGE_FONTS), then
            composed, then Arial
  cod4      fonts/cod4/<font> of the CoD2x language IWD (cp1252, with the glyph_fix.py letters), composed, Arial
  arial     Arial (Arial Bold for boldFont)
Composed letters (Composer): the base letter of the style with an accent taken from another letter of the style
(ŕ = r + the acute of é, ţ = t + the cedilla of ç, ų = u + the ogonek of ą), or one made of the style's glyphs (a caron
from the flipped circumflex, a breve like glyph_fix.py, ď ľ ť with an apostrophe, ș ț with a comma below). Arial is
rendered at the size that matches the capital letters of the style's font. Glyphs of a source font with another line
height than the style's font are scaled to it.

Output (into the CoD2x language IWD, language/build_language_iwd.py, after the other font scripts - it reads their
output):
  original  fonts/unicode/<font>,       materials/fonts/gamefonts_unicode,       images/gamefonts_unicode.iwi
  cod4      fonts/cod4/unicode/<font>,  materials/fonts/gamefonts_cod4_unicode,  images/gamefonts_cod4_unicode.iwi
  arial     fonts/arial/unicode/<font>, materials/fonts/gamefonts_arial_unicode, images/gamefonts_arial_unicode.iwi

Usage:
  python fonts/unicode_fonts.py --out <the IWD folder> [--style all|original|cod4|arial] [--cod2-main <CoD2>/main]
                                [--fonts <folder with the language and cod4 fonts, default --out>] [--preview <folder>]
                                [--verbose]
"""

import argparse
import collections
import os
import re
import sys
import unicodedata

from PIL import Image, ImageDraw, ImageFont, ImageOps

from arial_fonts import CAP_HEIGHT, game_font_metrics, pack, render_glyph
from fontfile import (FONTS, build, font_material, glyph_coords, glyph_image, make_iwi, material_image, pack_glyphs,
                      read_from_iwds, read_glyphs, read_iwi, rename_material, write)
from glyph_fix import Glyph, accent_above, accent_below, combine, draw_breve, fix, stem_width

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))

# style -> (font folder, material, image)
STYLES = {
    "original": ("unicode", "fonts/gamefonts_unicode", "gamefonts_unicode"),
    "cod4": ("cod4/unicode", "fonts/gamefonts_cod4_unicode", "gamefonts_cod4_unicode"),
    "arial": ("arial/unicode", "fonts/gamefonts_arial_unicode", "gamefonts_arial_unicode"),
}

# Unicode ranges of the 2 byte UTF-8 letters
RANGES = [(0x00A0, 0x017F),   # Latin-1 Supplement, Latin Extended-A
          (0x0218, 0x021B),   # Ș ș Ț ț (romanian)
          (0x0384, 0x03CE),   # Greek
          (0x0400, 0x045F),   # Cyrillic
          (0x0490, 0x0491)]   # Ґ ґ (ukrainian)
CODE_PAGES = ["cp1252", "cp1250", "cp1251", "cp1254"]  # the code pages of the texts that are not UTF-8

# The language fonts of the original style: (folder, code page, characters they draw wrong - the cp1252 glyph of the
# byte, a box or nothing; found with contact sheets)
LANGUAGE_FONTS = [
    ("czech", "cp1250", "ŚŹśźˇ˘ŁĄŞŻ˛łąşĽ˝ľżŔĂĹĘŃŢŕăĺęńţ˙"),
    ("polish", "cp1250", "‚„†‡‰Š‹ŤŽ‘’“”•—š›ťžŞşĽľŔĂĹČĚĎŇŐŘŮŰŢŕăĺčěďňőřůűţ˙"),
    ("turkish", "cp1254", ""),
    ("russian", "cp1251", "ЂЃѓ€ЉЊЌЋЏђљњќћџЎўЈҐЁЄЇІіґёєјЅѕї"),
]

EXTRA_HEADER = os.path.join(REPO, "src", "mss32", "charset_extra.h")
EXTRA_LETTER = 0xE000
EMOJI_SCALE = 0.85  # emoji size / font size (Segoe UI Emoji is taller than the letters of Arial)


def extra_chars():
    """[(code point, kind)] of charset_extra.h in its order (the index is the letter - EXTRA_LETTER)"""
    text = open(EXTRA_HEADER, encoding="utf-8").read()
    table = text[text.index("charset_extra[] = {"):]
    entries = [(int(cp, 16), kind) for cp, kind in re.findall(r"\{\s*0x([0-9A-Fa-f]+),\s*CHARSET_EXTRA_(\w+)", table)]
    if [cp for cp, _ in entries] != sorted(cp for cp, _ in entries):
        sys.exit("charset_extra.h is not sorted by the code point")
    return entries


def has_glyph(font, ch):
    """True if the font has the character (its image differs from the one of a character no font has)"""
    def mask(c):
        m = font.getmask(c)
        return m.size, bytes(Image.Image()._new(m).tobytes())
    return mask(ch) != mask("\U000E0FFF")


def render_emoji(font, ch):
    """(RGBA image or None, x0, y_top from the baseline, advance) of a color emoji"""
    advance = int(round(font.getlength(ch)))
    size = int(font.size * 3)
    origin = (size // 3, size * 2 // 3)  # the pen position on the canvas (baseline)
    canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    ImageDraw.Draw(canvas).text(origin, ch, font=font, anchor="ls", embedded_color=True)
    box = canvas.getchannel("A").getbbox()
    if box is None:
        return None, 0, 0, advance
    return canvas.crop(box), box[0] - origin[0], box[1] - origin[1], advance


def printable(ch):
    return ch.isprintable() or ch in "\xa0\xad"  # no-break space, soft hyphen (the game fonts draw it as '-')


def letters():
    """[(letter, unicode character)] of the fonts, None = an empty glyph"""
    result = [(b, chr(b)) for b in range(0x20, 0x7F)] + [(0x7F, None)]
    for b in range(0x80, 0x100):
        try:
            ch = bytes([b]).decode("cp1252")
        except UnicodeDecodeError:
            continue
        if printable(ch):
            result.append((b, ch))
    codes = {code for first, last in RANGES for code in range(first, last + 1)}
    for code_page in CODE_PAGES:  # every character of the code pages of the texts below U+0800
        for b in range(0x80, 0x100):
            try:
                codes.add(ord(bytes([b]).decode(code_page)))
            except UnicodeDecodeError:
                pass
    for code in sorted(codes):
        ch = chr(code)
        if 0x80 <= code <= 0x7FF and printable(ch):  # else unassigned, or not a 2 byte character
            result.append((int.from_bytes(ch.encode("utf-8"), "big"), ch))
    for i, (code, kind) in enumerate(extra_chars()):
        result.append((EXTRA_LETTER + i, None if kind == "EMPTY" else chr(code)))
    return result


# ------------------------------------------------------------------------------------------------------------------
# Source fonts
# ------------------------------------------------------------------------------------------------------------------

class FontFiles:
    """Fonts, materials and images of the IWDs of the game, or of a folder (the CoD2x language IWD build)"""
    def __init__(self, main=None, folder=None):
        self.main, self.folder = main, folder
        self.atlases = {}

    def read(self, path):
        if self.main:
            return read_from_iwds(self.main, path)
        full = os.path.join(self.folder, path)
        if not os.path.exists(full):
            sys.exit("%s not found (run the font scripts of language/build_language_iwd.py first)" % full)
        with open(full, "rb") as f:
            return f.read()

    def atlas(self, font_data):
        """The image of a font (its material -> image), RGBA"""
        image = material_image(self.read("materials/" + font_material(font_data)))
        if image not in self.atlases:
            self.atlases[image] = read_iwi(self.read("images/%s.iwi" % image))
        return self.atlases[image]


def source_glyphs(files, path, code_page, skip, target_line, target_baseline):
    """{character: Glyph} of a source font in the coordinates of the target font (scaled to its line height, at its
    baseline). Without the skipped characters, empty glyphs (other than the space) and boxes (the image of the
    control characters and 127, the replacement glyph of the font)."""
    data = files.read(path)
    atlas = files.atlas(data)
    line, _, baseline = game_font_metrics(data)
    scale = target_line / line
    glyphs = read_glyphs(data)
    boxes = {tuple(round(v, 5) for v in g[6:10]) for g in glyphs if g[4] > 0 and (g[0] < 0x20 or g[0] == 0x7F)}
    result = {}
    for g in glyphs:
        letter, x0, y0, dx, w, h = g[:6]
        if letter < 0x20 or letter > 0xFF or letter == 0x7F:
            continue
        try:
            ch = bytes([letter]).decode(code_page)
        except UnicodeDecodeError:
            continue
        if ch in skip or not printable(ch):
            continue
        if w == 0 or h == 0:
            if ch == " ":
                result[ch] = Glyph(None, 0, 0, round(dx * scale))
            continue
        if tuple(round(v, 5) for v in g[6:10]) in boxes:
            continue
        img = glyph_image(atlas, g)
        if scale != 1:
            img = img.resize((max(1, round(w * scale)), max(1, round(h * scale))), Image.LANCZOS)
        result[ch] = Glyph(img, round(x0 * scale), target_baseline + round((y0 - baseline) * scale), round(dx * scale))
    return result


# ------------------------------------------------------------------------------------------------------------------
# Composed letters
# ------------------------------------------------------------------------------------------------------------------

# Accents above: combining mark -> (lowercase donors, uppercase donors), pairs of (letter with the accent, without)
ABOVE = {
    "\u0300": ("èeàa", "ÈEÀA"),          # grave
    "\u0301": ("éeáaóo", "ÉEÁAÓO"),      # acute
    "\u0302": ("êeâa", "ÊEÂA"),          # circumflex
    "\u0303": ("ñnõo", "ÑNÕO"),          # tilde
    "\u0304": ("", ""),                  # macron (made of ¯)
    "\u0306": ("ğgăa", "ĞGĂA"),          # breve
    "\u0307": ("żzėe", "ŻZĖE"),          # dot
    "\u0308": ("ëeäa", "ËEÄA"),          # diaeresis
    "\u030A": ("åaůu", "ÅAŮU"),          # ring
    "\u030B": ("őoűu", "ŐOŰU"),          # double acute
    "\u030C": ("šsčcžzěe", "ŠSČCŽZ"),    # caron
}
# Accents below: combining mark -> (lowercase donors, uppercase donors)
BELOW = {
    "\u0327": ("çcşs", "ÇCŞS"),          # cedilla
    "\u0328": ("ąaęe", "ĄAĘE"),          # ogonek (at the right of the letter)
}
COMMA_BELOW_CEDILLA = set("ĢĶķĻļŅņŖŗ")  # latvian: decomposed with a cedilla, drawn with a comma below
NO_COMPOSE = set("ģ")                    # a turned comma above - Arial
CARON_APOSTROPHE = set("dtlL")           # ď ť ľ Ľ: the caron is an apostrophe right of the stem
# Spacing accents (standalone) -> the combining mark
SPACING = {"ˇ": "\u030C", "˘": "\u0306", "˙": "\u0307", "˝": "\u030B", "ˆ": "\u0302", "˜": "\u0303", "¨": "\u0308",
           "´": "\u0301", "¯": "\u0304", "˚": "\u030A", "˛": "\u0328", "¸": "\u0327"}
# Other characters made of the style's glyphs: character -> (glyph_fix.py operation, arguments)
OPERATIONS = {
    "\xad": ("copy", ("-",)), "Đ": ("copy", ("Ð",)), "đ": ("stroke", ("d", "n")), "ħ": ("stroke", ("h", "n")),
    "ı": ("dotless", ("i", "n")), "\u0237": ("dotless", ("j", "n")),  # dotless j (the body of ĵ)
    "‚": ("copy", (",",)), "„": ("repeat", (",", 2)), "…": ("repeat", (".", 3)),
    "‘": ("copy", ("'",)), "’": ("copy", ("'",)), "“": ("copy", ('"',)), "”": ("copy", ('"',)),
    "–": ("dash", ("-", "n")), "—": ("long", ("-", "M")), "™": ("superscript", ("T", "M")),
    "Ł": ("slash", ("L",)), "ł": ("slash", ("l",)),
    "Є": ("bar", ("С",)), "є": ("bar", ("с",)), "Ґ": ("upturn", ("Г",)), "ґ": ("upturn", ("г",)),  # ukrainian
    "Œ": ("ligature", ("O", "E", "I")), "œ": ("ligature", ("o", "e", "l")), "№": ("numero", ("N", "o")),
    # cyrillic letters that look like latin ones, only in a style with cyrillic letters (Б)
    "Ѕ": ("copy", ("S",)), "ѕ": ("copy", ("s",)), "І": ("copy", ("I",)), "і": ("copy", ("i",)),
    "Ј": ("copy", ("J",)), "ј": ("copy", ("j",)), "Ї": ("copy", ("Ï",)), "ї": ("copy", ("ï",)),
}
CYRILLIC_COPIES = set("ЅѕІіЈјЇї")


def ink(g):
    """(left, top, right, bottom) of the visible pixels of a glyph in the coordinates of the pen"""
    box = g.img.getbbox() or (0, 0, g.img.size[0], g.img.size[1])
    return g.x0 + box[0], g.y0 + box[1], g.x0 + box[2], g.y0 + box[3]


def crop_ink(g):
    box = g.img.getbbox()
    if box is None:
        return None
    return Glyph(g.img.crop(box), g.x0 + box[0], g.y0 + box[1], g.dx)


class Composer:
    """Letters of a font of a style: the glyphs of the sources (the first one wins), composed ones on demand"""
    def __init__(self, sources):
        self.letters = {}  # character -> (Glyph, source name)
        for label, glyphs in sources:
            for ch, g in glyphs.items():
                self.letters.setdefault(ch, (g, label))
        self.cyrillic = "Б" in self.letters
        self.memo = {}

    def get(self, ch):
        """Glyph of a character from the sources or composed, or None"""
        if ch in self.letters:
            return self.letters[ch][0]
        if ch not in self.memo:
            self.memo[ch] = None  # no recursion
            self.memo[ch] = self.compose(ch)
        return self.memo[ch]

    def source(self, ch):
        if ch in self.letters:
            return self.letters[ch][1]
        return "composed" if self.memo.get(ch) is not None else None

    def letter(self, ch):
        """Glyph with an image, or None"""
        g = self.get(ch)
        return g if g is not None and g.img is not None and g.img.getbbox() else None

    # Accents --------------------------------------------------------------------------------------------------------

    def donor_above(self, donors):
        """(accent image, gap between its bottom and the top of the letter) of the first donor pair that has one"""
        for i in range(0, len(donors), 2):
            marked, plain = self.letter(donors[i]), self.letter(donors[i + 1])
            if marked is None or plain is None:
                continue
            found = accent_above(marked, plain)
            if found:
                img, _, ay = found
                return img, ink(plain)[1] - (ay + img.size[1])
        return None

    def accent_above(self, mark, upper):
        """(accent image, gap above the letter) of a mark for a lowercase or uppercase letter, or None"""
        lower_donors, upper_donors = ABOVE[mark]
        found = self.donor_above(upper_donors if upper else lower_donors)
        if found:
            return found
        acute = self.donor_above(ABOVE["\u0301"][1 if upper else 0]) or self.donor_above(ABOVE["\u0301"][0 if upper else 1])
        if acute is None:
            return None
        gap = acute[1]
        img = None
        if mark == "\u030C":  # caron: the circumflex upside down
            circumflex = self.donor_above(ABOVE["\u0302"][1 if upper else 0])
            if circumflex:
                img = ImageOps.flip(circumflex[0])
                gap = circumflex[1]
        elif mark == "\u0306":  # breve: an arc as wide as the acute (glyph_fix.py)
            u = self.letter("u")
            w, h = max(3, acute[0].size[0] + 2), max(2, acute[0].size[1] - 1)
            img = draw_breve(w, h, stem_width(u.img) if u is not None else 1)
        elif mark == "\u0307":  # dot: the dot of i
            i, n = self.letter("i"), self.letter("n")
            if i is not None and n is not None:
                dot = accent_above(i, n)
                if dot:
                    img = dot[0]
                    if not upper:
                        gap = ink(n)[1] - (dot[2] + img.size[1])
        elif mark == "\u030B":  # double acute: the acute twice
            a = acute[0]
            shift = max(2, round(a.size[0] * 0.6)) if a.size[0] >= 4 else a.size[0] + 1
            img = combine([(a, 0, 0), (a, shift, 0)], 0).img
        elif mark == "\u0304":  # macron: the spacing macron ¯
            macron = self.letter("¯")
            if macron is not None:
                img = crop_ink(macron).img
                img = img.resize((max(2, min(img.size[0], acute[0].size[0] + 2)), img.size[1]), Image.LANCZOS)
        if img is not None:
            return img, gap
        # the accent of the other case, at the gap of the acute of this case
        found = self.donor_above(lower_donors if upper else upper_donors)
        return (found[0], gap) if found else None

    def accent_below(self, mark, upper):
        """(accent image, x from the right of the letter's ink, y below its bottom) of the first donor that has one"""
        lower_donors, upper_donors = BELOW[mark]
        for donors in ((upper_donors, lower_donors) if upper else (lower_donors, upper_donors)):
            for i in range(0, len(donors), 2):
                marked, plain = self.letter(donors[i]), self.letter(donors[i + 1])
                if marked is None or plain is None:
                    continue
                found = accent_below(marked, plain)
                if found:
                    img, ax, ay = found
                    return img, ax - ink(plain)[2], ay - ink(plain)[3]
        if mark == "̨":  # ogonek: the cedilla mirrored, at the right of the letter
            cedilla = self.accent_below("̧", upper)
            if cedilla is not None:
                img, _, y = cedilla
                return ImageOps.mirror(img), -round(img.size[0] * 0.7), max(-1, y - 1)
        return None

    # Composition ------------------------------------------------------------------------------------------------------

    def body(self, base, above):
        """The glyph of the base letter (i and j without the dot when there is an accent above)"""
        if above and base in "iі":
            base = "ı"
        elif above and base in "jј":
            base = "\u0237"
        return self.letter(base)

    def compose(self, ch):
        if ch == "\xa0":  # no-break space
            space = self.get(" ")
            return Glyph(None, 0, 0, space.dx) if space else None
        if ch in OPERATIONS:
            if ch in CYRILLIC_COPIES and not self.cyrillic:
                return None
            op, args = OPERATIONS[ch]
            parts = {a: self.letter(a) for a in args if isinstance(a, str)}
            if any(g is None for g in parts.values()):
                return None
            if op == "slash":
                return self.slash(parts[args[0]])
            if op == "bar":
                return self.bar(parts[args[0]])
            if op == "upturn":
                return self.upturn(parts[args[0]])
            if op == "long":
                return self.long_dash(*(parts[a] for a in args))
            if op == "ligature":
                return self.ligature(*(parts[a] for a in args))
            return fix(op, args, parts)
        if ch in SPACING:
            return self.spacing(SPACING[ch])
        if ch in NO_COMPOSE or "GREEK" in unicodedata.name(ch, ""):
            return None  # greek: all letters from Arial
        decomposed = unicodedata.normalize("NFD", ch)
        if len(decomposed) != 2:
            return None
        base, mark = decomposed
        upper = ch.isupper()

        if mark == "\u030C" and base in CARON_APOSTROPHE:
            return self.caron_apostrophe(base)
        if mark == "\u0326" or (mark == "\u0327" and ch in COMMA_BELOW_CEDILLA):
            return self.comma_below(base)
        if mark in ABOVE:
            body = self.body(base, True)
            accent = self.accent_above(mark, upper) if body else None
            if accent is None:
                return None
            img, gap = accent
            left, top, right, _ = ink(body)
            x = round((left + right) / 2 - img.size[0] / 2)
            return combine([(body.img, body.x0, body.y0), (img, x, top - gap - img.size[1])], body.dx)
        if mark in BELOW:
            body = self.body(base, False)
            accent = self.accent_below(mark, upper) if body else None
            if accent is None:
                return None
            img, x_right, y = accent
            left, _, right, bottom = ink(body)
            x = right + x_right if mark == "\u0328" else round((left + right) / 2 - img.size[0] / 2)
            return combine([(body.img, body.x0, body.y0), (img, x, bottom + y)], body.dx)
        return None

    def spacing(self, mark):
        """A spacing accent: the accent of the lowercase letters at its height"""
        if mark in BELOW:
            accent = self.accent_below(mark, False)
            plain = self.letter(BELOW[mark][0][1])
            if accent is None or plain is None:
                return None
            img, _, y = accent
            y += ink(plain)[3]
        else:
            accent = self.accent_above(mark, False)
            plain = self.letter("o")
            if accent is None or plain is None:
                return None
            img, gap = accent
            y = ink(plain)[1] - gap - img.size[1]
        space = max(1, round(img.size[0] * 0.3))
        return Glyph(img, space, y, img.size[0] + 2 * space)

    def caron_apostrophe(self, base):
        """ď ť ľ Ľ: the letter with an apostrophe right of the top of its stem"""
        body = self.body(base, False)
        apostrophe = self.letter("’") or self.letter("'")
        if body is None or apostrophe is None:
            return None
        img = crop_ink(apostrophe).img
        _, top, right, _ = ink(body)
        rows = max(1, round(body.img.size[1] * 0.3))  # the top of the stem
        box = body.img.crop((0, 0, body.img.size[0], rows)).getbbox()
        stem_right = body.x0 + (box[2] if box else body.img.size[0])
        x = stem_right + (1 if body.img.size[1] >= 10 else 0)
        g = combine([(body.img, body.x0, body.y0), (img, x, top)], body.dx)
        g.dx = max(body.dx, x + img.size[0] + max(0, body.dx - right))
        return g

    def slash(self, body):
        """Ł ł: the letter with a slanted stroke across its stem"""
        left, top, right, bottom = ink(body)
        rows = max(1, round(body.img.size[1] * 0.3))
        box = body.img.crop((0, 0, body.img.size[0], rows)).getbbox()  # the top of the stem
        stem_left, stem_right = body.x0 + box[0], body.x0 + box[2]
        stem = stem_right - stem_left
        thick = max(1, round(stem * 0.6))
        reach = max(1, round((bottom - top) * 0.15))
        cx, cy = (stem_left + stem_right) / 2, top + (bottom - top) * 0.55
        scale = 8
        w, h = 2 * reach + stem, 2 * reach + 1
        big = Image.new("L", (w * scale, h * scale), 0)
        ImageDraw.Draw(big).line((0, h * scale, w * scale, 0), fill=255, width=thick * scale)
        img = big.resize((w, h), Image.LANCZOS)
        x, y = round(cx - w / 2), round(cy - h / 2)
        return combine([(body.img, body.x0, body.y0), (img, x, y)], body.dx)

    @staticmethod
    def stroke_rows(body, column):
        """Rows of the first run of ink from the top in a column of a glyph (the thickness of a horizontal stroke)"""
        px = [body.img.getpixel((column, y)) for y in range(body.img.size[1])]
        start = next((y for y, a in enumerate(px) if a >= 128), None)
        if start is None:
            return 1
        return max(1, next((y for y in range(start, len(px)) if px[y] < 128), len(px)) - start)

    def bar(self, body):
        """Є є: С с with a bar in the middle (as thick as the top stroke, from the stem to 2/3 of the width)"""
        box = body.img.getbbox()
        thick = self.stroke_rows(body, (box[0] + box[2]) // 2)
        left = box[0] + stem_width(body.img)
        right = box[0] + round((box[2] - box[0]) * 0.7)
        if right <= left:
            return None
        y = (box[1] + box[3]) // 2 - thick // 2
        bar = Image.new("L", (right - left, thick), 255)
        return combine([(body.img, body.x0, body.y0), (bar, body.x0 + left, body.y0 + y)], body.dx)

    def upturn(self, body):
        """Ґ ґ: Г г with a stroke up at the right end of the top bar"""
        box = body.img.getbbox()
        thick = self.stroke_rows(body, box[2] - 1)  # the end of the bar (the serif)
        width = max(1, min(stem_width(body.img), thick + 1))
        height = max(2, round((box[3] - box[1]) * 0.25))
        stroke = Image.new("L", (width, height + thick), 255)
        return combine([(body.img, body.x0, body.y0), (stroke, body.x0 + box[2] - width, body.y0 + box[1] - height)],
                       body.dx)

    def long_dash(self, dash, wide):
        """— : the ink of the hyphen as wide as the ink of M, with the side bearings of the hyphen"""
        ink_dash, ink_wide = crop_ink(dash), crop_ink(wide)
        w = max(ink_dash.img.size[0] + 1, ink_wide.img.size[0])
        img = ink_dash.img.resize((w, ink_dash.img.size[1]), Image.LANCZOS)
        return Glyph(img, ink_dash.x0, ink_dash.y0, dash.dx - ink_dash.img.size[0] + w)

    def ligature(self, a, b, stem):
        """Œ œ: the two letters joined, overlapping by the stem (the ink width of I / l)"""
        overlap = crop_ink(stem).img.size[0]
        a_right = ink(a)[2]
        x_b = a_right - overlap - (ink(b)[0] - b.x0)
        return combine([(a.img, a.x0, a.y0), (b.img, x_b + b.x0, b.y0)], x_b + b.dx)

    def comma_below(self, base):
        """ș ț (and the latvian ķ ļ ņ ŗ Ģ): the letter with a comma below"""
        body = self.body(base, False)
        comma = self.letter(",")
        if body is None or comma is None:
            return None
        img = crop_ink(comma).img
        cedilla = self.accent_below("\u0327", base.isupper())
        if cedilla is not None and img.size[1] > cedilla[0].size[1] + 1:  # not larger than the cedilla
            h = cedilla[0].size[1] + 1
            img = img.resize((max(1, round(img.size[0] * h / img.size[1])), h), Image.LANCZOS)
        left, _, right, bottom = ink(body)
        x = round((left + right) / 2 - img.size[0] / 2)
        return combine([(body.img, body.x0, body.y0), (img, x, bottom + 1)], body.dx)


# ------------------------------------------------------------------------------------------------------------------
# Font sets
# ------------------------------------------------------------------------------------------------------------------

def build_style(style, args, game, built, entries_of, chars, kinds, template):
    folder, material, image = STYLES[style]
    print("Font set '%s': %d letters, %d characters -> %s" % (style, len(entries_of), len(chars), args.out))

    glyphs = {}  # (font, character) -> (image 'L' or 'RGBA', x0, top from the baseline, advance)
    metrics = {}
    origin = collections.defaultdict(lambda: collections.defaultdict(list))  # font -> source -> characters
    for name in FONTS:
        # The line height and baseline of the style's font (cod4: the CoD4 fonts, else the fonts of the game)
        target = built.read("fonts/cod4/" + name) if style == "cod4" else game.read("fonts/" + name)
        line, cap, baseline = game_font_metrics(target)
        metrics[name] = (line, baseline)
        size = max(6, int(round(cap / CAP_HEIGHT)))
        arial = ImageFont.truetype(args.arial_bold if name == "boldFont" else args.arial, size)
        symbol = ImageFont.truetype(args.symbol, size)
        emoji = ImageFont.truetype(args.emoji, max(6, int(round(size * EMOJI_SCALE))))

        sources = []
        if style == "original":
            sources.append(("game", source_glyphs(game, "fonts/" + name, "cp1252", "", line, baseline)))
            for language, code_page, skip in LANGUAGE_FONTS:
                sources.append((language, source_glyphs(built, "fonts/%s/%s" % (language, name), code_page, skip, line, baseline)))
        elif style == "cod4":
            sources.append(("cod4", source_glyphs(built, "fonts/cod4/" + name, "cp1252", "", line, baseline)))
        composer = Composer(sources)

        for ch in chars:
            kind = kinds.get(ch)
            if kind == "EMOJI":
                if not has_glyph(emoji, ch):
                    sys.exit("Segoe UI Emoji has no U+%04X" % ord(ch))
                glyphs[(name, ch)] = render_emoji(emoji, ch)
                origin[name]["emoji"].append(ch)
                continue
            g = composer.get(ch)
            if g is not None:
                glyphs[(name, ch)] = (g.img, g.x0, g.y0 - baseline, g.dx)
                origin[name][composer.source(ch)].append(ch)
            elif kind == "SYMBOL" and not has_glyph(arial, ch):
                if not has_glyph(symbol, ch):
                    sys.exit("Arial and Segoe UI Symbol have no U+%04X" % ord(ch))
                glyphs[(name, ch)] = render_glyph(symbol, ch)
                origin[name]["symbol"].append(ch)
            else:
                glyphs[(name, ch)] = render_glyph(arial, ch)
                origin[name]["arial"].append(ch)

    for name in FONTS:
        print("  %-12s line %2d: %s" % (name, metrics[name][0], ", ".join("%s %d" % (k, len(v)) for k, v in origin[name].items())))
        if args.verbose:
            for source, cs in origin[name].items():
                print("      %-9s %s" % (source, "".join(c for c in cs if ord(c) >= 0x80)))

    for width, height in ((1024, 1024), (1024, 2048), (2048, 2048)):
        pos = pack(glyphs, width, height)
        if pos is not None:
            break
    else:
        sys.exit("The glyphs do not fit into 2048x2048")
    atlas = Image.new("RGBA", (width, height), (255, 255, 255, 0))
    for k, (x, y) in pos.items():
        img = glyphs[k][0]
        if img.mode == "L":  # white letter, the image is the alpha
            atlas.paste((255, 255, 255, 255), (x, y), img)
        else:
            atlas.paste(img, (x, y))
    empty = (width - 1, height - 1)

    for name in FONTS:
        line, baseline = metrics[name]
        entries = []
        for letter, ch in entries_of:
            img, left, top, advance = glyphs[(name, ch)] if ch is not None else (None, 0, 0, 0)
            advance = max(0, min(advance, 255))
            if img is None:
                s = (empty[0] + 0.5) / width
                t = (empty[1] + 0.5) / height
                entries.append((letter, 0, -line, advance, 0, 0, s, t, s, t))
                continue
            x, y = pos[(name, ch)]
            w, h = img.size
            entries.append((letter, max(-128, min(127, left)), max(-128, min(127, baseline + top)), advance, w, h,
                            *glyph_coords(x, y, w, h, width, height)))
        entries.sort(key=lambda e: (0 if 32 <= e[0] <= 127 else 1, e[0]))
        path = "fonts/%s/%s" % (folder, name)
        write(args.out, path, build(path, material, line, pack_glyphs(entries)))

    write(args.out, "materials/" + material, rename_material(template, {"fonts/gamefonts": material, "gamefonts": image}))
    write(args.out, "images/%s.iwi" % image, make_iwi(atlas))
    print("  image %dx%d" % (width, height))
    if args.preview:
        os.makedirs(args.preview, exist_ok=True)
        atlas.save(os.path.join(args.preview, image + ".png"))


def main():
    parser = argparse.ArgumentParser(description="Builds the unified CoD2 fonts of the font styles.")
    parser.add_argument("--style", default="all", choices=["all"] + list(STYLES))
    parser.add_argument("--arial", default="C:/Windows/Fonts/arial.ttf")
    parser.add_argument("--arial-bold", default="C:/Windows/Fonts/arialbd.ttf")
    parser.add_argument("--symbol", default="C:/Windows/Fonts/seguisym.ttf")
    parser.add_argument("--emoji", default="C:/Windows/Fonts/seguiemj.ttf")
    parser.add_argument("--cod2-main", default=os.path.join(REPO, "bin", "windows", "main"), help="main folder of CoD2")
    parser.add_argument("--fonts", help="folder with fonts/<language>, fonts/cod4 and their materials and images (the "
                        "CoD2x language IWD build), default --out")
    parser.add_argument("--out", required=True, help="output folder (the root of an IWD)")
    parser.add_argument("--preview", help="also save the atlases as PNG into this folder")
    parser.add_argument("--verbose", action="store_true", help="list the characters of every source")
    args = parser.parse_args()

    game = FontFiles(main=args.cod2_main)
    built = FontFiles(folder=args.fonts or args.out)
    template = read_from_iwds(args.cod2_main, "materials/fonts/gamefonts")
    entries_of = letters()
    chars = sorted({ch for _, ch in entries_of if ch is not None})
    kinds = {chr(code): kind for code, kind in extra_chars() if kind != "EMPTY"}
    for style in (list(STYLES) if args.style == "all" else [args.style]):
        build_style(style, args, game, built, entries_of, chars, kinds, template)


if __name__ == "__main__":
    main()
