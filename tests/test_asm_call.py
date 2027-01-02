"""
Builds and runs the unit tests of the calls of engine functions (tests/unit/test_asm_call.cpp: call<>() of
src/shared/asm_call.h) and of the hooks (tests/unit/test_asm_hook.cpp: hook<>() of src/shared/asm_hook.h, the entry
of a hook is only in the Windows build) at every optimization level. Before them the sources are checked: every hook
with a parameter in a register is installed with patch_call<name>() / hook<name>(), and the removed assembly helpers
(ASM_CALL, ASM) are not used.
They need no game and no build of CoD2x, only the compiler: tools/mingw (also of the main worktree), or g++ from PATH (Linux).

Usage:
  python tests/test_asm_call.py
Exit code 0 = all checks passed, 1 = a check failed, 2 = the tests were not built or crashed.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# The hooks (asm_hook.h) are only in the Windows build
TESTS = ["test_asm_call", "test_asm_hook"] if os.name == "nt" else ["test_asm_call"]
OPTIMIZATIONS = ["-O0", "-O1", "-O2", "-O3", "-Os"]


def find_compiler():
    """g++ of tools/mingw. It is not in a new worktree, then the one of the main worktree."""
    if os.name == "nt":
        git = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=ROOT, stdout=subprocess.PIPE)
        for root in [ROOT, os.path.dirname(git.stdout.decode().strip())]:
            compiler = os.path.join(root, "tools", "mingw", "bin", "g++.exe")
            if os.path.exists(compiler):
                return compiler
    return shutil.which("g++")


def check_sources():
    """
    A hook with a parameter in a register (esi<int> time) works only when it is installed with patch_call<name>(address)
    or hook<name>(): patch_call(address, (unsigned int)name) is compiled without an error and crashes the game. Finds such places,
    and the old assembly helpers that are removed. Returns the number of the problems.
    """
    sources = {}
    for folder in ["src/mss32", "src/shared", "src/linux"]:
        for name in os.listdir(os.path.join(ROOT, folder)):
            if name.endswith((".cpp", ".h")) and not name.startswith("symbols_") and name not in ("asm_call.h", "asm_hook.h", "assembly.h"):
                with open(os.path.join(ROOT, folder, name), encoding="utf-8", errors="replace") as file:
                    sources[folder + "/" + name] = file.read()

    # Functions with a register parameter: "name(... esi<...> ..." at the start of a line
    register = r"\b(?:eax|ebx|ecx|edx|esi|edi|ebp)(?:, *push\))?<" # esi<int>, also WL(esi, push)<int>
    hooks = set()
    for text in sources.values():
        for match in re.finditer(r"^[A-Za-z_][\w \t\*:<>]*?[ \*](\w+)\(([^;{]*?)\)\s*(?:\{|;)", text, re.MULTILINE):
            if re.search(register, match.group(2)):
                hooks.add(match.group(1))

    problems = 0
    for path, text in sorted(sources.items()):
        for number, line in enumerate(text.split("\n"), 1):
            code = line.split("//")[0]
            for name in hooks:
                # The address of the function taken in another way than hook<name>()
                if re.search(r"\(\s*(?:unsigned\s+int|uint32_t|uintptr_t|void\s*\*|DWORD)\s*\)\s*&?\s*%s\b" % name, code):
                    print("FAIL %s:%d: %s has a parameter in a register, install it with patch_call<%s>(address)" % (path, number, name, name))
                    problems += 1
            if re.search(r"\b(?:ASM_CALL|ASM_CALL_RETURN|ASM|ASM__\w+)\s*\(", code):
                print("FAIL %s:%d: the old assembly helpers are removed, see src/shared/assembly.h" % (path, number))
                problems += 1
    print("sources: %d hooks with a parameter in a register, %d problems" % (len(hooks), problems))
    return problems


def main():
    result = 1 if check_sources() else 0

    compiler = find_compiler()
    if not compiler:
        print("g++ was not found")
        return 2
    env = dict(os.environ, PATH=os.path.dirname(compiler) + os.pathsep + os.environ["PATH"])
    with tempfile.TemporaryDirectory() as folder:
        for test in TESTS:
            for optimization in OPTIMIZATIONS:
                program = os.path.join(folder, "%s%s.exe" % (test, optimization))
                # The flags of the build of CoD2x (-m32 -msse), with the optimization level
                flags = ["-std=c++17", "-m32", "-msse", optimization, "-Wall", "-Wextra", "-Werror"]
                if os.name == "nt":
                    flags.append("-static")
                print(test, optimization, end=": ", flush=True)
                if subprocess.run([compiler, *flags, "tests/unit/%s.cpp" % test, "-o", program], cwd=ROOT, env=env).returncode:
                    print("the tests were not built")
                    return 2
                code = subprocess.run([program], timeout=120).returncode
                if code not in (0, 1):
                    print("the tests crashed, exit code %#x" % (code & 0xffffffff))
                    return 2
                result = max(result, code)
    return result


if __name__ == "__main__":
    sys.exit(main())
