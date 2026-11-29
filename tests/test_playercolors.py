"""
End-to-end test of the player colors of a match (test mod tests/mods/test_playercolors), driven through the control pipe
of the debug game (tests/testlib.py, tools/game_pipe.py).

  1. Selects the test mod, backs up the profile config, starts the local match server (tools/match_server, the
     predefined match "5v5")
  2. Starts the game windowed: the cfg logs you in as tc-a1 and creates the match, which loads its first map
  3. For each scene: sets scr_test_scene through the pipe, waits for "SCENE <scene> READY on <map>", compares the colors the
     client received (color column of the pipe command "players") with the "EXPECT" lines of the gametype, and saves a
     screenshot of the frame (debug_screenshot - the back buffer, the window stays in the background):
       01 alive      you play, the teammates have their colors (name over the head, compass)
       02 dead       you follow a teammate, the teammates have their colors
       03 spectator  team colors (the colors are still received, the client does not use them)
       04 alive      second map of the match - the same colors as on the first map
       05 nomatch    after the match ended - no colors
  4. Quits the game, stops the match server, restores the profile config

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
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request, screenshot, wait_log  # noqa: E402

PLAYER_LINE = re.compile(r"^\s*(\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(.*?)(\s+\(you\))?\s*$")


def expected_colors(scene, map_prefix, logins=None):
    """{name: color} of the last EXPECT lines of the scene on the map in games_mp.log (-1 = none); fills logins {name: login}."""
    expected = {}
    with open(testlib.GAMES_LOG, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.search(r"EXPECT (\S+) (\S+) (.+?) (-?\d+) (\S+)\s*$", line)
            if m and m.group(1) == scene and m.group(2).startswith(map_prefix):
                expected[m.group(3)] = int(m.group(4))
                if logins is not None:
                    logins[m.group(3)] = m.group(5)
    return expected


def received_colors(pipe):
    """{name: color} of the other players from the pipe command "players" (-1 = none)."""
    received = {}
    for line in request(pipe, "players"):
        m = PLAYER_LINE.match(line)
        if not m or m.group(8):     # header line, or you (your own entity is not in the snapshot)
            continue
        color = m.group(6)
        received[m.group(7)] = int(color) if color.isdigit() else -1
    return received


def check_colors(pipe, scene, map_prefix):
    expected = expected_colors(scene, map_prefix)
    if not expected:
        check(False, "%s on %s: no EXPECT lines in games_mp.log" % (scene, map_prefix))
        return {}
    # The colors come with the next snapshots
    deadline = time.monotonic() + 5
    while True:
        received = received_colors(pipe)
        wrong = {n: (c, received.get(n)) for n, c in expected.items() if n in received and received[n] != c}
        if not wrong or time.monotonic() > deadline:
            break
        time.sleep(0.5)
    others = [n for n in expected if n in received]
    check(len(others) >= len(expected) - 1, "%s on %s: %d of %d players are in the snapshot" % (scene, map_prefix, len(others), len(expected)))
    check(not wrong, "%s on %s: colors %s" % (scene, map_prefix, ", ".join("%s=%s" % (n, received[n]) for n in sorted(others)) if not wrong
          else "wrong: " + ", ".join("%s expected %s got %s" % (n, e, g) for n, (e, g) in sorted(wrong.items()))))
    return received


def run_scene(pipe, out_dir, scene, map_prefix, shot):
    print("--- scene %s on %s" % (scene, map_prefix), flush=True)
    request(pipe, "set scr_test_scene " + scene)
    wait_log(pipe, r"SCENE %s READY on %s" % (scene, map_prefix), 60)
    received = check_colors(pipe, scene, map_prefix)
    screenshot(pipe, out_dir, shot)
    return received


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "playercolors_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the game at the end")
    args = parser.parse_args()

    with testlib.Session("test_playercolors", args.out, match_server=True, keep=args.keep) as session:
        out_dir = session.out_dir
        pipe = session.start_game()

        # The gametype starts with scr_test_scene alive
        print("--- waiting for the match, the map and the bots", flush=True)
        wait_log(pipe, r"SCENE alive READY on mp_toujane", 180)
        first = check_colors(pipe, "alive", "mp_toujane")
        first_logins = {}
        expected_colors("alive", "mp_toujane", first_logins)
        screenshot(pipe, out_dir, "01_alive_mp_toujane")

        run_scene(pipe, out_dir, "dead", "mp_toujane", "02_dead_mp_toujane")
        run_scene(pipe, out_dir, "spectator", "mp_toujane", "03_spectator_mp_toujane")

        # Second map of the match: the same colors
        print("--- map change to mp_burgundy", flush=True)
        request(pipe, "set scr_test_scene alive")
        request(pipe, "map mp_burgundy", reply_timeout=120)
        wait_log(pipe, r"SCENE alive READY on mp_burgundy", 120)
        second = check_colors(pipe, "alive", "mp_burgundy")
        second_logins = {}
        expected_colors("alive", "mp_burgundy", second_logins)
        screenshot(pipe, out_dir, "04_alive_mp_burgundy")
        # The bots are new after the map change (zPAM kicks the old ones), they log in again: compare the colors per login
        by_login_1 = {first_logins[n]: c for n, c in first.items() if first_logins.get(n, "-") != "-"}
        by_login_2 = {second_logins[n]: c for n, c in second.items() if second_logins.get(n, "-") != "-"}
        common = sorted(set(by_login_1) & set(by_login_2))
        changed = [l for l in common if by_login_1[l] != by_login_2[l]]
        check(len(common) >= 8 and not changed,
              "colors kept after the map change mp_toujane -> mp_burgundy: %s" % (
                  ", ".join("%s=%d" % (l, by_login_2[l]) for l in common) if not changed
                  else "changed: " + ", ".join("%s %d -> %d" % (l, by_login_1[l], by_login_2[l]) for l in changed)))

        # The match ends (match cancel -> fast_restart): no colors
        request(pipe, "set scr_test_scene nomatch")
        request(pipe, "match cancel")
        wait_log(pipe, r"SCENE nomatch READY on mp_burgundy", 120)
        check_colors(pipe, "nomatch", "mp_burgundy")
        screenshot(pipe, out_dir, "05_nomatch_mp_burgundy")

    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
