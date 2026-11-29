"""
The CoD2 font files, font materials and font images, shared by the scripts of this folder.

Font file (CoD2 and CoD4 use the same format):
  header   int32 name offset, int32 pixel height (line), int32 glyph count, int32 material offset
  glyphs   24 bytes per glyph: uint16 letter (the byte of the code page), int8 x0, int8 y0 (top of the glyph from the
           text position), uint8 dx (advance), uint8 width, uint8 height, pad, float s0 t0 s1 t1 (in the image)
  strings  the font name ("fonts/<folder>/<font>") and the material name, zero terminated
Material: a header (0x00 - 0x4f) with the offsets of its strings that follow it: "2d" (technique set), the name
("fonts/gamefonts"), the image ("gamefonts") and "colorMap" (sampler).
Image: IWI version 5, DXT5 (white, the alpha is the glyph), full mip chain stored from the smallest level, like
images/gamefonts.iwi of the game.
"""

import io
import math
import os
import struct
import sys
import zipfile

from PIL import Image

FONTS = ["smallFont", "normalFont", "bigFont", "extraBigFont", "boldFont", "consoleFont"]

GLYPH_SIZE = 24
HEADER_SIZE = 16


# ------------------------------------------------------------------------------------------------------------------
# Files
# ------------------------------------------------------------------------------------------------------------------

