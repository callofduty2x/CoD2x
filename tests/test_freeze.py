"""
Builds and runs the unit tests of the freeze detection (tests/unit/test_freeze.cpp): the wait of the main thread for the render
thread and the heartbeat of the main thread, with real Win32 events, threads and files. They need no game and no build of CoD2x,
only the compiler of Windows: tools/mingw (also of the main worktree).

Usage:
  python tests/test_freeze.py
Exit code 0 = all checks passed, 1 = a check failed, 2 = the tests were not built or crashed.
"""

import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = ["tests/unit/test_freeze.cpp", "src/mss32/freeze_watch.cpp"]


def find_compiler():
    """g++ of tools/mingw. It is not in a new worktree, then the one of the main worktree."""
    git = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=ROOT, stdout=subprocess.PIPE)
    for root in [ROOT, os.path.dirname(git.stdout.decode().strip())]:
        compiler = os.path.join(root, "tools", "mingw", "bin", "g++.exe")
        if os.path.exists(compiler):
            return compiler
    return None


def main():
    compiler = find_compiler()
    if not compiler:
        print("g++ of tools/mingw was not found")
        return 2
    env = dict(os.environ, PATH=os.path.dirname(compiler) + os.pathsep + os.environ["PATH"])
    with tempfile.TemporaryDirectory() as folder:
        program = os.path.join(folder, "test_freeze.exe")
        flags = ["-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-static"]
        if subprocess.run([compiler, *flags, *SOURCES, "-o", program], cwd=ROOT, env=env).returncode:
            print("the tests were not built")
            return 2
        code = subprocess.run([program], timeout=120).returncode
    if code not in (0, 1):
        print("the tests crashed, exit code %#x" % (code & 0xffffffff))
        return 2
    return code


if __name__ == "__main__":
    sys.exit(main())
