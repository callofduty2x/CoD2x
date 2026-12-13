"""
Screenshots for the preview of Options - Interface - Teammates (src/mss32/ownerdraw_teammates_preview.cpp), taken in the
debug game with the test mod tests/mods/test_teammates_preview (tests/testlib.py, tools/game_pipe.py).

The scene: mp_toujane, an allied (british) bot half behind the corner of a house, you are a spectator (cg_*Spectator).
No fog and no effects of the map (r_fog 0, fx_enable 0).
  1. Starts the game windowed at 800x600 with the default look (no filmtweaks, default gamma, cg_fov 80)
  2. Places the bot (BOT) and the camera (CAMERA, setviewpos) once
  3. Stops the game time (timescale 0.001) and takes the screenshots right one after the other (under 1 s): no x-ray,
     outline, outline with the visible parts, glow, glow with the visible parts - each x-ray in the grays SAMPLES, in
     CHECK_COLORS (must match the patch made from the grays) and in the first gray again (the bot did not move);
     reads the head point (headpoint)
  4. Takes a screenshot with the head info to compare with the preview
  5. Cuts the picture (400x300 pixels with the bot in the middle, scaled to 320x240 = units of the 640x480
     screen of the game) and writes
       src/embedded/iw_CoD2x_02/ui_mp/cod2x_teammates_preview.bmp    the picture, under it the patches: a column per variant, a row per gray
       src/mss32/ownerdraw_teammates_preview_scene.h                 the measured places (patches, wall, head point, distance)
  6. Quits the game, restores the profile config

Then repack the CoD2x IWD (mingw32-make zip_iwd IWD_NUM=02) and build. Needs a debug build (the pipe, debug_screenshot and
headpoint) and Pillow.

--measure (when the scene changes) finds BOT and EDGE and prints them: the edge of the wall on a screenshot without the
bot, the bot moved sideways until the edge goes through its head point (drawing_headPoint), the edge measured again where
the wall cuts the bot off, then the bot moved away from the wall until VISIBLE_PART of it is seen.

Usage (64-bit Python, from the repo root):
  python tests/test_teammates_preview.py [--out DIR] [--keep] [--measure]
Exit code 0 = written, 1 = a check failed (nothing written), 2 = the game crashed.
"""

import argparse
import math
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request, wait_log  # noqa: E402

from PIL import Image, ImageChops, ImageStat  # noqa: E402

ROOT = testlib.ROOT
PICTURE = os.path.join(ROOT, "src", "embedded", "iw_CoD2x_02", "ui_mp", "cod2x_teammates_preview.bmp")
HEADER = os.path.join(ROOT, "src", "mss32", "ownerdraw_teammates_preview_scene.h")

# The camera: setviewpos of the spectator
CAMERA = (361.0, 1440.0, 57.0, 136.0)
# The bot: behind the corner of the house with VISIBLE_PART of it seen, placed on the ground under this point (--measure)
BOT = (161.97, 1625.94, 75.0, 136.0)
# The edge of the wall: the first column of the screenshot of the left side of the house, the wall is right of it (--measure)
EDGE = 397
WALL_LEFT = False

# --measure: the edge is searched in these columns and rows of the screenshot (over the bush at its bottom), the search of
# the bot starts at MEASURE_BOT and moves it along the right side of the camera
MEASURE_BOT = (163.0, 1627.0, 75.0, 136.0)
EDGE_COLUMNS = (370, 430)
EDGE_ROWS = (20, 380)
VISIBLE_PART = 0.75     # the part of the bot seen, the rest is behind the wall

SCREEN_W, SCREEN_H = 800, 600
PIXELS = SCREEN_W / 640.0               # pixels of the screenshot per unit of the 640x480 screen
CROP_W, CROP_H = 400, 300               # pixels of the screenshot -> 320x240 units
POINT_Y = 100                           # the head point in the picture (units from the top): the head info over it, the body with its glow under it
MAX_PATCH_W = 80                        # 4 patches side by side under the 320 wide picture
VARIANTS = ("outline", "outline_visible", "glow", "glow_visible")    # the order of the patches
# The x-ray of a variant is taken in these grays (cg_xrayColorAllies "v v v"). Every step of the x-ray works per channel
# (xray.cpp: the glow clipped per channel at 1 - its denser middle is lighter - and the core added on top), so a channel of
# the x-ray in any color is the one of the grays around its value, interpolated (the preview does the same)
SAMPLES = (0.0, 0.25, 0.5, 0.75, 1.0)
CHECK_COLORS = ((0.5, 0.5, 1.0), (0.2, 1.0, 0.4), (1.0, 0.85, 0.1))     # taken too, must match the interpolated patch
MAX_ERROR = 3.0                         # mean difference (0 - 255) of a patch made from the grays and the real one
MAX_CAPTURE_TIME = 5.0                  # seconds of all screenshots of the x-ray: the game time still goes on (see capture)
MAX_MOVED = 20                          # pixels of a patch that may change (by more than 16) between the first gray and the same
                                        # gray taken again at the end (the bot did not move)
