"""
Film tweaks: the warning when the values turn most of the picture into one color - a white, black or one color screen
(filmtweak_isOneColor of src/mss32/filmtweak.cpp), in the debug game with the test mod tests/mods/test_filmtweak
(tests/testlib.py, tools/game_pipe.py).

Checks:
  - ui_filmTweakWarning for values that are fine (defaults, a usual contrast and brightness, the highest contrast of the
    menu, gamma, no saturation) and for values that are not (brightness 1 and -1, contrast 0, color 0 0 0, the values of
    a CoD4 config with high tints); not with r_filmTweakEnable 0
  - the banner in the middle of the screen when a map starts with such values, gone after 10 seconds (screenshots)
  - the line in the console when the warning starts, only once
  - the line of Options - Graphics - Filmtweaks is shown only with the warning (screenshots)

Usage (64-bit Python, from the repo root):
  python tests/test_filmtweak.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
"""

import argparse
import os
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, dvar, request, step  # noqa: E402

NEUTRAL = {
    "r_filmTweakEnable": "1", "r_filmTweakContrast": "1", "r_filmTweakBrightness": "0", "r_filmTweakGamma": "1",
    "r_filmTweakSaturation": "1", "r_filmTweakSkySaturation": "1", "r_filmTweakColor": "1 1 1",
    "r_filmTweakDarkTint": "1 1 1", "r_filmTweakLightTint": "1 1 1",
}

# (text, values over NEUTRAL, the warning)
CASES = [
    ("the defaults", {}, False),
    ("contrast 1.4, brightness 0.1", {"r_filmTweakContrast": "1.4", "r_filmTweakBrightness": "0.1"}, False),
    ("contrast 2, the highest of the menu", {"r_filmTweakContrast": "2"}, False),
    ("gamma 2", {"r_filmTweakGamma": "2"}, False),
    ("gamma 0.5", {"r_filmTweakGamma": "0.5"}, False),
    ("saturation 0 (black and white)", {"r_filmTweakSaturation": "0", "r_filmTweakSkySaturation": "0"}, False),
    ("brightness 0.5", {"r_filmTweakBrightness": "0.5"}, False),
    ("brightness 1 (white)", {"r_filmTweakBrightness": "1"}, True),
    ("brightness 1, film tweaks disabled", {"r_filmTweakBrightness": "1", "r_filmTweakEnable": "0"}, False),
    ("brightness -1 (black)", {"r_filmTweakBrightness": "-1"}, True),
    ("contrast 0 (gray)", {"r_filmTweakContrast": "0"}, True),
    ("contrast 4", {"r_filmTweakContrast": "4"}, True),
    ("color 0 0 0 (black)", {"r_filmTweakColor": "0 0 0"}, True),
    ("contrast 1.6, brightness 0.3, tints 2 2 2", {"r_filmTweakContrast": "1.6", "r_filmTweakBrightness": "0.3",
                                                   "r_filmTweakDarkTint": "2 2 2", "r_filmTweakLightTint": "2 2 2"}, True),
]

WARNING_LINE = "(r_filmTweakEnable 0 turns them off)"     # the end of the line, its start is in the language of the game


def set_values(pipe, values):
    for name, value in dict(NEUTRAL, **values).items():
        request(pipe, "set %s %s" % (name, value))
    time.sleep(0.3)     # checked every frame


def warning_shown(pipe):
    return any("options_filmtweak_warning" in line for line in request(pipe, "menus"))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "filmtweak_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    args = parser.parse_args()

    with testlib.Session("test_filmtweak", args.out, keep=args.keep) as session:
        # The map starts with a white screen: the banner in the middle of the screen for 10 seconds (the screenshots)
        pipe = session.start_game("+set", "r_filmTweakBrightness", "1")
        testlib.wait_log(pipe, r"READY ", 90)
        console = testlib.ConsoleLog(testlib.CONSOLE_LOG)
        check(dvar(pipe, "ui_filmTweakWarning") == "1", "the map starts with the warning")
        testlib.screenshot(pipe, args.out, "01_banner", settle=0.5)
        testlib.screenshot(pipe, args.out, "02_banner_gone", settle=11)

        # The console: one line when the warning starts
        set_values(pipe, {})
        mark = console.mark()
        set_values(pipe, {"r_filmTweakBrightness": "1"})
        time.sleep(1)
        count = console.since(mark).count(WARNING_LINE)
        check(count == 1, "the console has the warning once (%d)" % count)

        for text, values, expected in CASES:
            set_values(pipe, values)
            value = dvar(pipe, "ui_filmTweakWarning")
            check(value == ("1" if expected else "0"), "%s: %s" % (text, "warning" if expected else "no warning"))

        set_values(pipe, {"r_filmTweakBrightness": "1"})

        # The menu
        step(pipe, "key ESCAPE")
        time.sleep(0.5)
        step(pipe, "click MENU_OPTIONS")
        time.sleep(0.3)
        step(pipe, "click MENU_GRAPHICS")
        time.sleep(0.3)
        step(pipe, "click Filmtweaks")
        time.sleep(0.3)
        check(warning_shown(pipe), "Options - Graphics - Filmtweaks shows the warning")
        testlib.screenshot(pipe, args.out, "03_menu_warning")
        set_values(pipe, {"r_filmTweakBrightness": "0.2"})
        check(not warning_shown(pipe), "the warning is hidden with fine values")
        testlib.screenshot(pipe, args.out, "04_menu_fine")

    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
