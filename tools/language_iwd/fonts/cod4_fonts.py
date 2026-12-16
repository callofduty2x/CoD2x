"""
Converts the CoD4 fonts into a CoD2 font set "cod4" (cl_fontStyle "cod4").

CoD4 and CoD2 use the same font file format (fontfile.py). The CoD4 font image is DXT5 512x1024 like the CoD2 one, its IWI header differs only in the
version (6 -> 5) and the usage flags.

Input:
  --src (tools/language_iwd/sources/cod4)
                   fonts/{smallFont,normalFont,bigFont,extraBigFont,boldFont,consoleFont}
                                             raw/english/fonts of the CoD4 mod tools
                   images/gamefonts_pc.iwi   main/localized_english_iw00.iwd of CoD4
  CoD2 game        main/iw_13.iwd  materials/fonts/gamefonts  (template of the material)

Output (the set the unified fonts of the style "cod4" are made of, unicode_fonts.py; language/build_language_iwd.py):
  fonts/cod4/<font>
  materials/fonts/gamefonts_cod4
  images/gamefonts_cod4.iwi

The CoD4 fonts have the ASCII and Latin-1 characters (0x20 - 0x7e, 0xa1 - 0xff), not the cp1252 characters
0x80 - 0x9f (euro, S/Z with caron, oe, quotes, ...).

Usage:
  python fonts/cod4_fonts.py --out out [--src <folder>] [--cod2-main bin/windows/main]
"""

import argparse
import os
import sys

from fontfile import FONTS, is_iwi, read_from_iwds, rename_font, rename_material, write  # read_from_iwds: the CoD2 material

REPO = os.environ.get("COD2X_REPO", os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")))  # the CoD2x repository (bin/windows/main, src/embedded, tools/7zip)

SET_NAME = "cod4"
MATERIAL = "fonts/gamefonts_" + SET_NAME     # material name, also the path materials/<name>
IMAGE = "gamefonts_" + SET_NAME              # image name, the path images/<name>.iwi


def convert_image(data):
    """CoD4 IWI (version 6) to CoD2 IWI (version 5): the same header layout, other version and usage flags."""
    if not is_iwi(data, 6):
        sys.exit("gamefonts_pc.iwi is not a CoD4 IWI (version 6)")
    image = bytearray(data)
    image[3] = 5        # version
    image[5] = 0x01     # usage flags of the CoD2 font image
    return bytes(image)


def main():
    root = REPO
    parser = argparse.ArgumentParser(description="Converts the CoD4 fonts into the CoD2 font set 'cod4'.")
    parser.add_argument("--src", default=os.path.join(root, "tools", "language_iwd", "sources", "cod4"),
                        help="folder with the CoD4 files fonts/<font> and images/gamefonts_pc.iwi")
    parser.add_argument("--cod2-main", default=os.path.join(root, "bin", "windows", "main"), help="main folder of CoD2")
    parser.add_argument("--out", required=True, help="output folder (the root of an IWD)")
    args = parser.parse_args()

    print("Font set '%s' -> %s" % (SET_NAME, args.out))

    for name in FONTS:
        path = "fonts/%s/%s" % (SET_NAME, name)
        with open(os.path.join(args.src, "fonts", name), "rb") as f:
            write(args.out, path, rename_font(f.read(), path, MATERIAL))

    template = read_from_iwds(args.cod2_main, "materials/fonts/gamefonts")
    write(args.out, "materials/" + MATERIAL, rename_material(template, {"fonts/gamefonts": MATERIAL, "gamefonts": IMAGE}))

    with open(os.path.join(args.src, "images", "gamefonts_pc.iwi"), "rb") as f:
        write(args.out, "images/%s.iwi" % IMAGE, convert_image(f.read()))


if __name__ == "__main__":
    main()
