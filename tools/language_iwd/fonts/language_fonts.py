"""
Packs the fonts of a localized CoD2 version (russian, polish, czech, asian, ...) into the CoD2x language font files.

The game loads the fonts of a language from fonts/<language>/<font> (RegisterFontHack). In the localized versions these
fonts use the material "fonts/gamefonts", and the localized IWD replaces the image images/gamefonts.iwi with the one
that has the letters of the language. Two languages can therefore not be installed together.
This script renames the material and image of the language to fonts/gamefonts_<language> / gamefonts_<language>, so
the fonts of all languages can be in one folder next to the fonts of the game - the font sets the unified fonts are made
of (unicode_fonts.py, language/build_language_iwd.py).

Input (--src, a localized IWD or its extracted folder, e.g. localized_russian_iw00.iwd; the build uses the original
files in tools/language_iwd/sources/<language>):
  fonts/<language>/{smallFont,normalFont,bigFont,extraBigFont,boldFont,consoleFont}
                                       (--fonts-path: another folder, e.g. "fonts" of a version that replaced
                                       the western fonts of the english version)
  images/<image>.iwi                   the image of each material the fonts use (gamefonts.iwi), --image: a file
  materials/fonts/<material>           optional, the template from the game is used if missing

Output (--out):
  fonts/<language>/<font>
  materials/fonts/<material>_<language>
  images/<image>_<language>.iwi

Usage:
  python fonts/language_fonts.py --language russian --src sources/russian --out out
  python fonts/language_fonts.py --language czech --src sources/czech --fonts-path fonts --out out
  python fonts/language_fonts.py --language polish --src sources/polish --image sources/polish/images/gamefonts_pc_loc.iwi --material-template fonts/gamefonts --out out
"""

import argparse
import os
import struct
import sys
import zipfile

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))  # the CoD2x repository (bin/windows/main, src/embedded, tools/7zip)

from fontfile import (FONTS, GLYPH_SIZE, build, font_height, font_material, glyph_table, is_iwi, material_image,
                      read_from_iwds, rename_material, write)


class Source:
    """Files of a folder or an IWD. Some IWDs have entries with a different name in the central directory and in the
    local header (e.g. "fonts^bigFont" / "fonts/bigFont"), the name of the local header is used, like the game. The
    first entry of a name wins; a file is decompressed when it is read."""

    def __init__(self, path):
        self.folder = path if os.path.isdir(path) else None
        self.iwd = None
        self.files = {}  # lowercase name -> ZipInfo
        if self.folder is None:
            self.iwd = zipfile.ZipFile(path)
            for info in self.iwd.infolist():
                if info.file_size == 0:
                    continue
                self.iwd.fp.seek(info.header_offset)
                header = self.iwd.fp.read(30)
                name_len = struct.unpack_from("<H", header, 26)[0]
                info.orig_filename = self.iwd.fp.read(name_len).decode("cp437")
                name = info.orig_filename.replace("\\", "/").lower()
                self.files.setdefault(name, info)

    def read(self, path):
        """File content, or None if it does not exist."""
        if self.folder is not None:
            full = os.path.join(self.folder, path)
            if not os.path.exists(full):
                return None
            with open(full, "rb") as f:
                return f.read()
        info = self.files.get(path.lower())
        return None if info is None else self.iwd.read(info)


def convert_font(data, path, material):
    """Returns the font with the new name and material."""
    glyphs = glyph_table(data, path)
    for i in range(len(glyphs) // GLYPH_SIZE):
        s0, t0, s1, t1 = struct.unpack_from("<ffff", glyphs, i * GLYPH_SIZE + 8)
        if not (0 <= s0 <= s1 <= 1 and 0 <= t0 <= t1 <= 1):
            sys.exit("Font %s has a glyph outside of the image" % path)
    return build(path, material, font_height(data), glyphs)


def main():
    root = REPO
    parser = argparse.ArgumentParser(description="Packs the fonts of a localized CoD2 version.")
    parser.add_argument("--language", required=True, help="language name (russian, polish, czech, korean, ...)")
    parser.add_argument("--src", required=True, help="localized IWD or its extracted folder")
    parser.add_argument("--fonts-path", help="folder of the fonts in the source (default fonts/<language>)")
    parser.add_argument("--image", help="the font image file, if it is not in the source")
    parser.add_argument("--material-template", help="material of the game used when the material of the fonts is not in "
                        "the source (e.g. fonts/gamefonts)")
    parser.add_argument("--cod2-main", default=os.path.join(root, "bin", "windows", "main"), help="main folder of CoD2")
    parser.add_argument("--out", required=True, help="output folder (the root of an IWD)")
    args = parser.parse_args()
    lang = args.language.lower()
    src = Source(args.src)
    fonts_path = (args.fonts_path or "fonts/" + lang).strip("/")

    print("Fonts of '%s' -> %s" % (lang, args.out))

    materials = {}  # original material name -> new material name
    for name in FONTS:
        data = src.read(fonts_path + "/" + name)
        if data is None:
            sys.exit("Font %s/%s not found in %s" % (fonts_path, name, args.src))
        material = font_material(data)
        materials.setdefault(material, material + "_" + lang)
        path = "fonts/%s/%s" % (lang, name)
        write(args.out, path, convert_font(data, path, materials[material]))

    for material, new_material in materials.items():
        data = src.read("materials/" + material)
        template = material
        if data is None and args.material_template:
            # The material is not in the source and not in the game (the polish fonts use fonts/gamefonts_pc_loc)
            template = args.material_template
            data = read_from_iwds(args.cod2_main, "materials/" + template)
        elif data is None:
            data = read_from_iwds(args.cod2_main, "materials/" + material)

        image = material_image(data)
        new_image = image + "_" + lang
        write(args.out, "materials/" + new_material, rename_material(data, {template: new_material, image: new_image}))

        if args.image:
            with open(args.image, "rb") as f:
                iwi = f.read()
        else:
            iwi = src.read("images/%s.iwi" % image)
            if iwi is None:
                sys.exit("images/%s.iwi not found in %s" % (image, args.src))
        if not is_iwi(iwi, 5):
            sys.exit("images/%s.iwi is not a CoD2 IWI (version 5)" % image)
        write(args.out, "images/%s.iwi" % new_image, iwi)


if __name__ == "__main__":
    main()
