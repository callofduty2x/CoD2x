"""
A running client that is changed to a dedicated server (test mod tests/mods/test_dedicated, tests/testlib.py).

The game crashed when the first map started: SV_SpawnServer loads the menus of a match (ui_mp/ingame.txt) once, but the
client and its renderer are shut down by then, and a menu keyword that asks the renderer ("background" registers a
material) called a NULL pointer. The mod has such a ui_mp/wm_quickmessage.menu, like zPAM.

Cases, each in a new game (a dedicated server can not be changed back):
  console   the client in the main menu, "set dedicated 1" and "devmap" in the console: the map starts, no menu file is
            loaded, a second map and a map_restart work
  menu      the same from the menu Start New Server with Dedicated: LAN
  listen    a listen server (dedicated 0) loads the menus of the match as before and its client plays
  started   a server started with +set dedicated 1 starts its map as before

Dedicated 2 (internet) is not started: the server would be announced to the master servers (sv_master1 and 2 are read
only). It takes the same path, only the heartbeats differ.

Usage (64-bit Python, from the repo root, needs a debug build: make build_win DEBUG=1):
  python tests/test_dedicated.py [--out DIR] [--case NAME] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
"""

import argparse
import os
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, dvar, request, step  # noqa: E402

MAP = "mp_toujane"
MENU = "Loading 'ui_mp/wm_quickmessage.menu'"


def wait_server(pipe, map_name=MAP, timeout=90):
    """Waits until the server runs the map, None = any map (the game answers again when the map is loaded)."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            if dvar(pipe, "sv_running") == "1" and (map_name is None or dvar(pipe, "mapname") == map_name):
                return True
        except TimeoutError:
            pass
        time.sleep(0.5)
    return False


def check_dedicated(pipe, console, mark, how, map_name=MAP):
    check(wait_server(pipe, map_name), "%s: the server runs %s" % (how, dvar(pipe, "mapname")))
    check(dvar(pipe, "dedicated") == "1", "%s: dedicated is %s" % (how, dvar(pipe, "dedicated")))
    check(MENU not in console.since(mark), "%s: the menus of a match are not loaded" % how)
    request(pipe, "map_restart", 90)
    request(pipe, "devmap " + MAP, 90)
    time.sleep(2)
    check(wait_server(pipe) and request(pipe, "!ping") == ["pong"], "%s: map_restart and a second map work" % how)


def case_console(session, console):
    pipe = session.start_game()
    mark = console.mark()
    request(pipe, "set dedicated 1")
    request(pipe, "devmap " + MAP, 90)
    check_dedicated(pipe, console, mark, "console")
    return pipe


def case_menu(session, console):
    pipe = session.start_game()
    mark = console.mark()
    step(pipe, "click MENU_START_NEW_SERVER")
    time.sleep(0.5)
    request(pipe, "set ui_dedicated 1")     # Dedicated: LAN
    step(pipe, "click accept")              # Start, with the map selected in the list
    check_dedicated(pipe, console, mark, "menu", None)
    return pipe


def case_listen(session, console):
    pipe = session.start_game()
    mark = console.mark()
    request(pipe, "devmap " + MAP, 120)
    check(bool(testlib.wait_until(lambda: "clientStateName=ACTIVE" in request(pipe, "!state")[0], 60)),
          "listen: the client of the listen server plays")
    check(MENU in console.since(mark), "listen: the menus of a match are loaded")
    return pipe


def case_started(session, console):
    session.dedicated = True
    try:
        pipe = session.start_game("+devmap", MAP)
    finally:
        session.dedicated = False
    check(wait_server(pipe), "started: a server started with +set dedicated 1 runs %s" % MAP)
    return pipe


CASES = {"console": case_console, "menu": case_menu, "listen": case_listen, "started": case_started}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "dedicated_results"))
    parser.add_argument("--case", action="append", choices=list(CASES), help="only this case (repeatable)")
    parser.add_argument("--keep", action="store_true", help="leave the last game running")
    args = parser.parse_args()
    names = args.case or list(CASES)

    with testlib.Session("test_dedicated", args.out, keep=args.keep) as session:
        console = testlib.ConsoleLog(testlib.CONSOLE_LOG)
        for name in names:
            print("--- " + name, flush=True)
            pipe = CASES[name](session, console)
            if not (args.keep and name == names[-1]):
                testlib.quit_game(pipe, session.game)

    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
