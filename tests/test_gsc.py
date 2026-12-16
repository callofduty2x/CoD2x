"""
End-to-end test of the GSC functions of CoD2x that need no client (test mod tests/mods/test_gsc) on a dedicated server.

  1. Starts a dedicated server with the mod, it loads mp_toujane
  2. The gametype runs its checks once the map starts: values passed between the scripts and CoD2x (debug functions
     test_return* and test_getAll), stripColorCodes, player methods on a bot (test_playerGetName, getIp, getHWID, ...)
     and writes "CHECK PASS|FAIL <text>" lines and "TESTS DONE checks=<n> failed=<n>" (zPAM changes the map once
     after the first load and can cut off the first run - only the checks after the last "TESTS START" count)
  3. Reports each check, quits the server

Needs a debug build (the pipe and the test_* functions exist only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_gsc.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the server crashed.
Output: console_mp.log, games_mp.log in DIR (default bin/windows/mods/test/gsc_results).
"""

import argparse
import os
import re
import sys

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, wait_log  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "gsc_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the server at the end")
    args = parser.parse_args()

    with testlib.Session("test_gsc", args.out, dedicated=True, keep=args.keep) as session:
        pipe = session.start_game()
        print("--- waiting for the map and the checks of the gametype", flush=True)
        wait_log(pipe, r"TESTS DONE checks=\d+ failed=\d+", 120)

        with open(testlib.GAMES_LOG, "r", encoding="utf-8", errors="replace") as f:
            text = f.read()
        # zPAM changes the map once after the first load, a cut off first run is ignored
        text = text[text.rfind("TESTS START"):]
        for result, line in re.findall(r"CHECK (PASS|FAIL) (.*?)\s*$", text, re.MULTILINE):
            check(result == "PASS", line)
        done = re.search(r"TESTS DONE checks=(\d+) failed=(\d+)", text)
        check(done is not None and int(done.group(1)) > 0, "the gametype ran %s checks" % (done.group(1) if done else "no"))

    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
