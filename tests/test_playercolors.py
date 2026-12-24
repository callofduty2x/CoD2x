"""
End-to-end test of the player colors of a match (test mod tests/mods/test_playercolors), driven through the control pipe
of the debug game (tests/testlib.py, tools/game_pipe.py).

The game logs you in as tc-a1 and creates the match "5v5" of the local match server, which loads mp_toujane. You stand on a
spawnpoint of the allies, 8 bots in a row in front of you. The colors the client received (the pipe command "players") are
compared with the "EXPECT" lines of the gametype:
  1. alive      the teammates have their colors, your own color is the arrow in the middle of the compass (screenshot);
                the default teammates settings, the match is active
  2. dead       you follow a teammate, his color is in the middle of the compass (screenshot)
  3. no match   after "match cancel" nobody has a color, the match is not active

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
from testlib import check, request, screenshot, wait_log, wait_until  # noqa: E402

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
    """{name: color} of the EXPECT lines in games_mp.log (-1 = none)."""
    with open(testlib.GAMES_LOG, "r", encoding="utf-8", errors="replace") as f:
        return {name: int(color) for name, color in re.findall(r"EXPECT (.+?) (-?\d+)\s*$", f.read(), re.MULTILINE)}


def received_colors(pipe):
    """({name: color} of the other players in the snapshot, your own color or the one of the followed player), -1 = none."""
    others, own = {}, None
    for line in request(pipe, "players"):
        m = PLAYER_LINE.match(line)
        if not m or not m.group(1).isdigit():
            continue
        color = int(m.group(6)) if m.group(6).isdigit() else -1
        if m.group(8):
            own = color
        else:
            others[m.group(7)] = color
    return others, own


def check_colors(pipe, scene, expected, own):
    """The colors come with the next snapshots: waits for them, then checks them."""
    wait_until(lambda: received_colors(pipe) == (expected, own), 5)
    got, got_own = received_colors(pipe)
    check(got == expected, "%s: colors %s%s" % (scene, expected, "" if got == expected else " - got %s" % got))
    check(got_own == own, "%s: your color is %s%s" % (scene, own, "" if got_own == own else " - got %s" % got_own))


def check_dvar(pipe, name, value, text):
    ok = wait_until(lambda: "value=%d" % value in request(pipe, "!dvar " + name), 5)
    check(ok, "%s: %s is %d" % (text, name, value))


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
        check_colors(pipe, "alive", expected, 0)
        for name in ("sv_matchActive", "ui_matchActive"):
            check_dvar(pipe, name, 1, "match")
        for name, value in DEFAULTS.items():
            if "Dead" in name:
                request(pipe, "reset " + name)
            check_dvar(pipe, name, value, "default")
        screenshot(pipe, session.out_dir, "01_alive", settle=0.2)

        request(pipe, "set scr_test_case dead")
        wait_log(pipe, r"SCENE dead READY", 10)
        followed = [name for name, color in expected.items() if color == 1][0]      # the first bot, tc-a2
        wait_until(lambda: received_colors(pipe)[0].get(followed) == 1, 5)
        check(received_colors(pipe)[0].get(followed) == 1, "dead: the followed teammate %s has its color 1" % followed)
        screenshot(pipe, session.out_dir, "02_dead", settle=0.2)

        # The match ends (match cancel -> fast_restart, the bots come again): no colors
        request(pipe, "match cancel")

        def no_colors():
            others, own = received_colors(pipe)
            return bool(others) and own == -1 and set(others.values()) == {-1}

        check(wait_until(no_colors, 30), "no match: nobody has a color")
        for name in ("sv_matchActive", "ui_matchActive"):
            check_dvar(pipe, name, 0, "no match")

    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
