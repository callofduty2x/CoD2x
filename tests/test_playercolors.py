"""
End-to-end test of the player colors set by the script (test mod tests/mods/test_playercolors), driven through the control pipe
of the debug game (tests/testlib.py, tools/game_pipe.py).

The game logs you in as tc-a1 and creates the match "5v5" of the local match server, which loads mp_toujane. You stand on a
spawnpoint of the allies, 8 bots in a row in front of you. The colors the client received (the pipe command "players") are
compared with the "EXPECT" lines of the gametype:
  1. alive      the teammates have their colors, the ones of the enemies are not sent, your own color is the arrow in the middle of the compass (screenshot);
                the default teammates settings, the match is active
  2. dead       you follow a teammate, his color is in the middle of the compass (screenshot)
  3. remove     setPlayerColor(undefined) of a teammate and of you
  4. restart    map_restart(true), the script does not set the colors again: they are kept
  5. no match   after "match cancel" (fast_restart) nobody has a color, the match is not active
In 1, 2 and 5 also the x-ray settings marked in the menu as used now (ui_xrayUsed): In Match, without a match In Public; in 1 and 5
the button X-ray of the options opens that page.

Needs a debug build (the pipe, debug_screenshot and the GSC method test_playerSetUserinfo exist only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_playercolors.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots (PNG, or BMP without Pillow), console_mp.log, games_mp.log, the match server log and its uploads in
DIR (default bin/windows/mods/test/playercolors_results).
"""

import argparse
import os
import re
import sys

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import PLAYER_COLORS, check, check_open, request, screenshot, step, wait_log, wait_until  # noqa: E402

BOTS = 8
PLAYER_LINE = re.compile(r"^\s*(\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(.*?)(\s+\(you\))?\s*$")

# The default settings: x-ray, names and weapons through walls in a match, only the nation icon without one
# (the cfg resets the ones of a playing player)
DEFAULTS = {
    "cg_xrayDead": 0, "cg_headNationIconDead": 1, "cg_headNameDead": 0, "cg_headWeaponIconDead": 0, "cg_headWeaponNameDead": 0,
    "cg_xrayDeadMatch": 2, "cg_headNationIconDeadMatch": 0, "cg_headNameDeadMatch": 2, "cg_headWeaponIconDeadMatch": 2,
    "cg_headWeaponNameDeadMatch": 0, "cg_headNationIconAliveMatch": 0, "cg_headNameAliveMatch": 2,
    "cg_headWeaponIconAliveMatch": 2, "cg_headWeaponNameAliveMatch": 0,
}


def expected_colors():
    """{name: color} of the EXPECT lines in games_mp.log, the last ones ("-" = none)."""
    with open(testlib.GAMES_LOG, "r", encoding="utf-8", errors="replace") as f:
        return {name: PLAYER_COLORS[int(color)] if int(color) >= 0 else "-"
                for name, color in re.findall(r"EXPECT (.+?) (-?\d+)\s*$", f.read(), re.MULTILINE)}


def received_colors(pipe):
    """({name: color} of the other players, your own color or the one of the followed player), rrggbb, "-" = none."""
    others, own = {}, None
    for line in request(pipe, "players"):
        m = PLAYER_LINE.match(line)
        if not m or not m.group(1).isdigit():
            continue
        color = m.group(6)
        if m.group(8):
            own = color
        else:
            others[m.group(7)] = color
    return others, own


def check_colors(pipe, scene, expected, own):
    """The colors come with the next server commands: waits for them, then checks them."""
    wait_until(lambda: received_colors(pipe) == (expected, own), 5)
    got, got_own = received_colors(pipe)
    check(got == expected, "%s: colors %s%s" % (scene, expected, "" if got == expected else " - got %s" % got))
    check(got_own == own, "%s: your color is %s%s" % (scene, own, "" if got_own == own else " - got %s" % got_own))


def check_dvar(pipe, name, value, text):
    ok = wait_until(lambda: "value=%d" % value in request(pipe, "!dvar " + name), 5)
    check(ok, "%s: %s is %d" % (text, name, value))


def check_xray_used(pipe, page, text):
    """The page of Options - Interface - X-ray marked as used now."""
    ok = wait_until(lambda: testlib.dvar(pipe, "ui_xrayUsed") == page, 5)
    check(ok, "%s: the x-ray settings used now are %s" % (text, page))


def check_xray_button(pipe, section, text):
    """The button X-ray of Options - Interface opens the page used now. Closes the menus again."""
    step(pipe, "key ESCAPE")
    for item in ("MENU_OPTIONS", "COD2X_INTERFACE", "COD2X_XRAY"):
        wait_until(lambda: any(item in line for line in request(pipe, "menus")), 5)
        step(pipe, "click " + item)
    ok = wait_until(lambda: testlib.dvar(pipe, "ui_options_section") == section, 5)
    check(ok, "%s: the button X-ray opens %s" % (text, section))
    step(pipe, "key ESCAPE", "key ESCAPE")
    check_open(pipe, "options_multi", False, "%s: the options are closed" % text)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "playercolors_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the game at the end")
    args = parser.parse_args()

    with testlib.Session("test_playercolors", args.out, match_server=True, keep=args.keep) as session:
        pipe = session.start_game()

        wait_log(pipe, r"SCENE alive READY", 90)
        expected = expected_colors()
        check(len(expected) == BOTS, "%d of %d bots are in the game" % (len(expected), BOTS))
        check_colors(pipe, "alive", expected, PLAYER_COLORS[0])
        wait_log(pipe, r"GET you 1 enemy 1 none 1$", 5)             # getPlayerColor
        check_dvar(pipe, "sv_matchActive", 1, "match")
        check_xray_used(pipe, "match", "alive in a match")
        check_xray_button(pipe, "options_interface_teammates_match", "alive in a match")
        for name, value in DEFAULTS.items():
            if "Dead" in name:
                request(pipe, "reset " + name)
            check_dvar(pipe, name, value, "default")
        screenshot(pipe, session.out_dir, "01_alive", settle=0.2)

        request(pipe, "set scr_test_case dead")
        wait_log(pipe, r"SCENE dead READY", 10)
        followed = [name for name, color in expected.items() if color == PLAYER_COLORS[1]][0]      # the first bot, tc-a2
        wait_until(lambda: received_colors(pipe)[0].get(followed) == PLAYER_COLORS[1], 5)
        check(received_colors(pipe)[0].get(followed) == PLAYER_COLORS[1], "dead: the followed teammate %s has its color" % followed)
        check_xray_used(pipe, "match", "dead in a match")
        screenshot(pipe, session.out_dir, "02_dead", settle=0.2)

        request(pipe, "set scr_test_case remove")
        wait_log(pipe, r"SCENE remove READY", 10)
        expected = expected_colors()
        check(sorted(expected.values()).count("-") == 4, "remove: one more bot is without a color")
        check_colors(pipe, "remove", expected, "-")

        request(pipe, "set scr_test_case restart")
        wait_log(pipe, r"SCENE restarted READY", 60)
        check_colors(pipe, "restart", expected_colors(), "-")
        check(expected_colors() == expected, "restart: the colors are kept over map_restart(true)")

        # The match ends (match cancel -> fast_restart, the bots come again): no colors
        request(pipe, "match cancel")

        def no_colors():
            others, own = received_colors(pipe)
            return bool(others) and own == "-" and set(others.values()) == {"-"}

        check(wait_until(no_colors, 30), "no match: nobody has a color")
        check_dvar(pipe, "sv_matchActive", 0, "no match")
        check_xray_used(pipe, "public", "no match")
        check_xray_button(pipe, "options_interface_teammates", "no match")

    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
