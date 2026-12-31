"""
Slide bug - dedicated server + a SEPARATE client (the real networked scenario, two processes).

Unlike test_slide.py (a listen server, where the client and the server are the same process), this starts a dedicated
server running the test_slide gametype and a separate client that connects to it over the loopback. The client is
driven for the movement (run forward, jump) through ITS debug pipe; the knockback case is set on the SERVER through
its debug pipe (scr_test_case is a server dvar the gametype reads); and the horizontal speed is logged by the gametype
on the SERVER (authoritative). This is the scenario the sv_running gate of the fix is meant for: the server clears the
airborne knockback bit (authoritative), the client's own prediction is never touched.

Run: [COD2X_GAME_DIR=...] python tests/test_slide_ded.py [--keep]
"""
import os
import re
import sys
import time
import argparse
import subprocess

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import testlib
from testlib import Session, request, wait_log, check
import game_pipe
import test_slide as T   # reuse: games_mark, games_since, speeds, analyse, analyse_ground

SERVER_PORT = 28960
CLIENT_PORT = 28961


def launch_client(out_dir):
    """Starts a separate client that connects to the loopback dedicated server. Its own fs_homepath keeps its logs out
    of the server's games_mp.log. Returns (process, pipe)."""
    home = os.path.join(out_dir, "client_home")
    os.makedirs(home, exist_ok=True)
    exe = os.path.join(testlib.GAME_DIR, "CoD2MP_s.exe")
    client = subprocess.Popen(
        [exe] + testlib.NO_FOCUS + [
            "+set", "r_fullscreen", "0",
            "+set", "fs_basepath", testlib.GAME_DIR,
            "+set", "fs_homepath", home,
            "+set", "fs_game", "mods/test",
            "+set", "cl_punkbuster", "0",
            "+set", "net_port", str(CLIENT_PORT),
            "+connect", "127.0.0.1:%d" % SERVER_PORT,
        ], cwd=testlib.GAME_DIR)
    print("client pid %d" % client.pid, flush=True)
    pipe = game_pipe.GamePipe(client.pid, connect_timeout=60, reply_timeout=30)
    request(pipe, "!ping")
    return client, pipe


def join(client_pipe):
    """If the connecting client did not auto-spawn, join a team through the menu (auto-assign + first weapon)."""
    for cmd in ("menus", "click MPUI_1_AUTOASSIGN", "click MPUI_1_MP40", "click MPUI_1_KAR98K"):
        try:
            request(client_pipe, cmd)
            time.sleep(0.3)
        except Exception:
            pass


def scenario(server_pipe, client_pipe, case, settle=3.5):
    mark = T.games_mark()
    time.sleep(1.0)
    request(server_pipe, "set scr_test_case " + case)
    time.sleep(0.3)
    request(client_pipe, "move forward 1500")
    time.sleep(0.55)
    request(client_pipe, "move jump")
    time.sleep(0.35)
    request(client_pipe, "release")
    time.sleep(settle)
    return T.games_since(mark)


def scenario_ground(server_pipe, settle=3.0):
    mark = T.games_mark()
    time.sleep(1.0)
    request(server_pipe, "set scr_test_case ground")
    time.sleep(settle)
    return T.games_since(mark)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(testlib.GAME_DIR, "mods", "test", "out_slide_ded"))
    ap.add_argument("--keep", action="store_true")
    args = ap.parse_args()

    client = None
    with Session("test_slide", args.out, dedicated=True, keep=args.keep) as s:
        server_pipe = s.start_game()
        time.sleep(2.5)                                  # let the dedicated server load the map
        client, client_pipe = launch_client(args.out)

        # The gametype spawns the first connecting non-bot player as "you" and logs SLIDEREADY from onReady.
        try:
            wait_log(server_pipe, r"SLIDEREADY \d+ z=-?\d+", 30)
        except Exception:
            print("no SLIDEREADY yet, trying to join a team via the menu...", flush=True)
            join(client_pipe)
            wait_log(server_pipe, r"SLIDEREADY \d+ z=-?\d+", 40)

        m = re.search(r"SLIDEREADY \d+ z=(-?\d+)", T.games_since(0))
        ground_z = int(m.group(1))
        print("ready (dedicated server + separate client), ground z = %d" % ground_z, flush=True)

        ground = T.analyse_ground("GROUND standing hit", scenario_ground(server_pipe))
        control = T.analyse("CONTROL run+jump", scenario(server_pipe, client_pipe, "control"), ground_z)
        air = T.analyse("AIR   run+jump+hit", scenario(server_pipe, client_pipe, "air"), ground_z)

        if control and air:
            print("\nSUMMARY (dedicated+client): control slides ~%d u / %d ms | air slides ~%d u / %d ms"
                  % (control["dist"], control["stop_ms"], air["dist"], air["stop_ms"]), flush=True)
            check(air["dist"] <= control["dist"] * 1.6,
                  "air hit landing slide is within a normal landing on a dedicated server (slide bug fixed): %d vs %d units"
                  % (air["dist"], control["dist"]))

        if client:
            try:
                request(client_pipe, "quit")
            except Exception:
                pass
            time.sleep(1)
            if client.poll() is None:
                client.terminate()

    if client and client.poll() is None:
        client.kill()
    sys.exit(s.exit_code())


if __name__ == "__main__":
    main()
