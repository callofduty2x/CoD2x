"""
End-to-end test of the fast reload fix (src/shared/weapons.cpp), test mod tests/mods/test_fastreload, driven through the
control pipe of the debug game (tests/testlib.py, tools/game_pipe.py).

The bug: fire a bolt action weapon, press reload, switch the weapon twice - the reload cycles the bolt and the double
switch cancels the rest, so the weapon fires sooner than after fireTime + rechamberTime.

For every bolt action weapon and for g_cod2x 7 (the fix) and 6 (vanilla behavior, to see that the test finds the bug):
  normal    fire, then fire as soon as possible            -> the time between the shots
  trick     fire, reload, double weapon switch, fire       -> the time between the shots
Checks: with the fix the trick is never faster than the normal shot. The vanilla times are printed only.
The shots are logged by the gametype with the server time (50 ms steps).

Needs a debug build (the pipe; g_cod2x can be changed only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_fastreload.py [--out DIR] [--keep] [--weapons kar98k_mp,shotgun_mp]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: console_mp.log and games_mp.log in DIR (default bin/windows/mods/test/fastreload_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request  # noqa: E402

WEAPONS = ["kar98k_mp", "kar98k_sniper_mp", "enfield_mp", "enfield_scope_mp", "mosin_nagant_mp", "mosin_nagant_sniper_mp",
           "springfield_mp", "shotgun_mp"]
CANCEL_AFTER = 0.85     # seconds after the shot the reload is canceled at: after the bolt of the reload (0.55 - 0.65 s)
TOLERANCE = 0.11        # the shots are logged in 50 ms steps


class Log:
    """New lines of the gametype and the base in games_mp.log, without the time in front."""

    def __init__(self):
        self.position = 0

    def read(self):
        if not os.path.exists(testlib.GAMES_LOG):
            return []
        with open(testlib.GAMES_LOG, "r", encoding="utf-8", errors="replace") as f:
            f.seek(self.position)
            text = f.read()
            self.position = f.tell()
        lines = [re.sub(r"^\s*\d+:\d\d ", "", line) for line in text.splitlines()]
        return [line for line in lines if re.match(r"(READY|BOT|CASE|SHOT|RELOAD|SWITCH|DAMAGE) ", line)]

    def wait(self, pattern, timeout):
        """The first new line matching the regex (None on timeout) and all the lines read meanwhile."""
        seen = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            for line in self.read():
                seen.append(line)
                if re.search(pattern, line):
                    return line, seen
            time.sleep(0.02)
        return None, seen


def shot_time(line):
    return int(re.search(r"SHOT \S+ (\d+)", line).group(1))


def run_case(pipe, log, weapon, trick, verbose):
    """One case: the seconds between the first two shots of the weapon, None if the second shot did not come."""
    request(pipe, "release")
    request(pipe, "set scr_test_case " + weapon)
    ready, _ = log.wait(r"CASE %s READY" % weapon, 10)
    if not ready:
        return None

    request(pipe, "aim bot0 chest")
    time.sleep(0.2)
    request(pipe, "fire")
    start = time.monotonic()
    first, lines = log.wait(r"SHOT %s " % weapon, 2)
    if not first:
        return None

    request(pipe, "aim bot1 chest")
    if trick:
        request(pipe, "press +reload 100")
        time.sleep(max(0, CANCEL_AFTER - (time.monotonic() - start)))
        request(pipe, "weapnext")
        time.sleep(0.06)
        request(pipe, "weapnext")

    # Fire is pressed again and again until the second shot is out
    second = None
    deadline = time.monotonic() + 5
    while not second and time.monotonic() < deadline:
        request(pipe, "fire")
        second, more = log.wait(r"SHOT %s " % weapon, 0.08)
        lines += more
    request(pipe, "release")

    if verbose:
        for line in lines:
            print("        " + line, flush=True)
    return (shot_time(second) - shot_time(first)) / 1000.0 if second else None


def fmt(seconds):
    return "no second shot" if seconds is None else "%.2f s" % seconds


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "fastreload_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    parser.add_argument("--weapons", default=",".join(WEAPONS), help="weapons to test, separated by commas")
    parser.add_argument("--verbose", action="store_true", help="print the log lines of every case")
    args = parser.parse_args()

    with testlib.Session("test_fastreload", args.out, keep=args.keep) as session:
        pipe = session.start_game()
        log = Log()
        ready, _ = log.wait(r"READY .* with 2 bots", 90)
        check(bool(ready), "the player is spawned and the 2 bots stand")
        if ready:
            print("    " + ready, flush=True)
            for protocol, name in ((7, "fix"), (6, "vanilla")):
                request(pipe, "set g_cod2x %d" % protocol)
                time.sleep(0.5)
                for weapon in args.weapons.split(","):
                    normal = run_case(pipe, log, weapon, False, args.verbose)
                    trick = run_case(pipe, log, weapon, True, args.verbose)
                    text = "g_cod2x %d (%s) %-22s normal %s, trick %s" % (protocol, name, weapon, fmt(normal), fmt(trick))
                    if protocol == 7:
                        check(normal is not None and trick is not None and trick >= normal - TOLERANCE,
                              text + " - the trick is not faster")
                    else:
                        gain = "" if normal is None or trick is None else " (%.2f s faster)" % (normal - trick)
                        print("INFO " + text + gain, flush=True)

    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