def write(out_dir, path, data):
    full = os.path.join(out_dir, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as f:
        f.write(data)
    print("  %-40s %7d bytes" % (path, len(data)))


_iwd_indexes = {}  # main folder -> {lowercase path: (IWD path, ZipInfo)}


def _iwd_index(main_dir):
    """{lowercase path: (IWD path, ZipInfo)} of the IWDs of a main folder, the last IWD in the alphabetical order wins
    (like the game), in one IWD the last entry of a name"""
    index = _iwd_indexes.get(main_dir)
    if index is None:
        index = {}
        for name in sorted(os.listdir(main_dir), key=str.lower):
            if not name.lower().endswith(".iwd"):
                continue
            path = os.path.join(main_dir, name)
            with zipfile.ZipFile(path) as iwd:
                for info in iwd.infolist():
                    index[info.filename.lower()] = (path, info)
        _iwd_indexes[main_dir] = index
    return index


def read_from_iwds(main_dir, path):
    """Reads a file from the IWDs of a main folder, the last IWD in the alphabetical order wins (like the game)."""
    found = _iwd_index(main_dir).get(path.lower())
    if found is None:
        sys.exit("File %s not found in the IWDs of %s" % (path, main_dir))
    with zipfile.ZipFile(found[0]) as iwd:
        return iwd.read(found[1])


def read_cstring(data, offset):
    return data[offset:data.index(b"\0", offset)].decode("latin-1")


# ------------------------------------------------------------------------------------------------------------------
# Fonts
# ------------------------------------------------------------------------------------------------------------------

def header(data):
    """(name offset, height, glyph count, material offset) of a font file"""
    return struct.unpack_from("<iiii", data, 0)


def font_height(data):
    return header(data)[1]


def font_name(data):
    return read_cstring(data, header(data)[0])


def font_material(data):
    """Name of the material of a font file"""
    return read_cstring(data, header(data)[3])


def glyph_table(data, path):
    """The glyphs of a font file as they are stored (count * GLYPH_SIZE bytes)"""
    count = header(data)[2]
    glyphs = data[HEADER_SIZE:HEADER_SIZE + count * GLYPH_SIZE]
    if len(glyphs) != count * GLYPH_SIZE:
        sys.exit("Font %s is truncated" % path)
    return glyphs


def read_glyphs(data):
    """[[letter, x0, y0, dx, w, h, s0, t0, s1, t1]]"""
    count = header(data)[2]
    glyphs = []
    for i in range(count):
        letter, x0, y0, dx, w, h, _ = struct.unpack_from("<HbbBBBB", data, HEADER_SIZE + i * GLYPH_SIZE)
        s0, t0, s1, t1 = struct.unpack_from("<ffff", data, HEADER_SIZE + i * GLYPH_SIZE + 8)
        glyphs.append([letter, x0, y0, dx, w, h, s0, t0, s1, t1])
    return glyphs


def pack_glyphs(glyphs):
    """The stored glyphs of [(letter, x0, y0, dx, w, h, s0, t0, s1, t1)]"""
    return b"".join(struct.pack("<HbbBBBBffff", *g[:6], 0, *g[6:]) for g in glyphs)


def glyph_order(g):
    """Sort key of the glyphs in the order of the fonts of the game: 32 - 127, 1 - 31, 128 - 255. The game indexes the
    ASCII glyphs directly (index = letter - 32)."""
    letter = g[0]
    return (0 if 32 <= letter <= 127 else 1 if letter < 32 else 2), letter


def build(name, material, height, glyphs):
    """Font file of its name (the path "fonts/<folder>/<font>"), material, height and stored glyphs"""
    name = name.encode("latin-1") + b"\0"
    name_offset = HEADER_SIZE + len(glyphs)
    material_offset = name_offset + len(name)
    return (struct.pack("<iiii", name_offset, height, len(glyphs) // GLYPH_SIZE, material_offset) + glyphs + name +
            material.encode("latin-1") + b"\0")


def rename_font(data, name, material):
    """The font with a new name and material"""
    return build(name, material, font_height(data), glyph_table(data, name))


def replace_glyphs(data, glyphs):
    """The font file with the glyphs (read_glyphs, new ones may be added, sorted by glyph_order), the same name and
    material"""
    return build(font_name(data), font_material(data), font_height(data), pack_glyphs(sorted(glyphs, key=glyph_order)))


def glyph_coords(x, y, w, h, W, H):
    """s0, t0, s1, t1 of the glyph at x y (w x h pixels) of a font image W x H. Like in the fonts of the game the
    coordinates are half a pixel inside (x + 0.5): the game draws a glyph pixel by pixel and reads the image at the
    centers of its pixels. Without the half pixel every pixel is a mix of two pixels of the image (blurred, moved)."""
    return (x + 0.5) / W, (y + 0.5) / H, (x + 0.5 + w) / W, (y + 0.5 + h) / H


def glyph_position(g, W, H):
    """x, y of a glyph (read_glyphs) in its font image W x H: the coordinates without the half pixel of glyph_coords
    (rounding them would move some glyphs by a pixel)"""
    return int(math.floor(g[6] * W + 0.001)), int(math.floor(g[7] * H + 0.001))


def glyph_image(atlas, g):
    """The alpha of a glyph (read_glyphs) in the font image"""
    x, y = glyph_position(g, *atlas.size)
    return atlas.crop((x, y, x + g[4], y + g[5])).split()[3]


# ------------------------------------------------------------------------------------------------------------------
# Materials
# ------------------------------------------------------------------------------------------------------------------

def material_strings(data):
    """Strings that follow the header of a material and their offsets (the header ends at the first string)."""
    start = min(struct.unpack_from("<I", data, 0)[0], 0x50)
    strings, offsets, offset = [], [], start
    for s in data[start:].split(b"\0")[:-1]:
        strings.append(s.decode("latin-1"))
        offsets.append(offset)
        offset += len(s) + 1
    return start, strings, offsets


def material_image(data):
    """Name of the image of a font material ("2d" technique set, name, image, "colorMap")."""
    _, strings, _ = material_strings(data)
    for s in strings:
        if s not in ("2d", "colorMap") and not s.startswith("fonts/"):
            return s
    sys.exit("Image of the material not found")


def rename_material(data, names):
    """Material with the strings renamed by the dictionary names, the string offsets in the header are remapped."""
    start, strings, offsets = material_strings(data)
    new_strings = [names.get(s, s) for s in strings]

    remap, offset = {}, start
    for old, s in zip(offsets, new_strings):
        remap[old] = offset
        offset += len(s) + 1

    header = bytearray(data[:start])
    for i in range(0, start, 4):
        value = struct.unpack_from("<I", header, i)[0]
        if value in remap:
            struct.pack_into("<I", header, i, remap[value])

    return bytes(header) + b"".join(s.encode("latin-1") + b"\0" for s in new_strings)


# ------------------------------------------------------------------------------------------------------------------
# Images
# ------------------------------------------------------------------------------------------------------------------

IWI_DXT5 = 0x0D


def is_iwi(data, version, format=None):
    """An IWI of the version (5 CoD2, 6 CoD4) and image format"""
    return data[:3] == b"IWi" and data[3] == version and (format is None or data[4] == format)


def read_iwi(data):
    """Level 0 of a DXT5 IWI (the last data, the mips are stored from the smallest) as an RGBA image"""
    if not is_iwi(data, 5, IWI_DXT5):
        sys.exit("Not a CoD2 DXT5 IWI")
    w, h = struct.unpack_from("<HH", data, 6)
    size = w * h
    dds = bytearray(b"DDS " + struct.pack("<I", 124))
    dds += struct.pack("<IIIIII", 0x81007, h, w, size, 0, 1) + b"\0" * 44
    dds += struct.pack("<II4sIIIII", 32, 4, b"DXT5", 0, 0, 0, 0, 0)
    dds += struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)
    return Image.open(io.BytesIO(bytes(dds) + data[len(data) - size:] + b"\0" * 64)).convert("RGBA")


def dxt5_alpha_block(alpha):
    """DXT5 block of 16 alpha values (white color)"""
    a0, a1 = max(alpha), min(alpha)
    if a0 == a1:
        indices = [0] * 16
    else:
        # 8 values: a0, a1, then 6 interpolated
        levels = [a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
        indices = [min(range(8), key=lambda j: abs(levels[j] - a)) for a in alpha]
    bits = 0
    for i, idx in enumerate(indices):
        bits |= idx << (3 * i)
    return bytes([a0, a1]) + bits.to_bytes(6, "little") + struct.pack("<HHI", 0xFFFF, 0xFFFF, 0)


def rgb565(c):
    return ((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3)


def dxt_color_block(pixels):
    """DXT color block of 16 (r, g, b, a) pixels: white if every visible pixel is white (the letters), else the
    darkest and the brightest visible pixel as the end points (emoji)"""
    visible = [p for p in pixels if p[3] > 0]
    if all(min(p[:3]) >= 248 for p in visible):
        return struct.pack("<HHI", 0xFFFF, 0xFFFF, 0)
    lum = lambda p: 2 * p[0] + 5 * p[1] + p[2]
    hi, lo = max(visible, key=lum), min(visible, key=lum)
    c0, c1 = rgb565(hi), rgb565(lo)
    if c0 == c1:
        return struct.pack("<HHI", c0, c1, 0)
    if c0 < c1:
        c0, c1 = c1, c0
    expand = lambda c: (((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)
    e0, e1 = expand(c0), expand(c1)
    palette = [e0, e1, tuple((2 * a + b) // 3 for a, b in zip(e0, e1)), tuple((a + 2 * b) // 3 for a, b in zip(e0, e1))]
    bits = 0
    for i, p in enumerate(pixels):
        idx = min(range(4), key=lambda j: sum((palette[j][k] - p[k]) ** 2 for k in range(3))) if p[3] else 0
        bits |= idx << (2 * i)
    return struct.pack("<HHI", c0, c1, bits)


def dxt5(img):
    """DXT5 data of an 'L' image used as alpha (white color), or of an 'RGBA' image"""
    w, h = img.size
    bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
    px = img.load()
    rgba = img.mode == "RGBA"
    out = bytearray()
    for by in range(bh):
        for bx in range(bw):
            block = []
            for y in range(4):
                for x in range(4):
                    sx, sy = min(bx * 4 + x, w - 1), min(by * 4 + y, h - 1)
                    block.append(px[sx, sy])
            if not rgba:
                out += dxt5_alpha_block(block)
                continue
            out += dxt5_alpha_block([p[3] for p in block])[:8] + dxt_color_block(block)
    return bytes(out)


def make_iwi(img):
    """IWI version 5, DXT5, usage 0x01, full mip chain (smallest first) like images/gamefonts.iwi"""
    levels = [img]
    while levels[-1].size != (1, 1):
        w, h = levels[-1].size
        if levels[-1].mode == "RGBA":  # premultiplied, so the transparent pixels do not darken the edges
            levels.append(levels[-1].convert("RGBa").resize((max(1, w // 2), max(1, h // 2)), Image.BOX).convert("RGBA"))
        else:
            levels.append(levels[-1].resize((max(1, w // 2), max(1, h // 2)), Image.BOX))
    data = [dxt5(level) for level in levels]
    header_size = 28
    total = header_size + sum(len(d) for d in data)
    sizes = [total]
    for d in data[:3]:
        sizes.append(sizes[-1] - len(d))
    header = b"IWi" + bytes([5, IWI_DXT5, 0x01]) + struct.pack("<HHH", img.size[0], img.size[1], 1) + struct.pack("<4I", *sizes)
    return header + b"".join(reversed(data))
