"""
Shared parts of the automated in-game tests (tests/test_*.py): a test mod from tests/mods is run in the debug game,
driven through its control pipe (tools/game_pipe.py, src/mss32/debug_pipe.cpp).

    with testlib.Session("test_playercolors", out_dir, match_server=True) as s:
        pipe = s.start_game()
        testlib.wait_log(pipe, r"READY", 60)
        testlib.check(ok, "what was checked")
        testlib.screenshot(pipe, out_dir, "01_name")
    return s.exit_code()

The session selects the test mod (tools/test/select_test_mod.ps1), backs up the profile config, optionally starts the
local match server (tools/match_server), and at the end quits the game, stops the server, restores the config and
copies the logs into out_dir. An exception inside the block is a failed check; a crash of the game keeps it open
(the crash dialog) for inspection. Needs a debug build of mss32.dll (the pipe exists only there).
Session(..., dedicated=True) starts a dedicated server instead of the client (no window rendering, server-only tests).

The match server is controlled with match_control() (its control API: replace the match data, test responses, the
requests it received), see tools/match_server/match_server.py.
"""

import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.dont_write_bytecode = True
import game_pipe  # noqa: E402

# COD2X_GAME_DIR = a copy of the game folder, for a test while another game runs from bin/windows (its mss32.dll is not replaced then)
GAME_DIR = os.path.abspath(os.environ.get("COD2X_GAME_DIR") or os.path.join(ROOT, "bin", "windows"))
TEST_DIR = os.path.join(GAME_DIR, "mods", "test")
GAMES_LOG = os.path.join(TEST_DIR, "games_mp.log")
CONSOLE_LOG = os.path.join(TEST_DIR, "console_mp.log")
CONFIG = os.path.join(GAME_DIR, "main", "players", "default", "config_mp.cfg")
MATCH_SERVER = os.path.join(ROOT, "tools", "match_server", "match_server.py")
MATCH_SERVER_PORT = 28999
PLAYER_COLORS = ["ff3333", "33cc33", "3366ff", "ffff66", "ff9900", "cc66ff"]     # getTestColor() of the base (_test.gsc)

# The games of the tests do not take the focus of the application the user works in (window.cpp, debug builds).
# Every test adds NO_FOCUS to the command line of its game.
NO_FOCUS = ["+set", "win_noFocus", "1"]

results = []        # (ok, text)


def check(ok, text):
    """Records and prints one check."""
    results.append((ok, text))
    print(("PASS " if ok else "FAIL ") + text, flush=True)


def request(pipe, line, reply_timeout=None):
    """One pipe request, its output lines. An error reply raises RuntimeError."""
    saved = pipe.reply_timeout
    if reply_timeout:
        pipe.reply_timeout = reply_timeout
    try:
        ok, output, error = pipe.request(line)
    finally:
        pipe.reply_timeout = saved
    if not ok:
        raise RuntimeError("%r failed: %s" % (line, error))
    return output


def step(pipe, *lines):
    """Requests of one step: keys and clicks are handled in the next frame."""
    for line in lines:
        request(pipe, line)
        time.sleep(0.1)


def dvar(pipe, name):
    """Value of the cvar as text, None if the game does not have it."""
    for line in request(pipe, "!dvar " + name):
        if line.startswith("value="):
            return line[len("value="):]
    return None


def bound(pipe, key):
    """The command of the key, "" for none."""
    text = "\n".join(request(pipe, "bind " + key))
    found = re.search(r'"%s" = "(.*)"' % re.escape(key), text, re.IGNORECASE | re.DOTALL)
    return found.group(1) if found else ""


def is_open(pipe, menu):
    return any(menu in line for line in request(pipe, "menus"))


def check_open(pipe, menu, opened, text):
    """Check: the menu is open (opened=False: closed) within 2 seconds."""
    check(bool(wait_until(lambda: is_open(pipe, menu) == opened, 2)), text)


def quit_game(pipe, process, timeout=20):
    """Quits the game through its pipe (or a function that opens one) and waits for the process, a game that does not
    end is killed."""
    if process.poll() is not None:
        return
    try:
        (pipe() if callable(pipe) else pipe).request("quit")
    except Exception:
        pass    # quit gets no reply
    try:
        process.wait(timeout)
    except subprocess.TimeoutExpired:
        process.kill()