# The x-ray of a variant (cg_xraySpectator, cg_xrayVisibleSpectator)
VARIANT_CVARS = {"outline": (1, 0), "outline_visible": (1, 1), "glow": (2, 0), "glow_visible": (2, 1)}

# The default look: settings that change the screenshots
SETTINGS = [
    "r_filmTweakEnable 0", "reset r_gamma", "cg_fov 80", "r_fog 0", "fx_enable 0", "cg_drawGun 0", "cg_drawCrosshair 0", "cg_drawCrosshairNames 0",
    "cg_draw2D 0", "cg_xraySpectator 0", "cg_xrayVisibleSpectator 0", "cg_xrayCenterFadeRadius 0", "reset cg_xrayOutlineWidth",
    "reset cg_xrayGlowIntensity", "reset cg_xrayGlowCoreIntensity", "reset cg_xrayColorAllies", "reset cg_teamColorCustom",
    "cg_headNationIconSpectator 0", "cg_headNameSpectator 0", "cg_headWeaponIconSpectator 0", "cg_headWeaponNameSpectator 0",
    "cg_headIconScale 1", "cg_headOffset 0",
]

moves = 0


def shot(pipe, out_dir, name, *commands, settle=1.0):
    """Runs the commands, takes a screenshot into out_dir/name.png and returns it."""
    for command in commands:
        request(pipe, command)
    testlib.screenshot(pipe, out_dir, name, settle)
    image = Image.open(os.path.join(out_dir, name + ".png")).convert("RGB")
    if image.size != (SCREEN_W, SCREEN_H):
        raise RuntimeError("screenshot %s is %dx%d, not %dx%d" % (name, image.size[0], image.size[1], SCREEN_W, SCREEN_H))
    return image


def capture(pipe, out_dir, name, *commands):
    """Runs the commands and saves the next frame as out_dir/name.bmp as fast as possible (no settle, the result polled
    every 10 ms), returns the path - read it later. The commands and debug_screenshot run at the start of the same frame."""
    for command in commands:
        request(pipe, command)
    relative = os.path.relpath(os.path.join(out_dir, name + ".bmp"), testlib.GAME_DIR).replace("\\", "/")
    request(pipe, "debug_screenshot " + relative)
    if not testlib.game_pipe.wait_log(pipe, r"debug_screenshot: (wrote|failed) " + re.escape(relative), 5, 0.01, 50):
        raise RuntimeError("timeout waiting for the screenshot " + name)
    return os.path.join(testlib.GAME_DIR, relative)


def load(path):
    """A screenshot of capture as RGB, saved as PNG next to it."""
    image = Image.open(path).convert("RGB")
    if image.size != (SCREEN_W, SCREEN_H):
        raise RuntimeError("screenshot %s is %dx%d, not %dx%d" % (path, image.size[0], image.size[1], SCREEN_W, SCREEN_H))
    image.save(path[:-4] + ".png")
    os.remove(path)
    return image


def move_bot(pipe, x, y, z, yaw):
    """Moves the bot and waits until it stands there."""
    global moves
    moves += 1
    request(pipe, "set scr_test_bot_x %.3f" % x)
    request(pipe, "set scr_test_bot_y %.3f" % y)
    request(pipe, "set scr_test_bot_z %.3f" % z)
    request(pipe, "set scr_test_bot_yaw %.3f" % yaw)
    request(pipe, "set scr_test_bot_move %d" % moves)
    wait_log(pipe, r"BOT MOVED %d " % moves, 10)
    time.sleep(2.0)     # the bot lands and stands still


