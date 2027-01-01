"""
End-to-end test of the semi-automatic click fix (src/shared/weapons.cpp), test mod tests/mods/test_semiauto, driven
through the control pipe of the debug game (tests/testlib.py, tools/game_pipe.py).

The bug: a click in the fireTime of the last shot (0.135 s for the M1 Garand) is lost, and when the button is still down
at the end of fireTime, the weapon waits for its release. A fast player loses every second click.

For g_cod2x 7 (the fix) and 6 (vanilla behavior, to see that the test finds the bug):
  fast      6 clicks, one every 0.12 s                     -> every click is a shot, not faster than fireTime
  hold      2 clicks in 0.07 s, the second one stays down  -> 2 shots, a held button does not fire again
The same clicks with bolt action and automatic weapons   -> the same number of shots with and without the fix
The shots are logged by the gametype with the server time (50 ms steps).

Needs a debug build (the pipe; g_cod2x can be changed only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_semiauto.py [--out DIR] [--keep] [--weapons m1garand_mp,colt_mp]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: console_mp.log and games_mp.log in DIR (default bin/windows/mods/test/semiauto_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request  # noqa: E402

# Semi-automatic weapon: its fireTime in ms
SEMIAUTO = {"m1garand_mp": 135, "m1carbine_mp": 135, "g43_mp": 135, "svt40_mp": 135,
            "colt_mp": 125, "luger_mp": 135, "webley_mp": 135, "tt30_mp": 125}
OTHERS = ["kar98k_mp", "shotgun_mp", "thompson_mp", "bar_mp"]
FAST = [(i * 0.12, 0.04) for i in range(6)]     # clicks: start and length in seconds
HOLD = [(0, 0.03), (0.07, 0.6)]
TOLERANCE = 60                                  # ms, the shots are logged in 50 ms steps


class Log:
    """New lines of the gametype in games_mp.log, without the time in front."""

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
        return [line for line in lines if re.match(r"(READY|CASE|SHOT) ", line)]

    def wait(self, pattern, timeout):
        """The first new line matching the regex, None on timeout."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            for line in self.read():
                if re.search(pattern, line):
                    return line
            time.sleep(0.02)
        return None


def run_case(pipe, log, weapon, clicks):
    """The server times (ms) of the shots, None if the weapon was not ready."""
    request(pipe, "release")
    request(pipe, "set scr_test_case " + weapon)
    if not log.wait(r"CASE %s READY" % weapon, 10):
        return None

    events = sorted([(t, "+attack") for t, _ in clicks] + [(t + length, "-attack") for t, length in clicks])
    start = time.perf_counter()
    for t, command in events:
        while time.perf_counter() < start + t:
            time.sleep(0.001)
        request(pipe, command)
    time.sleep(0.4)
    return [int(line.split()[2]) for line in log.read() if line.startswith("SHOT %s " % weapon)]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "semiauto_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    parser.add_argument("--weapons", default=",".join(list(SEMIAUTO) + OTHERS), help="weapons to test, separated by commas")
    args = parser.parse_args()

    with testlib.Session("test_semiauto", args.out, keep=args.keep) as session:
        pipe = session.start_game()
        log = Log()
        ready = log.wait(r"READY .* with 2 bots", 90)
        check(bool(ready), "the player is spawned and the 2 bots stand")
        weapons = args.weapons.split(",") if ready else []
        others = {}
        for protocol, name in ((7, "fix"), (6, "vanilla")):
            request(pipe, "set g_cod2x %d" % protocol)
            time.sleep(0.5)
            for weapon in weapons:
                fast = run_case(pipe, log, weapon, FAST)
                hold = run_case(pipe, log, weapon, HOLD)
                if fast is None or hold is None:
                    check(False, weapon + ": the weapon is ready")
                    continue
                text = "g_cod2x %d (%s) %-13s fast %d of %d shots in %d ms, hold %d of 2" % (
                    protocol, name, weapon, len(fast), len(FAST), fast[-1] - fast[0] if fast else 0, len(hold))
                if weapon not in SEMIAUTO:
                    if protocol == 7:
                        others[weapon] = (len(fast), len(hold))
                        print("INFO " + text, flush=True)
                    else:
                        check(others.get(weapon) == (len(fast), len(hold)), text + " - the same as with the fix")
                elif protocol == 7:
                    slow_enough = bool(fast) and fast[-1] - fast[0] >= (len(fast) - 1) * SEMIAUTO[weapon] - TOLERANCE
                    check(len(fast) == len(FAST) and len(hold) == 2 and slow_enough, text)
                else:
                    check(len(fast) < len(FAST) and len(hold) == 1, text + " - the clicks are lost")

    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
