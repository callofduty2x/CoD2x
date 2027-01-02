"""
End-to-end test of the version and the language button of the main menu (menu cod2x_footer, src/mss32/menu_footer.cpp), driven
through the control pipe of the debug game (tests/testlib.py).

On a 4:3 screen the main menu covers the whole screen and the buttons under it could not be clicked. Checks on a 4:3, 5:4 and
16:9 window:
  - both buttons open their menu, from the main menu and from the options
  - a click next to them opens nothing
  - the main menu works after the opened menu is closed
  - in Join Game the buttons are hidden and can not be clicked

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_menu_footer.py [--out DIR]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots in DIR (default bin/windows/mods/test/menu_footer_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, check_open, is_open, request, step, wait_until  # noqa: E402

MODES = ("640x480", "1280x1024", "1280x720")
BUTTONS = (("cod2x_version", "cod2x_versions"), ("language_button", "language_select"))


def position(pipe, name):
    """The center of the shown item for the command click, None when it is not shown."""
    for line in request(pipe, "menus"):
        m = re.match(r"\s*([\d.-]+)\s+([\d.-]+)\s+%s\s" % name, line)
        if m:
            return float(m.group(1)), float(m.group(2))
    return None


def check_buttons(pipe, where):
    for button, menu in BUTTONS:
        x, y = position(pipe, button)
        step(pipe, "click %g %g" % (x, y - 30))
        time.sleep(0.2)
        check(not is_open(pipe, menu), "%s: a click over %s does not open %s" % (where, button, menu))
        step(pipe, "click %g %g" % (x, y))
        check_open(pipe, menu, True, "%s: %s opens %s" % (where, button, menu))
        step(pipe, "key ESCAPE")
        check_open(pipe, menu, False, "%s: ESC closes %s" % (where, menu))


def test_mode(session, mode):
    pipe = session.start_game("+set", "r_mode", mode, "+set", "r_aspectRatio", "auto", "+set", "loc_textLanguage", "english", mod=False)
    if not wait_until(lambda: is_open(pipe, "MENU_OPTIONS"), 15):
        raise RuntimeError("the main menu is not open")
    time.sleep(1)
    testlib.screenshot(pipe, session.out_dir, mode, settle=0.2)

    check_buttons(pipe, mode)
    version = position(pipe, "cod2x_version")

    step(pipe, "click MENU_OPTIONS")
    check_open(pipe, "options_multi", True, "%s: the main menu works after them, the options are open" % mode)
    time.sleep(0.3)
    check_buttons(pipe, mode + " options")
    step(pipe, "key ESCAPE")
    check_open(pipe, "options_multi", False, "%s: ESC closes the options" % mode)

    request(pipe, "ui_version_show 0")      # as Join Game does
    time.sleep(0.2)
    check(position(pipe, "cod2x_version") is None, "%s: the button is hidden" % mode)
    step(pipe, "click %g %g" % version)
    time.sleep(0.3)
    check(not is_open(pipe, "cod2x_versions"), "%s: a hidden button can not be clicked" % mode)
    testlib.quit_game(pipe, session.game)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "menu_footer_results"))
    args = parser.parse_args()

    with testlib.Session("test_config_editor", args.out) as s:     # any mod, the game stays in the main menu
        for mode in MODES:
            test_mode(s, mode)
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
