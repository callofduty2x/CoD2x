"""
Test of the automatic zPAM updates of a dedicated server (src/shared/zpam.cpp): into which main folder a new
version is installed (the game folder or fs_homepath) and which files the server loads from both of them.
The same cases run on the Linux server (cod2_lnxded with libCoD2x.so) and on the Windows server.

Not a test mod: a server with fs_game does not update zPAM. The servers run without a mod in a copy of the game
folder (hard links) with small zip files as zPAM (zpam901.iwd, zpam_maps_v91.iwd ...), the gametype is the stock
dm. The master server is the fake one of tools/fake_master.py (POST /api/updater/check, the servers ask it with
+set sv_updateUrl, debug builds): it records what a server sent, answers with a manifest or fails, and has the
files of the manifest; the command sv_updateCheck asks again.

Home paths: on Linux a server gets its home path the usual way, as ~/.callofduty2 of its user (HOME is set to a
folder of the test), a server without one in a case below has an empty one. On Windows the home path is the game
folder unless it is set with +set fs_homepath. Case 2 sets fs_homepath on both.

  1. zPAM in the game folder: without zpam.json all versions are loaded, the update is installed next to them,
     the map pack that is already there is not downloaded again, the old version is hidden after a map change
  2. zPAM in fs_homepath/main, a writable game folder: installed into the game folder, the home path is not touched
  3. Hosting: read-only game folder with a newer zPAM, the customer has an older one in the home path - the newer
     one is loaded from the game folder, nothing is downloaded, the next version is installed into the home path;
     a file that is in both folders is loaded once, from the home path
  4. zPAM only in a read-only game folder: the update is installed into the home path; when that one is
     read-only too: one message, nothing is downloaded or written
  5. A file with the right name and size but another content in the game folder is not trusted: downloaded
  6. Two servers, a shared read-only game folder, a home path each: an update of one does not change the other
  7. Two servers, a shared writable game folder: one installs, the other downloads nothing and loads it too
  8. Block list: a blocked version is not loaded, an unblocked one is again; with zpam.json in both folders the
     list that was written later is used, a file without the time of the list (blockUpdated) is read too
  9. An empty server restarts its map after a minute to load the new version
 10. The master server fails (HTTP 500, an answer that is not JSON): the zPAM stays, the next good check installs
 11. fs_cod2xInstallPath: with 2 the update is installed into the home path although the zPAM is in the writable game
     folder; with 1 and a read-only game folder the server does not start (Linux only: the error of the Windows
     server is a window)
 12. The CoD2x update of the library (Linux only): a new libCoD2x.so of the master server is not installed into a
     read-only game folder and the server keeps running; in a writable one it replaces the library, the old one
     is kept as a backup, and the server starts with it
 13. Test versions (zpam902_test1.iwd): installed like a release, newer than zpam901 and older than zpam902

Needs a debug build (sv_updateUrl; on Windows also the pipe): make build_linux / make build_win

Linux (python3 3.6+, not as root - root can write a read-only folder). GAME_DIR is a game folder on a Linux file
system (not /mnt/c of WSL) with cod2_lnxded and main/ with the stock iwd files:
  GAME_DIR=/home/cod2 python3 tests/test_zpam.py [--only 3,6]
      LIB=...    libCoD2x.so, default bin/linux/libCoD2x.so of this repository
      WORK=...   folder of the test, default /tmp/cod2x_zpam_test
Windows (64-bit Python, from the repo root), the game folder is bin/windows (or COD2X_GAME_DIR):
  python tests/test_zpam.py [--only 3,6]

Exit code 0 = all checks passed, 1 = a check failed, 2 = a server crashed.
Output: the console logs of the servers in <folder of the test>/results.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
import zipfile

sys.dont_write_bytecode = True
WINDOWS = os.name == "nt"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

sys.path.insert(0, os.path.join(ROOT, "tools"))
import fake_master  # noqa: E402

if WINDOWS:
    import game_pipe  # noqa: E402
    SOURCE = os.path.abspath(os.environ.get("COD2X_GAME_DIR") or os.path.join(ROOT, "bin", "windows"))
    TEST_DIR = os.path.join(SOURCE, "zpam_test")
    SERVER_FILE = "CoD2MP_s.exe"
    LOG_NAME = "console_mp.log"
else:
    SOURCE = os.path.abspath(os.environ.get("GAME_DIR") or os.getcwd())
    LIB = os.environ.get("LIB") or os.path.join(ROOT, "bin", "linux", "libCoD2x.so")
    TEST_DIR = os.path.abspath(os.environ.get("WORK") or "/tmp/cod2x_zpam_test")
    SERVER_FILE = "cod2_lnxded"
    LOG_NAME = "console_mp_server.log"

GAME = os.path.join(TEST_DIR, "game")               # the game folder of the servers (fs_basepath)
GAME_MAIN = os.path.join(GAME, "main")
WWW = os.path.join(TEST_DIR, "www")                 # files of the manifest
RESULTS = os.path.join(TEST_DIR, "results")         # console logs of the servers
EVERYONE = "*S-1-1-0"
PORT_A, PORT_B = 28971, 28972

results = []        # (ok, text)


class ServerCrashed(Exception):
    pass


def check(ok, text):
    """Records and prints one check."""
    results.append((ok, text))
    print(("PASS " if ok else "FAIL ") + text, flush=True)


def wait_until(func, timeout, interval=0.25):
    """Calls func until it returns a true value (returned) or the timeout passes (the last value is returned)."""
    deadline = time.monotonic() + timeout
    while True:
        value = func()
        if value or time.monotonic() > deadline:
            return value
        time.sleep(interval)


# ---------------------------------------------------------------------------------------------------------------
# Files

def make_iwd(name, variant=""):
    """A small zip as a zPAM iwd file. Another variant has the same size and another content."""
    path = os.path.join(WWW, name if not variant else name + "." + variant)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as z:
        info = zipfile.ZipInfo("zpam_test/%s.txt" % name[:-4], (2026, 1, 1, 0, 0, 0))
        z.writestr(info, ("%s %-8s" % (name, variant)) * 64)
    return path


def put(name, directory, variant=""):
    """Copies the file of the web server into a main folder, as an admin would install it."""
    os.makedirs(directory, exist_ok=True)
    shutil.copyfile(os.path.join(WWW, name if not variant else name + "." + variant), os.path.join(directory, name))


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def zpam_files(directory):
    """Names of the zPAM iwd files, of zpam.json and of their temporary files in the folder, sorted."""
    if not os.path.isdir(directory):
        return []
    return sorted(n for n in os.listdir(directory) if re.match(r"zpam.*\.(iwd|json|part|tmp|test)$", n, re.I))


def read_state(directory):
    with open(os.path.join(directory, "zpam.json")) as f:
        return json.load(f)


def write_state(directory, zpam, maps, block, updated, block_updated=None):
    os.makedirs(directory, exist_ok=True)
    state = {"zpam": zpam, "maps": maps, "block": block, "updated": updated}
    if block_updated is not None:
        state["blockUpdated"] = block_updated
    with open(os.path.join(directory, "zpam.json"), "w") as f:
        json.dump(state, f)


def set_read_only(directory, read_only):
    """Nobody can add, replace or delete a file of the folder. Only the folder itself: the files in it are hard
    links, a permission of a file would change the original too."""
    if not WINDOWS:
        os.chmod(directory, 0o555 if read_only else 0o755)
        return
    subprocess.run(["icacls", directory, "/remove:d", EVERYONE], check=True, stdout=subprocess.DEVNULL)
    if read_only:
        subprocess.run(["icacls", directory, "/deny", EVERYONE + ":(WD,AD,DC)"], check=True, stdout=subprocess.DEVNULL)


def link_file(source, target):
    """A hard link of the file. If it can not be linked: a symbolic link on Linux, a copy on Windows."""
    try:
        os.link(source, target)
    except OSError:
        if WINDOWS:
            shutil.copy2(source, target)
        else:
            os.symlink(source, target)


def link_tree(source, target):
    """Hard links of all files of the folder."""
    os.makedirs(target, exist_ok=True)
    for name in os.listdir(source):
        s, t = os.path.join(source, name), os.path.join(target, name)
        if os.path.isdir(s):
            link_tree(s, t)
        else:
            link_file(s, t)


def build_game_folder():
    """The folder of the test with the game folder of the servers: the stock iwd files, no zPAM, no files of a client."""
    if os.path.isdir(GAME_MAIN):
        set_read_only(GAME, False)
        set_read_only(GAME_MAIN, False)
    shutil.rmtree(TEST_DIR, ignore_errors=True)
    os.makedirs(GAME_MAIN)
    os.makedirs(WWW)

    if WINDOWS:
        for name in os.listdir(SOURCE):
            source = os.path.join(SOURCE, name)
            if os.path.isfile(source) and re.search(r"\.(exe|dll|txt|ini|inf)$", name, re.I) and not re.search(r"\.old$|hotreload", name, re.I):
                link_file(source, os.path.join(GAME, name))
        for folder in ("miles", "pb"):
            if os.path.isdir(os.path.join(SOURCE, folder)):
                link_tree(os.path.join(SOURCE, folder), os.path.join(GAME, folder))
        # A Windows server does not load a map without a player profile
        os.makedirs(os.path.join(GAME_MAIN, "players", "default"))
        with open(os.path.join(GAME_MAIN, "players", "active.txt"), "w") as f:
            f.write("default")
    else:
        shutil.copy(os.path.join(SOURCE, SERVER_FILE), os.path.join(GAME, SERVER_FILE))
        shutil.copy(LIB, os.path.join(GAME, "libCoD2x.so"))
        os.chmod(os.path.join(GAME, SERVER_FILE), 0o755)

    for name in os.listdir(os.path.join(SOURCE, "main")):
        if re.match(r"(iw_\d\d|localized_english_iw\d\d)\.iwd$", name, re.I):
            link_file(os.path.join(SOURCE, "main", name), os.path.join(GAME_MAIN, name))


def reset_folders():
    """The state before a case: no zPAM in the game folder, no home paths."""
    set_read_only(GAME_MAIN, False)
    for name in os.listdir(GAME_MAIN):
        if re.match(r"zpam|console_mp|iw_CoD2x", name, re.I):
            os.remove(os.path.join(GAME_MAIN, name))
    for name in os.listdir(TEST_DIR):
        if name.startswith("home"):
            shutil.rmtree(os.path.join(TEST_DIR, name))
    if WINDOWS:
        shutil.rmtree(os.path.join(GAME_MAIN, "players", "default"), ignore_errors=True)   # the config the server wrote
        os.makedirs(os.path.join(GAME_MAIN, "players", "default"))


def home(name):
    """Folder of the home path "A", "B" (given to the server the usual way of the system) or "Set" (+set fs_homepath)."""
    return os.path.join(TEST_DIR, "home" + name)


def home_main(name):
    """The main folder of the home path: on Linux the usual one is ~/.callofduty2/main."""
    if WINDOWS or name == "Set":
        return os.path.join(home(name), "main")
    return os.path.join(home(name), ".callofduty2", "main")


# ---------------------------------------------------------------------------------------------------------------
# The master server

class Master(fake_master.FakeMaster):
    """The fake master server (tools/fake_master.py) with the zPAM files of the manifest."""

    def manifest(self, names, block=()):
        """Sets the answer of the update check: these files are the current zPAM, these versions are blocked.
        The recorded update checks and downloads start again."""
        self.set_update(names, block)
        self.clear()


# ---------------------------------------------------------------------------------------------------------------
# A dedicated server

class Server:
    servers = []    # started ones, stopped at the end of a case
    case = 0        # number of the running case
    saved = 0       # saved console logs of the case

    def __init__(self, name, master, port=PORT_A, home_name=None, extra=()):
        self.name = name
        args = ["+set", "dedicated", "1", "+set", "net_port", str(port), "+set", "sv_punkbuster", "0",
                "+set", "logfile", "2", "+set", "developer", "1", "+set", "sv_update", "0",
                "+set", "sv_wwwDownload", "1", "+set", "sv_wwwBaseURL", master.url,
                "+set", "sv_updateUrl", master.check_url, "+set", "g_gametype", "dm"]
        if home_name and (WINDOWS or home_name == "Set"):
            args += ["+set", "fs_homepath", home(home_name)]
        args += list(extra) + ["+map", "mp_toujane"]

        if WINDOWS:
            self.main = home_main(home_name) if home_name else GAME_MAIN
        else:
            self.main = home_main(home_name or "Default")
        self.log_path = os.path.join(self.main, LOG_NAME)
        self.log_saved = False
        if os.path.exists(self.log_path):
            os.remove(self.log_path)    # of a server of this case that ran before, it is saved in the results

        self.output = None
        self.pipe = None
        if WINDOWS:
            self.process = subprocess.Popen([os.path.join(GAME, SERVER_FILE)] + args, cwd=GAME)
            Server.servers.append(self)     # before the pipe: a server without it must be stopped too
            self.pipe = game_pipe.GamePipe(self.process.pid, connect_timeout=60, reply_timeout=60)
        else:
            # The home path of the user of the server, an empty one for a server without a home path of the case
            user = home(home_name if home_name in ("A", "B") else "Default")
            os.makedirs(user, exist_ok=True)
            self.output = open(os.path.join(TEST_DIR, "server_%d.out" % port), "wb")
            self.process = subprocess.Popen(["./" + SERVER_FILE] + args, cwd=GAME, env=dict(os.environ, HOME=user, LD_PRELOAD="./libCoD2x.so"),
                                            stdin=subprocess.PIPE, stdout=self.output, stderr=subprocess.STDOUT)
            Server.servers.append(self)
        self.command("echo started")

    def command(self, line):
        """Runs a console command. Windows: returns its output."""
        if WINDOWS:
            ok, output, error = self.pipe.request(line)
            if not ok:
                raise RuntimeError("%s: %r failed: %s" % (self.name, line, error))
            return output
        if self.process.poll() is not None:
            raise ServerCrashed("%s is gone (exit code %s), see server_*.out" % (self.name, self.process.returncode))
        self.process.stdin.write((line + "\n").encode())
        self.process.stdin.flush()
        return None

    def mark(self):
        return os.path.getsize(self.log_path) if os.path.exists(self.log_path) else 0

    def since(self, mark=0):
        if not os.path.exists(self.log_path):
            return ""
        with open(self.log_path, "rb") as f:
            f.seek(mark)
            return f.read().decode("utf-8", "replace")

    def wait(self, pattern, mark=0, timeout=40):
        """Waits for a console line matching the regex after the mark, returns the match; raises on timeout."""
        regex = re.compile(pattern, re.MULTILINE)

        def find():
            if self.process.poll() is not None:
                raise ServerCrashed("%s is gone (exit code %s)" % (self.name, self.process.returncode))
            return regex.search(self.since(mark))
        found = wait_until(find, timeout)
        if not found:
            raise RuntimeError("%s: timeout waiting for /%s/ in %s" % (self.name, pattern, LOG_NAME))
        return found

    def wait_check(self, mark=0):
        """Waits until the update check and its install are done, returns what it ended with."""
        return self.wait(r"(zPAM: (Installed|Update failed|Nothing to install|The folder .* is read-only)"
                         r"|CoD2x: Failed to check for updates|Auto-Updater: Request failed)[^\r\n]*", mark, 60).group(0)

    def check_again(self):
        """Asks the master server again, waits for the result."""
        mark = self.mark()
        self.command("sv_updateCheck")
        return self.wait_check(mark)

    def wait_map(self, mark, timeout=60):
        self.wait(r"^-+ Game Initialization", mark, timeout)
        time.sleep(2)

    def load_map(self):
        """A map change: the file system is restarted, the server can switch to another version."""
        mark = self.mark()
        self.command("map mp_toujane")
        self.wait_map(mark)

    def path(self):
        """Lines of the path command: the search path of the server."""
        mark = self.mark()
        lines = self.command("path")
        if lines is None:
            self.wait(r"^File Handles:", mark, 15)
            time.sleep(0.3)
            lines = self.since(mark).splitlines()
        return lines

    def loaded(self):
        """zPAM iwd files in the search path of the server as "base/zpam901.iwd" or "home/zpam901.iwd", and their count."""
        files = []
        for line in self.path():
            m = re.search(r"(\S*)[\\/]main[\\/](zpam\w*\.iwd)", line, re.I)
            if m:
                where = "base" if os.path.normcase(os.path.normpath(m.group(1))) == os.path.normcase(GAME) else "home"
                files.append("%s/%s" % (where, m.group(2).lower()))
        return sorted(set(files)), len(files)

    def stop(self):
        if self.process.poll() is None:
            try:
                if not WINDOWS or self.pipe:
                    self.command("quit")
            except Exception:
                pass    # quit gets no reply
            try:
                self.process.wait(20 if not WINDOWS or self.pipe else 0)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        if self.pipe:
            self.pipe.close()
        if self.output:
            self.output.close()
        self.save_log()

    def save_log(self):
        """Copies the console log to the results, once."""
        if not self.log_saved and os.path.exists(self.log_path):
            Server.saved += 1
            shutil.copyfile(self.log_path, os.path.join(RESULTS, "case%d_%d_%s" % (Server.case, Server.saved, LOG_NAME)))
            self.log_saved = True


def check_loaded(server, expected, text):
    files, count = server.loaded()
    check(files == sorted(expected) and count == len(expected), "%s: %s - loaded %s" % (server.name, text, ", ".join(files) or "nothing")
          + ("" if count == len(files) else " (%d entries)" % count))


# ---------------------------------------------------------------------------------------------------------------
# Cases

def case_game_folder(master):
    """1. zPAM in the game folder"""
    put("zpam900.iwd", GAME_MAIN)
    put("zpam901.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])

    s = Server("server", master)
    result = s.wait_check()
    request = dict(master.checks[0]) if master.checks else {}
    check(request.get("game") == "CoD2x MP" and request.get("type") == "server" and request.get("zpam") == "zpam901.iwd"
          and request.get("os") == ("win-x86" if WINDOWS else "linux-i386") and re.match(r"\d+\.\d+\.\d+\.\d+", request.get("version", "")),
          "the server asks the master server with its newest zPAM: %s" % request)
    check("zPAM: Automatic updates are installed into %s\n" % GAME_MAIN in s.since().replace("\r", ""),
          "the console names the game folder as the place of the updates")
    check("Installed zpam902.iwd" in result and master.downloads == ["zpam902.iwd"],
          "zpam902 is installed, the map pack that is already there is not downloaded again - %s, downloads: %s" % (result, master.downloads))
    check_loaded(s, ["base/zpam900.iwd", "base/zpam901.iwd", "base/zpam_maps_v91.iwd"], "before the map change all the old versions are still loaded")
    state = read_state(GAME_MAIN)
    check(state["zpam"] == "zpam902.iwd" and state["maps"] == "zpam_maps_v91.iwd" and state.get("blockUpdated", 0) > 0,
          "zpam.json in the game folder: %s" % state)

    s.load_map()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "after a map change only the new version")
    check(zpam_files(GAME_MAIN) == ["zpam.json", "zpam900.iwd", "zpam901.iwd", "zpam902.iwd", "zpam_maps_v91.iwd"],
          "no temporary file is left, the old versions stay for 7 days: %s" % zpam_files(GAME_MAIN))
    s.check_again()
    check(master.checks[-1].get("zpam") == "zpam902.iwd", "the next check tells the master server the new version: %s" % master.checks[-1].get("zpam"))
    if not WINDOWS:
        check(zpam_files(s.main) == [], "nothing is written to ~/.callofduty2/main: %s" % zpam_files(s.main))


def case_home(master):
    """2. zPAM installed in fs_homepath/main (+set fs_homepath)"""
    put("zpam901.iwd", home_main("Set"))
    put("zpam_maps_v91.iwd", home_main("Set"))
    master.manifest(["zpam902.iwd", "zpam_maps_v92.iwd"])

    s = Server("server", master, home_name="Set")
    result = s.wait_check()
    check("zPAM: Automatic updates are installed into %s\n" % GAME_MAIN in s.since().replace("\r", ""),
          "the console names the game folder as the place of the updates: it is writable")
    check("zpam902.iwd" in result and "zpam_maps_v92.iwd" in result, "both files are installed - %s" % result)
    check(zpam_files(GAME_MAIN) == ["zpam.json", "zpam902.iwd", "zpam_maps_v92.iwd"], "they are in the game folder: %s" % zpam_files(GAME_MAIN))
    check(zpam_files(home_main("Set")) == ["zpam901.iwd", "zpam_maps_v91.iwd"], "the home path is not touched: %s" % zpam_files(home_main("Set")))
    s.load_map()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v92.iwd"], "after a map change the new version, the old one of the home path is not loaded")


def case_hosting(master):
    """3. Read-only game folder with a newer zPAM, an older one in the home path"""
    put("zpam902.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    put("zpam901.iwd", home_main("A"))
    set_read_only(GAME_MAIN, True)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])

    s = Server("server", master, home_name="A")
    result = s.wait_check()
    check("Nothing to install" in result and master.downloads == [],
          "the files of the game folder are used, nothing is downloaded - %s, downloads: %s" % (result, master.downloads))
    check(zpam_files(home_main("A")) == ["zpam.json", "zpam901.iwd"], "only zpam.json is written, into the home path: %s" % zpam_files(home_main("A")))
    s.load_map()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "the newer zPAM of the game folder is loaded, the older one of the customer is not")

    master.manifest(["zpam903.iwd", "zpam_maps_v91.iwd"])
    result = s.check_again()
    check("Installed zpam903.iwd" in result and "zpam903.iwd" in zpam_files(home_main("A")),
          "the next version is installed into the home path - %s" % result)
    s.load_map()
    check_loaded(s, ["home/zpam903.iwd", "base/zpam_maps_v91.iwd"], "zPAM of the home path with the map pack of the game folder")
    check(zpam_files(GAME_MAIN) == ["zpam902.iwd", "zpam_maps_v91.iwd"], "the game folder is not touched: %s" % zpam_files(GAME_MAIN))
    s.stop()

    # The same file in both folders
    put("zpam_maps_v91.iwd", home_main("A"))
    s = Server("server (restarted)", master, home_name="A")
    s.wait_check()
    check_loaded(s, ["home/zpam903.iwd", "home/zpam_maps_v91.iwd"], "a file that is in both folders is loaded once, from the home path")


def case_read_only(master):
    """4. zPAM only in a read-only game folder"""
    put("zpam901.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    shutil.copyfile(os.path.join(WWW, "zpam900.iwd"), os.path.join(GAME_MAIN, "iw_CoD2x_01.iwd"))   # of a client or of CoD2x 1.4.6
    set_read_only(GAME_MAIN, True)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])

    s = Server("server", master, home_name="A")
    result = s.wait_check()
    check(not any("iw_cod2x" in line.lower() for line in s.path()) and os.path.exists(os.path.join(GAME_MAIN, "iw_CoD2x_01.iwd")),
          "the server starts with a CoD2x iwd file it can not delete and does not load it")
    check("zPAM: Automatic updates are installed into %s\n" % home_main("A") in s.since().replace("\r", ""),
          "the console names the home path as the place of the updates")
    check("Installed zpam902.iwd" in result and master.downloads == ["zpam902.iwd"],
          "zpam902 is installed, the map pack of the game folder is not downloaded - %s, downloads: %s" % (result, master.downloads))
    check(zpam_files(home_main("A")) == ["zpam.json", "zpam902.iwd"] and zpam_files(GAME_MAIN) == ["zpam901.iwd", "zpam_maps_v91.iwd"],
          "it is in the home path, the game folder is not touched - home path: %s" % zpam_files(home_main("A")))
    s.load_map()
    check_loaded(s, ["home/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zPAM of the home path with the map pack of the game folder")

    # No folder can be written. The console log of the running server is open, it is still written.
    set_read_only(home_main("A"), True)
    master.manifest(["zpam903.iwd", "zpam_maps_v91.iwd"])
    try:
        result = s.check_again()
        check("The folder %s is read-only, automatic update skipped" % GAME_MAIN in result, "no writable folder: one message - %s" % result)
        mark = s.mark()
        s.command("sv_updateCheck")
        time.sleep(3)
        check("read-only" not in s.since(mark) and "Update failed" not in s.since(), "the next check prints nothing, no error is reported")
        check(master.downloads == [] and zpam_files(home_main("A")) == ["zpam.json", "zpam902.iwd"],
              "nothing is downloaded or written - downloads: %s, home path: %s" % (master.downloads, zpam_files(home_main("A"))))
        check_loaded(s, ["home/zpam902.iwd", "base/zpam_maps_v91.iwd"], "the zPAM stays")
    finally:
        set_read_only(home_main("A"), False)


def case_wrong_content(master):
    """5. A file with the right name and size but another content"""
    put("zpam902.iwd", GAME_MAIN, "other")
    put("zpam_maps_v91.iwd", GAME_MAIN)
    put("zpam901.iwd", home_main("A"))
    set_read_only(GAME_MAIN, True)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])
    check(os.path.getsize(os.path.join(GAME_MAIN, "zpam902.iwd")) == os.path.getsize(os.path.join(WWW, "zpam902.iwd"))
          and sha256(os.path.join(GAME_MAIN, "zpam902.iwd")) != sha256(os.path.join(WWW, "zpam902.iwd")),
          "the file of the game folder has the size of the manifest and another content")

    s = Server("server", master, home_name="A")
    result = s.wait_check()
    check("Installed zpam902.iwd" in result and master.downloads == ["zpam902.iwd"], "it is downloaded - %s, downloads: %s" % (result, master.downloads))
    check(sha256(os.path.join(home_main("A"), "zpam902.iwd")) == sha256(os.path.join(WWW, "zpam902.iwd")), "the home path has the file of the manifest")
    s.load_map()
    check_loaded(s, ["home/zpam902.iwd", "base/zpam_maps_v91.iwd"], "the file of the home path is loaded, the other one is not")
    result = s.check_again()
    check("Nothing to install" in result and master.downloads == ["zpam902.iwd"], "the next check downloads nothing - %s" % result)


def case_two_homes(master):
    """6. Two servers, a shared read-only game folder, a home path each"""
    put("zpam_maps_v91.iwd", GAME_MAIN)
    put("zpam901.iwd", home_main("A"))
    put("zpam901.iwd", home_main("B"))
    set_read_only(GAME_MAIN, True)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])

    a = Server("server A", master, PORT_A, "A")
    b = Server("server B", master, PORT_B, "B")
    result_a, result_b = a.wait_check(), b.wait_check()
    check("Installed zpam902.iwd" in result_a and "Installed zpam902.iwd" in result_b and master.downloads == ["zpam902.iwd"] * 2,
          "each server installs zpam902 into its home path, the map pack of the game folder is shared - downloads: %s" % master.downloads)
    a.load_map()
    b.load_map()
    check_loaded(a, ["home/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zpam902")
    check_loaded(b, ["home/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zpam902")

    master.manifest(["zpam903.iwd", "zpam_maps_v91.iwd"])
    result = a.check_again()
    a.load_map()
    b.load_map()
    check("Installed zpam903.iwd" in result, "server A installs zpam903 - %s" % result)
    check_loaded(a, ["home/zpam903.iwd", "base/zpam_maps_v91.iwd"], "zpam903")
    check_loaded(b, ["home/zpam902.iwd", "base/zpam_maps_v91.iwd"], "not changed by the update of server A")
    check("zpam903.iwd" not in zpam_files(home_main("B")) and zpam_files(GAME_MAIN) == ["zpam_maps_v91.iwd"],
          "nothing is written to the home path of server B and to the game folder")


def case_shared_folder(master):
    """7. Two servers, a shared writable game folder"""
    put("zpam901.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    master.manifest(["zpam901.iwd", "zpam_maps_v91.iwd"])

    a = Server("server A", master, PORT_A, "A")
    b = Server("server B", master, PORT_B, "B")
    a.wait_check()
    b.wait_check()
    check(master.downloads == [], "the installed version is the current one, nothing is downloaded")

    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])
    result = a.check_again()
    check("Installed zpam902.iwd" in result and "zpam902.iwd" in zpam_files(GAME_MAIN), "server A installs zpam902 into the game folder - %s" % result)
    a.load_map()
    check_loaded(a, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zpam902 after a map change")
    check_loaded(b, ["base/zpam901.iwd", "base/zpam_maps_v91.iwd"], "still zpam901, its map did not change")

    result = b.check_again()
    check("Nothing to install" in result and master.downloads == ["zpam902.iwd"], "server B downloads nothing - %s, downloads: %s" % (result, master.downloads))
    b.load_map()
    check_loaded(b, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zpam902 after a map change")
    check(zpam_files(home_main("A")) == [] and zpam_files(home_main("B")) == [], "nothing is written to the home paths")


def case_block(master):
    """8. Block list"""
    put("zpam901.iwd", GAME_MAIN)
    put("zpam902.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    write_state(GAME_MAIN, "zpam902.iwd", "zpam_maps_v91.iwd", [], 1000)      # a file without blockUpdated
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])

    s = Server("server", master)
    s.wait_check()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zpam.json without blockUpdated is read, the newest version is loaded")

    # Rollback: the master server answers with the older version and blocks the newer one
    master.manifest(["zpam901.iwd", "zpam_maps_v91.iwd"], block=["zpam902.iwd"])
    mark = s.mark()
    s.check_again()
    check("zPAM: Blocked versions: zpam902.iwd" in s.since(mark) and read_state(GAME_MAIN)["block"] == ["zpam902.iwd"], "the block list is saved")
    s.load_map()
    check_loaded(s, ["base/zpam901.iwd", "base/zpam_maps_v91.iwd"], "the blocked version is not loaded")

    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])
    mark = s.mark()
    s.check_again()
    check("zPAM: Blocked versions: none" in s.since(mark), "the block is removed")
    s.load_map()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "the version is loaded again")
    s.stop()

    # zpam.json in both folders: zPAM was installed in the game folder, which is read-only now, then in the home path
    reset_folders()
    put("zpam902.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    put("zpam901.iwd", home_main("A"))
    write_state(GAME_MAIN, "zpam902.iwd", "zpam_maps_v91.iwd", ["zpam902.iwd"], 2000, 2000)
    write_state(home_main("A"), "zpam901.iwd", "zpam_maps_v91.iwd", [], 3000, 3000)
    set_read_only(GAME_MAIN, True)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])
    s = Server("server (newer list in the home path)", master, home_name="A")
    s.wait_check()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "the block of the older file in the game folder is not used")
    s.stop()

    # The file of the game folder is the newer one and still blocks a version the master server has unblocked
    set_read_only(GAME_MAIN, False)
    write_state(GAME_MAIN, "zpam902.iwd", "zpam_maps_v91.iwd", ["zpam902.iwd"], 5000, 5000)
    write_state(home_main("A"), "zpam901.iwd", "zpam_maps_v91.iwd", [], 3000, 3000)
    set_read_only(GAME_MAIN, True)
    s = Server("server (newer list in the game folder)", master, home_name="A")
    s.wait_check()
    files, _ = s.loaded()
    check(files == ["base/zpam_maps_v91.iwd", "home/zpam901.iwd"], "at the start the newer list of the game folder blocks zpam902 - loaded %s" % ", ".join(files))
    state = read_state(home_main("A"))
    check("zPAM: Blocked versions: none" in s.since() and state["block"] == [] and state["blockUpdated"] > 5000,
          "the list of the master server is written to the home path as the newer one: %s" % state)
    s.load_map()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "the unblocked version is loaded")
    check(read_state(GAME_MAIN)["block"] == ["zpam902.iwd"], "the file of the game folder is not written")


def case_empty_server(master):
    """9. An empty server loads the new version by itself"""
    put("zpam901.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    write_state(GAME_MAIN, "zpam901.iwd", "zpam_maps_v91.iwd", [], int(time.time()), int(time.time()))
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])

    s = Server("server", master)
    result = s.wait_check()
    check("Installed zpam902.iwd" in result, "zpam902 is installed - %s" % result)
    check_loaded(s, ["base/zpam901.iwd", "base/zpam_maps_v91.iwd"], "still zpam901")
    mark = s.mark()
    started = time.monotonic()
    s.wait(r"zPAM: Server is empty, restarting the map to load the new version", mark, 90)
    waited = time.monotonic() - started
    s.wait_map(mark)
    check(50 < waited < 75, "the server restarts its map after a minute without players (%.0f s)" % waited)
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zpam902")


def case_master_fails(master):
    """10. The master server fails"""
    put("zpam901.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])
    master.answer(fake_master.CHECK, status=500)

    s = Server("server", master)
    result = s.wait_check()
    check("HTTP 500" in result and len(master.checks) == 1, "HTTP 500: the failed check is printed - %s" % result)
    master.answer(fake_master.CHECK, "<html>maintenance</html>")
    result = s.check_again()
    check("Invalid response" in result and len(master.checks) == 2, "an answer that is not JSON: the failed check is printed - %s" % result)
    check(master.downloads == [] and zpam_files(GAME_MAIN) == ["zpam901.iwd", "zpam_maps_v91.iwd"],
          "nothing is downloaded or written - downloads: %s, game folder: %s" % (master.downloads, zpam_files(GAME_MAIN)))
    s.load_map()
    check_loaded(s, ["base/zpam901.iwd", "base/zpam_maps_v91.iwd"], "the installed zPAM stays loaded")

    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])
    result = s.check_again()
    check("Installed zpam902.iwd" in result, "the master server works again: the next check installs the update - %s" % result)
    s.load_map()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zpam902 after a map change")


def case_install_dvar(master):
    """11. fs_cod2xInstallPath chooses the folder"""
    put("zpam901.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"])

    s = Server("server (fs_cod2xInstallPath 2)", master, home_name="A", extra=["+set", "fs_cod2xInstallPath", "2"])
    result = s.wait_check()
    check("Installed zpam902.iwd" in result and zpam_files(home_main("A")) == ["zpam.json", "zpam902.iwd"],
          "the update is installed into the home path - %s, home path: %s" % (result, zpam_files(home_main("A"))))
    check(zpam_files(GAME_MAIN) == ["zpam901.iwd", "zpam_maps_v91.iwd"], "the writable game folder is not touched: %s" % zpam_files(GAME_MAIN))
    s.load_map()
    check_loaded(s, ["home/zpam902.iwd", "base/zpam_maps_v91.iwd"], "zPAM of the home path with the map pack of the game folder")
    s.stop()

    if WINDOWS:
        return
    set_read_only(GAME_MAIN, True)
    try:
        Server("server (fs_cod2xInstallPath 1)", master, home_name="A", extra=["+set", "fs_cod2xInstallPath", "1"])
    except (ServerCrashed, OSError):
        pass    # it can be gone before its first command
    s = Server.servers[-1]
    ended = wait_until(lambda: s.process.poll() is not None, 20)
    s.output.flush()
    with open(s.output.name, "rb") as f:
        output = f.read().decode("utf-8", "replace")
    error = re.search(r"fs_cod2xInstallPath 1: the folder .* can not be written", output)
    check(ended and error and GAME_MAIN in error.group(0),
          "a read-only game folder: the server does not start - %s" % (error.group(0) if error else "no error, running: %s" % (not ended)))


def case_library(master):
    """12. CoD2x update of the library (libCoD2x.so, Linux only)"""
    if WINDOWS:
        print("skipped on Windows")
        return
    lib = os.path.join(GAME, "libCoD2x.so")
    log = lib + ".log"
    new = os.path.join(WWW, "libCoD2x.so")
    with open(LIB, "rb") as f:
        data = f.read()
    with open(new, "wb") as f:
        f.write(data + b"\n")       # another file that is loaded the same way
    old_hash, new_hash = sha256(lib), sha256(new)
    offer = {"available": "1", "url": master.url + "/libCoD2x.so", "version": "9.9.9.9"}
    update = ["+set", "sv_update", "1"]
    done = r"Update 9\.9\.9\.9 (installed|not installed)[^\r\n]*"

    def backups():
        return sorted(n for n in os.listdir(GAME) if re.match(r"libCoD2x\.so\..*(old|new)", n))

    def log_text():
        if not os.path.exists(log):
            return ""
        with open(log) as f:
            return f.read()

    try:
        # The folder of the library can not be written
        master.set_update(update=offer)
        master.clear()
        set_read_only(GAME, True)
        s = Server("server (read-only folder)", master, home_name="A", extra=update)
        result = s.wait(done, 0, 60).group(0)
        check("not installed" in result and sha256(lib) == old_hash and backups() == [],
              "read-only game folder: the update is not installed, the library stays - %s, files: %s" % (result, backups()))
        failure = re.search(r"Download failed[^\r\n]*", s.since())
        check(bool(failure), "the console says why - %s" % (failure.group(0) if failure else "nothing"))
        mark = s.mark()
        s.command("sv_updateCheck")
        s.wait(done, mark, 60)
        time.sleep(1)
        check(s.process.poll() is None, "the server keeps running, the next check tries again")
        s.load_map()
        check(s.process.poll() is None, "a map change works")
        s.stop()

        # A writable folder
        set_read_only(GAME, False)
        master.clear()
        s = Server("server (writable folder)", master, home_name="A", extra=update)
        result = s.wait(done, 0, 60).group(0)
        files = backups()
        check("9.9.9.9 installed" in result and sha256(lib) == new_hash, "writable game folder: the new library is installed - %s" % result)
        check(len(files) == 1 and files[0].endswith(".old") and sha256(os.path.join(GAME, files[0])) == old_hash,
              "the old library is kept as a backup, no temporary file is left: %s" % files)
        check(master.downloads == ["libCoD2x.so"], "it was downloaded once: %s" % master.downloads)
        check(log_text().count("Update 9.9.9.9 installed") == 1 and "Backup:" in log_text(),
              "libCoD2x.so.log has the update:\n%s" % log_text().rstrip())
        mark = s.mark()
        s.command("sv_updateCheck")
        s.wait(r"New version will be loaded after application restart", mark, 60)
        check(master.downloads == ["libCoD2x.so"] and len(backups()) == 1,
              "the next check does not install it again: %s" % master.downloads)
        s.stop()

        # The new library runs
        master.set_update()
        s = Server("server (new library)", master, home_name="A", extra=update)
        s.wait(r"CoD2x: No updates available", 0, 60)
        check(sha256(lib) == new_hash and s.process.poll() is None, "the server starts with the new library, no update is offered")
    finally:
        set_read_only(GAME, False)
        master.set_update()
        for name in backups() + ["libCoD2x.so.log"]:
            if os.path.exists(os.path.join(GAME, name)):
                os.remove(os.path.join(GAME, name))
        for server in Server.servers:
            server.stop()
        shutil.copy(LIB, lib)


def case_test_versions(master):
    """13. Test versions (zpam902_test1.iwd)"""
    put("zpam901.iwd", GAME_MAIN)
    put("zpam_maps_v91.iwd", GAME_MAIN)
    master.manifest(["zpam902_test1.iwd", "zpam_maps_v91.iwd"])
    s = Server("server", master)
    result = s.wait_check()
    check("Installed zpam902_test1.iwd" in result, "a test version is installed - %s" % result)
    s.load_map()
    check_loaded(s, ["base/zpam902_test1.iwd", "base/zpam_maps_v91.iwd"], "it is newer than zpam901")

    for name, text in (("zpam902_test2.iwd", "the second test version is newer than the first one"),
                       ("zpam902_test10.iwd", "the numbers are compared, not the texts"),
                       ("zpam902.iwd", "the release is newer than its test versions"),
                       ("zpam903_test1.iwd", "a test version of the next release is newer than the release")):
        master.manifest([name, "zpam_maps_v91.iwd"])
        result = s.check_again()
        check("Installed " + name in result, "%s is installed - %s" % (name, result))
        s.load_map()
        check_loaded(s, ["base/" + name, "base/zpam_maps_v91.iwd"], text)
        s.check_again()
        check(master.checks[-1].get("zpam") == name, "the next check tells the master server this version: %s" % master.checks[-1].get("zpam"))

    master.manifest(["zpam902.iwd", "zpam_maps_v91.iwd"], ["zpam903_test1.iwd"])
    s.check_again()
    s.load_map()
    check_loaded(s, ["base/zpam902.iwd", "base/zpam_maps_v91.iwd"], "a blocked test version is not loaded")


CASES = [case_game_folder, case_home, case_hosting, case_read_only, case_wrong_content, case_two_homes, case_shared_folder,
         case_block, case_empty_server, case_master_fails, case_install_dvar, case_library, case_test_versions]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", default="", help="numbers of the cases to run, for example 3,6")
    args = parser.parse_args()
    only = [int(n) for n in args.only.split(",") if n]

    if not os.path.isfile(os.path.join(SOURCE, SERVER_FILE)) or not os.path.isdir(os.path.join(SOURCE, "main")):
        sys.exit("No game folder with %s and main: %s%s" % (SERVER_FILE, SOURCE, "" if WINDOWS else " (set GAME_DIR)"))
    if not WINDOWS and not os.path.isfile(LIB):
        sys.exit("Library not found: %s (make build_linux, or set LIB)" % LIB)
    if not WINDOWS and os.geteuid() == 0:
        sys.exit("Run it as a normal user, root can write a read-only folder")

    build_game_folder()
    os.makedirs(RESULTS)
    for name in ("zpam900.iwd", "zpam901.iwd", "zpam902.iwd", "zpam903.iwd", "zpam_maps_v91.iwd", "zpam_maps_v92.iwd",
                 "zpam902_test1.iwd", "zpam902_test2.iwd", "zpam902_test10.iwd", "zpam903_test1.iwd"):
        make_iwd(name)
    make_iwd("zpam902.iwd", "other")
    master = Master(WWW)
    print("%s server in %s" % ("Windows" if WINDOWS else "Linux", GAME), flush=True)

    crashed = False
    for number, case in enumerate(CASES, 1):
        if only and number not in only:
            continue
        print("\n%s" % case.__doc__.strip(), flush=True)
        Server.case, Server.saved = number, 0
        reset_folders()
        try:
            case(master)
        except Exception as e:
            crashed = isinstance(e, ServerCrashed) or (WINDOWS and isinstance(e, game_pipe.GameCrashed))
            check(False, "%s: %s" % ("a server crashed" if crashed else type(e).__name__, e))
        for server in Server.servers:
            if not crashed:
                server.stop()
            server.save_log()
        del Server.servers[:]
        if crashed:
            break

    if not crashed:
        set_read_only(GAME_MAIN, False)
    failed = [t for ok, t in results if not ok]
    print("\n%d checks, %d failed - logs in %s" % (len(results), len(failed), RESULTS))
    sys.exit(2 if crashed else 1 if failed or not results else 0)


if __name__ == "__main__":
    main()
