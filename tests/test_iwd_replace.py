"""
Test of the IWD files that are open in a running game (iwd_CreateFileA, iwd_writeEmbeddedFile in src/shared/iwd.cpp):

  1. While the game runs, its IWD files can be deleted and written again (a mod is packed again)
  2. A second game from the same folder replaces a CoD2x IWD with another content that is open in another program
     (two builds of CoD2x), it does not end with "Error while deleting existing file: Permission denied"
  3. The first game goes on and reads its files, also after the file system is restarted (a map is loaded)

Needs a debug build (the pipe): make build_win. No other game may run from bin/windows with an older mss32.dll.

Usage (64-bit Python, from the repo root):
  python tests/test_iwd_replace.py [--out DIR]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
"""

import argparse
import ctypes
import glob
import os
import sys

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request, wait_log  # noqa: E402

MAIN = os.path.join(testlib.GAME_DIR, "main")
GENERIC_READ = 0x80000000
FILE_SHARE_ALL = 7      # read, write, delete - as the game opens an IWD
OPEN_EXISTING = 3


def read(path):
    with open(path, "rb") as f:
        return f.read()


def replace(path, data):
    """Deletes the file and writes it again, the error or None."""
    try:
        os.remove(path)
        with open(path, "wb") as f:
            f.write(data)
        return None
    except OSError as e:
        return str(e)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "iwd_replace_results"))
    args = parser.parse_args()

    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.CreateFileW.restype = ctypes.c_void_p

    with testlib.Session("test_language", args.out) as session:
        first = session.start_game()
        wait_log(first, r"READY .* with 2 bots", 90)

        iwds = glob.glob(os.path.join(MAIN, "iw_CoD2x_02*.iwd")) + glob.glob(os.path.join(MAIN, "localized_CoD2x_01*.iwd"))
        check(len(iwds) == 2, "the CoD2x IWD files are in main: %s" % ", ".join(os.path.basename(p) for p in iwds))
        contents = {path: read(path) for path in iwds}

        # Other content (a zip can have bytes behind its end), written while the first game has the files open
        for path in iwds + [os.path.join(testlib.TEST_DIR, "test_language.iwd")]:
            data = contents.get(path) or read(path)
            error = replace(path, data + b"\0" if path in contents else data)
            check(error is None, "%s replaced while the game runs%s" % (os.path.basename(path), "" if error is None else ": " + error))

        handles = [kernel32.CreateFileW(path, GENERIC_READ, FILE_SHARE_ALL, None, OPEN_EXISTING, 0, None) for path in iwds]
        first_game = session.game
        try:
            second = session.start_game()
            check(True, "the second game started")
            for path in iwds:
                check(read(path) == contents[path], "%s has the content of the second game" % os.path.basename(path))
            try:
                request(second, "quit")
            except Exception:
                pass    # quit gets no reply
            session.game.wait(20)
        finally:
            for handle in handles:
                kernel32.CloseHandle(ctypes.c_void_p(handle))
            if session.game is not first_game and session.game.poll() is None:
                session.game.kill()
            session.game = first_game

        check(not glob.glob(os.path.join(MAIN, "*.old")), "no renamed file is left in main")
        request(first, "echo before_restart")
        request(first, "map mp_toujane", 60)

        def ready_again():
            # The loading can print more lines than the log keeps, then the whole log is behind the mark
            return "READY " in "\n".join(request(first, "!log 500")).rsplit("before_restart", 1)[-1]
        check(testlib.wait_until(ready_again, 60, 1), "the first game loaded the map again")
    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
