"""
End-to-end test of the HUD layout in the options (Options - Interface - Layout) on screens of different shapes: the preview
(src/mss32/ownerdraw_hud_preview.cpp) and the horizontal sliders, driven through the control pipe of the debug game
(tests/testlib.py).

The HUD is placed from the edges of the real screen, which is 640 units wide on 4:3, 768 on 16:10 and 853 on 16:9 (r_aspectRatio).

Checks for each shape of the screen:
  - both ends of the sliders can be set (they reach the edges of a 16:9 screen)
  - the cvars keep a value of the far side of the screen on the server (cgame registers some of them again)
  - screenshots: NN_game (the HUD in the match) and NN_preview (the same settings in the options) - compare the places by eye

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_hud_preview.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots in DIR (default bin/windows/mods/test/hud_preview_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, check_open, dvar, request, step, wait_log  # noqa: E402
from test_slider_value import items  # noqa: E402

# Name: (r_mode, r_aspectRatio, width of the screen in units). The modes are ones every monitor has; 16:10 is a stretched 16:9 window.
MODES = {
    "4x3": ("800x600", "standard", 640.0),
    "16x10": ("1280x720", "wide 16:10", 768.0),
    "16x9": ("1280x720", "wide 16:9", 480.0 * 16 / 9),
}

# Cvar name of the slider: its range (ui_mp/cod2x_options_interface.menu)
SLIDERS = {
    "cg_hudCompassOffsetX": (-50, 800),
    "cg_gameMessageOffsetX": (0, 800),
    "cg_hudChatPosition[0]": (0, 800),
    "cg_drawFPSPositionX": (-210, 640),
}

# Settings of the screenshots: {cvar: value}, w = width of the screen in units
LAYOUTS = {
    "default": lambda w: {"cg_hudCompassOffsetX": 0, "cg_hudCompassOffsetY": 0, "cg_hudCompassSize": 1, "cg_gameMessageOffsetX": 0,
                          "cg_gameMessageOffsetY": 0, "cg_hudChatPosition": "5 150", "cg_drawFPSPositionX": 640, "cg_drawFPSPositionY": 0},
    "moved": lambda w: {"cg_hudCompassOffsetX": w - 140, "cg_hudCompassOffsetY": -200, "cg_hudCompassSize": 1, "cg_gameMessageOffsetX": w / 2 - 100,
                        "cg_gameMessageOffsetY": 60, "cg_hudChatPosition": "%g 300" % (w / 2), "cg_drawFPSPositionX": 640 - w + 150, "cg_drawFPSPositionY": 0},
}


def value(pipe, name):
    """The number of the slider."""
    m = re.match(r"(.*)\[(\d)\]$", name)
    return float(dvar(pipe, m.group(1)).split()[int(m.group(2))] if m else dvar(pipe, name))


def test_ranges(pipe, width):
    for name, (low, high) in SLIDERS.items():
        x, y, _ = items(pipe, "options_slider")[name]
        for offset, expected in ((-45, low), (50, high)):       # both sides of the bar, the item is 110 wide
            # The cursor has 640 units over the whole width of the screen
            step(pipe, "click %g %g" % (x + offset * 640 / width, y))
            time.sleep(0.2)
            check(abs(value(pipe, name) - expected) < 1.5, "%s: an end of the slider is %g, expected %g" % (name, value(pipe, name), expected))


def test_mode(session, mode):
    resolution, aspect, width = MODES[mode]
    print("--- %s: %g units wide" % (mode, width), flush=True)
    pipe = session.start_game("+set", "r_mode", resolution, "+set", "r_aspectRatio", aspect, "+set", "loc_textLanguage", "english")
    wait_log(pipe, r"READY", 90)
    check(dvar(pipe, "r_aspectRatio") == aspect, "r_aspectRatio is %s: %s" % (aspect, dvar(pipe, "r_aspectRatio")))
    request(pipe, "set cg_drawFPS Simple")
    request(pipe, "set cg_drawLagometer 1")

    for name, layout in LAYOUTS.items():
        for cvar, number in layout(width).items():
            request(pipe, "set %s %s" % (cvar, number))
            if cvar != "cg_hudChatPosition":
                check(abs(float(dvar(pipe, cvar)) - float(number)) < 0.01, "%s %s is allowed: %s" % (cvar, number, dvar(pipe, cvar)))
            else:
                check(dvar(pipe, cvar) == number, "%s %s is allowed: %s" % (cvar, number, dvar(pipe, cvar)))
        request(pipe, "kill")
        request(pipe, "say enemy at the bridge")
        testlib.screenshot(pipe, session.out_dir, "%s_%s_game" % (mode, name), settle=1.5)

        step(pipe, "key ESCAPE")
        time.sleep(0.5)
        step(pipe, "click MENU_OPTIONS")
        time.sleep(0.3)
        step(pipe, "click COD2X_INTERFACE")
        time.sleep(0.3)
        step(pipe, "click COD2X_LAYOUT")
        check_open(pipe, "options_interface_layout", True, "the page Layout is open")
        testlib.screenshot(pipe, session.out_dir, "%s_%s_preview" % (mode, name), settle=0.5)
        if name == "moved":
            test_ranges(pipe, width)
        for _ in range(4):      # back to the game
            if not any("options" in line or "main" in line for line in request(pipe, "menus")):
                break
            step(pipe, "key ESCAPE")
            time.sleep(0.4)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "hud_preview_results"))
    parser.add_argument("--keep", action="store_true", help="leave the last game running at the end")
    args = parser.parse_args()

    for mode in MODES:
        with testlib.Session("test_fastreload", os.path.join(args.out, mode), keep=args.keep and mode == list(MODES)[-1]) as s:
            test_mode(s, mode)
        if s.crashed:
            break
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
