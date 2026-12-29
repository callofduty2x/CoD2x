"""
End-to-end test of the config editor of the Options menu (src/mss32/config_editor.cpp, Options - Game - Config), test mod
tests/mods/test_config_editor, driven through the control pipe of the debug game (tests/testlib.py).

Checks:
  - a config with a comment, a key, cvars of the game, of a mod and unknown ones: which lines are marked for the removal
  - the views (all, to remove, not in the config), the search, the mouse and the keys
  - Keep / Remove; a line of the game can not be removed
  - Edit line: a cvar in the game and in the file, a value out of the limits, a cvar that is not in the config; comments,
    other commands (not run), binds (another command, another key, a wrong key), another cvar, an emptied line
  - Clean config: asks, keeps a copy, the other lines stay as they are; the game does not write the cvars again
  - a read-only config: an error and nothing is changed
  - nothing is marked in a config the game made itself, on a map and in the main menu after a restart. A failure here means a
    saved cvar that is registered only on a map and is not in src/mss32/config_editor_cvars.cpp, see the skill cod2x-cvars

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_config_editor.py [--out DIR] [--keep]
  python tests/test_config_editor.py --languages russian,polish      only screenshots, to see that the texts fit
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots in DIR (default bin/windows/mods/test/config_editor_results).
"""

import argparse
import glob
import os
import re
import stat
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import CONFIG, check, request, wait_until  # noqa: E402

SECTION = "options_game_config"
EDIT, CONFIRM, MESSAGE = "cod2x_config_edit", "cod2x_config_confirm", "cod2x_config_message"
ROW_X, ROW_Y, ROW_HEIGHT = 200, 133, 13    # the first row of the list on the screen

# The game does not write the config with com_writeConfig 0: the lines stay as they are here
LINES = [
    '// my comment',
    'unbindall',
    'bind F6 "say hello"',
    'seta com_writeConfig "0"',
    'seta sensitivity "3"',
    'seta cg_subtitles "1"',                    # registered when a map is loaded
    'seta test_old_cvar "1 ^1red"',             # unknown
    'set TEST_typo 7',                          # unknown
    'seta test_keep "5"',                       # unknown
    'seta j4lLogin "abc"',                      # a mod
    'seta com_introPlayed "1"',                 # else the game starts with the intro video
    'bind F9 "vstr test_fps1"',                 # a script of the player: the cvars a key runs by vstr are not unknown,
    'seta test_fps1 "com_maxfps 125; bind F9 vstr test_fps2"',      # also the ones they run
    'seta test_fps2 "com_maxfps 250; bind F9 vstr test_fps1"',
]


def step(pipe, *lines):
    """Requests of one step: keys and clicks are handled in the next frame."""
    for line in lines:
        request(pipe, line)
        time.sleep(0.1)


def screenshot(pipe, out, name):
    testlib.screenshot(pipe, out, name, settle=0.2)


def dvar(pipe, name):
    for line in request(pipe, "!dvar " + name):
        if line.startswith("value="):
            return line[len("value="):]
    return None


def is_open(pipe, menu):
    return any(menu in line for line in request(pipe, "menus"))


def check_open(pipe, menu, opened, text):
    check(bool(wait_until(lambda: is_open(pipe, menu) == opened, 2)), text)


def counts(pipe):
    """The numbers on the buttons of the views: all lines, to remove, not in the config."""
    names = ("ui_configViewAll", "ui_configViewRemoved", "ui_configViewMissing")
    return tuple(int(re.search(r"\((\d+)\)", dvar(pipe, name) or "(-1)").group(1)) for name in names)


def check_counts(pipe, lines, removed, text):
    wait_until(lambda: counts(pipe)[:2] == (lines, removed), 2)
    check(counts(pipe)[:2] == (lines, removed), "%s: %s, expected %s" % (text, counts(pipe)[:2], (lines, removed)))


