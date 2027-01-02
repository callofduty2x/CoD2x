"""
End-to-end test of the custom binds of the Options menu (src/mss32/custom_binds.cpp, Options - Controls - Custom), test
mod tests/mods/test_custom_binds, driven through the control pipe of the debug game (tests/testlib.py).

Checks, with the menu used like a player does it (clicks, keys, typed texts):
  - the list has the binds without a row in the options: chat, team chat, commands
  - Add: the popup takes the next key, a chat text with ; and quotes is bound and arrives in the chat as it was written
  - Edit: the texts come back unchanged, another key frees the old one, the characters of a new key are not typed
  - what is wrong is shown and nothing is bound: no key, no text, ; in quotes of a command, a too long bind
  - Delete asks first
  - the mouse: a click selects a row, a double click edits it, the wheel scrolls a long list
  - a row of the other sections that takes the key of a custom bind says so, and does not write back old keys
  - Echo, Toggle and Set: their fields, what is wrong, the bind and its effect in the game
  - a text longer than its field: the drawn part follows the cursor and the click (screenshots 30 - 33)
  - the cheats of Controls - Interact take keys and work: noclip, god, demigod, give all / ammo / ammo 999 / frag / smoke
  - the key rows of a menu of the mod, with its own commands ("openscriptmenu ...")
  - the binds are the same after a restart of the game (config_mp.cfg)
  - the menu Demos, which shares the code of the lists and popups, still opens
  - the fields of Start New Server with a cvar that is a number: a click, the arrows, typed and deleted digits

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_custom_binds.py [--out DIR] [--keep]
  python tests/test_custom_binds.py --languages russian,polish      only screenshots, to see that the texts fit
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots, console_mp.log and games_mp.log in DIR (default bin/windows/mods/test/custom_binds_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import bound, check, check_open, dvar, is_open, request, step, wait_until  # noqa: E402

SEMICOLON = "\u037e"        # CHAT_BIND_SEMICOLON
LIST = "options_controls_custom"
EDIT, CONFIRM, MESSAGE = "cod2x_binds_edit", "cod2x_binds_confirm", "cod2x_binds_message"
LONG_COMMAND = "echo " + "long " * 60
ROW_X, ROW_Y = 250, 100     # the first row of a section of Controls (OPTIONS_ROWS_ORIGIN)
ECHO, TOGGLE, SET, COMMAND = "2", "3", "4", "5"     # bindType_e

# The cheats of Controls - Interact: y of the row, key for the test, command
CHEATS = ((172, "b", "noclip"), (187, "h", "god"), (202, "i", "demigod"), (217, "j", "give all"), (232, "l", "give ammo"),
          (247, "m", "give ammo 999"), (262, "n", "give frag"), (277, "o", "give smoke"))


def screenshot(pipe, out, name):
    testlib.screenshot(pipe, out, name, settle=0.2)


def unbind(pipe, keys):
    """Frees the keys, returns their commands for restore_binds."""
    old = {key: bound(pipe, key) for key in keys}
    for key in old:
        request(pipe, "unbind " + key)
    return old


def restore_binds(pipe, old):
    for key, command in old.items():
        request(pipe, 'bind %s "%s"' % (key, command.replace('"', '\\"')) if command else "unbind " + key)


def check_bound(pipe, key, expected, text):
    value = bound(pipe, key)
    expected = re.sub(r"\^\d", "", expected)    # the pipe removes the color codes
    check(value == expected, "%s: %s = %r%s" % (text, key, value, "" if value == expected else ", expected %r" % expected))


def open_controls(pipe):
    """The menu of the game, Options, Controls."""
    step(pipe, "key ESCAPE")
    time.sleep(0.5)
    step(pipe, "click MENU_OPTIONS")
    time.sleep(0.3)
    step(pipe, "click MENU_CONTROLS")


def close_menus(pipe):
    step(pipe, "key ESCAPE")
    time.sleep(0.3)
    step(pipe, "key ESCAPE")


def edit_key(pipe, key):
    """Selects the row of the key with the arrows and opens its popup."""
    step(pipe, "key HOME")
    for _ in range(40):
        step(pipe, "click binds_edit")
        if dvar(pipe, "ui_customBindKey") == key and is_open(pipe, EDIT):
            return True
        if is_open(pipe, EDIT) or is_open(pipe, MESSAGE):
            step(pipe, "key ESCAPE")
        step(pipe, "key DOWNARROW")
    return False


def replace_text(pipe, text):
    """Types the text in place of the one in the popup."""
    step(pipe, 'type "%s"' % ("\x08" * len(dvar(pipe, "ui_customBindText"))))
    if text:
        step(pipe, 'type "%s"' % text.replace('"', '\\"'))
    value = dvar(pipe, "ui_customBindText")
    check(value == text, "the text is replaced: %r" % value)


def test_menu(pipe, out):
    unbind(pipe, ("F5", "F9", "F10", "F11", "g"))
    request(pipe, 'bind F6 "say hello all"')
    request(pipe, 'bind k "say_team ^1#^7K ^3team"')
    request(pipe, 'bind F7 "+scores ; r_gamma 1.2"')
    request(pipe, 'bind F8 "%s"' % LONG_COMMAND)

    open_controls(pipe)
    step(pipe, "click COD2X_BINDS_TAB")
    check_open(pipe, LIST, True, "Custom is open")
    screenshot(pipe, out, "01_list")

    # Add
    step(pipe, "click binds_add")
    check_open(pipe, EDIT, True, "Add opens the popup")
    screenshot(pipe, out, "02_add")
    step(pipe, "key F9")
    check(dvar(pipe, "ui_customBindKey") == "F9", "the popup takes the pressed key")
    step(pipe, 'type "Rush B; \\"go\\" ^1now"')
    screenshot(pipe, out, "03_preview")
    step(pipe, "click binds_ok")
    check_open(pipe, EDIT, False, "OK closes the popup")
    check_bound(pipe, "F9", "say \"Rush B%s 'go' ^1now\"" % SEMICOLON, "added chat bind")
    screenshot(pipe, out, "04_added")

    # Edit: the key is changed, its characters are not in the text
    step(pipe, "click binds_edit")
    check(dvar(pipe, "ui_customBindKey") == "F9", "the added bind is selected")
    check(dvar(pipe, "ui_customBindText") == "Rush B; 'go' ^1now", "the text of the bind comes back")
    step(pipe, "click binds_key", "key g 700")
    time.sleep(1)
    check(dvar(pipe, "ui_customBindText") == "Rush B; 'go' ^1now", "a held new key is not typed into the text")
    step(pipe, "click binds_key", "key F10", "key ENTER")
    check_bound(pipe, "F9", "", "the old key is free")
    check_bound(pipe, "g", "", "a key that was changed again is free")
    check_bound(pipe, "F10", "say \"Rush B%s 'go' ^1now\"" % SEMICOLON, "the new key")

    # A used key, Cancel
    step(pipe, "click binds_edit", "click binds_key", "key F6")
    screenshot(pipe, out, "05_key_used")
    step(pipe, "click binds_cancel")
    check_open(pipe, EDIT, False, "Cancel closes the popup")
    check_bound(pipe, "F6", "say hello all", "Cancel changes nothing")

    # The mouse button is a key only over the button of the key; Cancel while the popup waits for a key
    step(pipe, "click binds_edit", "click binds_key", "click binds_key")
    check(dvar(pipe, "ui_customBindKey") not in ("F10", ""), "a click on the key button binds the mouse button")
    step(pipe, "click binds_key", "click binds_cancel")
    check_open(pipe, EDIT, False, "Cancel works while the popup waits for a key")

    # What is wrong
    step(pipe, "click binds_add", "key ESCAPE")
    check_open(pipe, EDIT, True, "Escape only stops the waiting for a key")
    check(dvar(pipe, "ui_customBindCapture") == "0", "the popup does not wait for a key")
    screenshot(pipe, out, "06_no_key")
    step(pipe, "click binds_ok")
    check_open(pipe, EDIT, True, "no key: the popup stays open")
    check(dvar(pipe, "ui_customBindCapture") == "1", "no key: OK asks for it")
    step(pipe, "key F11", "click binds_ok")
    check_open(pipe, EDIT, True, "no text: the popup stays open")
    step(pipe, "click binds_type_team")
    check(dvar(pipe, "ui_customBindType") == "1", "a click selects the type Team chat")
    step(pipe, "click binds_type_command")
    check(dvar(pipe, "ui_customBindType") == COMMAND, "a click selects the type Command")
    # The text is still edited after the click
    step(pipe, 'type "echo \\"a;b\\""', "click binds_ok")
    check_open(pipe, EDIT, True, "; in quotes of a command: the popup stays open")
    screenshot(pipe, out, "07_error_quotes")
    check_bound(pipe, "F11", "", "nothing is bound")
    replace_text(pipe, "+scores; echo ^1x")
    step(pipe, "key ENTER")
    check_open(pipe, EDIT, False, "Enter is OK")
    check_bound(pipe, "F11", "+scores; echo ^1x", "added command")

    # The other binds
    check(edit_key(pipe, "F6") and dvar(pipe, "ui_customBindText") == "hello all" and dvar(pipe, "ui_customBindType") == "0", "chat bind without quotes")
    step(pipe, "key ESCAPE")
    check_open(pipe, EDIT, False, "Escape closes the popup")
    check(edit_key(pipe, "K") and dvar(pipe, "ui_customBindText") == "^1#^7K ^3team" and dvar(pipe, "ui_customBindType") == "1", "team chat bind")
    step(pipe, "key ESCAPE")
    check(edit_key(pipe, "F7") and dvar(pipe, "ui_customBindText") == "+scores ; r_gamma 1.2" and dvar(pipe, "ui_customBindType") == COMMAND, "command bind")
    step(pipe, "key ESCAPE", "key DOWNARROW", "key ENTER")
    check_open(pipe, MESSAGE, True, "a too long bind is not edited")
    screenshot(pipe, out, "08_too_long")
    step(pipe, "key ENTER")
    check_open(pipe, MESSAGE, False, "Enter closes the message")

    # Delete the long one
    step(pipe, "key DEL")
    check_open(pipe, CONFIRM, True, "Delete asks")
    screenshot(pipe, out, "09_delete")
    step(pipe, "click binds_no")
    check(bound(pipe, "F8") != "", "No keeps the bind")
    step(pipe, "click binds_delete", "key ENTER")
    check_open(pipe, CONFIRM, False, "Enter is Yes")
    check_bound(pipe, "F8", "", "deleted")

    # A row of Interact takes the key of a custom bind (F6), its message; the last row there: Vote No
    step(pipe, "click MENU_INTERACT", "click %d %d" % (ROW_X, ROW_Y + 120 + 6), "key F6")
    check_open(pipe, MESSAGE, True, "a row that took the key of a custom bind says so")
    screenshot(pipe, out, "10_replaced")
    check_bound(pipe, "F6", "vote no", "the row has the key")
    step(pipe, "key ENTER")
    check_open(pipe, MESSAGE, False, "Enter closes the message")

    # Back to a custom bind; the next change of a row must not write the old key back
    step(pipe, "click COD2X_BINDS_TAB", "click binds_add", "key F6")
    step(pipe, 'type "back"', "click binds_ok")
    check_bound(pipe, "F6", 'say "back"', "a custom bind took the key of a row")
    step(pipe, "click MENU_INTERACT", "click %d %d" % (ROW_X, ROW_Y + 105 + 6), "key F5")
    check_bound(pipe, "F5", "vote yes", "another row was changed")
    check_bound(pipe, "F6", 'say "back"', "it did not write the old key back")
    close_menus(pipe)


def test_mouse(pipe, out):
    """Clicks and the wheel in a list that is longer than its box (17 rows): 25 keys are bound."""
    old = unbind(pipe, "bhijlmnopquvxyz1234567890")
    for key in old:
        request(pipe, "bind %s echo test_%s" % (key, key))
    open_controls(pipe)
    step(pipe, "click COD2X_BINDS_TAB", "key HOME")

    def row_text(row):
        """Double clicks the row of the box, the text of its popup."""
        y = ROW_Y + 15 + row * 15 + 7
        time.sleep(0.4)         # not a double click with the last click
        request(pipe, "click 150 %d" % y)
        time.sleep(0.05)
        request(pipe, "click 150 %d" % y)
        opened = wait_until(lambda: is_open(pipe, EDIT), 1)
        text = dvar(pipe, "ui_customBindText") if opened else None
        if opened:
            step(pipe, "key ESCAPE")
        return text

    # The rows are in the order of the key numbers: the digits are the first ones
    for row in (4, 0, 9):
        text = row_text(row)
        check(text == "test_%d" % row, "double click on the row %d: %r" % (row, text))

    # One click selects, the button Edit takes the selected row
    time.sleep(0.4)
    step(pipe, "click 150 %d" % (ROW_Y + 15 + 2 * 15 + 7), "click binds_edit")
    check(dvar(pipe, "ui_customBindText") == "test_2", "a click selects the row")
    step(pipe, "key ESCAPE")

    # The wheel scrolls the rows and keeps the selected one; a click without a move of the mouse takes the new row under it
    step(pipe, "click 150 %d" % (ROW_Y + 15 + 7), "key MWHEELDOWN")
    screenshot(pipe, out, "11_scrolled")
    step(pipe, "click binds_edit")
    check(dvar(pipe, "ui_customBindText") == "test_0", "the wheel keeps the selected row")
    step(pipe, "key ESCAPE")
    text = row_text(0)
    check(text == "test_3", "the wheel scrolls 3 rows: %r" % text)
    step(pipe, "key MWHEELUP", "key MWHEELUP")
    text = row_text(0)
    check(text == "test_0", "the wheel stops at the first row: %r" % text)
    close_menus(pipe)
    restore_binds(pipe, old)


def test_types(pipe, out):
    """Echo, Toggle and Set: added in the popup, read back, used in the game."""
    unbind(pipe, "pqu")
    request(pipe, "set cg_fov 80")
    open_controls(pipe)
    step(pipe, "click COD2X_BINDS_TAB")

    step(pipe, "click binds_add", "key p", "click binds_type_echo", 'type "FOV; ^2$(cg_fov)"')
    screenshot(pipe, out, "20_echo")
    step(pipe, "click binds_ok")
    check_bound(pipe, "p", 'echo "FOV%s ^2$(cg_fov)"' % SEMICOLON, "added echo")
    step(pipe, "click binds_edit")
    check(dvar(pipe, "ui_customBindText") == "FOV; ^2$(cg_fov)" and dvar(pipe, "ui_customBindType") == ECHO, "the echo comes back")
    step(pipe, "key ESCAPE")

    # Toggle: two fields, Tab goes to the other one and back
    step(pipe, "click binds_add", "key q", "click binds_type_toggle", "key ENTER")
    check_open(pipe, EDIT, True, "no cvar: the popup stays open")
    screenshot(pipe, out, "21_toggle_no_cvar")
    step(pipe, 'type "cg_fow"', "key TAB", 'type "80 95"')
    screenshot(pipe, out, "22_toggle_unknown")
    step(pipe, "key TAB", 'type "\x08v"')
    check(dvar(pipe, "ui_customBindCvar") == "cg_fov" and dvar(pipe, "ui_customBindValue") == "80 95", "Tab switches the fields")
    screenshot(pipe, out, "23_toggle")
    step(pipe, "key ENTER")
    check_bound(pipe, "q", "toggle cg_fov 80 95", "added toggle")
    step(pipe, "click binds_edit")
    check((dvar(pipe, "ui_customBindCvar"), dvar(pipe, "ui_customBindValue"), dvar(pipe, "ui_customBindType")) == ("cg_fov", "80 95", TOGGLE),
          "the toggle comes back")

    # A text has no on / off
    step(pipe, 'type "%s"' % ("\x08" * 5), "click binds_cvar", 'type "%sname"' % ("\x08" * 6), "key ENTER")
    check_open(pipe, EDIT, True, "toggle of a text without values: the popup stays open")
    screenshot(pipe, out, "24_toggle_text")
    step(pipe, "key ESCAPE")

    step(pipe, "click binds_add", "key u", "click binds_type_set", 'type "cg_fov"', "key ENTER")
    check_open(pipe, EDIT, True, "set without a value: the popup stays open")
    step(pipe, 'type "90"')     # the value is edited now
    screenshot(pipe, out, "25_set")
    step(pipe, "click binds_ok")
    check_bound(pipe, "u", "set cg_fov 90", "added set")
    step(pipe, "click binds_edit")
    check((dvar(pipe, "ui_customBindCvar"), dvar(pipe, "ui_customBindValue"), dvar(pipe, "ui_customBindType")) == ("cg_fov", "90", SET),
          "the set comes back")
    step(pipe, "key ESCAPE")
    screenshot(pipe, out, "26_types_list")
    close_menus(pipe)

    # In the game
    for key, expected in (("q", "95"), ("q", "80"), ("u", "90"), ("q", "80")):
        step(pipe, "key " + key)
        check(dvar(pipe, "cg_fov") == expected, "%s: cg_fov is %s, expected %s" % (key, dvar(pipe, "cg_fov"), expected))
    step(pipe, "key p")
    check(any(line.strip() == "FOV; 80" for line in request(pipe, "!log 10")), "the echo is printed with ; and the value")


def test_long_text(pipe, out):
    """A text longer than the field: the drawn part follows the cursor, "..." where it goes on."""
    open_controls(pipe)
    step(pipe, "click COD2X_BINDS_TAB", "click binds_add", "key F8")
    text = " ".join("word%d" % i for i in range(1, 31))
    step(pipe, 'type "%s"' % text)
    screenshot(pipe, out, "30_long_end")
    step(pipe, "key HOME")
    screenshot(pipe, out, "31_long_start")
    step(pipe, *["key RIGHTARROW"] * 90)
    screenshot(pipe, out, "32_long_middle")
    step(pipe, 'type "#"')
    check(dvar(pipe, "ui_customBindText") == text[:90] + "#" + text[90:], "the arrows move over the hidden part")
    step(pipe, 'type "\x08"')
    # A click in the middle of the drawn part, at its start and end the text goes on
    step(pipe, "click 300 238", 'type "#"')
    screenshot(pipe, out, "33_long_click")
    clicked = (dvar(pipe, "ui_customBindText") or "").find("#")
    check(45 < clicked < 90, "a click puts the cursor into the drawn part: %d" % clicked)
    step(pipe, "key ESCAPE")
    close_menus(pipe)


def ammo():
    """The last line AMMO of the test mod: frag, smoke, weapon."""
    found = re.findall(r"AMMO frag=(-?\d+) smoke=(-?\d+) weapon=(-?\d+)", read_games_log())
    return tuple(int(n) for n in found[-1]) if found else None


def test_cheats(pipe, out):
    """The rows of the cheats in Controls - Interact: they take keys, which work on the devmap."""
    old = unbind(pipe, [key for _, key, _ in CHEATS])
    open_controls(pipe)
    step(pipe, "click MENU_INTERACT")
    for y, key, command in CHEATS:
        step(pipe, "click %d %d" % (ROW_X, ROW_Y + y + 6), "key " + key)
        check_bound(pipe, key, command, "the row takes the key")
    screenshot(pipe, out, "40_cheats")
    step(pipe, "click COD2X_BINDS_TAB")
    screenshot(pipe, out, "41_cheats_not_custom")
    close_menus(pipe)

    def press(key, expected, text):
        step(pipe, "key " + key)
        value = wait_until(lambda: expected(ammo()) and ammo(), 3)
        check(bool(value), "%s: %s" % (text, value or ammo()))

    check(wait_until(lambda: ammo() is not None, 3) and ammo()[:2] == (0, 0), "no grenades at the start: %s" % (ammo(),))
    start = ammo()[2]
    press("n", lambda a: a[0] > 0 and a[1] == 0 and a[2] == start, "give frag gives only grenades")
    press("o", lambda a: a[0] > 0 and a[1] > 0 and a[2] == start, "give smoke gives only smoke grenades")
    press("m", lambda a: a[2] > start, "give ammo 999 fills the current weapon")
    screenshot(pipe, out, "42_ammo")

    full = ammo()
    step(pipe, "press +frag 200")
    check(bool(wait_until(lambda: ammo()[0] == full[0] - 1, 6)), "a grenade was thrown: %s" % (ammo(),))
    press("n", lambda a: a[0] == full[0], "give frag fills the grenades again")
    for key, pattern in (("b", "noclip"), ("b", "noclip"), ("i", "demigod"), ("h", "godmode")):
        step(pipe, "key " + key)
        time.sleep(0.3)
        check(any(pattern in line.lower() for line in request(pipe, "!log 6")), "%s: %s is printed" % (key, pattern))
    step(pipe, "key h", "key i")    # off again
    press("j", lambda a: a[0] > 0, "give all")
    restore_binds(pipe, old)


def test_mod_menu(pipe, out):
    """The key rows of a menu of a mod, with commands that are not of the game (menu_binds.cpp)."""
    menu = "test_custom_binds"
    commands = (("row_menu", "openscriptmenu test_custom_binds bind"), ("row_say", "say mod key"), ("row_vote", "vote yes"))
    old = unbind(pipe, "bhijk")
    request(pipe, "set scr_test_menu 1")
    check_open(pipe, menu, True, "the menu of the mod is open")
    for (row, command), key in zip(commands, "bhi"):
        step(pipe, "click " + row, "key " + key)
        check_bound(pipe, key, command, "the row of the mod takes the key")

    # A bind changed in the console is not written back by another row
    request(pipe, "unbind h")
    request(pipe, "bind j say mod key")
    step(pipe, "click row_menu", "key k")
    check_bound(pipe, "k", commands[0][1], "the second key of the row")
    check((bound(pipe, "b"), bound(pipe, "h"), bound(pipe, "j")) == (commands[0][1], "", "say mod key"), "the keys changed in the console stay")
    screenshot(pipe, out, "50_mod_menu")
    step(pipe, "key ESCAPE")
    check_open(pipe, menu, False, "the menu of the mod is closed")

    for key in "bk":
        position = os.path.getsize(testlib.GAMES_LOG)
        step(pipe, "key " + key)
        check(bool(wait_until(lambda: "MENURESPONSE test_custom_binds bind" in read_games_log(position), 3)), "%s opens the script menu" % key)
    restore_binds(pipe, old)


def read_games_log(position=0):
    with open(testlib.GAMES_LOG, "rb") as f:
        f.seek(position)
        return f.read().decode("utf-8", errors="replace")


def test_chat(pipe, out):
    for key, text in (("F10", "Rush B; 'go' ^1now"), ("F6", "back")):
        position = os.path.getsize(testlib.GAMES_LOG)       # only the new lines, the log is kept over a restart
        step(pipe, "key " + key)
        check(bool(wait_until(lambda: re.search(r"say;.*" + re.escape(text), read_games_log(position)), 3)), "%s: the server got %r" % (key, text))
        time.sleep(1)       # the flood protection
    screenshot(pipe, out, "11_chat")


def test_demos(pipe, out):
    try:
        request(pipe, "disconnect")
    except RuntimeError:
        pass            # the game ends the command with Com_Error (ERR_DISCONNECT)
    time.sleep(2)
    step(pipe, "click COD2X_DEMOS")
    check_open(pipe, "cod2x_demos", True, "the menu Demos is open")
    screenshot(pipe, out, "12_demos")
    step(pipe, "key DOWNARROW", "key ESCAPE")
    check_open(pipe, "cod2x_demos", False, "the menu Demos is closed")


def test_number_fields(pipe, out):
    """The edit fields of the original menu of a new server: their cvars are numbers, not texts."""
    step(pipe, "click MENU_START_NEW_SERVER")
    check_open(pipe, "createserver_serversettings", True, "the menu of a new server is open")

    def click_field(name):
        for line in request(pipe, "menus"):
            found = re.match(r"^\s+(-?\d+)\s+(-?\d+)\s.*\sdvar " + name + r"\s*$", line)
            if found:
                step(pipe, "click %s %s" % found.groups())

    old = dvar(pipe, "sv_maxPing")
    request(pipe, "sv_maxPing 13")
    click_field("sv_maxping")
    step(pipe, "key END", "key LEFTARROW", 'type "2"')
    check(dvar(pipe, "sv_maxPing") == "123", "digits are typed at the cursor: %s" % dvar(pipe, "sv_maxPing"))
    step(pipe, "key HOME", "key RIGHTARROW", "key DEL", "key END", 'type "\x08"')
    check(dvar(pipe, "sv_maxPing") == "1", "digits are deleted: %s" % dvar(pipe, "sv_maxPing"))
    step(pipe, "key ENTER")
    request(pipe, "sv_maxPing " + old)

    click_field("sv_maxclients")
    step(pipe, "key LEFTARROW", "key RIGHTARROW", "key ENTER")
    check(is_open(pipe, "createserver_serversettings"), "a click on the maximum of players")
    screenshot(pipe, out, "13_number_fields")
    step(pipe, "key ESCAPE")


def language_screenshots(language, out):
    """The section and the popup in another language, to see that the texts fit."""
    with testlib.Session("test_custom_binds", os.path.join(out, language)) as s:
        pipe = s.start_game("+set", "loc_textLanguage", language)
        testlib.wait_log(pipe, r"READY", 60)
        request(pipe, 'bind F6 "say_team ^1#^7hello"')
        request(pipe, "bind F7 +talk")
        open_controls(pipe)
        step(pipe, "click COD2X_BINDS_TAB")
        check_open(pipe, LIST, True, language + ": Custom is open")
        screenshot(pipe, s.out_dir, "list")
        step(pipe, "click binds_add")
        screenshot(pipe, s.out_dir, "popup_waiting")
        step(pipe, "key F6", 'type "%s"' % ("WWW hello to everybody " * 5))   # longer than the field
        screenshot(pipe, s.out_dir, "popup")
        step(pipe, "click binds_type_echo")
        screenshot(pipe, s.out_dir, "popup_echo")
        step(pipe, "key F9", "click binds_key", "key F9", "click binds_type_toggle", 'type "cg_fov"')
        screenshot(pipe, s.out_dir, "popup_toggle")
        step(pipe, "key ESCAPE", "click MENU_INTERACT")
        screenshot(pipe, s.out_dir, "cheats")
    return s


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "custom_binds_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running at the end")
    parser.add_argument("--languages", help="only screenshots of the menu in these languages: russian,polish,...")
    args = parser.parse_args()

    if args.languages:
        return max([language_screenshots(language, args.out).exit_code() for language in args.languages.split(",")])

    with testlib.Session("test_custom_binds", args.out, keep=args.keep) as s:
        pipe = s.start_game()
        testlib.wait_log(pipe, r"READY", 60)
        test_menu(pipe, s.out_dir)
        test_mouse(pipe, s.out_dir)
        test_types(pipe, s.out_dir)
        test_long_text(pipe, s.out_dir)
        test_cheats(pipe, s.out_dir)
        test_mod_menu(pipe, s.out_dir)
        test_chat(pipe, s.out_dir)

        # The binds are saved by the game, the next start has them
        testlib.quit_game(pipe, s.game)
        pipe = s.start_game()
        testlib.wait_log(pipe, r"READY", 60)
        check_bound(pipe, "F10", "say \"Rush B%s 'go' ^1now\"" % SEMICOLON, "after a restart")
        check_bound(pipe, "F6", 'say "back"', "after a restart")
        check_bound(pipe, "F11", "+scores; echo ^1x", "after a restart")
        test_chat(pipe, s.out_dir)
        test_demos(pipe, s.out_dir)
        test_number_fields(pipe, s.out_dir)
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
