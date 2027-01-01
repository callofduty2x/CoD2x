"""
End-to-end test of the sensitivity while aiming down the sights (src/mss32/mouse.cpp): sensitivity_ads for weapons
without a scope, sensitivity_scope for the ones with a scope. It uses the test mod tests/mods/test_fastreload, which gives
the weapon of a case, and is driven through the control pipe of the debug game (tests/testlib.py).

The mouse is moved by writing into the mouse counters of the game (the window has no focus), cl_showMouseRate 1 prints the
sensitivity the game used for that move.

Checks for the kar98k (iron sights), the kar98k sniper (scope) and the colt (iron sights, aiming does not change the fov):
  - not aimed: both cvars change nothing
  - aimed, both cvars 1: the sensitivity of the original game, lower with the zoom (the same for the colt)
  - aimed: the cvar of the weapon multiplies it, the other one changes nothing; for the colt both change nothing
Then, after a disconnect to the main menu, Options - Controls - Mouse: the slider of the cvar is there, there are no keys
and every row is above the Back button.

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_sensitivity.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: a screenshot of the page and the logs in DIR (default bin/windows/mods/test/sensitivity_results).
"""

import argparse
import ctypes
import os
import re
import sys
import time
from ctypes import wintypes

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, check_open, dvar, is_open, request, step, wait_log, wait_until  # noqa: E402

SENSITIVITY = 5.0
MOUSE_DX = 0x98FDA8     # cl_mouseDx[2] (mouse.cpp)
ROW_HEIGHT, BACK_HEIGHT = 15, 20    # of the Options menu (cod2x_options.h)
CASES = [               # weapon, its cvar, the cvar of the other weapons, aiming zooms
    ("kar98k_mp", "sensitivity_ads", "sensitivity_scope", True),
    ("kar98k_sniper_mp", "sensitivity_scope", "sensitivity_ads", True),
    ("colt_mp", "sensitivity_ads", "sensitivity_scope", False),     # adsZoomFov 80 = cg_fov, like all pistols
]

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.WriteProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]


def move_mouse(process):
    """One count to the right in both buffers of the mouse, the next frame reads one of them."""
    data = (ctypes.c_int * 2)(1, 1)
    if not kernel32.WriteProcessMemory(int(process._handle), MOUSE_DX, data, ctypes.sizeof(data), None):
        raise ctypes.WinError(ctypes.get_last_error())


def used_sensitivity(pipe, process):
    """The sensitivity the game uses for a move of the mouse now."""
    marker = "sensitivity-%d" % time.monotonic_ns()
    request(pipe, "echo " + marker)

    def read():
        move_mouse(process)
        time.sleep(0.05)
        lines = request(pipe, "!log 50")
        start = max((i for i, line in enumerate(lines) if marker in line), default=len(lines))
        values = [m.group(1) for m in (re.search(r"[\d.]+ : ([\d.]+)\s*$", line) for line in lines[start:]) if m]
        return values and float(values[-1])

    value = wait_until(read, 5, 0.05)
    if not value:
        raise RuntimeError("the game did not print the sensitivity of the move")
    return value


def set_cvars(pipe, **values):
    for name, value in values.items():
        request(pipe, "set %s %g" % (name, value))


def near(a, b):
    return abs(a - b) <= 0.002 * max(abs(a), abs(b))


def test_weapon(pipe, process, weapon, own, other, zooms):
    request(pipe, "set scr_test_case " + weapon)
    wait_log(pipe, r"CASE %s READY" % weapon, 15)

    # Not the value of the cvar sensitivity: the game scales it with the fov of the view also without aiming
    set_cvars(pipe, **{own: 1, other: 1})
    hip = used_sensitivity(pipe, process)
    set_cvars(pipe, **{own: 0.5, other: 3})
    used = used_sensitivity(pipe, process)
    check(near(used, hip), "%s not aimed, %s 0.5, %s 3: %.3f, not changed (%.3f)" % (weapon, own, other, used, hip))

    request(pipe, "toggleads")
    time.sleep(1.5)     # the weapon is fully aimed
    set_cvars(pipe, **{own: 1, other: 1})
    original = used_sensitivity(pipe, process)
    if zooms:
        check(original < hip * 0.99, "%s aimed: %.3f, lower with the zoom" % (weapon, original))
    else:
        check(near(original, hip), "%s aimed: %.3f, the same without a zoom" % (weapon, original))

    for value in (0.5, 2):
        set_cvars(pipe, **{own: value})
        used = used_sensitivity(pipe, process)
        expected = original * value if zooms else original
        check(near(used, expected), "%s aimed, %s %g: %.3f%s" % (weapon, own, value, used, "" if zooms else ", not changed"))

    set_cvars(pipe, **{own: 1, other: 3})
    used = used_sensitivity(pipe, process)
    check(near(used, original), "%s aimed, %s 3: %.3f, not changed" % (weapon, other, used))
    request(pipe, "leaveads")


def item_centers(lines, name):
    """The y of the centers of the items with the name, from the lines of "menus": "   118  330  options_label   COD2X_DESKTOP_CURSOR"."""
    found = (re.match(r"\s+[\d.-]+\s+([\d.-]+)\s+%s\s" % name, line) for line in lines)
    return [float(m.group(1)) for m in found if m]


def test_menu(pipe, out):
    if not wait_until(lambda: is_open(pipe, "MENU_OPTIONS"), 15):
        raise RuntimeError("the main menu is not open")
    check(dvar(pipe, "sensitivity_ads") is not None, "sensitivity_ads exists in the main menu")
    step(pipe, "click MENU_OPTIONS")
    time.sleep(0.3)
    step(pipe, "click MENU_CONTROLS")
    check_open(pipe, "options_controls_look", True, "Options - Controls - Mouse is open")
    lines = request(pipe, "menus")
    check(any("sensitivity_ads" in line for line in lines), "the page has the slider of sensitivity_ads")
    check(not any("options_bind" in line for line in lines), "the page has no keys")
    last_row = max(item_centers(lines, "options_label"), default=0)
    back = min(item_centers(lines, "options_back"), default=0)
    check(0 < last_row + ROW_HEIGHT / 2 <= back - BACK_HEIGHT / 2, "the last row (y %g) is above the Back button (y %g)" % (last_row, back))
    testlib.screenshot(pipe, out, "01_mouse", settle=0.5)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "sensitivity_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    args = parser.parse_args()

    sys.stdout.reconfigure(encoding="utf-8", errors="replace")     # the console lines of the game
    with testlib.Session("test_fastreload", args.out, keep=args.keep) as session:
        pipe = session.start_game()
        wait_log(pipe, r"READY .* with 2 bots", 90)
        set_cvars(pipe, cg_fov=80, sensitivity=SENSITIVITY, cl_mouseAccel=0, m_filter=0, cl_showMouseRate=1)
        for case in CASES:
            test_weapon(pipe, session.game, *case)
        pipe.request("disconnect")      # replies with an error: the engine ends the command with Com_Error (ERR_DISCONNECT)
        test_menu(pipe, session.out_dir)
    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
