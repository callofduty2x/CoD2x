"""
End-to-end test of the values next to the sliders of the options, which can be typed (src/mss32/editfield_number.cpp,
menu_dvar_setTypedValue in menu_dvar.cpp), driven through the control pipe of the debug game (tests/testlib.py).

Checks:
  - a click on the value selects it, a typed number and Enter set the cvar; nothing is set before Enter
  - ESC, an empty text and "-" leave the cvar as it was, a value that is not changed keeps all its decimals
  - only a number can be typed or pasted, a comma is a dot
  - a click elsewhere sets the number: also a click on the slider, the reset button or the value of another row
  - a number out of the slider is set if the cvar allows it, else the nearest allowed one
  - one number of a cvar ("name[1]"), a divided ("name/1000") and a reversed one ("1-name")
  - the value of a disabled slider can not be edited
  - the timer resolution 0.54

The clipboard of the user is used by the test: its text is put back at the end.

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_slider_value.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots in DIR (default bin/windows/mods/test/slider_value_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from test_editfield import CTRL_V, get_clipboard, set_clipboard  # noqa: E402
from testlib import check, check_open, dvar, is_open, request, step, wait_until  # noqa: E402


def items(pipe, name):
    """The shown items with the name: {cvar: (x, y, disabled)}, x and y of their centers."""
    found = {}
    for line in request(pipe, "menus"):
        m = re.match(r"\s*([\d.-]+)\s+([\d.-]+)\s+%s\s.*?dvar (\S+)(\s+\(disabled\))?" % name, line)
        if m:
            found[m.group(3)] = (float(m.group(1)), float(m.group(2)), bool(m.group(4)))
    return found


def click_value(pipe, cvar):
    x, y, _ = items(pipe, "options_slider_value")[cvar]
    step(pipe, "click %g %g" % (x, y))


def is_editing(pipe):
    return any("ui_sliderValue" in line for line in request(pipe, "menus"))


def type_value(pipe, cvar, text, *keys):
    """Clicks on the value, types the text over it and presses the keys."""
    click_value(pipe, cvar)
    step(pipe, 'type "%s"' % text, *["key " + key for key in keys])
    time.sleep(0.2)


def near(pipe, cvar, expected):
    value = dvar(pipe, cvar)
    return value is not None and abs(float(value) - expected) < 1e-5 * max(1, abs(expected))


def check_value(pipe, cvar, expected, text):
    check(near(pipe, cvar, expected), "%s: %s = %s, expected %g" % (text, cvar, dvar(pipe, cvar), expected))


def open_page(pipe, tab, section, page):
    step(pipe, "click " + tab)
    time.sleep(0.3)
    if section:
        step(pipe, "click " + section)
    check_open(pipe, page, True, "%s is open" % page)
    time.sleep(0.3)


def test_look(pipe, out):
    open_page(pipe, "MENU_CONTROLS", None, "options_controls_look")
    request(pipe, "set sensitivity 5")
    request(pipe, "set sensitivity_MG 1")
    request(pipe, "set sensitivity_scope 1")

    click_value(pipe, "sensitivity")
    check(is_editing(pipe) and dvar(pipe, "ui_sliderValue") == "5.00", "a click edits the value: %r" % dvar(pipe, "ui_sliderValue"))
    testlib.screenshot(pipe, out, "01_selected", settle=0.1)
    step(pipe, 'type "3.217"')
    check(dvar(pipe, "ui_sliderValue") == "3.217", "the number is typed over the old one: %r" % dvar(pipe, "ui_sliderValue"))
    check_value(pipe, "sensitivity", 5, "not set before Enter")
    step(pipe, "key ENTER")
    time.sleep(0.2)
    check_value(pipe, "sensitivity", 3.217, "Enter sets it")
    check(not is_editing(pipe), "the editing ended")
    testlib.screenshot(pipe, out, "02_set", settle=0.3)

    type_value(pipe, "sensitivity", "9", "ESCAPE")
    check_value(pipe, "sensitivity", 3.217, "ESC does not set it")
    check(is_open(pipe, "options_controls_look") and not is_editing(pipe), "ESC ends only the editing")
    type_value(pipe, "sensitivity", "\x08", "ENTER")
    check_value(pipe, "sensitivity", 3.217, "an empty text")
    type_value(pipe, "sensitivity", "-", "ENTER")
    check_value(pipe, "sensitivity", 3.217, "only a minus")

    # Only numbers
    type_value(pipe, "sensitivity", "a4,x2.5-")
    check(dvar(pipe, "ui_sliderValue") == "4.25", "only a number can be typed: %r" % dvar(pipe, "ui_sliderValue"))
    step(pipe, "key ENTER")
    check_value(pipe, "sensitivity", 4.25, "the comma is a dot")
    set_clipboard("2.345 ms")
    click_value(pipe, "sensitivity")
    step(pipe, 'type "%s"' % CTRL_V, "key ENTER")
    check_value(pipe, "sensitivity", 2.345, "a pasted number")

    # Out of the slider (1 - 30) and out of the cvar (0.01 - 100)
    type_value(pipe, "sensitivity", "0.75", "ENTER")
    check_value(pipe, "sensitivity", 0.75, "under the minimum of the slider")
    type_value(pipe, "sensitivity_MG", "5000", "ENTER")
    check_value(pipe, "sensitivity_MG", 100, "over the maximum of the cvar")

    # The edited text is the drawn one: rounded to 2 decimals, or with 3 - 4 exact ones. Not changed, the cvar keeps its decimals.
    for value, text in (("0.888889", "0.89"), ("3.1234567", "3.12"), ("0.545", "0.545"), ("12", "12.00")):
        request(pipe, "set sensitivity " + value)
        before = dvar(pipe, "sensitivity")
        click_value(pipe, "sensitivity")
        check(dvar(pipe, "ui_sliderValue") == text, "%s is edited as %s: %r" % (value, text, dvar(pipe, "ui_sliderValue")))
        step(pipe, "key ENTER")
        check(dvar(pipe, "sensitivity") == before, "not changed by Enter: %s" % dvar(pipe, "sensitivity"))

    # A click elsewhere: on the value of another row, on the slider, on the reset button of the same row
    type_value(pipe, "sensitivity", "6.5")
    click_value(pipe, "sensitivity_scope")
    check_value(pipe, "sensitivity", 6.5, "a click on another value sets it")
    check(is_editing(pipe) and dvar(pipe, "ui_sliderValue") == "1.00", "the other value is edited: %r" % dvar(pipe, "ui_sliderValue"))
    step(pipe, 'type "1.5"')
    x, y, _ = items(pipe, "options_slider")["sensitivity_scope"]
    step(pipe, "click %g %g" % (x, y))
    time.sleep(0.2)
    value = float(dvar(pipe, "sensitivity_scope"))
    check(not is_editing(pipe) and abs(value - 1.5) > 0.01 and abs(value - 1) > 0.01, "a click on the slider wins: %g" % value)
    type_value(pipe, "sensitivity_scope", "2.5")
    x, y, _ = items(pipe, "options_reset")["sensitivity_scope"]
    step(pipe, "click %g %g" % (x, y))
    time.sleep(0.2)
    check_value(pipe, "sensitivity_scope", 1, "a click on the reset button wins")

    # The right button: the context menu
    x, y, _ = items(pipe, "options_slider_value")["sensitivity"]
    step(pipe, "click %g %g MOUSE2" % (x, y))
    time.sleep(0.2)
    check(any(line.startswith("item paste") for line in request(pipe, "contextmenu")) and is_editing(pipe), "the right button opens the context menu")
    step(pipe, "key ESCAPE", "key ESCAPE")
    check(not is_editing(pipe) and is_open(pipe, "options_controls_look"), "ESC closes the context menu and ends the editing")


def test_timer(pipe, out):
    open_page(pipe, "MENU_GRAPHICS", "MENU_PERFORMANCE", "options_graphics_performance")
    request(pipe, "set com_timerResolution 1")
    request(pipe, "set com_timerResolutionValue 0.5")
    time.sleep(0.3)
    type_value(pipe, "com_timerResolutionValue", "0.540", "ENTER")
    check_value(pipe, "com_timerResolutionValue", 0.54, "the timer resolution")
    type_value(pipe, "com_timerResolutionValue", "0.545", "ENTER")
    check_value(pipe, "com_timerResolutionValue", 0.545, "the timer resolution with 3 decimals")
    testlib.screenshot(pipe, out, "03_timer", settle=0.3)
    type_value(pipe, "com_timerResolutionValue", "0.1", "ENTER")
    check_value(pipe, "com_timerResolutionValue", 0.5, "under the minimum of the cvar")

    request(pipe, "set com_timerResolution 0")
    time.sleep(0.3)
    x, y, disabled = items(pipe, "options_slider_value")["com_timerResolutionValue"]
    step(pipe, "click %g %g" % (x, y))
    check(disabled and not is_editing(pipe), "the value of a disabled slider is not edited")
    request(pipe, "set com_timerResolution 1")


def test_forms(pipe, out):
    open_page(pipe, "COD2X_INTERFACE", "COD2X_LAYOUT", "options_interface_layout")
    shown = items(pipe, "options_slider_value")
    for name, cvar, text, expected in (("cg_hudChatPosition[1]", "cg_hudChatPosition", "123", "5 123"),
                                       ("cg_chatTime/1000", "cg_chatTime", "7.5", "7500"),
                                       ("cg_hudCompassOffsetX", "cg_hudCompassOffsetX", "-12.5", "-12.5")):
        if name not in shown or dvar(pipe, cvar) is None:
            check(False, "%s is on the page" % name)
            continue
        if cvar == "cg_hudChatPosition":
            request(pipe, "set cg_hudChatPosition 5 150")
        type_value(pipe, name, text, "ENTER")
        check(dvar(pipe, cvar) == expected, "%s typed %s: %s" % (name, text, dvar(pipe, cvar)))
    testlib.screenshot(pipe, out, "04_layout", settle=0.3)

    open_page(pipe, "MENU_GRAPHICS", "MENU_QUALITY", "options_graphics_quality")
    type_value(pipe, "1-r_lodScale", "0.25", "ENTER")
    check_value(pipe, "r_lodScale", 0.75, "a reversed value")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "slider_value_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running at the end")
    args = parser.parse_args()

    saved = get_clipboard()
    try:
        with testlib.Session("test_config_editor", args.out, keep=args.keep) as s:     # any mod, the game stays in the main menu
            pipe = s.start_game(mod=False)
            if not wait_until(lambda: is_open(pipe, "MENU_OPTIONS"), 15):
                raise RuntimeError("the main menu is not open")
            time.sleep(1)
            step(pipe, "click MENU_OPTIONS")
            time.sleep(0.3)
            test_look(pipe, s.out_dir)
            test_timer(pipe, s.out_dir)
            test_forms(pipe, s.out_dir)
    finally:
        set_clipboard(saved)
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