def read_config():
    with open(CONFIG, encoding="latin-1", newline="") as f:
        return f.read()


def write_config(lines):
    with open(CONFIG, "w", encoding="latin-1", newline="") as f:
        f.write("".join(line + "\n" for line in lines))


def has_cvar(name):
    return re.search(r"^seta? %s " % name, read_config(), re.MULTILINE | re.IGNORECASE) is not None


def backups():
    return set(glob.glob(os.path.join(os.path.dirname(CONFIG), "config_mp_*.cfg")))


def open_section(pipe):
    """Options - Game - Config from the main menu, or on a map from the menu of the game."""
    if any("clientStateName=ACTIVE" in line for line in request(pipe, "!state")):
        step(pipe, "key ESCAPE")
    if not wait_until(lambda: is_open(pipe, "MENU_OPTIONS"), 15):
        raise RuntimeError("the menu with Options is not open: %s" % request(pipe, "menus")[:5])
    step(pipe, "click MENU_OPTIONS")
    time.sleep(0.3)
    step(pipe, "click Config")
    check_open(pipe, SECTION, True, "Options - Game - Config is open")


def search(pipe, text):
    """Only the lines with the text; the first one is selected."""
    step(pipe, "click config_search_clear", "click config_search", 'type "%s"' % text, "key ENTER", "key HOME")


def selected(pipe):
    """Text of the selected line."""
    step(pipe, "click config_edit")
    text = dvar(pipe, "ui_configLine") if is_open(pipe, EDIT) else None
    step(pipe, "key ESCAPE")
    return text


def replace_line(pipe, text):
    """Types the text in place of the one in the popup."""
    old = dvar(pipe, "ui_configLine")
    if old:
        step(pipe, 'type "%s"' % ("\x08" * len(old)))
    if text:
        step(pipe, 'type "%s"' % text.replace('"', '\\"'))


def edit_line(pipe, find, text):
    """Changes the first line with the searched text."""
    search(pipe, find)
    step(pipe, "click config_edit")
    replace_line(pipe, text)
    step(pipe, "click config_ok")


def bound(pipe, key):
    """The command of the key, "" for none."""
    found = re.search(r'"%s" = "(.*)"' % key, "\n".join(request(pipe, "bind " + key)), re.IGNORECASE)
    return found.group(1) if found else ""


def quit_game(s, pipe):
    try:
        request(pipe, "quit")
    except Exception:
        pass            # quit gets no reply
    s.game.wait(20)


def test_lines(pipe, out):
    count = len(LINES)
    open_section(pipe)
    check_counts(pipe, count, 3, "lines, to remove")
    check(counts(pipe)[2] > 100, "cvars that are not in this short config: %d" % counts(pipe)[2])
    path = dvar(pipe, "ui_configPath") or ""
    check(path.startswith("main\\players\\") and CONFIG.replace("/", "\\").endswith("\\" + path), "the path of the config is shown: %s" % path)
    screenshot(pipe, out, "01_all")

    # The mouse and the keys
    for row in (6, 4, 9, 0, 2):
        time.sleep(0.4)     # not a double click with the last click
        step(pipe, "click %d %d" % (ROW_X, ROW_Y + row * ROW_HEIGHT + 6))
        check(selected(pipe) == LINES[row], "a click selects %s" % LINES[row])
    step(pipe, "key HOME", "key DOWNARROW", "key DOWNARROW", "key DOWNARROW", "key ENTER")
    check(is_open(pipe, EDIT) and dvar(pipe, "ui_configLine") == LINES[3], "Enter edits the line selected by the arrows")
    step(pipe, "key ESCAPE")

    # The view of the lines to remove, Keep
    step(pipe, "click config_view_removed")
    screenshot(pipe, out, "02_to_remove")
    search(pipe, "KEEP")
    check(selected(pipe) == 'seta test_keep "5"', "the search")
    check(dvar(pipe, "ui_configToggle") == "Keep", "the button is Keep")
    step(pipe, "click config_toggle")
    check_counts(pipe, count, 2, "Keep")
    step(pipe, "click config_view_all")
    check(dvar(pipe, "ui_configToggle") == "Remove", "the button is Remove")
    screenshot(pipe, out, "03_kept")

    # The line of a mod: removed and kept again
    search(pipe, "j4l")
    step(pipe, "key DEL")
    check_counts(pipe, count, 3, "Delete marks the line of a mod")
    step(pipe, "key DEL")
    check_counts(pipe, count, 2, "Delete again keeps it")

    # The lines that can not be changed here
    search(pipe, "sensitivity")
    step(pipe, "click config_toggle")
    check_open(pipe, MESSAGE, True, "a cvar of the game can not be removed")
    screenshot(pipe, out, "04_game_cvar")
    step(pipe, "key ENTER")
    check_open(pipe, MESSAGE, False, "Enter closes the message")
    check(read_config().splitlines() == LINES, "the file is not changed yet")


