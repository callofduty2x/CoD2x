"""
End-to-end test of cl_noprint (test mod tests/mods/test_killfeed), driven through the control pipe of the debug game
(tests/testlib.py, tools/game_pipe.py).

  1. Starts the game windowed with "+set cl_noprint 1" on the command line and loads the map - it crashed in the first frame,
     because the engine sets up the console only in the first print
  2. Runs the killfeed case e17 (game message, killfeed line, game message) and opens the console: no crash, and the console
     buffer of the client, which holds every line of the console, game messages and killfeed, stays empty
  3. Sets cl_noprint 0 and runs the case again: the messages and the killfeed line are in the buffer

The buffer is read from the memory of the game (tools/game_inspect.py), console_mp.log is written also with cl_noprint 1.

Needs a debug build (the pipe exists only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_noprint.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots, console_mp.log and games_mp.log in DIR (default bin/windows/mods/test/noprint_results).
"""

import argparse
import os
import re
import struct
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request, screenshot, wait_until # noqa: E402
import game_inspect  # noqa: E402

# Console of CoD2MP_s.exe, see src/mss32/text.cpp
CON_INITIALIZED = 0x005e1780
CONSOLE_BUFFER = 0x005e1784         # uint16 cells: color << 8 | character
CONSOLE_BUFFER_CELLS = 0x10000
CONSOLE_LINE_CELLS = 0x00601794     # cl_consoleBufferSize

MESSAGE_BEFORE = "Normal game message before the kill"
MESSAGE_AFTER = "Normal game message after the kill"


def console_lines(process):
    """The lines of the console buffer that are not empty."""
    cells = struct.unpack("<%dH" % CONSOLE_BUFFER_CELLS, process.read(CONSOLE_BUFFER, CONSOLE_BUFFER_CELLS * 2))
    width = process.u32(CONSOLE_LINE_CELLS)
    text = "".join(chr(c & 0xff) if c & 0xff >= 0x20 else " " for c in cells)
    lines = [text[i:i + width].rstrip() for i in range(0, len(text), width)]
    return [line for line in lines if line]


def run_case(pipe):
    """Runs the case e17, returns the names of the attacker and the victim."""
    def kills():
        with open(testlib.GAMES_LOG, "r", encoding="utf-8", errors="replace") as f:
            return re.findall(r"(\S+?)(?:\^7)? kills (\S+)", f.read())

    count = len(kills())
    request(pipe, "set scr_test_case e17")
    wait_until(lambda: len(kills()) > count, 10)
    found = kills()[count:]
    if not found:
        raise RuntimeError("the case e17 did not run")
    time.sleep(1)       # the messages come with the next snapshots
    return found[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "noprint_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the game at the end")
    args = parser.parse_args()

    with testlib.Session("test_killfeed", args.out, keep=args.keep) as session:
        pipe = session.start_game("+set", "cl_noprint", "1", "+set", "scr_test_auto", "0")
        process = game_inspect.Process(session.game.pid)
        check("value=1" in request(pipe, "!dvar cl_noprint"), "the game started with cl_noprint 1")
        check(process.u32(CON_INITIALIZED) == 1, "the console is set up")

        testlib.game_pipe.wait_state(pipe, ["clientStateName=ACTIVE"], 90, 0.5)
        check(True, "the client is on the map")
        time.sleep(3)   # the bots connect and are lined up

        run_case(pipe)
        request(pipe, "toggleconsole")
        screenshot(pipe, session.out_dir, "01_noprint_console")
        request(pipe, "toggleconsole")
        screenshot(pipe, session.out_dir, "02_noprint")
        lines = console_lines(process)
        check(not lines, "cl_noprint 1: nothing is printed%s" % ("" if not lines else " - %r" % lines[:5]))

        request(pipe, "set cl_noprint 0")
        attacker, victim = run_case(pipe)
        screenshot(pipe, session.out_dir, "03_print", settle=0)
        lines = console_lines(process)
        check(all(any(message in line for line in lines) for message in (MESSAGE_BEFORE, MESSAGE_AFTER)),
              "cl_noprint 0: the game messages are printed")
        check(any(attacker in line and victim in line and "kills" not in line for line in lines),
              "cl_noprint 0: the killfeed line %s - %s is printed" % (attacker, victim))
        request(pipe, "toggleconsole")
        screenshot(pipe, session.out_dir, "04_print_console")

    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