class ConsoleLog:
    """A console_mp.log (logfile 2 writes every line at once), read from a mark: the size of the file at that moment."""

    def __init__(self, path):
        self.path = path

    def mark(self):
        return os.path.getsize(self.path) if os.path.exists(self.path) else 0

    def since(self, mark=0):
        if not os.path.exists(self.path):
            return ""
        with open(self.path, "rb") as f:
            f.seek(mark)
            return f.read().decode("utf-8", "replace")

    def wait(self, pattern, mark, timeout=20):
        """Waits for a line matching the regex after the mark, returns the match; raises RuntimeError on timeout."""
        regex = re.compile(pattern, re.MULTILINE)
        found = wait_until(lambda: regex.search(self.since(mark)), timeout)
        if not found:
            raise RuntimeError("timeout waiting for /%s/ in %s" % (pattern, self.path))
        return found


def wait_log(pipe, pattern, timeout):
    """Waits for a console line matching the regex, raises RuntimeError on timeout."""
    if not game_pipe.wait_log(pipe, pattern, timeout, 0.25, 500):
        raise RuntimeError("timeout waiting for /%s/" % pattern)


def screenshot(pipe, out_dir, name, settle=1.5):
    """debug_screenshot of the next frame into out_dir/name (PNG with Pillow, BMP otherwise), after settle seconds."""
    relative = os.path.relpath(os.path.join(out_dir, name + ".bmp"), GAME_DIR).replace("\\", "/")
    time.sleep(settle)
    request(pipe, "debug_screenshot " + relative)
    wait_log(pipe, r"debug_screenshot: (wrote|failed) " + re.escape(relative), 15)
    bmp = os.path.join(GAME_DIR, relative)
    if not os.path.exists(bmp):
        check(False, "screenshot %s was not written (see the console)" % name)
        return
    try:
        from PIL import Image
        png = bmp[:-4] + ".png"
        Image.open(bmp).save(png)
        os.remove(bmp)
        print("screenshot " + png, flush=True)
    except ImportError:
        print("screenshot " + bmp, flush=True)


def wait_until(func, timeout, interval=0.25):
    """Calls func until it returns a true value (returned) or the timeout passes (the last value is returned)."""
    deadline = time.monotonic() + timeout
    while True:
        value = func()
        if value or time.monotonic() > deadline:
            return value
        time.sleep(interval)


