"""
End-to-end test of the protocol of the server (g_cod2x) in a played demo (test mod tests/mods/test_language, driven through the
control pipe of the debug game).

The game does not set the cvars of the recorded system info while a demo plays, CoD2x sets g_cod2x of it (CL_SystemInfoChanged in
cgame.cpp). Two demos are recorded on the listen server and played:
  1. round     recorded within one round: the server did not send g_cod2x during the recording
  2. restart   recorded over a fast_restart: the server sent it again (SV_ClientBegin)
In both g_cod2x is 7 from the first game message to the end, the messages are translated the CoD2x way (a "^7" behind the
parameter with color codes), and it is 0 again after the demo. The x-ray settings marked in the menu as used now (ui_xrayUsed)
are the ones of a demo, and none after it.
Before them, demos recorded by the mod (cl_demoAutoRecordName) with characters a file can not have in its name: the second one of
the same name gets a suffix.

Needs a debug build (the pipe and the logged messages exist only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_demo.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: console_mp.log, games_mp.log in DIR (default bin/windows/mods/test/demo_results).
"""

import argparse
import os
import re
import shutil
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request, wait_log, wait_until  # noqa: E402

PROTOCOL = 7
NAME = "$7 ^7@+Reaper $7"
MESSAGE = NAME + "x^7 Joined Axis"      # vanilla: without the ^7
DEMOS_DIR = os.path.join(testlib.GAME_DIR, "main", "demos")
RECORDED_DIR = os.path.join(testlib.TEST_DIR, "demos")
AUTO_NAME = "test_demo_a/b:c"
AUTO_FILES = ["test_demo_a_b_c", "test_demo_a_b_c_1"]


def state(pipe):
    return dict(re.findall(r"(\w+)=(\S*)", " ".join(request(pipe, "!state"))))


def disconnect(pipe):
    try:
        request(pipe, "disconnect")
    except RuntimeError:
        pass        # the game disconnects by Com_Error
    return wait_until(lambda: state(pipe)["clientState"] == "0", 20)


def print_messages(pipe):
    for _ in range(2):
        request(pipe, "set scr_test_case name_other")
        time.sleep(1)


def record(pipe, demo, restart):
    request(pipe, "record " + demo)
    time.sleep(1)
    print_messages(pipe)
    if restart:
        request(pipe, "fast_restart")
        wait_until(lambda: state(pipe)["clientStateName"] == "ACTIVE", 20)
        time.sleep(6)       # the bots are added again
        print_messages(pipe)
    request(pipe, "stoprecord")
    time.sleep(0.5)


def record_auto(pipe):
    for demo in AUTO_FILES:
        request(pipe, 'set cl_demoAutoRecordName "%s"' % AUTO_NAME)
        path = os.path.join(RECORDED_DIR, demo + ".dm_1")
        check(wait_until(lambda: os.path.exists(path), 5), "a demo named %s by the mod is recorded into %s.dm_1" % (AUTO_NAME, demo))
        request(pipe, 'set cl_demoAutoRecordName ""')
        time.sleep(0.5)


def play(pipe, demo, messages):
    position = os.path.getsize(testlib.CONSOLE_LOG)
    try:
        request(pipe, "demo " + demo, 60)
    except RuntimeError as e:
        print("%s: %s" % (demo, e), flush=True)     # the mod is unloaded, the state is checked below
    playing = wait_until(lambda: state(pipe)["demo_isPlaying"] == "1" and state(pipe)["clientStateName"] == "ACTIVE", 30)
    check(playing, "%s: the demo plays" % demo)
    check(wait_until(lambda: testlib.dvar(pipe, "ui_xrayUsed") == "demo", 5), "%s: the x-ray settings used now are the ones of a demo" % demo)

    values = []
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        now = state(pipe)
        if now["demo_isPlaying"] != "1":
            break
        values.append(now["g_cod2x"])
        time.sleep(0.1)
    check(values and set(values) == {str(PROTOCOL)}, "%s: g_cod2x is %d in the whole demo - was %s" % (demo, PROTOCOL, sorted(set(values))))
    check(wait_until(lambda: state(pipe)["g_cod2x"] == "0", 5), "%s: g_cod2x is 0 after the demo" % demo)
    check(wait_until(lambda: testlib.dvar(pipe, "ui_xrayUsed") == "none", 5), "%s: no x-ray settings are used after the demo" % demo)

    with open(testlib.CONSOLE_LOG, "rb") as f:
        f.seek(position)
        log = f.read().decode("utf-8", "replace")
    found = [text.strip() for text in re.findall(r"(?<!bold )game message \(\d+ bytes\): (.* Joined Axis)", log)]
    check(found == [MESSAGE] * messages, "%s: %d messages are translated the CoD2x way - got %s" % (demo, messages, found))
    first, turned_on = log.find("game message ("), log.find("CoD2x: Changes turned on")
    check(0 <= turned_on < first and log.count("CoD2x: Changes turned on") == 1, "%s: the changes are turned on once, before the first message" % demo)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "demo_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the game at the end")
    args = parser.parse_args()

    demos = {"test_demo_round": (False, 2), "test_demo_restart": (True, 4)}     # name: (restart, messages)
    try:
        with testlib.Session("test_language", args.out, keep=args.keep) as session:
            pipe = session.start_game("+set", "loc_textLanguage", "english")
            wait_log(pipe, r"READY .* with 2 bots", 90)
            request(pipe, 'set name "%s"' % NAME)
            time.sleep(1)
            record_auto(pipe)
            for demo, (restart, _) in demos.items():
                record(pipe, demo, restart)

            check(disconnect(pipe), "disconnected")             # a listen server can not play a demo
            os.makedirs(DEMOS_DIR, exist_ok=True)               # the disconnect unloads the mod
            for demo, (_, messages) in demos.items():
                shutil.copy2(os.path.join(RECORDED_DIR, demo + ".dm_1"), DEMOS_DIR)
                play(pipe, demo, messages)
    finally:
        for demo in [*demos, *AUTO_FILES]:
            for folder in (DEMOS_DIR, RECORDED_DIR):
                path = os.path.join(folder, demo + ".dm_1")
                if os.path.exists(path):
                    os.remove(path)
    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
