"""
End-to-end test of the monitor the windowed game picks its resolutions from (src/mss32/window.cpp, R_GetMonitorFromCvars),
driven through the control pipe of the debug game (tools/game_pipe.py).

The renderer registers r_mode as a list of the display modes of one monitor. A saved r_mode that is not in the list is
replaced by the first mode of the list. Vanilla picks the monitor under the outer corner of the window (vid_xpos,
vid_ypos), which with the invisible resize border of the window is often a neighbour monitor: a window at the left edge
of a landscape monitor got the modes of the portrait monitor next to it and started as 664x1176.

The cases are generated from the monitors of this computer (the more monitors of different sizes, the better):
  - a window at the edges and corners of every monitor, a few pixels over them
  - a window that is by its larger part on the neighbour monitor
  - a window outside of all monitors
  - a borderless window (r_mode = the size of the monitor) on every monitor
  - one game: vid_restart, a new r_mode + vid_restart, the window moved over an edge + vid_restart
For every case the game is started with "+set vid_xpos X +set vid_ypos Y +set r_mode WxH" and its own fs_homepath (the
profile config and the logs of bin/windows are not touched), then r_mode, the size of the client area and the style of
the window are compared with what the monitor that holds the largest part of the window gives.

Needs a debug build (the pipe exists only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_window_monitor.py [--out DIR] [--only TEXT] [--list]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
"""

import argparse
import ctypes
import os
import re
import shutil
import subprocess
import sys
import time
from ctypes import wintypes

sys.dont_write_bytecode = True
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import game_pipe  # noqa: E402

GAME_DIR = os.path.join(ROOT, "bin", "windows")

WS_CAPTION = 0x00C00000
WINDOW_STYLE = 0x00CF0000           # WS_CAPTION | WS_SYSMENU | WS_OVERLAPPEDWINDOW of R_CreateWindow
GWL_STYLE = -16
MONITOR_DEFAULTTONULL = 0
MONITOR_DEFAULTTOPRIMARY = 1
SWP_NOSIZE, SWP_NOZORDER, SWP_NOACTIVATE = 0x1, 0x4, 0x10

user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SetProcessDPIAware()


class MONITORINFOEX(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.DWORD), ("rcMonitor", wintypes.RECT), ("rcWork", wintypes.RECT),
                ("dwFlags", wintypes.DWORD), ("szDevice", wintypes.WCHAR * 32)]


class DEVMODE(ctypes.Structure):
    _fields_ = [("dmDeviceName", wintypes.WCHAR * 32), ("dmSpecVersion", wintypes.WORD), ("dmDriverVersion", wintypes.WORD),
                ("dmSize", wintypes.WORD), ("dmDriverExtra", wintypes.WORD), ("dmFields", wintypes.DWORD),
                ("dmPosition", wintypes.POINTL), ("dmDisplayOrientation", wintypes.DWORD), ("dmDisplayFixedOutput", wintypes.DWORD),
                ("dmColor", wintypes.SHORT), ("dmDuplex", wintypes.SHORT), ("dmYResolution", wintypes.SHORT),
                ("dmTTOption", wintypes.SHORT), ("dmCollate", wintypes.SHORT), ("dmFormName", wintypes.WCHAR * 32),
                ("dmLogPixels", wintypes.WORD), ("dmBitsPerPel", wintypes.DWORD), ("dmPelsWidth", wintypes.DWORD),
                ("dmPelsHeight", wintypes.DWORD), ("dmDisplayFlags", wintypes.DWORD), ("dmDisplayFrequency", wintypes.DWORD),
                ("dmICMMethod", wintypes.DWORD), ("dmICMIntent", wintypes.DWORD), ("dmMediaType", wintypes.DWORD),
                ("dmDitherType", wintypes.DWORD), ("dmReserved1", wintypes.DWORD), ("dmReserved2", wintypes.DWORD),
                ("dmPanningWidth", wintypes.DWORD), ("dmPanningHeight", wintypes.DWORD)]


MONITORENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMONITOR, wintypes.HDC, ctypes.POINTER(wintypes.RECT), wintypes.LPARAM)
WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumDisplayMonitors.argtypes = [wintypes.HDC, ctypes.c_void_p, MONITORENUMPROC, wintypes.LPARAM]
user32.GetMonitorInfoW.argtypes = [wintypes.HMONITOR, ctypes.POINTER(MONITORINFOEX)]
user32.EnumDisplaySettingsW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, ctypes.POINTER(DEVMODE)]
user32.MonitorFromRect.argtypes = [ctypes.POINTER(wintypes.RECT), wintypes.DWORD]
user32.MonitorFromRect.restype = wintypes.HMONITOR
user32.MonitorFromPoint.argtypes = [wintypes.POINT, wintypes.DWORD]
user32.MonitorFromPoint.restype = wintypes.HMONITOR
user32.AdjustWindowRectEx.argtypes = [ctypes.POINTER(wintypes.RECT), wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
user32.EnumWindows.argtypes = [WNDENUMPROC, wintypes.LPARAM]
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wintypes.UINT]
user32.IsWindowVisible.argtypes = [wintypes.HWND]

results = []        # (ok, text)


def check(ok, text):
    results.append((ok, text))
    print(("  PASS " if ok else "  FAIL ") + text, flush=True)


class Monitor:
    def __init__(self, handle):
        info = MONITORINFOEX()
        info.cbSize = ctypes.sizeof(info)
        user32.GetMonitorInfoW(handle, ctypes.byref(info))
        self.handle = handle
        self.name = info.szDevice.replace("\\\\.\\", "")
        self.primary = bool(info.dwFlags & 1)
        self.left, self.top = info.rcMonitor.left, info.rcMonitor.top
        self.width = info.rcMonitor.right - info.rcMonitor.left
        self.height = info.rcMonitor.bottom - info.rcMonitor.top
        self.work_left, self.work_top = info.rcWork.left, info.rcWork.top
        # The modes as the renderer lists them: 32 bit, sorted by the width and the height, at least 640x480
        modes = set()
        mode = DEVMODE()
        mode.dmSize = ctypes.sizeof(mode)
        index = 0
        while user32.EnumDisplaySettingsW(info.szDevice, index, ctypes.byref(mode)):
            if mode.dmBitsPerPel == 32 and mode.dmPelsWidth >= 640 and mode.dmPelsHeight >= 480:
                modes.add((mode.dmPelsWidth, mode.dmPelsHeight))
            index += 1
        self.modes = sorted(modes)

    def window_mode(self):
        """A mode for a window that is clearly smaller than the monitor: the largest one up to 60 % of its size."""
        fits = [m for m in self.modes if m[0] <= self.width * 0.6 and m[1] <= self.height * 0.6]
        return max(fits, key=lambda m: m[0] * m[1]) if fits else self.modes[0]

    def __str__(self):
        return "%s %dx%d at (%d, %d)%s" % (self.name, self.width, self.height, self.left, self.top, " primary" if self.primary else "")


def get_monitors():
    handles = []
    user32.EnumDisplayMonitors(None, None, MONITORENUMPROC(lambda h, dc, rect, data: handles.append(h) or True), 0)
    return [Monitor(h) for h in handles]


def frame_size(width, height):
    """Size of the window with borders for a client area."""
    rect = wintypes.RECT(0, 0, width, height)
    user32.AdjustWindowRectEx(ctypes.byref(rect), WINDOW_STYLE, False, 0)
    return rect.right - rect.left, rect.bottom - rect.top


def monitor_of_window(monitors, x, y, mode):
    """The monitor with the largest part of the window (corner x y, client area mode), the primary one for a window outside."""
    width, height = frame_size(*mode)
    rect = wintypes.RECT(x, y, x + width, y + height)
    handle = user32.MonitorFromRect(ctypes.byref(rect), MONITOR_DEFAULTTONULL)
    for m in monitors:
        if m.handle == handle:
            return m, True
    return next(m for m in monitors if m.primary), False


def monitor_of_point(monitors, x, y):
    handle = user32.MonitorFromPoint(wintypes.POINT(x, y), MONITOR_DEFAULTTOPRIMARY)
    return next(m for m in monitors if m.handle == handle)


def mode_text(mode):
    return "%dx%d" % mode


def game_window(pid, timeout=20):
    """The visible main window (class CoD2) of the game."""
    found = []

    def callback(hwnd, data):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        name = ctypes.create_unicode_buffer(64)
        user32.GetClassNameW(hwnd, name, 64)
        if owner.value == pid and name.value == "CoD2" and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True

    deadline = time.monotonic() + timeout
    while True:
        user32.EnumWindows(WNDENUMPROC(callback), 0)
        if found or time.monotonic() > deadline:
            return found[0] if found else None
        time.sleep(0.25)


