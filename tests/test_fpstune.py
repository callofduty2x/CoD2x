"""
End-to-end test of Find Best Settings, the command fpstune (src/mss32/fpstune*.cpp), driven through the control pipe of the
debug game (tests/testlib.py). It measures for real, so it takes minutes; the settings it finds are not checked.

Parts (--part):
  - popup: the popups of Options - Graphics - Performance: the goal, then the length with its times, Back, Advanced with the
    total time of the chosen settings and without Start when nothing is chosen, Cancel starts nothing
  - both: a test started from the popups and stopped by Cancel: the settings are as before and the map is left; a test with
    nothing to measure does not stop it. Then the short test of both goals to its end.
  - stable: nothing is measured without an FPS limit
  - max: nothing is measured with the FPS limit, the timer and the sleep type stay
  - timer: only the resolutions are measured, with a last round; the other settings stay, Restore puts the timer of the
    player (off) back. Then one stopped while it measures: there is nothing to restore
  - advanced: only the frame sleep type, started by Start of Advanced: 3 combinations, no resolutions
  - long: the long test of both goals, the longest one there is: also the resolutions around the best ones in steps of 0.001 ms,
    the last round with the most even ones and the one of the player, a resolution of the last round is used, Restore puts the
    one of the player back
No test may take more than 5 minutes (MAX_SECONDS), also with the FPS limit 125 and with everything chosen in Advanced.
Every test that runs to its end: it takes as long as it says, the buttons of the result are under its texts.

The parts do not depend on each other. At the same time they need more game folders (COD2X_GAME_DIR, see testlib.py).

The place of the buttons under the texts is seen in the screenshots result_*.png.

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_fpstune.py [--part popup|both|stable|max|timer|advanced|long|all] [--language german] [--out DIR] [--keep]
  (popup takes half a minute, the other ones 2 to 6 minutes)
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots in DIR (default bin/windows/mods/test/fpstune_results).
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, check_open, dvar, is_open, request, screenshot, step, wait_until  # noqa: E402

SETTINGS = ["com_timerResolution", "com_timerResolutionValue", "com_frameSleepType", "com_priority", "com_affinity", "com_maxfps"]
PLAYER_RESOLUTION = "0.5455"     # not one of the steps of 0.001 ms: it is measured too
MAX_SECONDS = 300


def settings(pipe):
    return {name: dvar(pipe, name) for name in SETTINGS}


def buttons(pipe):
    """The value of ui_fpstune: 0 = no buttons, 1 = measuring, 2 = result, 3 = result with changed settings."""
    return int(dvar(pipe, "ui_fpstune"))


def in_main_menu(pipe):
    return any("clientStateName=DISCONNECTED" in line for line in request(pipe, "!state")) and is_open(pipe, "MENU_OPTIONS")


def click(pipe, name):
    step(pipe, "click " + name)
    time.sleep(0.3)


def seconds(text):
    """The seconds of a time of the popups, "2:50 min"."""
    match = re.match(r"(\d+):(\d\d) min$", text)
    return int(match.group(1)) * 60 + int(match.group(2)) if match else 0


def times(pipe):
    return [seconds(dvar(pipe, "ui_fpstune_time_" + length)) for length in ("short", "normal", "long")]


def open_popup(pipe):
    for name in ("MENU_OPTIONS", "MENU_GRAPHICS", "MENU_PERFORMANCE", "COD2X_FIND_BEST_SETTINGS"):
        click(pipe, name)
    check_open(pipe, "cod2x_fpstune_goal", True, "the popup of the goal is open")


def run_test(pipe, log, start, minutes):
    """Starts a test, waits for its result, checks its time and the place of its buttons, returns its log."""
    mark = log.mark()
    start()
    told = []
    def started():
        told[:] = re.findall(r"it takes (\d+) seconds after the map", log.since(mark))
        return told
    check(wait_until(started, 30), "the test starts")
    check(wait_until(lambda: buttons(pipe) == 1, 120), "the map is loaded")
    begin = time.time()
    check(wait_until(lambda: buttons(pipe) >= 2, minutes * 60, 1), "the test ends in %d minutes" % minutes)
    took = time.time() - begin
    check(bool(told) and took < int(told[0]) + 25, "it takes as long as it says: %.0f s, said %s s" % (took, told))
    time.sleep(0.5)
    places = [float(m.group(1)) for m in (re.match(r"\s*[\d.-]+\s+([\d.-]+)\s+fpstune_", line) for line in request(pipe, "menus")) if m]
    check(len(places) == buttons(pipe) and min(places) > 440, "the buttons of the result are under its texts: y %s" % places)
    return log.since(mark).replace("\r\n", "\n"), int(told[0]) if told else 0


def combinations(text):
    """(average FPS with the limit, without it) of every combination in the log."""
    return [(float(a), float(b)) for a, b in re.findall(r"limit \d+:\s+([\d.]+) FPS .*stutter .* \| no limit\s+([\d.]+) FPS", text)]


def check_resolutions(text, count, last_counts):
    """The rounds of the resolutions of the timer in the console log."""
    if "resolutions of the timer with the best combination" not in text:
        check(False, "the resolutions are measured")
        return
    first = re.search(r"\* = measured again:\n(.*?)\nfpstune:", text, re.S)
    check(first is not None, "the first round is in the log")
    values = re.findall(r"(\*?)([\d.]+) ms [\d.]+", first.group(1) if first else "")
    check(len(values) == count, "the first round has %d resolutions with the one of the player: %d" % (count, len(values)))
    again = [value for star, value in values if star]
    check(PLAYER_RESOLUTION in again and len(again) in last_counts, "measured again with the one of the player: %s" % again)
    last = text[text.index("resolutions of the timer with the best combination"):]
    check(re.findall(r"([\d.]+) ms   limit", last) == sorted(again, key=float), "the last round measured them, sorted")
    used = re.search(r"resolution of the timer used: ([\d.]+) ms", last)
    check(used is not None and used.group(1) in again, "one of the last round is used: %s" % (used and used.group(1)))


def leave_result(pipe):
    step(pipe, "click " + ("fpstune_restore" if buttons(pipe) == 3 else "fpstune_close"))
    check(wait_until(lambda: in_main_menu(pipe), 30), "the button of the result leaves the map")


def test_popup(pipe, out_dir):
    open_popup(pipe)
    screenshot(pipe, out_dir, "popup_goal")
    found = {}
    for goal in ("stable", "max", "both"):
        click(pipe, "fpstunegoal_" + goal)
        check_open(pipe, "cod2x_fpstune_length", True, "%s: the popup of the length is open" % goal)
        found[goal] = times(pipe)
        check(0 < found[goal][0] < found[goal][1] < found[goal][2], "%s: the times of the lengths: %s s" % (goal, found[goal]))
        shown = any("FPSTUNE_LONG_TEXT" in line for line in request(pipe, "menus"))
        check(shown == (goal != "max"), "%s: the note about the timer resolution is %s" % (goal, "shown" if shown else "hidden"))
        screenshot(pipe, out_dir, "popup_length_" + goal)
        click(pipe, "fpstunelength_back")
        check_open(pipe, "cod2x_fpstune_goal", True, "%s: Back opens the goal" % goal)
    check(all(found["max"][i] < found["stable"][i] <= found["both"][i] for i in range(3)), "max is the shortest one, both is not shorter than stable")

    click(pipe, "fpstunegoal_stable")
    click(pipe, "fpstunelength_back")
    click(pipe, "fpstunegoal_advanced")
    check_open(pipe, "cod2x_fpstune_advanced", True, "Advanced is open")
    total = seconds(dvar(pipe, "ui_fpstune_total"))
    check(total == found["stable"][1], "Advanced starts as the normal test: %d s" % total)
    screenshot(pipe, out_dir, "popup_advanced")
    click(pipe, "ui_fpstune_timer")
    more = seconds(dvar(pipe, "ui_fpstune_total"))
    check(more > total, "with the fine resolutions of the timer it takes longer: %d s" % more)
    request(pipe, "set ui_fpstune_length 2")
    for limit in (250, 125):
        request(pipe, "set com_maxfps %d" % limit)
        for goal in range(3):
            request(pipe, "set ui_fpstune_goal %d" % goal)
            time.sleep(0.2)
            most = seconds(dvar(pipe, "ui_fpstune_total"))
            check(0 < most <= MAX_SECONDS and max(times(pipe)) <= MAX_SECONDS,
                  "limit %d, goal %d: everything takes %d s, the lengths %s s" % (limit, goal, most, times(pipe)))
    for name, value in (("com_maxfps", 250), ("ui_fpstune_goal", 0), ("ui_fpstune_length", 1)):
        request(pipe, "set %s %d" % (name, value))
    click(pipe, "ui_fpstune_timer")
    for name in ("sleep", "priority", "processors"):
        before = dvar(pipe, "ui_fpstune_total")
        click(pipe, "ui_fpstune_" + name)
        check(dvar(pipe, "ui_fpstune_total") != before, "without %s the time changes: %s, before %s" % (name, dvar(pipe, "ui_fpstune_total"), before))
    check(dvar(pipe, "ui_fpstune_total") == "-", "nothing is chosen: no time")
    screenshot(pipe, out_dir, "popup_advanced_nothing")
    check(not any("fpstuneadvanced_start" in line for line in request(pipe, "menus")), "nothing is chosen: no Start")
    for name in ("sleep", "priority", "processors", "timer"):
        click(pipe, "ui_fpstune_" + name)
    check(seconds(dvar(pipe, "ui_fpstune_total")) == total, "everything is chosen again")

    click(pipe, "fpstuneadvanced_cancel")
    check_open(pipe, "cod2x_fpstune_advanced", False, "Cancel closes the popup")
    check(not any("clientStateName=ACTIVE" in line for line in request(pipe, "!state")), "Cancel starts nothing")


def test_cancel(pipe, out_dir):
    before = settings(pipe)
    open_popup(pipe)
    click(pipe, "fpstunegoal_both")
    click(pipe, "fpstunelength_long")
    check(wait_until(lambda: buttons(pipe) == 1, 120), "the test starts from the popup")
    time.sleep(15)
    screenshot(pipe, out_dir, "measuring")
    chosen = ["ui_fpstune_" + name for name in ("timer", "sleep", "priority", "processors")]
    values = [dvar(pipe, name) for name in chosen]
    for name in chosen:
        request(pipe, "set %s 0" % name)
    request(pipe, "fpstune advanced")
    time.sleep(0.5)
    check(buttons(pipe) == 1, "a test with nothing to measure does not stop the one that runs")
    for name, value in zip(chosen, values):
        request(pipe, "set %s %s" % (name, value))
    step(pipe, "click fpstune_cancel")
    check(wait_until(lambda: in_main_menu(pipe), 30), "Cancel leaves the map")
    after = settings(pipe)
    check(after == before, "the settings are as before: %s, before %s" % (after, before))


def test_both(pipe, out_dir, log):
    text, _ = run_test(pipe, log, lambda: request(pipe, "fpstune both short"), 8)
    screenshot(pipe, out_dir, "result_both")
    measured = combinations(text)
    check(len(measured) > 1 and all(a > 0 and b > 0 for a, b in measured), "%d combinations, all with and without the FPS limit" % len(measured))
    if dvar(pipe, "com_timerResolution") == "1":
        check("0.51 ms" in text, "the resolutions of the list are measured")
    check("measured again" not in text, "the short test has no last round")
    leave_result(pipe)


def test_stable(pipe, out_dir, log):
    text, _ = run_test(pipe, log, lambda: request(pipe, "fpstune stable"), 8)
    screenshot(pipe, out_dir, "result_stable")
    measured = combinations(text)
    check(len(measured) > 1 and all(a > 0 and b == 0 for a, b in measured), "%d combinations, all only with the FPS limit" % len(measured))
    leave_result(pipe)


def test_max(pipe, out_dir, log):
    before = settings(pipe)
    text, _ = run_test(pipe, log, lambda: request(pipe, "fpstune max"), 6)
    screenshot(pipe, out_dir, "result_max")
    measured = combinations(text)
    check(len(measured) > 1 and all(a == 0 and b > 0 for a, b in measured), "%d combinations, all only without an FPS limit" % len(measured))
    check("resolutions of the timer" not in text, "the resolutions are not measured")
    after = settings(pipe)
    same = ["com_timerResolution", "com_timerResolutionValue", "com_frameSleepType", "com_maxfps"]
    check([after[n] for n in same] == [before[n] for n in same], "the timer, the sleep type and the FPS limit stay: %s" % after)
    leave_result(pipe)


def test_timer(pipe, out_dir, log):
    """Only the timer, started with the timer off and the other settings not the default ones."""
    request(pipe, "set com_timerResolutionValue " + PLAYER_RESOLUTION)
    for name, value in (("com_timerResolution", 0), ("com_frameSleepType", 1), ("com_priority", 1)):
        request(pipe, "set %s %d" % (name, value))
    time.sleep(0.5)
    before = settings(pipe)
    text, _ = run_test(pipe, log, lambda: request(pipe, "fpstune timer"), 5)
    screenshot(pipe, out_dir, "result_timer")
    check("all combinations in the order" not in text, "the combinations are not measured")
    check_resolutions(text, 18, (5, 6))
    after = settings(pipe)
    check(after["com_timerResolution"] == "1", "the timer is on")
    others = ["com_frameSleepType", "com_priority", "com_affinity"]
    check([after[n] for n in others] == [before[n] for n in others], "the other settings stay: %s" % after)
    leave_result(pipe)
    check(settings(pipe) == before, "Restore puts the settings back: %s" % settings(pipe))

    # Stopped while the resolutions are measured: there is nothing to restore, a setting changed later stays
    mark = log.mark()
    request(pipe, "fpstune timer")
    check(wait_until(lambda: "the used combination" in log.since(mark), 120), "the resolutions are measured again")
    request(pipe, "fpstune cancel")
    check(wait_until(lambda: in_main_menu(pipe), 30), "fpstune cancel leaves the map")
    check(settings(pipe) == before, "the settings are as before: %s" % settings(pipe))
    request(pipe, "set com_priority 0")
    request(pipe, "fpstune restore")
    time.sleep(0.3)
    check(dvar(pipe, "com_priority") == "0", "fpstune restore after a stopped test changes nothing")


def test_advanced(pipe, out_dir, log):
    before = settings(pipe)
    open_popup(pipe)
    click(pipe, "fpstunegoal_advanced")
    for name in ("timer", "timer", "priority", "processors"):       # the timer: the list, all, no
        click(pipe, "ui_fpstune_" + name)
    shown = seconds(dvar(pipe, "ui_fpstune_total"))
    text, told = run_test(pipe, log, lambda: click(pipe, "fpstuneadvanced_start"), 4)
    screenshot(pipe, out_dir, "result_advanced")
    check(told <= shown < told + 10, "the popup showed the time of the test: %d s, %d s" % (shown, told))
    check(len(combinations(text)) == 3, "3 combinations: %d" % len(combinations(text)))
    check("resolutions of the timer" not in text, "the resolutions are not measured")
    after = settings(pipe)
    same = [name for name in SETTINGS if name != "com_frameSleepType"]
    check([after[n] for n in same] == [before[n] for n in same], "the settings that were not chosen stay: %s" % after)
    leave_result(pipe)


def test_long(pipe, out_dir, log):
    request(pipe, "set com_timerResolutionValue " + PLAYER_RESOLUTION)
    time.sleep(0.5)
    text, _ = run_test(pipe, log, lambda: request(pipe, "fpstune both long"), 7)
    screenshot(pipe, out_dir, "result_long")
    check(dvar(pipe, "com_timerResolution") == "1", "the timer is on: the long test always measures the resolutions")
    check_resolutions(text, 58, (7, 8))
    leave_result(pipe)
    value = float(dvar(pipe, "com_timerResolutionValue"))
    check(abs(value - float(PLAYER_RESOLUTION)) < 1e-5, "the resolution of the player is back: %g" % value)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--part", choices=["popup", "both", "stable", "max", "timer", "advanced", "long", "all"], default="both")
    parser.add_argument("--language", default="english", help="loc_textLanguage, to see its texts in the screenshots")
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "fpstune_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running at the end")
    args = parser.parse_args()

    with testlib.Session("test_config_editor", args.out, keep=args.keep) as s:     # any mod, fpstune runs only without one
        # A wide window: in a 4:3 one the texts are made smaller to fit and end higher
        pipe = s.start_game("+set", "logfile", "2", "+set", "r_mode", "1280x720", "+set", "loc_textLanguage", args.language, mod=False)
        if not wait_until(lambda: is_open(pipe, "MENU_OPTIONS"), 15):
            raise RuntimeError("the main menu is not open")
        time.sleep(1)
        log = testlib.ConsoleLog(os.path.join(testlib.GAME_DIR, "main", "console_mp.log"))
        tests = {
            "popup": lambda: test_popup(pipe, s.out_dir),
            "both": lambda: (test_cancel(pipe, s.out_dir), test_both(pipe, s.out_dir, log)),
            "stable": lambda: test_stable(pipe, s.out_dir, log),
            "max": lambda: test_max(pipe, s.out_dir, log),
            "timer": lambda: test_timer(pipe, s.out_dir, log),
            "advanced": lambda: test_advanced(pipe, s.out_dir, log),
            "long": lambda: test_long(pipe, s.out_dir, log),
        }
        for name, test in tests.items():
            if args.part in (name, "all"):
                test()
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