def test_edit(pipe, out):
    search(pipe, "sensitivity")
    step(pipe, "click config_edit")
    check(dvar(pipe, "ui_configLine") == 'seta sensitivity "3"', "the line is in the popup")
    replace_line(pipe, 'seta sensitivity "4.5"')
    screenshot(pipe, out, "10_edit")
    step(pipe, "click config_ok")
    check_open(pipe, EDIT, False, "OK closes the popup")
    check(dvar(pipe, "sensitivity") == "4.5", "the cvar has the new value")
    expected = [line.replace('sensitivity "3"', 'sensitivity "4.5"') for line in LINES]
    check(read_config().splitlines() == expected, "only its line is changed in the file")

    step(pipe, "click config_edit")
    replace_line(pipe, 'seta sensitivity "99999"')
    step(pipe, "key ENTER")
    check_open(pipe, MESSAGE, True, "a value out of the limits is an error")
    screenshot(pipe, out, "11_edit_error")
    step(pipe, "key ENTER")
    check(dvar(pipe, "sensitivity") == "4.5" and read_config().splitlines() == expected, "nothing is changed")

    # A cvar that is not in the config
    missing = counts(pipe)[2]
    step(pipe, "click config_view_missing")
    screenshot(pipe, out, "12_not_in_config")
    search(pipe, "cl_maxpackets")
    screenshot(pipe, out, "13_missing_search")
    step(pipe, "click config_edit")
    replace_line(pipe, 'seta cl_maxpackets "60"')
    step(pipe, "click config_ok")
    check(read_config().splitlines() == expected + ['seta cl_maxpackets "60"'], "the cvar is added at the end")
    check(counts(pipe)[2] == missing - 1, "it is not missing anymore")
    step(pipe, "click config_search_clear", "click config_view_all")
    return expected + ['seta cl_maxpackets "60"']


