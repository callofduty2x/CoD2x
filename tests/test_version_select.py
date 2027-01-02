"""
End-to-end test of Choose version, the installation of another version of CoD2x (src/mss32/version_select.cpp), driven through
the control pipe of the debug game (tests/testlib.py) with a fake master server (tools/fake_master.py).

Checks:
  - without another version the versions dialog has no button Choose version
  - the list has the versions with an address and the installed one, the newest first
  - the installed version can not be installed
  - the commands of the buttons do nothing while their menu is not open (a server can run them)
  - a file that can not be downloaded: an error, mss32.dll stays as it was
  - an older and a newer version: it is downloaded, replaces mss32.dll, is saved in the registry and the game starts again

The installed "other version" is a copy of the tested mss32.dll with a few bytes behind its end, no other version is started.

Needs a debug build (the pipe): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_version_select.py [--out DIR]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots in DIR (default bin/windows/mods/test/version_select_results).
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import time
import winreg

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, check_open, dvar, is_open, request, step, wait_until  # noqa: E402
import fake_master  # noqa: E402  (tools, added to the path by testlib)
import game_pipe  # noqa: E402

VERSIONS = "/api/updater/versions"
DLL = os.path.join(testlib.GAME_DIR, "mss32.dll")


def installed_version():
    with open(os.path.join(testlib.ROOT, "src", "shared", "version.h")) as f:
        return re.search(r'#define APP_VERSION "(.+)"', f.read()).group(1)


INSTALLED = installed_version()
NEWER = "1.5.0.1"       # the third number is lower, servers still let it in
NEWER_TEST = "1.5.0.1-test.2"


def version(name, url=None, day="2026-04-07"):
    entry = {"version": name, "publishedAt": day + "T09:58:38Z", "notes": "- Notes of %s" % name}
    if url:
        entry["downloadUrl"] = url
    return entry


def read(path):
    with open(path, "rb") as f:
        return f.read()


def game_pids():
    """Processes of the game of the tested folder."""
    command = "Get-Process CoD2MP_s -ErrorAction SilentlyContinue | ForEach-Object { \"$($_.Id)|$($_.Path)\" }"
    output = subprocess.run(["powershell", "-NoProfile", "-Command", command], stdout=subprocess.PIPE, universal_newlines=True).stdout
    exe = os.path.normcase(os.path.join(testlib.GAME_DIR, "CoD2MP_s.exe"))
    found = [line.split("|", 1) for line in output.splitlines() if "|" in line]
    return {int(pid) for pid, path in found if os.path.normcase(path) == exe}


def saved_versions():
    """COD2X_VERSION in the registry, also the one Windows redirects for a game without the administrator rights."""
    key = r"SOFTWARE\WOW6432Node\Activision\Call of Duty 2"
    found = []
    for root, path in ((winreg.HKEY_LOCAL_MACHINE, key), (winreg.HKEY_CURRENT_USER, r"Software\Classes\VirtualStore\MACHINE" + "\\" + key)):
        try:
            with winreg.OpenKey(root, path) as handle:
                found.append(winreg.QueryValueEx(handle, "COD2X_VERSION")[0])
        except OSError:
            pass
    return found


def start(session, master):
    pipe = session.start_game("+set", "r_mode", "1280x720", "+set", "loc_textLanguage", "english",
                              "+set", "cl_versionsUrl", master.url + VERSIONS, mod=False)
    if not wait_until(lambda: is_open(pipe, "MENU_OPTIONS"), 15):
        raise RuntimeError("the main menu is not open")
    time.sleep(1)
    return pipe


def open_versions(pipe):
    step(pipe, "click cod2x_version")
    check_open(pipe, "cod2x_versions", True, "the versions dialog is open")


def open_list(pipe):
    if not is_open(pipe, "cod2x_versions"):
        open_versions(pipe)
    wait_until(lambda: dvar(pipe, "ui_versionSelectAvailable") == "1", 5)
    step(pipe, "click version_select")
    check_open(pipe, "cod2x_version_select", True, "the list is open")


def select(pipe, row):
    """Selects the row of the list with the keys."""
    step(pipe, "key HOME", *["key DOWNARROW"] * row)
    time.sleep(0.2)


def test_none(session, master):
    master.answer(VERSIONS, {"versions": [version(INSTALLED, master.url + "/old.dll"), version("1.4.6.8")]})
    pipe = start(session, master)
    open_versions(pipe)
    wait_until(lambda: master.requests_to(VERSIONS), 5)
    time.sleep(0.5)
    check(dvar(pipe, "ui_versionSelectAvailable") == "0" and not is_open(pipe, "Choose version"), "only the installed version: no button")
    testlib.quit_game(pipe, session.game)


def check_install(session, master, pipe, name, file):
    """Installs the version of the open question and checks the game that starts again."""
    before = game_pids()
    try:
        request(pipe, "click version_confirm_yes")
    except (RuntimeError, ConnectionError, game_pipe.GameCrashed):
        pass    # the process ends
    session.game.wait(60)
    # Before the first frame of the started game, which saves its own version
    check(bool(wait_until(lambda: name in saved_versions(), 2, 0.05)), "%s is saved in the registry: %s" % (name, saved_versions()))
    check(master.downloads == [file], "%s was downloaded: %s" % (name, master.downloads))
    check(read(DLL) == read(os.path.join(master.files_dir, file)), "mss32.dll is the one of %s" % name)

    started = wait_until(lambda: game_pids() - before, 20)
    check(bool(started) and len(started) == 1, "the game started again: %s" % started)
    for pid in started or ():
        again = game_pipe.GamePipe(pid, connect_timeout=60, reply_timeout=30)
        check(request(again, "!ping") == ["pong"], "the installed version runs")
        try:
            again.request("quit")
        except (ConnectionError, game_pipe.GameCrashed):
            pass    # quit gets no reply: the pipe is closed or the process is gone
        wait_until(lambda: pid not in game_pids(), 20)


def test_older(session, master):
    original = read(DLL)
    pipe = start(session, master)

    request(pipe, "version_select open")
    request(pipe, "version_select yes")
    check(not is_open(pipe, "cod2x_version_select") and not master.downloads, "the commands do nothing without their menu")

    open_versions(pipe)
    check(bool(wait_until(lambda: dvar(pipe, "ui_versionSelectAvailable") == "1", 5)), "the button is shown")
    testlib.screenshot(pipe, session.out_dir, "01_versions", settle=0.5)
    open_list(pipe)
    request(pipe, "version_select yes")
    check(not master.downloads, "nothing is installed without the question")
    testlib.screenshot(pipe, session.out_dir, "02_list", settle=0.5)

    # 0 newer, 1 newer test, 2 installed, 3 1.4.6.8, 4 1.4.6.6 (the file is not there); 1.4.6.7 is not offered
    select(pipe, 2)
    check(dvar(pipe, "ui_versionSelectInstalled") == "1", "the third row is the installed version")
    testlib.screenshot(pipe, session.out_dir, "03_installed", settle=0.3)
    select(pipe, 0)
    step(pipe, "click 322 290")     # on the empty part of the list, which gets the focus: the installed one is still marked
    testlib.screenshot(pipe, session.out_dir, "03_list_focused", settle=0.5)
    select(pipe, 2)
    check(not is_open(pipe, "version_select_install"), "the button Install is hidden")
    step(pipe, "key ENTER")
    request(pipe, "version_select ask")
    time.sleep(0.2)
    check(not is_open(pipe, "cod2x_version_confirm"), "the installed version can not be installed")

    select(pipe, 1)
    check(dvar(pipe, "ui_versionSelectInstalled") == "0", "another version can be installed")
    step(pipe, "click version_select_install")
    check_open(pipe, "cod2x_version_confirm", True, "the question is open")
    testlib.screenshot(pipe, session.out_dir, "04_question_test", settle=0.5)
    step(pipe, "click version_confirm_no")
    check_open(pipe, "cod2x_version_confirm", False, "No closes the question")
    check(not master.downloads, "No does not install")

    select(pipe, 9)     # the last one
    step(pipe, "key ENTER")
    check_open(pipe, "cod2x_version_confirm", True, "Enter asks too")
    step(pipe, "click version_confirm_yes")
    wait_until(lambda: "missing.dll" in master.downloads, 10)
    testlib.wait_log(pipe, r"Failed to download and replace file", 10)
    check(master.downloads == ["missing.dll"], "the last row is 1.4.6.6: %s" % master.downloads)
    check(read(DLL) == original, "a failed download: mss32.dll is not changed")
    testlib.screenshot(pipe, session.out_dir, "05_error", settle=0.5)

    master.clear()
    step(pipe, "key ESCAPE")
    time.sleep(0.5)
    open_list(pipe)
    select(pipe, 3)
    step(pipe, "click version_select_install")
    check_open(pipe, "cod2x_version_confirm", True, "the question is open again")
    testlib.screenshot(pipe, session.out_dir, "06_question_older", settle=0.5)
    check_install(session, master, pipe, "1.4.6.8", "old.dll")


def test_newer(session, master):
    master.clear()
    pipe = start(session, master)
    open_list(pipe)
    step(pipe, "click version_select_install")      # the newest one is selected
    check_open(pipe, "cod2x_version_confirm", True, "the question is open")
    check_install(session, master, pipe, NEWER, "new.dll")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "version_select_results"))
    args = parser.parse_args()

    with testlib.Session("test_config_editor", args.out) as s:     # any mod, the game stays in the main menu
        files = os.path.join(s.out_dir, "master")
        os.makedirs(files)
        backup = os.path.join(s.out_dir, "mss32.dll.bak")
        shutil.copy2(DLL, backup)
        for name in ("old.dll", "new.dll"):
            with open(os.path.join(files, name), "wb") as f:
                f.write(read(DLL) + name.encode())
        master = fake_master.FakeMaster(files)
        try:
            test_none(s, master)
            master.answer(VERSIONS, {"versions": [
                version(NEWER, master.url + "/new.dll", "2027-03-02"),
                version(NEWER_TEST, master.url + "/new.dll", "2027-02-11"),
                version(INSTALLED, master.url + "/old.dll", "2026-12-30"),
                version("1.4.6.8", master.url + "/old.dll"),
                version("1.4.6.7"),                                 # not offered
                version("1.4.6.6", master.url + "/missing.dll", "2026-02-20"),
            ]})
            test_older(s, master)
            test_newer(s, master)
        finally:
            master.close()
            if read(DLL) != read(backup) and s.game.poll() is not None:
                os.replace(DLL, DLL + ".test_version_select")   # also when it is still loaded
                shutil.copy2(backup, DLL)
                try:
                    os.remove(DLL + ".test_version_select")
                except OSError:
                    pass
    return s.exit_code()


if __name__ == "__main__":
    sys.exit(main())