def head_point(pipe, bot_name):
    """The head info point of the bot in pixels of the screenshot and its distance in front of the camera."""
    for line in request(pipe, "headpoint " + bot_name):
        m = re.search(r"screen ([-\d.]+) ([-\d.]+) depth ([-\d.]+)", line)
        if m:
            return (320 + float(m.group(1))) * PIXELS, (240 + float(m.group(2))) * PIXELS, float(m.group(3))
    raise RuntimeError("no head point of %s" % bot_name)


def find_edge(image, x0, x1, y0, y1):
    """The first column of the wall: the column where most rows have a step of the brightness (the edge is a vertical
    line, the other steps of the picture are not). Returns it and the parts of the rows of it and of the next best."""
    pixels = image.convert("L").load()
    parts = []
    for x in range(x0, x1):
        steps = sum(1 for y in range(y0, y1) if abs(pixels[x, y] - pixels[x - 1, y]) > 8)
        parts.append((steps / float(y1 - y0), x))
    parts.sort(reverse=True)
    return parts[0][1], parts[0][0], parts[1][0]


def occlusion_edge(empty, image, x0, x1):
    """The edge of the wall from the bot: in every row the column next to the wall where the bot is seen (the screenshot
    differs from the one without it) - where the wall cuts the bot off, the same column in many rows. Like find_edge, the
    edge is the first column right of it: the first one of the bot (wall left) or of the wall (wall right). Returns the
    most common one and the part of the rows of the bot that have it."""
    diff = ImageChops.difference(empty, image).convert("L").load()
    columns = range(x0, x1) if WALL_LEFT else range(x1 - 1, x0 - 1, -1)
    counts = {}
    rows = 0
    for y in range(SCREEN_H):
        first = next((x for x in columns if diff[x, y] > 12), None)
        if first is not None:
            first = first if WALL_LEFT else first + 1
            rows += 1
            counts[first] = counts.get(first, 0) + 1
    if not counts:
        return None, 0.0
    edge = max(counts, key=counts.get)
    return edge, counts[edge] / float(rows)


def bot_mask(empty, image):
    """The pixels of the bot: where the screenshot differs from the one without it."""
    return ImageChops.difference(empty, image).convert("L").point(lambda v: 255 if v > 12 else 0)


def interpolate(samples, color):
    """The patch in the color (r, g, b 0 - 1) from the patches in the grays SAMPLES, per channel like the preview."""
    steps = len(SAMPLES) - 1
    channels = []
    for c in range(3):
        i = min(int(color[c] * steps), steps - 1)
        t = color[c] * steps - i
        a = samples[i].split()[c]
        b = samples[i + 1].split()[c]
        channels.append(Image.blend(a, b, t))
    return Image.merge("RGB", channels)


def moved_pixels(a, b):
    """Pixels that differ by more than 16 (0 - 255) between two images: the bot moved."""
    return ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 16 else 0).histogram()[255]


def write_header(patch, wall_x, point_x, point_y, depth):
    with open(HEADER, "w", newline="\r\n") as f:
        f.write("""#ifndef OWNERDRAW_TEAMMATES_PREVIEW_SCENE_H
#define OWNERDRAW_TEAMMATES_PREVIEW_SCENE_H

// Generated by tests/test_teammates_preview.py - the scene of ui_mp/cod2x_teammates_preview.bmp, measured in the game.
// Units of the picture (320x240, 1 = 1 unit of the 640x480 screen of the game).

// The x-ray patches under the picture: their place in the picture and size. A column per variant, a row per gray
// (TEAMMATES_SAMPLES grays, cg_xrayColorAllies "v v v" with v evenly from 0 to 1)
#define TEAMMATES_PATCH_X       %d
#define TEAMMATES_PATCH_Y       %d
#define TEAMMATES_PATCH_WIDTH   %d
#define TEAMMATES_PATCH_HEIGHT  %d
#define TEAMMATES_SAMPLES       %d

// The edge of the wall: the wall is left of this column (TEAMMATES_WALL_LEFT 1) or from it to the right side of the picture
#define TEAMMATES_WALL_X        %d
#define TEAMMATES_WALL_LEFT     %d

// The head info point (j_head + 10 world units, cg_headOffset 0)
#define TEAMMATES_POINT_X       %.2ff
#define TEAMMATES_POINT_Y       %.2ff

// Distance of the head in front of the camera (world units), at cg_fov 80
#define TEAMMATES_DEPTH         %.1ff

#endif
""" % (patch[0], patch[1], patch[2] - patch[0], patch[3] - patch[1], len(SAMPLES), wall_x, 1 if WALL_LEFT else 0, point_x, point_y, depth))