def free_port():
    """A free UDP port for a server that a client connects to. A server without net_port takes the first free one itself."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("", 0))
        return s.getsockname()[1]


def match_url(match_id):
    """URL of a match of the local match server, for "match create"."""
    return "http://127.0.0.1:%d/match/%s" % (MATCH_SERVER_PORT, match_id)


def match_control(method, match_id, what, body=None):
    """Control API of the local match server: method PUT / DELETE / GET, what "data" / "response" / "requests";
    body is sent as JSON (a str as it is). Returns the parsed reply."""
    data = None
    if body is not None:
        data = (body if isinstance(body, str) else json.dumps(body)).encode("utf-8")
    req = urllib.request.Request("http://127.0.0.1:%d/control/%s/%s" % (MATCH_SERVER_PORT, match_id, what), data=data, method=method)
    with urllib.request.urlopen(req, timeout=10) as res:
        return json.loads(res.read().decode("utf-8"))


def match_requests(match_id, method=None):
    """Requests of the match the server received so far (optionally only GET or POST)."""
    return [r for r in match_control("GET", match_id, "requests") if method is None or r["method"] == method]


class Session:
    """One test run: see the module comment."""

    def __init__(self, mod, out_dir, match_server=False, match_token=None, dedicated=False, keep=False):
        self.mod = mod
        self.out_dir = os.path.abspath(out_dir)
        self.match_server = match_server
        self.match_token = match_token
        self.dedicated = dedicated
        self.keep = keep
        self.game = None
        self.server = None
        self.server_log = None
        self.crashed = False
        self.config_backup = os.path.join(self.out_dir, "config_mp.cfg.bak")

    def __enter__(self):
        subprocess.run(["powershell", "-ExecutionPolicy", "Bypass", "-File", os.path.join(ROOT, "tools", "test", "select_test_mod.ps1"),
                        "-Mod", self.mod], check=True, stdout=subprocess.DEVNULL)
        shutil.rmtree(self.out_dir, ignore_errors=True)
        os.makedirs(self.out_dir)
        if os.path.exists(GAMES_LOG):
            os.remove(GAMES_LOG)
        if os.path.exists(CONFIG):
            shutil.copy2(CONFIG, self.config_backup)
        self.has_config = os.path.exists(self.config_backup)
        if self.match_server:
            try:
                self._start_match_server()
            except BaseException:
                self.__exit__(None, None, None)     # __exit__ is not called when __enter__ fails
                raise
        return self

    def _start_match_server(self):
        """tools/match_server with the uploads in out_dir/match_uploads; waits until it listens."""
        self.server_log = open(os.path.join(self.out_dir, "match_server.log"), "w")
        command = [sys.executable, "-I", MATCH_SERVER, "--port", str(MATCH_SERVER_PORT), "--out", os.path.join(self.out_dir, "match_uploads")]
        if self.match_token:
            command += ["--token", self.match_token]
        self.server = subprocess.Popen(command, stdout=self.server_log, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
        deadline = time.monotonic() + 10
        while True:
            if self.server.poll() is not None:
                raise RuntimeError("the match server stopped (port %d in use?), see match_server.log" % MATCH_SERVER_PORT)
            try:
                socket.create_connection(("127.0.0.1", MATCH_SERVER_PORT), 0.5).close()
                return
            except OSError:
                if time.monotonic() > deadline:
                    raise RuntimeError("the match server does not listen on port %d" % MATCH_SERVER_PORT)
                time.sleep(0.2)

    def start_game(self, *args, mod=True):
        """Starts the game windowed (or the dedicated server) with the test mod (+ args), returns its pipe once it replies.
        mod=False: without the mod, the game stays in the main menu."""
        mode = ["+set", "dedicated", "1"] if self.dedicated else ["+set", "r_fullscreen", "0"]
        self.game = subprocess.Popen([os.path.join(GAME_DIR, "CoD2MP_s.exe")] + NO_FOCUS + mode +
                                     (["+set", "fs_game", "mods/test", "+exec", "test.cfg"] if mod else []) + list(args), cwd=GAME_DIR)
        print("game pid %d" % self.game.pid, flush=True)
        pipe = game_pipe.GamePipe(self.game.pid, connect_timeout=60, reply_timeout=30)
        request(pipe, "!ping")
        return pipe

    def __exit__(self, exc_type, exc, tb):
        if isinstance(exc, game_pipe.GameCrashed):
            self.crashed = True
            check(False, "the game crashed: %s" % exc)
        elif exc is not None:
            check(False, "%s: %s" % (exc_type.__name__, exc))

        game = self.game
        if game and game.poll() is None and not self.keep and not self.crashed:
            quit_game(lambda: game_pipe.GamePipe(game.pid, connect_timeout=5, reply_timeout=5), game)
        if self.server:
            self.server.kill()
            self.server.wait()
        if self.server_log:
            self.server_log.close()
        if os.path.exists(self.config_backup) and not self.keep:
            shutil.copy2(self.config_backup, CONFIG)
        elif not self.has_config and not self.keep and os.path.exists(CONFIG):
            os.remove(CONFIG)       # there was none (a new worktree): the one of the test has its binds and cvars
        for f in (GAMES_LOG, CONSOLE_LOG):
            if os.path.exists(f):
                shutil.copy2(f, self.out_dir)
        return not isinstance(exc, KeyboardInterrupt)    # other exceptions are a failed check

    def exit_code(self):
        """Prints the summary: 0 = all checks passed, 1 = a check failed (or none ran), 2 = the game crashed."""
        failed = [t for ok, t in results if not ok]
        print("\n%d checks, %d failed - results in %s" % (len(results), len(failed), self.out_dir))
        if self.crashed:
            print("The game crashed and shows the crash dialog (pid %d) - inspect it, then stop it" % self.game.pid)
            return 2
        return 1 if failed or not results else 0