def test_edit_lines(pipe, out, lines):
    """The lines that are not cvars, and another cvar or key in a line."""
    lines = list(lines)

    def change(find, old, new, text):
        edit_line(pipe, find, new)
        lines[lines.index(old)] = new
        check(read_config().splitlines() == lines, text)

    change("comment", "// my comment", '// other "comment"', "a comment is edited")
    change("unbindall", "unbindall", "echo hi", "another command is edited")
    check(not any(line.strip() == "hi" for line in request(pipe, "!log 40")), "it is not run")

    change("hello", 'bind F6 "say hello"', 'bind F6 "say \\"a; b\\""', "a bind with quotes is edited")
    check('a; b' in bound(pipe, "F6"), "the key has the new command: %s" % bound(pipe, "F6"))
    change("F6", 'bind F6 "say \\"a; b\\""', 'bind F7 "say moved"', "a bind is moved to another key")
    check(bound(pipe, "F7") == "say moved" and bound(pipe, "F6") == "", "the old key is free")
    search(pipe, "moved")
    step(pipe, "click config_edit")
    screenshot(pipe, out, "14_edit_bind")
    replace_line(pipe, 'bind NOKEY "say x"')
    step(pipe, "key ENTER")
    check_open(pipe, MESSAGE, True, "a wrong name of a key is an error")
    step(pipe, "key ENTER")
    check(bound(pipe, "F7") == "say moved" and read_config().splitlines() == lines, "nothing is changed")

    change("test_keep", 'seta test_keep "5"', 'seta test_renamed "5"', "another name of a cvar")
    check_counts(pipe, len(lines), 3, "the new name is unknown, to remove")
    step(pipe, "key DEL")
    check(dvar(pipe, "test_renamed") == "5", "the new cvar is set")
    change("test_renamed", 'seta test_renamed "5"', 'seta test_keep "5"', "the name is changed back")

    # The cursor of the edit field stays at the typed and the deleted character, also next to a color code
    old = 'seta test_old_cvar "1 ^1red"'
    search(pipe, "old_cvar")
    step(pipe, "click config_edit", "key HOME", *["key RIGHTARROW"] * old.index("^1"))
    step(pipe, 'type "AB"')
    check(dvar(pipe, "ui_configLine") == old.replace("^1", "AB^1"), "typed in front of a color code: %s" % dvar(pipe, "ui_configLine"))
    step(pipe, 'type "\x08\x08"')
    check(dvar(pipe, "ui_configLine") == old, "and deleted again: %s" % dvar(pipe, "ui_configLine"))
    step(pipe, "key ESCAPE")

    # Without a text the line is removed, but not of a cvar the game writes again
    edit_line(pipe, "sensitivity", "")
    check_open(pipe, MESSAGE, True, "the line of a cvar of the game can not be emptied")
    step(pipe, "key ENTER")
    check(read_config().splitlines() == lines, "it is still there")
    edit_line(pipe, "moved", "")
    lines.remove('bind F7 "say moved"')
    check(read_config().splitlines() == lines and bound(pipe, "F7") == "", "an emptied bind is removed and the key is free")
    step(pipe, "click config_search_clear")
    screenshot(pipe, out, "15_edited_lines")
    return lines


def test_clean(pipe, out, lines):
    os.chmod(CONFIG, stat.S_IREAD)
    old = backups()
    step(pipe, "click config_clean")
    check_open(pipe, CONFIRM, True, "Clean config asks")
    screenshot(pipe, out, "20_confirm")
    step(pipe, "click config_no")
    check(read_config().splitlines() == lines, "No changes nothing")
    step(pipe, "click config_clean", "key ENTER")
    check_open(pipe, MESSAGE, True, "a read-only config: a message")
    screenshot(pipe, out, "21_read_only")
    os.chmod(CONFIG, stat.S_IREAD | stat.S_IWRITE)
    check(read_config().splitlines() == lines and backups() == old, "a read-only config is not changed or copied")
    step(pipe, "key ENTER")

    # From the view of the other list, with its 6th row selected
    before = backups()
    step(pipe, "click config_view_missing", "key HOME", *["key DOWNARROW"] * 5)
    step(pipe, "click config_clean", "click config_yes")
    check_open(pipe, MESSAGE, True, "cleaned: a message")
    screenshot(pipe, out, "22_done")
    kept = [line for line in lines if "test_old_cvar" not in line and "TEST_typo" not in line]
    check(read_config().splitlines() == kept, "only the marked lines are removed")
    new = backups() - before
    check(len(new) == 1 and open(list(new)[0], encoding="latin-1").read().splitlines() == lines, "a copy of the old config is kept")
    step(pipe, "key ENTER")
    check_counts(pipe, len(kept), 0, "after Clean config")
    screenshot(pipe, out, "23_clean")
    step(pipe, "click config_edit")
    check(dvar(pipe, "ui_configView") == "0" and dvar(pipe, "ui_configLine") == kept[0], "all lines are shown, the first one is selected")
    step(pipe, "key ESCAPE")
    step(pipe, "click config_clean")
    check_open(pipe, MESSAGE, True, "nothing to remove: a message")
    step(pipe, "key ENTER")

    # The game writes the config itself: the removed cvars do not come back
    request(pipe, "com_writeConfig 1")
    request(pipe, "sensitivity 5")
    check(bool(wait_until(lambda: 'sensitivity "5"' in read_config(), 5)), "the game wrote the config")
    check(not has_cvar("test_old_cvar") and not has_cvar("TEST_typo"), "the removed cvars are not written again")
    check(has_cvar("test_keep") and has_cvar("j4lLogin"), "the kept ones are")
    check(has_cvar("test_fps1") and has_cvar("test_fps2"), "the cvars run by vstr are")
    wait_until(lambda: counts(pipe)[0] > 100, 3)
    check(counts(pipe)[0] > 100, "the list shows the new file: %d lines" % counts(pipe)[0])
    check(counts(pipe)[1] == 0, "nothing to remove in it")
    screenshot(pipe, out, "24_written_by_game")

    # The wheel
    step(pipe, "key HOME", "click %d %d" % (ROW_X, ROW_Y + 6), "key MWHEELDOWN", "key MWHEELDOWN")
    screenshot(pipe, out, "25_scrolled")


