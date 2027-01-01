"""
End-to-end test of the player name on a real older server (CoD2x 1.4.6.8, before the text codes and the UTF-8 names of
1.4.7.x), through the control pipe of the debug game (tests/testlib.py): the game connects with a name of an emoji and
a symbol and the name the server gave back is checked.

Checks:
  - the name of the player on the server (the pipe command "players"): the emoji and the symbol are a '?' each - what
    the preview of Options - Game - Player Name shows there (src/mss32/ownerdraw_name_preview.cpp)
  - the server is an older one: g_cod2x below 7, ui_textCodes 0

The older server is a game folder with the mss32.dll of the release 1.4.6.8 (--server-dir, default build/oldserver):
CoD2MP_s.exe, gfx_d3d_mp_x86_s.dll, localization.txt, version.inf, miles, main with the original iwds, and mss32.dll +
mss32_original.dll of CoD2x_1.4.6.8_windows.zip. It is started with sv_update 0 (no auto update) on a free port.

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_name_old_server.py [--out DIR] [--server-dir DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: the logs in DIR (default bin/windows/mods/test/name_old_server_results).
"""

import argparse
import ctypes
import os
import socket
import subprocess
import sys
import time
from ctypes import wintypes

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, dvar, request, wait_until  # noqa: E402

# The name and what an older server keeps of it: the emoji and the symbol are a '?' each, the spaces stay
NAME = ":fire: \U0001F525 \u2605 x"
EXPECTED = ":fire: ? ? x"


def start_server(server_dir, port):
    """The older dedicated server, its window minimized and not activated."""
    info = subprocess.STARTUPINFO()
    info.dwFlags = subprocess.STARTF_USESHOWWINDOW
    info.wShowWindow = 7    # SW_SHOWMINNOACTIVE
    return subprocess.Popen([os.path.join(server_dir, "CoD2MP_s.exe"), "+set", "dedicated", "1", "+set", "sv_update", "0",
                             "+set", "net_port", str(port), "+set", "sv_pure", "0", "+set", "g_gametype", "dm",
                             "+devmap", "mp_toujane"], cwd=server_dir, startupinfo=info)


def close_downgrade_box(pid):
    """The older mss32.dll shows the box "Version downgrade" when a newer CoD2x ran before it (the version in the
    registry) and waits for its OK: the box of the server is closed, without the focus. True if one was closed."""
    user32 = ctypes.WinDLL("user32")
    closed = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def on_window(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        title = ctypes.create_unicode_buffer(64)
        user32.GetWindowTextW(hwnd, title, 64)
        if owner.value == pid and title.value == "Version downgrade":
            user32.PostMessageW(hwnd, 0x0010, 0, 0)     # WM_CLOSE = the OK of a box with one button
            closed.append(hwnd)
        return True

    user32.EnumWindows(on_window, 0)
    return bool(closed)


def server_status(port):
    """The reply of the server to getstatus, None if it does not answer."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.settimeout(1)
        try:
            s.sendto(b"\xff\xff\xff\xffgetstatus", ("127.0.0.1", port))
            return s.recvfrom(8192)[0].decode("latin-1")
        except OSError:
            return None


def own_name(pipe):
    """The name of this client as the server gave it back (the pipe command "players"), as bytes of the game."""
    for line in request(pipe, "players"):
        if "(you)" in line:
            return line
    return None


def run(pipe, port):
    request(pipe, 'set name "%s"' % NAME)      # before the connect: it goes with the userinfo of the connect
    request(pipe, "connect 127.0.0.1:%d" % port)
    if not testlib.game_pipe.wait_state(pipe, ["clientStateName=ACTIVE"], 90, 0.5):
        raise RuntimeError("the game did not connect to the server")
    found = wait_until(lambda: EXPECTED in (own_name(pipe) or ""), 5)
    check(bool(found), "name %r is %r on the server: %r" % (NAME, EXPECTED, own_name(pipe)))
    state = " ".join(request(pipe, "!state"))
    check("g_cod2x=7" not in state and "g_cod2x=" in state, "the server is an older one: %s" % state)
    check(dvar(pipe, "ui_textCodes") == "0", "ui_textCodes is 0: %r" % dvar(pipe, "ui_textCodes"))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "name_old_server_results"))
    parser.add_argument("--server-dir", default=os.path.join(testlib.ROOT, "build", "oldserver"))
    parser.add_argument("--keep", action="store_true", help="leave the game running at the end")
    args = parser.parse_args()

    if not os.path.exists(os.path.join(args.server_dir, "CoD2MP_s.exe")):
        print("No older server in %s - see the comment of this file" % args.server_dir)
        return 1

    port = testlib.free_port()
    server = None
    try:
        with testlib.Session("test_config_editor", args.out, keep=args.keep) as s:     # any mod, it is not used
            server = start_server(args.server_dir, port)
            status = wait_until(lambda: close_downgrade_box(server.pid) and None or server_status(port), 60, 1)
            check(bool(status), "the older server runs (pid %d)" % server.pid)
            print("server: %s" % (status or "").replace("\n", " ")[:300], flush=True)
            pipe = s.start_game("+set", "name", "Player", mod=False)
            time.sleep(1)
            run(pipe, port)
    finally:
        if server and server.poll() is None:
            server.kill()
            server.wait()
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
