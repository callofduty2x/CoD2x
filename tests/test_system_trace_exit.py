"""
Builds and runs the unit test of the end of the kernel trace of the lagometer recording when the game exits
(tests/unit/test_system_trace_exit.cpp with the real src/mss32/system_trace.cpp). It needs no game, no build of CoD2x and no
administrator rights, only the compiler: tools/mingw (also of the main worktree). Windows only.

Usage:
  python tests/test_system_trace_exit.py
Exit code 0 = all checks passed, 1 = a check failed, 2 = the tests were not built or crashed.
"""

import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEST = "tests/unit/test_system_trace_exit.cpp"
SCENARIOS = {1: "quit", 2: "ExitProcess without the hook", 3: "FreeLibrary", 4: "quit, no trace runs"}


def find_compiler():
    """g++ of tools/mingw. It is not in a new worktree, then the one of the main worktree."""
    git = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=ROOT, stdout=subprocess.PIPE)
    for root in [ROOT, os.path.dirname(git.stdout.decode().strip())]:
        compiler = os.path.join(root, "tools", "mingw", "bin", "g++.exe")
        if os.path.exists(compiler):
            return compiler
    return None


def main():
    compiler = find_compiler() if os.name == "nt" else None
    if not compiler:
        print("g++ of tools/mingw was not found (Windows only)")
        return 2
    env = dict(os.environ, PATH=os.path.dirname(compiler) + os.pathsep + os.environ["PATH"])
    with tempfile.TemporaryDirectory() as folder:
        program = os.path.join(folder, "test_system_trace_exit.exe")
        dll = os.path.join(folder, "test_system_trace_exit_dll.dll")
        # system_trace.cpp like in the build of mss32.dll (-O0), with the trace functions of Windows replaced by the seam
        flags = ["-std=c++17", "-m32", "-msse", "-O0", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-address-of-packed-member",
            "-static"]
        builds = [
            [compiler, *flags, "-shared", "-DTEST_DLL", "-Isrc/shared", "-Isrc/mss32", "-include", "tests/unit/test_system_trace_exit_seam.h",
                TEST, "src/mss32/system_trace.cpp", "-o", dll, "-lntdll"],
            [compiler, *flags, TEST, "-o", program],
        ]
        for build in builds:
            if subprocess.run(build, cwd=ROOT, env=env).returncode:
                print("the tests were not built")
                return 2

        result = 0
        for scenario, name in SCENARIOS.items():
            code = subprocess.run([program, str(scenario)], timeout=60).returncode
            if code not in (0, 1):
                print("scenario %d (%s) crashed, exit code %#x" % (scenario, name, code & 0xffffffff))
                return 2
            result = max(result, code)
    return result


if __name__ == "__main__":
    sys.exit(main())
