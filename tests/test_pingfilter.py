"""
End-to-end test of the maximum-ping filter of the Join Server menu (src/mss32/server_browser.cpp + ui_mp/joinserver.menu,
driven through the control pipe of the debug game, tests/testlib.py).

Checks, with the menu used like a player does it (clicks, typed text):
  - the Join Server menu opens and ui_browserFilterPing defaults to off (empty)
  - the standard preset buttons set their value (30, 60, 90, 120) and a click on the tick clears it
  - the number field takes a typed custom value (25) without crashing the game
    (regression: a numeric dvar read as a string crashed when such a field was clicked - fixed by a string dvar)

The actual hiding of high-ping servers needs a live master server, so it is verified by hand, not here; this test
covers the menu-to-dvar wiring and the no-crash, which the filter (a one-line ping compare) then reads.

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  [COD2X_GAME_DIR=...] python tests/test_pingfilter.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
"""
import argparse
import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import testlib  # noqa: E402
from testlib import check, dvar, is_open, request, wait_until  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(testlib.GAME_DIR, "mods", "test", "out_pingfilter"))
    ap.add_argument("--keep", action="store_true")
    args = ap.parse_args()

    with testlib.Session("test_pingfilter", args.out, keep=args.keep) as s:
        pipe = s.start_game()

        # the client boots to the main menu; open Join Server from there
        def open_join():
            request(pipe, "openmenu joinserver")
            return is_open(pipe, "joinserver")
        check(bool(wait_until(open_join, 40)), "the Join Server menu opens")

        # the default, not the value: the dvar is archived, the config of the tester may have one
        check("default=" in request(pipe, "!dvar ui_browserFilterPing"), "ui_browserFilterPing defaults to off (empty)")

        def tick(name, value):  # set in the next frame
            return bool(wait_until(lambda: dvar(pipe, "ui_browserFilter%sOn" % name) == value, 3))

        # the standard preset buttons
        for item, val in (("ping30", "30"), ("ping60", "60"), ("ping90", "90"), ("ping120", "120")):
            request(pipe, "click " + item)
            check(dvar(pipe, "ui_browserFilterPing") == val, "the %s button sets the filter to %s" % (item, val))
        check(tick("Ping", "1"), "the tick of the ping filter is shown")

        request(pipe, "click pingclear")
        check(dvar(pipe, "ui_browserFilterPing") == "", "a click on the tick clears the filter")
        check(tick("Ping", "0"), "the tick of the ping filter is hidden")

        # a custom value, typed by hand into the number field (the old crash: clicking a numeric-dvar field)
        request(pipe, "click pingfilter")
        check("pong" in request(pipe, "!ping"), "the game survives clicking the ping field (no numeric-field crash)")
        request(pipe, "type 25")
        check(dvar(pipe, "ui_browserFilterPing") == "25", "a custom value (25) can be typed into the field")
        check(tick("Ping", "1"), "the tick is shown for a typed value too")

        # the search has the same tick
        request(pipe, "click searchclear")
        check(tick("Text", "0"), "the tick of the search is hidden without a text")
        request(pipe, "click searchfield")
        request(pipe, "type toujane")
        check(tick("Text", "1"), "the tick of the search is shown with a text")
        request(pipe, "click searchclear")
        check(dvar(pipe, "ui_browserFilterText") == "" and tick("Text", "0"), "a click on the tick clears the search")

    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