def measure(pipe, out_dir, bot_name):
    """--measure: finds the place of the bot (VISIBLE_PART of it seen) and the edge of the wall, prints BOT and EDGE."""
    BOT = MEASURE_BOT     # the search starts here
    yaw = math.radians(CAMERA[3])
    forward = (math.cos(yaw), math.sin(yaw))
    right = (math.sin(yaw), -math.cos(yaw))

    # The wall without the bot: the bot behind the camera. Above the ground: below it the bottom of the wall goes to the right
    print("--- the edge of the wall", flush=True)
    move_bot(pipe, CAMERA[0] - forward[0] * 80, CAMERA[1] - forward[1] * 80, BOT[2], BOT[3])
    empty = shot(pipe, out_dir, "00_empty", "setviewpos %g %g %g %g" % CAMERA)
    edge, part, second = find_edge(empty, EDGE_COLUMNS[0], EDGE_COLUMNS[1], EDGE_ROWS[0], EDGE_ROWS[1])
    print("    first guess: x %d px (a step in %d %% of the rows, the next column %d %%)" % (edge, part * 100, second * 100), flush=True)

    def place_bot(edge):
        """The bot sideways until its head point is on the edge. The server snaps the origin to whole world units
        (about 1.6 px here), so the best place is kept. Returns the error in pixels and the offset (units to the right)."""
        offset = 0.0
        best = None     # (error, offset)
        for attempt in range(6):
            move_bot(pipe, BOT[0] + right[0] * offset, BOT[1] + right[1] * offset, BOT[2], BOT[3])
            x, y, depth = head_point(pipe, bot_name)
            error = edge - x
            print("    offset %.2f units: head point at %.2f, %.2f px, edge %d px, error %.2f px, depth %.1f" % (offset, x, y, edge, error, depth), flush=True)
            if best is None or abs(error) < abs(best[0]):
                best = (error, offset)
            if abs(error) < 0.5:
                break
            pixels_per_unit = PIXELS * 320.0 / (depth * math.tan(math.radians(40)))    # horizontal fov 80
            offset += error / pixels_per_unit
        if best[1] != offset:
            move_bot(pipe, BOT[0] + right[0] * best[1], BOT[1] + right[1] * best[1], BOT[2], BOT[3])
        return best

    # The bot on the guess, then the real edge from where the wall cuts the bot off (the brightness of the edge can
    # have a weak step - a dark post in front of a dark room), again until it does not move
    print("--- the bot on the edge", flush=True)
    for attempt in range(3):
        error, edge_offset = place_bot(edge)
        seen = shot(pipe, out_dir, "00_bot_%d" % attempt)
        measured, part = occlusion_edge(empty, seen, EDGE_COLUMNS[0] - 40, EDGE_COLUMNS[1] + 80)
        print("    the wall cuts the bot off at x %s px (%d %% of its rows)" % (measured, part * 100), flush=True)
        if measured is None or part < 0.4 or measured == edge:
            break
        edge = measured
    check(measured == edge and part >= 0.4, "edge of the wall at x %s px (the bot is cut off there in %d %% of its rows)" % (measured, part * 100))
    check(abs(error) < 1.0, "the edge of the wall goes through the head point (error %.2f px)" % error)

    # The visible part of the bot: its pixels (the screenshot differs from the one without it) / all of them, counted
    # with the bot away from the wall (moved further from it)
    away = -1 if not WALL_LEFT else 1
    move_bot(pipe, BOT[0] + right[0] * (edge_offset + away * 40), BOT[1] + right[1] * (edge_offset + away * 40), BOT[2], BOT[3])
    whole_mask = bot_mask(empty, shot(pipe, out_dir, "00_bot_whole"))
    whole = whole_mask.histogram()[255]
    bbox = whole_mask.getbbox()
    check(bbox is not None and (bbox[2] < edge if not WALL_LEFT else bbox[0] >= edge),
          "the whole bot is seen away from the wall (%s, %d pixels)" % (bbox, whole))

    def visible_part(offset, name):
        move_bot(pipe, BOT[0] + right[0] * offset, BOT[1] + right[1] * offset, BOT[2], BOT[3])
        part = bot_mask(empty, shot(pipe, out_dir, name)).histogram()[255] / float(max(whole, 1))
        print("    offset %.2f units: %d %% of the bot is seen" % (offset, part * 100), flush=True)
        return part

    # The bot away from the wall until VISIBLE_PART of it is seen (secant search; whole world units, the best is kept)
    print("--- %d %% of the bot seen" % (VISIBLE_PART * 100), flush=True)
    tried = [(edge_offset, visible_part(edge_offset, "00_part_0"))]
    offset = edge_offset + away * 8
    for attempt in range(1, 6):
        tried.append((offset, visible_part(offset, "00_part_%d" % attempt)))
        if abs(tried[-1][1] - VISIBLE_PART) < 0.02:
            break
        (o0, f0), (o1, f1) = tried[-2], tried[-1]
        offset = o1 + (VISIBLE_PART - f1) * (o1 - o0) / (f1 - f0) if f1 != f0 else o1 + away * 2
        offset = max(min(offset, edge_offset + 30), edge_offset - 30)
    best_offset, best_part = min(tried, key=lambda t: abs(t[1] - VISIBLE_PART))
    if best_offset != tried[-1][0]:
        move_bot(pipe, BOT[0] + right[0] * best_offset, BOT[1] + right[1] * best_offset, BOT[2], BOT[3])
    check(abs(best_part - VISIBLE_PART) < 0.05, "%d %% of the bot is seen (%d %% wanted)" % (best_part * 100, VISIBLE_PART * 100))

    x, y = BOT[0] + right[0] * best_offset, BOT[1] + right[1] * best_offset
    print("--- put into tests/test_teammates_preview.py:\nBOT = (%.2f, %.2f, %.1f, %.1f)\nEDGE = %d" % (x, y, BOT[2], BOT[3], edge), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "teammates_preview_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the game at the end")
    parser.add_argument("--measure", action="store_true", help="only find the place of the bot and the edge of the wall (BOT, EDGE)")
    args = parser.parse_args()

    result = None
    with testlib.Session("test_teammates_preview", args.out, keep=args.keep) as session:
        out_dir = session.out_dir
        pipe = session.start_game("+set", "r_mode", "3")    # 800x600
        print("--- waiting for the map and the bot", flush=True)
        wait_log(pipe, r"TEAMMATES READY", 180)
        for command in SETTINGS:
            request(pipe, command)
        bot_name = next(line.split()[-1] for line in request(pipe, "players") if re.match(r"\s*\d+\s+allies\s", line))

        if args.measure:
            measure(pipe, out_dir, bot_name)
            return session.exit_code()

        # The bot at its place, the camera
        print("--- the scene", flush=True)
        move_bot(pipe, *BOT)
        request(pipe, "setviewpos %g %g %g %g" % CAMERA)
        time.sleep(0.5)
        edge = EDGE

        # The screenshots right one after the other, with the game time almost stopped. Even at timescale 0.001 a frame
        # is at least 1 ms of game time (Com_ModifyMsec), so the idle animation of the bot goes on a little with every
        # frame: the grays of a variant must match (checked by the first gray again at the end)
        print("--- the screenshots", flush=True)
        request(pipe, "timescale 0.001")
        start = time.time()
        paths = {"none": capture(pipe, out_dir, "01_none")}
        for i, k in enumerate(VARIANTS):
            style, visible = VARIANT_CVARS[k]
            colors = [("gray%d" % j, (v, v, v)) for j, v in enumerate(SAMPLES)] + \
                     [("check%d" % j, c) for j, c in enumerate(CHECK_COLORS)] + [("again", (SAMPLES[0],) * 3)]
            for name, rgb in colors:
                paths[k + "_" + name] = capture(pipe, out_dir, "%02d_%s_%s" % (i + 2, k, name), "cg_xraySpectator %d" % style,
                                                "cg_xrayVisibleSpectator %d" % visible, 'cg_xrayColorAllies "%g %g %g"' % rgb)
        point_x, point_y, depth = head_point(pipe, bot_name)
        seconds = time.time() - start
        check(seconds < MAX_CAPTURE_TIME, "the screenshots took %.2f s" % seconds)
        request(pipe, "reset cg_xrayColorAllies")
        request(pipe, "cg_xrayVisibleSpectator 0")
        images = {k: load(v) for k, v in paths.items()}
        shot(pipe, out_dir, "06_head_info", "cg_xraySpectator 0", "cg_draw2D 1", "cg_headNationIconSpectator 2", "cg_headNameSpectator 2",
             "cg_headWeaponIconSpectator 2", "cg_headWeaponNameSpectator 2")    # to compare with the preview
        request(pipe, "timescale 1")
        print("    head point at %.2f, %.2f px (edge %d px), depth %.1f units" % (point_x, point_y, edge, depth), flush=True)

        # The picture: 400x300 pixels with the bot in the middle -> 320x240. The edge on a whole column of the picture:
        # 5 pixels of the screenshot are 4 of the picture.
        crop_x = edge - 5 * int(round((edge - (point_x - CROP_W / 2.0)) / 5.0))
        crop_y = int(round(point_y - POINT_Y * PIXELS))
        check(0 <= crop_x and crop_x + CROP_W <= SCREEN_W and 0 <= crop_y and crop_y + CROP_H <= SCREEN_H,
              "the picture %d, %d %dx%d px is on the screenshot" % (crop_x, crop_y, CROP_W, CROP_H))
        pictures = {k: v.crop((crop_x, crop_y, crop_x + CROP_W, crop_y + CROP_H)).resize((320, 240), Image.LANCZOS) for k, v in images.items()}

        # The patches: everything the x-ray changes (in the darkest or the lightest gray), with a margin
        boxes = []
        for k in VARIANTS:
            changed = [ImageChops.difference(pictures["none"], pictures[k + "_" + c]).convert("L").point(lambda v: 255 if v > 6 else 0).getbbox()
                       for c in ("gray0", "gray%d" % (len(SAMPLES) - 1))]
            changed = [b for b in changed if b]
            if changed:
                boxes.append((min(b[0] for b in changed), min(b[1] for b in changed), max(b[2] for b in changed), max(b[3] for b in changed)))
        check(len(boxes) == len(VARIANTS), "the x-ray changes all %d variants" % len(VARIANTS))
        if boxes:
            patch = (max(0, min(b[0] for b in boxes) - 2), max(0, min(b[1] for b in boxes) - 2),
                     min(320, max(b[2] for b in boxes) + 2), min(240, max(b[3] for b in boxes) + 2))
            for k in VARIANTS:
                moved = moved_pixels(pictures[k + "_gray0"].crop(patch), pictures[k + "_again"].crop(patch))
                check(moved <= MAX_MOVED, "the bot did not move during the screenshots of %s (%d pixels changed)" % (k, moved))
                samples = [pictures["%s_gray%d" % (k, j)].crop(patch) for j in range(len(SAMPLES))]
                for j, color in enumerate(CHECK_COLORS):
                    real = pictures["%s_check%d" % (k, j)].crop(patch)
                    error = sum(ImageStat.Stat(ImageChops.difference(interpolate(samples, color), real)).mean) / 3.0
                    check(error < MAX_ERROR, "%s in %s made from the grays (mean difference %.2f)" % (k, color, error))
            check(patch[2] - patch[0] <= MAX_PATCH_W, "patch %d, %d %dx%d fits 4 times under the picture" % (patch[0], patch[1], patch[2] - patch[0], patch[3] - patch[1]))

        if all(ok for ok, _ in testlib.results):
            patch_w, patch_h = patch[2] - patch[0], patch[3] - patch[1]
            atlas = Image.new("RGBA", (320, 240 + patch_h * len(SAMPLES)), (0, 0, 0, 255))
            atlas.paste(pictures["none"].convert("RGBA"), (0, 0))
            for i, k in enumerate(VARIANTS):
                for j in range(len(SAMPLES)):
                    atlas.paste(pictures["%s_gray%d" % (k, j)].crop(patch).convert("RGBA"), (i * patch_w, 240 + j * patch_h))
            result = (atlas, patch, (edge - crop_x) * 320 // CROP_W, (point_x - crop_x) / PIXELS, (point_y - crop_y) / PIXELS, depth)

    if result:
        atlas, patch, wall_x, x, y, depth = result
        atlas.save(PICTURE, "BMP")
        write_header(patch, wall_x, x, y, depth)
        print("written %s\nwritten %s" % (PICTURE, HEADER))
    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
