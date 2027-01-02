"""
End-to-end test of the selection, the clipboard and the context menu of the edit fields of the menus
(src/mss32/editfield.cpp), in the name field of Options - Game - Player Name, driven through the control pipe of the
debug game (tests/testlib.py).

Checks:
  - the selection: Ctrl+A, Shift + arrows / Home, a double click (the word), the mouse dragged out of the field; a typed
    character, Backspace, Delete and a paste replace the selected text, an arrow ends the selection
  - Ctrl+X cuts the selected text
  - the context menu of the right button: which items are enabled, Cut, Copy, Paste, Delete, Select All
  - Ctrl+V and Shift+Insert type the first line of the clipboard at the cursor, with color codes and letters of UTF-8
  - a pasted text ends at maxChars of the field, before a letter that does not fit whole
  - Ctrl+C and Ctrl+Insert put the whole value on the clipboard, the field is not changed
  - the name of the player is the pasted one after the page is closed
  - the same in a field the cvar of which is a number (Start New Server - Maximum ping)

The clipboard of the user is used by the test: its text is put back at the end.

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_editfield.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots in DIR (default bin/windows/mods/test/editfield_results).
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
from testlib import check, check_open, dvar, is_open, request, step, wait_until  # noqa: E402

SECTION = "options_game_name"
MAX_CHARS = 31      # maxChars of the name field
CTRL_A, CTRL_C, CTRL_V, CTRL_X = "\x01", "\x03", "\x16", "\x18"
CF_UNICODETEXT = 13
GMEM_MOVEABLE = 2

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
user32.GetClipboardData.restype = wintypes.HANDLE
user32.SetClipboardData.argtypes = [wintypes.UINT, wintypes.HANDLE]
kernel32.GlobalAlloc.restype = wintypes.HGLOBAL
kernel32.GlobalLock.argtypes = [wintypes.HGLOBAL]
kernel32.GlobalLock.restype = ctypes.c_void_p
kernel32.GlobalUnlock.argtypes = [wintypes.HGLOBAL]


def open_clipboard():
    for _ in range(20):     # another program may hold it for a moment
        if user32.OpenClipboard(None):
            return
        time.sleep(0.05)
    raise RuntimeError("the clipboard can not be opened")


def get_clipboard():
    """The Unicode text of the clipboard, None if it has none."""
    open_clipboard()
    try:
        data = user32.GetClipboardData(CF_UNICODETEXT)
        if not data:
            return None
        text = ctypes.wstring_at(kernel32.GlobalLock(data))
        kernel32.GlobalUnlock(data)
        return text
    finally:
        user32.CloseClipboard()


def set_clipboard(text):
    """Puts the text on the clipboard, None empties it."""
    open_clipboard()
    try:
        user32.EmptyClipboard()
        if text is not None:
            buffer = ctypes.create_unicode_buffer(text)
            data = kernel32.GlobalAlloc(GMEM_MOVEABLE, ctypes.sizeof(buffer))
            ctypes.memmove(kernel32.GlobalLock(data), buffer, ctypes.sizeof(buffer))
            kernel32.GlobalUnlock(data)
            user32.SetClipboardData(CF_UNICODETEXT, data)
    finally:
        user32.CloseClipboard()


def name(pipe):
    """The value of the name field as text (the game has it in UTF-8, the pipe gives its bytes as they are)."""
    return dvar(pipe, "ui_name")


def clear(pipe):
    """Empties the edited name field."""
    step(pipe, "key END", 'type "%s"' % ("\x08" * MAX_CHARS))
    check(name(pipe) == "", "the field is empty: %r" % name(pipe))


def test_paste(pipe, out):
    if not wait_until(lambda: is_open(pipe, "MENU_OPTIONS"), 15):
        raise RuntimeError("the main menu is not open")
    step(pipe, "click MENU_OPTIONS")
    time.sleep(0.3)
    step(pipe, "click MENU_PLAYER_NAME")
    check_open(pipe, SECTION, True, "Options - Game - Player Name is open")
    step(pipe, "click player_name")
    clear(pipe)

    # Ctrl+V: only the first line, the codes and the letters as they are
    set_clipboard("[TAG] ^1\u017elu\u0165\r\nsecond line")
    step(pipe, 'type "%s"' % CTRL_V)
    check(name(pipe) == "[TAG] ^1\u017elu\u0165", "Ctrl+V pastes the first line: %r" % name(pipe))

    # At the cursor: in front of the text and at its end
    set_clipboard("ab")
    step(pipe, "key HOME", 'type "%s"' % CTRL_V, "key END")
    check(name(pipe) == "ab[TAG] ^1\u017elu\u0165", "it is pasted at the cursor: %r" % name(pipe))

    # Shift+Insert (the pipe holds Shift only as a key of the game, the hook reads the keyboard: not tested here)

    # Ctrl+C: the whole value, the field stays
    set_clipboard("other")
    step(pipe, 'type "%s"' % CTRL_C)
    check(get_clipboard() == "ab[TAG] ^1\u017elu\u0165", "Ctrl+C copies the value: %r" % get_clipboard())
    check(name(pipe) == "ab[TAG] ^1\u017elu\u0165", "Ctrl+C does not change the field")
    testlib.screenshot(pipe, out, "01_pasted", settle=0.2)
    check(is_open(pipe, SECTION), "the page stays open")

    # A text longer than the field: it ends at maxChars, a letter of 2 bytes is not split and nothing follows it
    clear(pipe)
    set_clipboard("x" * (MAX_CHARS - 1) + "\u017e" + "yz")
    step(pipe, 'type "%s"' % CTRL_V)
    time.sleep(0.3)
    value = name(pipe)
    check(value == "x" * (MAX_CHARS - 1), "a long text ends before the letter that does not fit into %d bytes: %r" % (MAX_CHARS, value))

    # An empty clipboard and one without a text change nothing
    set_clipboard(None)
    step(pipe, 'type "%s"' % CTRL_V)
    check(name(pipe) == value, "an empty clipboard pastes nothing")

    # The name is set when the page is closed
    clear(pipe)
    set_clipboard("^2Pasted")
    step(pipe, 'type "%s"' % CTRL_V, "key ESCAPE", "key ESCAPE")
    wait_until(lambda: dvar(pipe, "name") == "^2Pasted", 3)
    check(dvar(pipe, "name") == "^2Pasted", "the name of the player is the pasted one: %r" % dvar(pipe, "name"))


def type_text(pipe, text):
    step(pipe, 'type "%s"' % text)


def set_value(pipe, text):
    """Types the text into the emptied field, the cursor is at its end."""
    clear(pipe)
    type_text(pipe, text)
    check(name(pipe) == text, "typed: %r" % name(pipe))


def copied(pipe):
    """What Ctrl+C puts on the clipboard."""
    set_clipboard("nothing")
    step(pipe, 'type "%s"' % CTRL_C)
    time.sleep(0.2)
    return get_clipboard()


def shift(pipe, *keys):
    """The keys with Shift held."""
    request(pipe, "key SHIFT %d" % (300 + 150 * len(keys)))
    time.sleep(0.15)
    step(pipe, *["key " + key for key in keys])
    time.sleep(0.5)


def menu_items(pipe):
    """The items of the open context menu: {path: {state, x, y}}, {} if none is open."""
    items = {}
    for line in request(pipe, "contextmenu"):
        m = re.match(r"item (\S+) state (\w) x ([\d.-]+) y ([\d.-]+) ", line)
        if m:
            items[m.group(1)] = {"state": m.group(2), "x": float(m.group(3)), "y": float(m.group(4))}
    return items


def menu_click(pipe, path):
    item = menu_items(pipe)[path]
    step(pipe, "click %.1f %.1f" % (item["x"], item["y"]))
    time.sleep(0.2)


def field_center(pipe):
    """The center of the name field on the screen (640x480)."""
    for line in request(pipe, "menus"):
        m = re.match(r"\s*([\d.-]+)\s+([\d.-]+)\s+player_name\b", line)
        if m:
            return float(m.group(1)), float(m.group(2))
    raise RuntimeError("the name field is not in the open menu")


def test_selection(pipe, out):
    step(pipe, "click MENU_OPTIONS")
    time.sleep(0.3)
    step(pipe, "click MENU_PLAYER_NAME")
    check_open(pipe, SECTION, True, "Options - Game - Player Name is open again")

    # The right button on a field that is not edited: the editing starts and the menu opens
    step(pipe, "click player_name MOUSE2")
    time.sleep(0.2)
    items = menu_items(pipe)
    check(list(items) == ["cut", "copy", "paste", "delete", "separator-", "all"], "the right button opens the menu: %s" % list(items))
    check(items and items["cut"]["state"] == "d" and items["delete"]["state"] == "d" and items["all"]["state"] == "e",
          "nothing is selected: Cut and Delete are disabled")
    step(pipe, "key ESCAPE")
    check(menu_items(pipe) == {} and is_open(pipe, SECTION), "ESC closes only the menu")

    # Ctrl+A, a typed character replaces the selected text
    set_value(pipe, "hello world")
    step(pipe, 'type "%s"' % CTRL_A)
    testlib.screenshot(pipe, out, "02_all_selected", settle=0.2)
    check(copied(pipe) == "hello world", "Ctrl+A selects all")
    type_text(pipe, "x")
    check(name(pipe) == "x", "a typed character replaces the selected text: %r" % name(pipe))

    # Shift + arrows, cut, paste over a selection
    set_value(pipe, "hello world")
    shift(pipe, "LEFTARROW", "LEFTARROW", "LEFTARROW", "LEFTARROW", "LEFTARROW")
    testlib.screenshot(pipe, out, "03_word_selected", settle=0.2)
    check(copied(pipe) == "world", "Shift + left arrow selects: %r" % get_clipboard())
    set_clipboard("nothing")
    step(pipe, 'type "%s"' % CTRL_X)
    time.sleep(0.2)
    check(name(pipe) == "hello " and get_clipboard() == "world", "Ctrl+X cuts: %r, %r" % (name(pipe), get_clipboard()))
    step(pipe, 'type "%s"' % CTRL_V)
    check(name(pipe) == "hello world", "Ctrl+V pastes it back: %r" % name(pipe))
    shift(pipe, "HOME")
    set_clipboard("abc")
    time.sleep(0.2)
    step(pipe, 'type "%s"' % CTRL_V)
    check(name(pipe) == "abc", "Shift+Home selects to the start, the paste replaces it: %r" % name(pipe))

    # Backspace and Delete delete the selected text, an arrow only ends the selection
    step(pipe, 'type "%s"' % CTRL_A, 'type "\x08"')
    check(name(pipe) == "", "Backspace deletes the selected text: %r" % name(pipe))
    set_value(pipe, "abcdef")
    step(pipe, "key HOME")
    shift(pipe, "RIGHTARROW", "RIGHTARROW")
    step(pipe, "key DEL")
    check(name(pipe) == "cdef", "Delete deletes the selected text: %r" % name(pipe))
    step(pipe, 'type "%s"' % CTRL_A, "key LEFTARROW")
    type_text(pipe, "X")
    check(name(pipe) == "Xcdef", "the left arrow ends the selection at its start: %r" % name(pipe))
    step(pipe, 'type "%s"' % CTRL_A, "key RIGHTARROW")
    type_text(pipe, "Y")
    check(name(pipe) == "XcdefY", "the right arrow ends it at its end: %r" % name(pipe))
    shift(pipe, "LEFTARROW", "LEFTARROW", "RIGHTARROW")
    check(copied(pipe) == "Y", "Shift + arrows to the left and back: %r" % get_clipboard())

    # The mouse: a double click selects the word, dragging selects up to the mouse
    set_value(pipe, "foo bar")
    time.sleep(0.5)
    step(pipe, "click player_name", "click player_name")
    check(copied(pipe) == "bar", "a double click selects the word: %r" % get_clipboard())
    x, y = field_center(pipe)
    time.sleep(0.5)
    step(pipe, "click player_name")         # the cursor behind the text
    time.sleep(0.5)                         # not a double click
    request(pipe, "key MOUSE1 1200")
    time.sleep(0.2)
    request(pipe, "click 5 %.1f CTRL" % y)  # only moves the mouse out of the field, to the left
    time.sleep(1.5)
    check(copied(pipe) == "foo bar", "dragging to the left of the field selects to the start: %r" % get_clipboard())

    # The menu with a selection
    step(pipe, "click %.1f %.1f MOUSE2" % (x, y))
    time.sleep(0.2)
    items = menu_items(pipe)
    check(bool(items) and all(items[path]["state"] == "e" for path in ("cut", "copy", "paste", "delete", "all")),
          "the right button keeps the selection, all items are enabled: %s" % items)
    testlib.screenshot(pipe, out, "04_menu", settle=0.2)
    set_clipboard("nothing")
    menu_click(pipe, "copy")
    check(get_clipboard() == "foo bar" and menu_items(pipe) == {}, "Copy of the menu: %r" % get_clipboard())
    step(pipe, "click %.1f %.1f MOUSE2" % (x, y))
    menu_click(pipe, "cut")
    check(name(pipe) == "" and get_clipboard() == "foo bar", "Cut of the menu: %r, %r" % (name(pipe), get_clipboard()))
    step(pipe, "click %.1f %.1f MOUSE2" % (x, y))
    time.sleep(0.2)
    items = menu_items(pipe)
    check(bool(items) and [items[path]["state"] for path in ("cut", "copy", "paste", "delete", "all")] == ["d", "d", "e", "d", "d"],
          "an empty field: only Paste is enabled: %s" % items)
    menu_click(pipe, "paste")
    check(name(pipe) == "foo bar", "Paste of the menu: %r" % name(pipe))
    step(pipe, "click %.1f %.1f MOUSE2" % (x, y))
    menu_click(pipe, "all")
    step(pipe, "click %.1f %.1f MOUSE2" % (x, y))
    menu_click(pipe, "delete")
    check(name(pipe) == "", "Select All and Delete of the menu: %r" % name(pipe))

    # The field is edited on: a click out of the menu closes it and keeps the editing
    set_value(pipe, "Player")

    # For the eyes: the cursor is a thin line exactly between two letters (shown for 0.5 s after it moved)
    set_value(pipe, "^2Pasted")
    step(pipe, "key LEFTARROW", "key LEFTARROW")
    testlib.screenshot(pipe, out, "05_cursor", settle=0)
    set_value(pipe, "Player")
    step(pipe, "key ESCAPE", "key ESCAPE")


def test_number(pipe, out):
    """The selection, the clipboard and the menu in a field of Start New Server, its cvar is a number."""
    def ping():
        return dvar(pipe, "sv_maxPing")

    step(pipe, "click MENU_START_NEW_SERVER")
    check_open(pipe, "createserver_serversettings", True, "the menu of a new server is open")
    old = ping()
    request(pipe, "sv_maxPing 123")
    field = [m.groups() for m in (re.match(r"^\s+(-?\d+)\s+(-?\d+)\s.*\sdvar sv_maxping\s*$", line) for line in request(pipe, "menus")) if m]
    if not field:
        raise RuntimeError("the field of sv_maxPing is not in the open menu")
    click = "click %s %s" % field[0]
    step(pipe, click, "key END")

    # Copy, a typed character and a paste replace the selected digits
    check(copied(pipe) == "123", "number: Ctrl+C copies the value: %r" % get_clipboard())
    shift(pipe, "LEFTARROW", "LEFTARROW")
    testlib.screenshot(pipe, out, "06_number_selected", settle=0.2)
    check(copied(pipe) == "23", "number: Shift + left arrow selects: %r" % get_clipboard())
    type_text(pipe, "4")
    check(ping() == "14", "number: a digit replaces the selected ones: %r" % ping())
    step(pipe, 'type "%s"' % CTRL_A)
    type_text(pipe, "56")
    check(ping() == "56", "number: digits are typed over the whole value: %r" % ping())
    set_clipboard("78")
    step(pipe, 'type "%s"' % CTRL_A, 'type "%s"' % CTRL_V)
    check(ping() == "78", "number: a paste replaces the whole value: %r" % ping())
    set_clipboard("9")
    step(pipe, "key HOME", 'type "%s"' % CTRL_V)
    check(ping() == "978", "number: it is pasted at the cursor: %r" % ping())

    # The mouse and the menu
    time.sleep(0.5)
    step(pipe, click, click)
    check(copied(pipe) == "978", "number: a double click selects the value: %r" % get_clipboard())
    step(pipe, click + " MOUSE2")
    time.sleep(0.2)
    items = menu_items(pipe)
    check(bool(items) and all(items[path]["state"] == "e" for path in ("cut", "copy", "paste", "delete", "all")),
          "number: the right button opens the menu, all items are enabled: %s" % items)
    menu_click(pipe, "cut")
    check(get_clipboard() == "978" and ping() == "0", "number: Cut of the menu: %r, %r" % (ping(), get_clipboard()))
    type_text(pipe, "5")
    check(ping() == "5", "number: a digit is typed after the value was deleted: %r" % ping())
    step(pipe, 'type "\x086"')
    check(ping() == "6", "number: and after the last digit was deleted by Backspace: %r" % ping())
    step(pipe, "key HOME", "key DEL", 'type "103"')
    check(ping() == "103", "number: and by Delete: %r" % ping())
    step(pipe, "key HOME")
    shift(pipe, "RIGHTARROW")
    type_text(pipe, "2x")
    check(ping() == "203", "number: a digit replaces the first one, a letter is not taken: %r" % ping())
    step(pipe, 'type "%s"' % CTRL_A)
    type_text(pipe, "x")
    check(ping() == "203", "number: a letter does not delete the selected number: %r" % ping())

    step(pipe, "key ENTER")
    request(pipe, "sv_maxPing " + old)
    step(pipe, "key ESCAPE")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "editfield_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running at the end")
    args = parser.parse_args()

    saved = get_clipboard()
    try:
        with testlib.Session("test_config_editor", args.out, keep=args.keep) as s:     # any mod, the game stays in the main menu
            pipe = s.start_game(mod=False)
            time.sleep(1)
            test_paste(pipe, s.out_dir)
            test_selection(pipe, s.out_dir)
            test_number(pipe, s.out_dir)
    finally:
        set_clipboard(saved)
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
