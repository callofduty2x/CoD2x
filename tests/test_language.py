"""
End-to-end test of the hint strings of triggers (setHintString, src/mss32/language_message.cpp), test mod
tests/mods/test_language, driven through the control pipe of the debug game (tests/testlib.py, tools/game_pipe.py).

The stock hints have the key of +activate as "&&1" ("Hold USE [&&1] to plant explosives"). The game of the player puts
the key in after the translation, so a "&&1" without a parameter must stay in the translated text.

Every case sets the hint of the trigger in front of the player (scr_test_case hint_...) and compares the text the game
draws (the debug build logs it as "hint string: <text>"), with g_cod2x 7 and with 6 (the way of older servers).

Needs a debug build (the pipe, the log of the hint; g_cod2x can be changed only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_language.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: console_mp.log, games_mp.log and screenshots in DIR (default bin/windows/mods/test/language_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request, screenshot, wait_log  # noqa: E402

# (case, the hint as it is drawn). F is bound to +activate. Two cases in a row must have different texts (only a
# changed text is logged).
CASES = {
    7: [
        ("hint_plant", "Hold USE [F] to plant explosives"),
        ("hint_param", "P1 one=[7]"),
        ("hint_defuse", "Hold USE [F] to defuse explosives"),
        ("hint_params", "P3 a=[a] b=[2] c=[c]"),
        ("hint_plain", "Press F to buy"),
        ("hint_param_key", "P1 one=[F]"),
        ("hint_localized", "P1 one=[Press USE [F] to use]"),
        ("hint_nested", "NESTED first={Press USE [F] to use} second={b} last=c"),
        ("hint_missing", "EMPTY [F][] end"),
    ],
    6: [
        ("hint_plant", "Hold USE [F] to plant explosives"),
        ("hint_param", "P1 one=[7]"),
        ("hint_plain", "Press F to buy"),
        ("hint_localized", "P1 one=[Press USE [F] to use]"),
        ("hint_missing", "EMPTY [F][] end"),
    ],
}
SCREENSHOTS = [(7, "hint_plant"), (7, "hint_param")]


def console_size():
    return os.path.getsize(testlib.CONSOLE_LOG) if os.path.exists(testlib.CONSOLE_LOG) else 0


def hints_since(position):
    """The hint strings logged after the position of console_mp.log."""
    with open(testlib.CONSOLE_LOG, "r", encoding="utf-8", errors="replace") as f:
        f.seek(position)
        return [text.strip() for text in re.findall(r"hint string: (.*)", f.read())]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "language_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    args = parser.parse_args()

    with testlib.Session("test_language", args.out, keep=args.keep) as session:
        pipe = session.start_game("+set", "loc_textLanguage", "english")
        wait_log(pipe, r"READY .* with 2 bots", 90)
        request(pipe, "unbindall")      # one key for +activate (the config is restored at the end)
        request(pipe, "bind F +activate")
        request(pipe, "set cg_cursorHints 4")
        time.sleep(1)

        for protocol, cases in CASES.items():
            request(pipe, "set g_cod2x %d" % protocol)
            time.sleep(0.5)
            for case, expected in cases:
                position = console_size()
                request(pipe, "set scr_test_case " + case)
                found = testlib.wait_until(lambda: expected in hints_since(position), 5)
                hints = hints_since(position)
                check(found and hints[-1] == expected, "g_cod2x %d %-15s %r%s" % (
                    protocol, case, expected, "" if found else " - drawn: %r" % hints))
                if (protocol, case) in SCREENSHOTS:
                    screenshot(pipe, args.out, "%d_%s" % (protocol, case))

    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
