"""
Builds and runs the unit tests of the delta of the texts sent to the clients (tests/unit/test_data_delta.cpp). They need no
game and no build of CoD2x, only the compiler: tools/mingw (also of the main worktree), or g++ from PATH (Linux).

Usage:
  python tests/test_data_delta.py
Exit code 0 = all checks passed, 1 = a check failed, 2 = the tests were not built or crashed.
"""

import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = ["tests/unit/test_data_delta.cpp", "src/shared/data_delta.cpp", "src/shared/data_format.cpp"]


def find_compiler():
    """g++ of tools/mingw. It is not in a new worktree, then the one of the main worktree."""
    if os.name == "nt":
        git = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=ROOT, stdout=subprocess.PIPE)
        for root in [ROOT, os.path.dirname(git.stdout.decode().strip())]:
            compiler = os.path.join(root, "tools", "mingw", "bin", "g++.exe")
            if os.path.exists(compiler):
                return compiler
    return shutil.which("g++")


def main():
    compiler = find_compiler()
    if not compiler:
        print("g++ was not found")
        return 2
    env = dict(os.environ, PATH=os.path.dirname(compiler) + os.pathsep + os.environ["PATH"])
    with tempfile.TemporaryDirectory() as folder:
        program = os.path.join(folder, "test_data_delta.exe")
        # The assertions of the library stop the test when it reads outside of a string or a vector
        flags = ["-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-static", "-D_GLIBCXX_ASSERTIONS"]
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