def window_state(hwnd):
    rect, client = wintypes.RECT(), wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(rect))
    user32.GetClientRect(hwnd, ctypes.byref(client))
    return {"rect": (rect.left, rect.top, rect.right, rect.bottom), "client": (client.right, client.bottom),
            "caption": (user32.GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION}


def request(pipe, line, reply_timeout=30):
    pipe.reply_timeout = reply_timeout
    ok, output, error = pipe.request(line)
    if not ok:
        raise RuntimeError("%r failed: %s" % (line, error))
    return output


def dvar_value(pipe, name):
    for line in request(pipe, "!dvar " + name):
        if line.startswith("value="):
            return line[len("value="):]
    return None


class Game:
    """One game with its own fs_homepath, started with a window position and a mode."""

    def __init__(self, home, x, y, mode):
        shutil.rmtree(home, ignore_errors=True)
        os.makedirs(home)
        self.process = subprocess.Popen(
            [os.path.join(GAME_DIR, "CoD2MP_s.exe"), "+set", "fs_homepath", home, "+set", "r_fullscreen", "0",
             "+set", "vid_xpos", str(x), "+set", "vid_ypos", str(y), "+set", "r_mode", mode_text(mode)], cwd=GAME_DIR)
        self.pipe = game_pipe.GamePipe(self.process.pid, connect_timeout=60, reply_timeout=30)
        request(self.pipe, "!ping")

    def close(self):
        if self.process.poll() is None:
            try:
                game_pipe.GamePipe(self.process.pid, connect_timeout=5, reply_timeout=5).request("quit")
            except Exception:
                pass    # quit gets no reply
            try:
                self.process.wait(20)
            except subprocess.TimeoutExpired:
                self.process.kill()


def check_window(monitors, game, what, x, y, mode):
    """Compares r_mode and the window of the game with the monitor that holds the largest part of the window at x y."""
    monitor, on_screen = monitor_of_window(monitors, x, y, mode)
    expected = mode if mode in monitor.modes else monitor.modes[0]
    borderless = expected == (monitor.width, monitor.height)

    r_mode = dvar_value(game.pipe, "r_mode")
    hwnd = game_window(game.process.pid)
    if not hwnd:
        check(False, "%s: no game window" % what)
        return
    state = window_state(hwnd)
    check(r_mode == mode_text(expected), "%s: r_mode %s (expected %s, modes of %s)" % (what, r_mode, mode_text(expected), monitor.name))
    if borderless:
        rect = (monitor.left, monitor.top, monitor.left + monitor.width, monitor.top + monitor.height)
        check(not state["caption"] and state["rect"] == rect, "%s: borderless window %s covers %s %s" % (what, state["rect"], monitor.name, rect))
    else:
        check(state["caption"] and state["client"] == expected, "%s: client area %s (expected %s, with a title bar)" %
              (what, mode_text(state["client"]), mode_text(expected)))
        if on_screen:
            check(state["rect"][:2] == (x, y), "%s: window corner %s (expected %s)" % (what, state["rect"][:2], (x, y)))
        else:
            primary = next(m for m in monitors if m.primary)
            check(state["rect"][:2] == (primary.work_left, primary.work_top), "%s: window outside of the monitors moved to %s" % (what, state["rect"][:2]))


def build_cases(monitors):
    """(name, x, y, mode) of the games started with a position."""
    cases = []
    for m in monitors:
        mode = m.window_mode()
        width, height = frame_size(*mode)
        right, bottom = m.left + m.width, m.top + m.height
        places = [
            ("left edge, 12 px over", m.left - 12, m.top),
            ("top left corner, 4 and 8 px over", m.left - 4, m.top - 8),
            ("top left corner, 8 px over", m.left - 8, m.top - 8),
            ("top edge, 8 px over", m.left + 100, m.top - 8),
            ("left edge lower, 12 px over", m.left - 12, m.top + m.height // 3),
            ("right edge, 40 % over", right - width * 6 // 10, m.top + 50),
            ("bottom right corner, 30 % over", right - width * 7 // 10, bottom - height * 7 // 10),
            ("center", m.left + (m.width - width) // 2, m.top + (m.height - height) // 2),
            ("left edge, 70 % over", m.left - width * 7 // 10, m.top + 50),
        ]
        for name, x, y in places:
            cases.append(("%s %s: %s" % (m.name, mode_text(mode), name), x, y, mode))
        cases.append(("%s: borderless" % m.name, m.left, m.top, (m.width, m.height)))
    primary = next(m for m in monitors if m.primary)
    cases.append(("outside of all monitors", -32000, -32000, primary.window_mode()))
    return cases


def run_case(monitors, home, name, x, y, mode):
    expected, _ = monitor_of_window(monitors, x, y, mode)
    corner = monitor_of_point(monitors, x, y)
    print("\n%s - %s at (%d, %d): window on %s, corner on %s" % (name, mode_text(mode), x, y, expected.name, corner.name), flush=True)
    game = Game(home, x, y, mode)
    try:
        check_window(monitors, game, "start", x, y, mode)
    finally:
        game.close()


def run_restart_case(monitors, home):
    """One game on the primary monitor: vid_restart, a new mode, the window moved over the left and top edge."""
    primary = next(m for m in monitors if m.primary)
    mode = primary.window_mode()
    smaller = [m for m in primary.modes if m[0] < mode[0] and m[1] < mode[1]]
    x, y = primary.left - 12, primary.top
    print("\nrestarts - %s at (%d, %d) on %s" % (mode_text(mode), x, y, primary.name), flush=True)
    game = Game(home, x, y, mode)
    try:
        check_window(monitors, game, "start", x, y, mode)

        request(game.pipe, "vid_restart", 60)
        time.sleep(2)
        check_window(monitors, game, "vid_restart", x, y, mode)

        if smaller:
            mode = smaller[-1]
            request(game.pipe, "r_mode " + mode_text(mode))
            request(game.pipe, "vid_restart", 60)
            time.sleep(2)
            check_window(monitors, game, "r_mode %s + vid_restart" % mode_text(mode), x, y, mode)

        for name, x, y in (("moved 4 and 8 px over the top left corner", primary.left - 4, primary.top - 8),
                           ("moved 12 px over the left edge, lower", primary.left - 12, primary.top + 300),
                           ("moved inside", primary.left + 200, primary.top + 100)):
            hwnd = game_window(game.process.pid)
            user32.SetWindowPos(hwnd, None, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)
            time.sleep(0.5)
            moved = (dvar_value(game.pipe, "vid_xpos"), dvar_value(game.pipe, "vid_ypos")) == (str(x), str(y))
            check(moved, "%s: vid_xpos / vid_ypos follow the window" % name)
            request(game.pipe, "vid_restart", 60)
            time.sleep(2)
            check_window(monitors, game, name + " + vid_restart", x, y, mode)
    finally:
        game.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out", default=os.path.join(GAME_DIR, "mods", "test", "window_monitor_results"))
    parser.add_argument("--only", help="run only the cases with this text in the name")
    parser.add_argument("--list", action="store_true", help="print the monitors and the cases, start nothing")
    args = parser.parse_args()

    monitors = get_monitors()
    print("Monitors:")
    for m in monitors:
        print("  %s - window mode %s, modes %s" % (m, mode_text(m.window_mode()), " ".join(mode_text(x) for x in m.modes)))

    cases = build_cases(monitors) + [("restarts", None, None, None)]
    if args.only:
        cases = [c for c in cases if args.only.lower() in c[0].lower()]
    if args.list:
        for name, x, y, mode in cases:
            if mode:
                window, _ = monitor_of_window(monitors, x, y, mode)
                corner = monitor_of_point(monitors, x, y)
                print("%-60s %-10s at (%6d, %6d)  window on %s, corner on %s%s" % (name, mode_text(mode), x, y, window.name, corner.name,
                                                                                   "  <- differs" if window != corner else ""))
            else:
                print(name)
        return 0

    home = os.path.join(os.path.abspath(args.out), "home")
    crashed = False
    for name, x, y, mode in cases:
        try:
            if mode:
                run_case(monitors, home, name, x, y, mode)
            else:
                run_restart_case(monitors, home)
        except game_pipe.GameCrashed as e:
            check(False, "%s: the game crashed: %s" % (name, e))
            crashed = True
            break
        except Exception as e:
            check(False, "%s: %s: %s" % (name, type(e).__name__, e))

    failed = [t for ok, t in results if not ok]
    print("\n%d checks, %d failed" % (len(results), len(failed)))
    for t in failed:
        print("  FAIL " + t)
    if crashed:
        print("The game crashed and shows the crash dialog - inspect it, then stop it")
        return 2
    return 1 if failed or not results else 0


if __name__ == "__main__":
    sys.exit(main())