def test_own_config(s, pipe, out):
    """A config the game made itself, on a map."""
    testlib.wait_log(pipe, r"READY", 60)
    open_section(pipe)
    wait_until(lambda: counts(pipe)[0] > 300, 3)
    check(counts(pipe)[0] > 300 and counts(pipe)[1] == 0, "nothing is marked on a map: %s" % (counts(pipe),))
    step(pipe, "click config_view_removed")
    screenshot(pipe, out, "30_map")
    quit_game(s, pipe)

    # After a restart the cvars of cgame are not registered yet
    pipe = s.start_game(mod=False)
    time.sleep(1)
    open_section(pipe)
    wait_until(lambda: counts(pipe)[0] > 300, 3)
    check(counts(pipe)[0] > 300 and counts(pipe)[1] == 0, "nothing is marked in the main menu: %s" % (counts(pipe),))
    step(pipe, "click config_view_removed")
    screenshot(pipe, out, "31_main_menu")


def language_screenshots(pipe, out, language):
    open_section(pipe)
    search(pipe, "test_old")
    screenshot(pipe, out, language + "_1_list")
    step(pipe, "click config_clean")
    screenshot(pipe, out, language + "_2_confirm")
    step(pipe, "click config_no", "click config_search_clear", "click config_view_missing")
    screenshot(pipe, out, language + "_3_missing")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "config_editor_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running at the end")
    parser.add_argument("--languages", help="only screenshots of the menu in these languages: russian,polish,...")
    args = parser.parse_args()

    old = backups()
    try:
        with testlib.Session("test_config_editor", args.out, keep=args.keep) as s:
            if args.languages:
                for language in args.languages.split(","):
                    write_config(LINES)
                    pipe = s.start_game("+set", "loc_textLanguage", language, mod=False)
                    time.sleep(1)
                    language_screenshots(pipe, s.out_dir, language)
                    quit_game(s, pipe)
            else:
                write_config(LINES)
                pipe = s.start_game(mod=False)
                time.sleep(1)
                test_lines(pipe, s.out_dir)
                lines = test_edit(pipe, s.out_dir)
                lines = test_edit_lines(pipe, s.out_dir, lines)
                test_clean(pipe, s.out_dir, lines)
                quit_game(s, pipe)

                os.remove(CONFIG)
                test_own_config(s, s.start_game(), s.out_dir)
    finally:
        os.chmod(CONFIG, stat.S_IREAD | stat.S_IWRITE)
        for path in backups() - old:    # the copies made by this test
            os.remove(path)
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
