"""
Film tweaks: the warning when the values turn most of the picture into one color - a white, black or one color screen
(filmtweak_isOneColor of src/mss32/filmtweak.cpp), in the debug game with the test mod tests/mods/test_filmtweak
(tests/testlib.py, tools/game_pipe.py).

Checks:
  - ui_filmTweakWarning for values that are fine (defaults, a usual contrast and brightness, the highest contrast of the
    menu, gamma, no saturation) and for values that are not (brightness 1 and -1, contrast 0, color 0 0 0, the values of
    a CoD4 config with high tints); not with r_filmTweakEnable 0
  - the banner in the middle of the screen when a map starts with such values, gone after 10 seconds (screenshots)
  - the line in the console when the warning starts, only once
  - the line of Options - Graphics - Filmtweaks is shown only with the warning (screenshots)

Film tweaks per map (src/mss32/filmtweak_maps.cpp, saved in the config as the cvars r_filmTweakMap_<map> with named
values and r_filmTweakDefault, no own file):
  - a set of the config is read (the game starts with r_filmTweakMap_mp_carentan), a missing value is the default
  - Save for this map makes a set of the map, a change then goes into it and the default set stays
  - another map has the default values, the map has its own ones again after a return
  - the menu opens with the set of the map selected, the sliders edit the selected row (the line "You are editing ...",
    ui_filmTweakMapEditing), a closed menu puts the values of the map back, Delete puts the map back on the default set
  - a cvar of a set changed while the game runs (exec of a config, the console) is read: a save keeps it, its map uses it
  - the list of the sets in the menu (screenshot)

Usage (64-bit Python, from the repo root):
  python tests/test_filmtweak.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, dvar, request, step  # noqa: E402

NEUTRAL = {
    "r_filmTweakEnable": "1", "r_filmTweakContrast": "1", "r_filmTweakBrightness": "0", "r_filmTweakGamma": "1",
    "r_filmTweakSaturation": "1", "r_filmTweakSkySaturation": "1", "r_filmTweakColor": "1 1 1",
    "r_filmTweakDarkTint": "1 1 1", "r_filmTweakLightTint": "1 1 1",
}

# (text, values over NEUTRAL, the warning)
CASES = [
    ("the defaults", {}, False),
    ("contrast 1.4, brightness 0.1", {"r_filmTweakContrast": "1.4", "r_filmTweakBrightness": "0.1"}, False),
    ("contrast 2, the highest of the menu", {"r_filmTweakContrast": "2"}, False),
    ("gamma 2", {"r_filmTweakGamma": "2"}, False),
    ("gamma 0.5", {"r_filmTweakGamma": "0.5"}, False),
    ("saturation 0 (black and white)", {"r_filmTweakSaturation": "0", "r_filmTweakSkySaturation": "0"}, False),
    ("brightness 0.5", {"r_filmTweakBrightness": "0.5"}, False),
    ("brightness 1 (white)", {"r_filmTweakBrightness": "1"}, True),
    ("brightness 1, film tweaks disabled", {"r_filmTweakBrightness": "1", "r_filmTweakEnable": "0"}, False),
    ("brightness -1 (black)", {"r_filmTweakBrightness": "-1"}, True),
    ("contrast 0 (gray)", {"r_filmTweakContrast": "0"}, True),
    ("contrast 4", {"r_filmTweakContrast": "4"}, True),
    ("color 0 0 0 (black)", {"r_filmTweakColor": "0 0 0"}, True),
    ("contrast 1.6, brightness 0.3, tints 2 2 2", {"r_filmTweakContrast": "1.6", "r_filmTweakBrightness": "0.3",
                                                   "r_filmTweakDarkTint": "2 2 2", "r_filmTweakLightTint": "2 2 2"}, True),
]

LIST_X, LIST_Y = 200, 314  # the first row of the list of the sets (a wide screen draws the menu narrower: x 118 - 342)
# The set of mp_carentan the game starts with, like a line of a config changed by hand: not all the values
CARENTAN_SET = ["+set", "r_filmTweakMap_mp_carentan", "contrast 1.3 brightness 0.1"]
TOUJANE_TEXT = "contrast 1.5 brightness 0 gamma 1 saturation 1 skySaturation 1 color 1 1 1 darkTint 1 1 1 lightTint 1 1 1"
WARNING_LINE = "(r_filmTweakEnable 0 turns them off)"     # the end of the line, its start is in the language of the game


def set_values(pipe, values):
    for name, value in dict(NEUTRAL, **values).items():
        request(pipe, "set %s %s" % (name, value))
    time.sleep(0.3)     # checked every frame


def warning_shown(pipe):
    return any("options_filmtweak_warning" in line for line in request(pipe, "menus"))


def open_filmtweaks(pipe):
    """The menu of the game, Options - Graphics - Filmtweaks."""
    step(pipe, "key ESCAPE")
    time.sleep(0.5)
    step(pipe, "click MENU_OPTIONS")
    time.sleep(0.3)
    step(pipe, "click MENU_GRAPHICS")
    time.sleep(0.3)
    step(pipe, "click Filmtweaks")
    time.sleep(0.3)


def close_menus(pipe):
    for _ in range(3):
        step(pipe, "key ESCAPE")
        time.sleep(0.3)
        if not any("options" in line for line in request(pipe, "menus")):
            return


def contrast(pipe):
    return float(dvar(pipe, "r_filmTweakContrast"))


def saved_sets():
    """{map or "default": contrast} of the sets in the config, written half a second after a change."""
    time.sleep(1.5)
    sets = {}
    for name, text in config_sets().items():
        sets[name] = float(re.match(r"contrast (\S+) ", text).group(1))
    return sets


def config_sets():
    """{map or "default": text} of the cvars of the sets in the config (r_filmTweakMap_<map>, r_filmTweakDefault)."""
    sets = {}
    with open(testlib.CONFIG, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            found = re.match(r'seta r_filmTweak(?:Map_(\S+)|Default) "(.+)"', line.strip())
            if found:
                sets[found.group(1) or "default"] = found.group(2)
    return sets


def change_map(pipe, console, name):
    mark = console.mark()
    request(pipe, "devmap " + name, reply_timeout=120)
    console.wait(r"READY ", mark, 120)
    time.sleep(1)


def test_maps(pipe, console, out):
    """The sets of the maps, with Options - Graphics - Filmtweaks open on mp_toujane."""
    set_values(pipe, {"r_filmTweakContrast": "1.1"})
    check(dvar(pipe, "ui_filmTweakMapCanSave") == "1", "the map has no own values yet: Save for this map is enabled")
    sets = saved_sets()
    check(sets == {"default": 1.1, "mp_carentan": 1.3},
          "a change without a set of the map goes to the default set (r_filmTweakDefault): %r" % sets)

    step(pipe, "click filmtweak_maps_save")
    set_values(pipe, {"r_filmTweakContrast": "1.5"})
    check(dvar(pipe, "ui_filmTweakMapCanSave") == "0", "Save for this map is disabled once the map has own values")
    sets = saved_sets()
    check(sets == {"default": 1.1, "mp_toujane": 1.5, "mp_carentan": 1.3},
          "a change goes to the set of the map, the default set stays: %r" % sets)
    text = config_sets().get("mp_toujane")
    check(text == TOUJANE_TEXT, "the config has the values of the map with their names: %r" % text)
    check(not os.path.exists(os.path.join(os.path.dirname(testlib.CONFIG), "filmtweaks_mp.cfg")), "no own file of the sets")
    testlib.screenshot(pipe, out, "05_maps_list")

    # Another map and back
    close_menus(pipe)
    change_map(pipe, console, "mp_burgundy")
    check(contrast(pipe) == 1.1, "another map has the default values (contrast %g)" % contrast(pipe))
    change_map(pipe, console, "mp_carentan")
    values = (contrast(pipe), float(dvar(pipe, "r_filmTweakBrightness")), float(dvar(pipe, "r_filmTweakGamma")))
    check(values == (1.3, 0.1, 1.0), "a set of the config is read, a value it does not have is the default: %r" % (values,))
    change_map(pipe, console, "mp_toujane")
    check(contrast(pipe) == 1.5, "the map has its own values again (contrast %g)" % contrast(pipe))

    # The menu selects the set of the map; the sliders edit the selected row (the default set, mp_carentan, mp_toujane)
    open_filmtweaks(pipe)
    editing = dvar(pipe, "ui_filmTweakMapEditing")
    check(editing.endswith("mp_toujane") and contrast(pipe) == 1.5, "the menu opens with the set of the map selected: %s" % ascii(editing))
    testlib.screenshot(pipe, out, "06_maps_editing_map")
    step(pipe, "click %d %d" % (LIST_X, LIST_Y))
    time.sleep(0.3)
    editing = dvar(pipe, "ui_filmTweakMapEditing")
    check("mp_" not in editing and contrast(pipe) == 1.1, "the default row selected: its values are edited: %s" % ascii(editing))
    check(dvar(pipe, "ui_filmTweakMapCanDelete") == "0", "the default row can not be deleted")
    request(pipe, "set r_filmTweakContrast 1.2")
    sets = saved_sets()
    check(sets == {"default": 1.2, "mp_toujane": 1.5, "mp_carentan": 1.3}, "a change goes to the selected row: %r" % sets)
    testlib.screenshot(pipe, out, "07_maps_editing_default")
    step(pipe, "click %d %d" % (LIST_X, LIST_Y + 15))
    time.sleep(0.3)
    editing = dvar(pipe, "ui_filmTweakMapEditing")
    check(editing.endswith("mp_carentan") and contrast(pipe) == 1.3, "the row of another map selected: its values are edited: %s" % ascii(editing))
    close_menus(pipe)
    time.sleep(0.3)
    check(contrast(pipe) == 1.5, "the menu closed: the values of the map again (contrast %g)" % contrast(pipe))

    # Delete: the menu opens with the row of the map selected
    open_filmtweaks(pipe)
    check(dvar(pipe, "ui_filmTweakMapCanDelete") == "1", "the row of a map can be deleted")
    step(pipe, "click filmtweak_maps_delete")
    time.sleep(0.3)
    sets = saved_sets()
    check(contrast(pipe) == 1.2 and sets == {"default": 1.2, "mp_carentan": 1.3},
          "Delete puts the map back on the default values and takes its cvar out of the config: %r" % sets)
    check(dvar(pipe, "ui_filmTweakMapCanSave") == "1", "Save for this map is enabled again")
    testlib.screenshot(pipe, out, "08_maps_deleted")

    # A set made by something else while the game runs (exec of a config, the console) is used and a save keeps it
    request(pipe, 'seta r_filmTweakMap_mp_dawnville "contrast 1.6 brightness 0.1"')
    time.sleep(0.3)
    request(pipe, "set r_filmTweakContrast 1.25")
    sets = saved_sets()
    check(sets == {"default": 1.25, "mp_carentan": 1.3, "mp_dawnville": 1.6},
          "a set of a cvar changed while the game runs stays after a save: %r" % sets)
    close_menus(pipe)
    change_map(pipe, console, "mp_dawnville")
    check(contrast(pipe) == 1.6, "and its map uses it (contrast %g)" % contrast(pipe))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "filmtweak_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    args = parser.parse_args()

    with testlib.Session("test_filmtweak", args.out, keep=args.keep) as session:
        # The map starts with a white screen: the banner in the middle of the screen for 10 seconds (the screenshots)
        # Without the sets of the config of the player (the config is put back at the end): a text without values is no set
        no_sets = ["+set", "r_filmTweakDefault", "-"]
        for name in config_sets():
            if name != "default":
                no_sets += ["+set", "r_filmTweakMap_" + name, "-"]
        values = []
        for name, value in dict(NEUTRAL, r_filmTweakBrightness="1").items():
            values += ["+set", name, value]
        pipe = session.start_game(*no_sets, *values, *CARENTAN_SET)
        testlib.wait_log(pipe, r"READY ", 90)
        console = testlib.ConsoleLog(testlib.CONSOLE_LOG)
        check(dvar(pipe, "ui_filmTweakWarning") == "1", "the map starts with the warning")
        testlib.screenshot(pipe, args.out, "01_banner", settle=0.5)
        testlib.screenshot(pipe, args.out, "02_banner_gone", settle=11)

        # The console: one line when the warning starts
        set_values(pipe, {})
        mark = console.mark()
        set_values(pipe, {"r_filmTweakBrightness": "1"})
        time.sleep(1)
        count = console.since(mark).count(WARNING_LINE)
        check(count == 1, "the console has the warning once (%d)" % count)

        for text, values, expected in CASES:
            set_values(pipe, values)
            value = dvar(pipe, "ui_filmTweakWarning")
            check(value == ("1" if expected else "0"), "%s: %s" % (text, "warning" if expected else "no warning"))

        set_values(pipe, {"r_filmTweakBrightness": "1"})

        # The menu
        step(pipe, "key ESCAPE")
        time.sleep(0.5)
        step(pipe, "click MENU_OPTIONS")
        time.sleep(0.3)
        step(pipe, "click MENU_GRAPHICS")
        time.sleep(0.3)
        step(pipe, "click Filmtweaks")
        time.sleep(0.3)
        check(warning_shown(pipe), "Options - Graphics - Filmtweaks shows the warning")
        testlib.screenshot(pipe, args.out, "03_menu_warning")
        set_values(pipe, {"r_filmTweakBrightness": "0.2"})
        check(not warning_shown(pipe), "the warning is hidden with fine values")
        testlib.screenshot(pipe, args.out, "04_menu_fine")

        test_maps(pipe, console, args.out)

    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
