"""
End-to-end test of the downloads of missing files (src/mss32/downloading.cpp): a missing file is asked from the game
server first, a zPAM iwd is taken from cod2x.me only when the server has no www download for it or its www download
fails. Test mod tests/mods/test_download on a dedicated server, a client connects to it; both are driven through the
control pipe of the debug game (tests/testlib.py, tools/game_pipe.py).

Nothing is downloaded from the internet. Two local web servers (tools/fake_master.py):
  the web of the server    sv_wwwBaseURL - the game folder of the server; a "broken" URL is a folder that is not there
  cod2x.me                 +set cl_zpamUrl on the client (debug builds) in place of https://cod2x.me/zpam

The server and the client run in two copies of the game folder (hard links, <game folder>/download_test), with the
real zPAM and map pack in both. In every case the server gets two new small files that the client does not have and
has to download - main/zpam9NN.iwd (a zPAM iwd by its name) and mods/test/extra_9NN.iwd (not zPAM) - then the client
connects. Checked: which web server was asked for which file, what the server sent by UDP, the content of the file the
client ends with, and that the client gets into the game.

   1. www download of the server works                    both files from its web, cod2x.me is not asked - also when
                                                          its zPAM iwd differs from the one of cod2x.me
   2. no www download (sv_wwwDownload 0)                  zPAM iwd from cod2x.me (the UDP download is stopped), the
                                                          other file by UDP
   3. downloads off (sv_allowDownload 0)                  zPAM iwd from cod2x.me in place of the error
   4. broken sv_wwwBaseURL                                zPAM iwd from cod2x.me, the server is told "wwwdl done";
                                                          the other file "wwwdl fail" and UDP
   5. broken sv_wwwBaseURL, cod2x.me fails                "wwwdl fail" and UDP as in the original game
   6. no www download, cod2x.me fails                     UDP
   7. changed iwd on the server, broken sv_wwwBaseURL     the file of cod2x.me has a wrong checksum: the second time
                                                          the UDP download of the server is used, no loop
   8. changed iwd on the server, no www download          the same
   9. cl_wwwDownload 0 on the client                      as the original game: UDP, no web server is asked
  10. downloads off, cod2x.me fails                       the error of the server, the client is not in the game

The download screen ("Downloading: ... (46%)", "Estimated time left", "Transfer rate"): the zPAM iwd has 30 MB and the
web servers send it with 3 MB per second. The client prints the texts of the screen twice a second
(cl_downloadScreenPrint 1, debug builds) and a screenshot is taken (download_screen_9NN.bmp in DIR). Checked: the
percent is right up to the end (the original game showed 11%, 0%, -10% above 21.47 MB), the time left starts under
12 seconds and only goes down, the rate stays about 3 MB/sec.

  11. from the web of the server, http                    libwww of the original game
  12. from the web of the server, https                   a self-signed certificate made with openssl (skipped without it)
  13. from cod2x.me, no www download
  14. from cod2x.me, broken sv_wwwBaseURL

Needs a debug build (the pipe, cl_zpamUrl, cl_downloadScreenPrint, sv_updateUrl): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_download.py [--out DIR] [--keep] [--only 4,7]
Exit code 0 = all checks passed, 1 = a check failed, 2 = a game crashed.
Output: the console logs of the server and the client in DIR (default <server copy>/mods/test/download_results).
"""

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import time
import zipfile

sys.dont_write_bytecode = True
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The game folder the copies are made of. testlib (the session of the server) works in COD2X_GAME_DIR: the copy of the server.
SOURCE = os.path.abspath(os.environ.get("COD2X_GAME_DIR") or os.path.join(ROOT, "bin", "windows"))
WORK = os.path.join(SOURCE, "download_test")
SERVER = os.path.join(WORK, "server")               # game folder of the dedicated server
CLIENT = os.path.join(WORK, "client")               # game folder of the client
COD2X_WWW = os.path.join(WORK, "cod2x_www")         # files of the local cod2x.me
os.environ["COD2X_GAME_DIR"] = SERVER

import testlib  # noqa: E402
from testlib import check, request, wait_until  # noqa: E402
import game_pipe  # noqa: E402
import fake_master  # noqa: E402

PORT = 28973
CLIENT_LOG = os.path.join(CLIENT, "main", "console_mp.log")
CONNECT_TIMEOUT = 120


class ConsoleLog:
    """A console_mp.log, read from a mark (the size of the file at that moment)."""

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
        regex = re.compile(pattern, re.MULTILINE)
        found = wait_until(lambda: regex.search(self.since(mark)), timeout)
        if not found:
            raise RuntimeError("timeout waiting for /%s/ in %s" % (pattern, self.path))
        return found


# ---------------------------------------------------------------------------------------------------------------
# Files

def link_file(source, target):
    try:
        os.link(source, target)
    except OSError:
        shutil.copy2(source, target)


def link_tree(source, target):
    os.makedirs(target, exist_ok=True)
    for name in os.listdir(source):
        s, t = os.path.join(source, name), os.path.join(target, name)
        if os.path.isdir(s):
            link_tree(s, t)
        else:
            link_file(s, t)


def newest(names, pattern):
    """The file name with the highest number in the group of the regex, None if there is none."""
    found = [(int(m.group(1)), n) for n in names for m in [re.match(pattern, n, re.I)] if m]
    return max(found)[1] if found else None


def build_game_folder(folder):
    """A copy of the game folder: the game, the stock iwd files, the newest zPAM and map pack, the player profiles.
    mss32.dll is a real copy - a build while the test runs must not replace the one of a running game."""
    main = os.path.join(folder, "main")
    os.makedirs(main)
    for name in os.listdir(SOURCE):
        source = os.path.join(SOURCE, name)
        if not os.path.isfile(source) or not re.search(r"\.(exe|dll|txt|ini|inf)$", name, re.I) or re.search(r"crash|freeze|hotreload|\.old", name, re.I):
            continue
        if name.lower() == "mss32.dll":
            shutil.copy2(source, os.path.join(folder, name))
        else:
            link_file(source, os.path.join(folder, name))
    for name in ("miles", "pb"):
        if os.path.isdir(os.path.join(SOURCE, name)):
            link_tree(os.path.join(SOURCE, name), os.path.join(folder, name))

    names = os.listdir(os.path.join(SOURCE, "main"))
    zpam = [newest(names, r"zpam(\d+)\.iwd$"), newest(names, r"zpam_maps_v(\d+)\.iwd$")]
    if None in zpam:
        sys.exit("No zPAM (zpamNNN.iwd and zpam_maps_vN.iwd) in %s" % os.path.join(SOURCE, "main"))
    for name in names:
        if re.match(r"(iw_\d\d|localized_english_iw\d\d)\.iwd$", name, re.I) or name in zpam:
            link_file(os.path.join(SOURCE, "main", name), os.path.join(main, name))

    players = os.path.join(SOURCE, "main", "players")
    if os.path.isdir(players):
        shutil.copytree(players, os.path.join(main, "players"))
    else:
        os.makedirs(os.path.join(main, "players", "default"))
        with open(os.path.join(main, "players", "active.txt"), "w") as f:
            f.write("default")


def make_iwd(path, script, text, padding=0):
    """A small iwd file with one script: maps/mp/gametypes/<script>.gsc with getText() returning the text.
    The gametype of the test mod calls it, so a client must have the file. padding: bytes of a second file that
    can not be compressed, for a big iwd."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        info = zipfile.ZipInfo("maps/mp/gametypes/%s.gsc" % script, (2026, 1, 1, 0, 0, 0))
        z.writestr(info, '// Written by tests/test_download.py\ngetText()\n{\n\treturn "%s";\n}\n' % text)
        if padding:
            info = zipfile.ZipInfo("test_download_padding.bin", (2026, 1, 1, 0, 0, 0))
            z.writestr(info, os.urandom(padding), zipfile.ZIP_STORED)


def make_certificate(folder):
    """A self-signed certificate for the https web of the server: (certificate file, key file), None without openssl."""
    git = [os.path.join(os.environ.get(v, ""), "Git", d, "openssl.exe")
           for v in ("ProgramFiles", "ProgramFiles(x86)", "LocalAppData") for d in (r"mingw64\bin", r"usr\bin")]
    openssl = shutil.which("openssl") or next((p for p in git if os.path.isfile(p)), None)
    if not openssl:
        return None
    cert, key = os.path.join(folder, "cert.pem"), os.path.join(folder, "key.pem")
    result = subprocess.run([openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=127.0.0.1",
                             "-keyout", key, "-out", cert], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return (cert, key) if result.returncode == 0 and os.path.isfile(cert) else None


def sha256(path):
    if not os.path.isfile(path):
        return None
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def client_has(folder, name, server_file):
    """True if the client has the file of the server: as <name>.iwd, or as <name>.<checksum>.iwd - the name the game
    gives a download when it already has a file of that name with another content."""
    directory = os.path.join(CLIENT, folder)
    wanted = sha256(server_file)
    names = [n for n in (os.listdir(directory) if os.path.isdir(directory) else [])
             if re.match(re.escape(name[:-4]) + r"(\.[0-9a-f]{8})?\.iwd$", n, re.I)]
    return any(sha256(os.path.join(directory, n)) == wanted for n in names)


# ---------------------------------------------------------------------------------------------------------------
# The client

class Client:
    def __init__(self, cod2x_url):
        args = ["+set", "r_fullscreen", "0", "+set", "logfile", "2", "+set", "developer", "1",
                "+set", "cl_allowDownload", "1", "+set", "cl_wwwDownload", "1", "+set", "cl_zpamUrl", cod2x_url]
        self.process = subprocess.Popen([os.path.join(CLIENT, "CoD2MP_s.exe")] + args, cwd=CLIENT)
        print("client pid %d" % self.process.pid, flush=True)
        self.pipe = game_pipe.GamePipe(self.process.pid, connect_timeout=60, reply_timeout=30)
        request(self.pipe, "!ping")
        self.log = ConsoleLog(CLIENT_LOG)

    def cmd(self, line):
        try:
            return request(self.pipe, line)
        except RuntimeError:
            return []       # a command that ends in Com_Error (disconnect) is "aborted"

    def state(self):
        return game_pipe.parse_state(request(self.pipe, "!state")[0]).get("clientStateName", "")

    def connect(self, shot=None):
        """Connects to the server. Returns "ACTIVE" in the game, "DISCONNECTED" when the connect ended in an
        error, the last state on timeout. shot: name of a screenshot taken 5 seconds later (the download screen
        of a big file), written into the game folder of the client."""
        self.cmd("connect 127.0.0.1:%d" % PORT)
        time.sleep(1)
        seen = []
        start = time.monotonic()

        def done():
            nonlocal shot
            state = self.state()
            if not seen or seen[-1] != state:
                seen.append(state)
            if shot and time.monotonic() - start > 4:
                self.cmd("debug_screenshot " + shot)
                shot = None
            return state if state in ("ACTIVE", "DISCONNECTED") else None
        return wait_until(done, CONNECT_TIMEOUT, 0.25) or seen[-1]

    def disconnect(self):
        if self.state() != "DISCONNECTED":
            self.cmd("disconnect")
            wait_until(lambda: self.state() == "DISCONNECTED", 15)

    def stop(self, keep):
        if self.process.poll() is None and not keep:
            try:
                self.pipe.request("quit")
            except Exception:
                pass    # quit gets no reply
            try:
                self.process.wait(20)
            except subprocess.TimeoutExpired:
                self.process.kill()
        self.pipe.close()


# ---------------------------------------------------------------------------------------------------------------
# Cases

class Case:
    def __init__(self, number, title, www="ok", allow=1, cod2x="same", extra=True, cl_www=1, big=False):
        self.number = number        # the files are zpam<number>.iwd and extra_<number>.iwd
        self.title = title
        self.big = big              # the zPAM iwd has BIG_SIZE and is sent slowly, the download screen is checked
        self.www = www              # www download of the server: "ok", "https", "broken" (a URL without the files) or "off"
        self.allow = allow          # sv_allowDownload
        self.cod2x = cod2x          # zPAM iwd of cod2x.me: "same" as the one of the server, "other" content, None = 404
        self.extra = extra          # a new file that is not zPAM (False: the client has the one of the last case)
        self.cl_www = cl_www        # cl_wwwDownload of the client
        self.zpam = "zpam%d.iwd" % number
        self.extra_name = "extra_%d.iwd" % number


CASES = [
    Case(901, "www download of the server works, its zPAM iwd differs from the one of cod2x.me", cod2x="other"),
    Case(902, "no www download (sv_wwwDownload 0)", www="off"),
    Case(903, "downloads off (sv_allowDownload 0)", www="off", allow=0, extra=False),
    Case(904, "broken sv_wwwBaseURL", www="broken"),
    Case(905, "broken sv_wwwBaseURL, cod2x.me fails", www="broken", cod2x=None),
    Case(906, "no www download, cod2x.me fails", www="off", cod2x=None),
    Case(907, "changed iwd on the server, broken sv_wwwBaseURL", www="broken", cod2x="other"),
    Case(908, "changed iwd on the server, no www download", www="off", cod2x="other"),
    Case(909, "cl_wwwDownload 0 on the client", cl_www=0),
    Case(910, "downloads off, cod2x.me fails", www="off", allow=0, cod2x=None, extra=False),
    Case(921, "download screen: a 30 MB file from the web of the server (http)", extra=False, big=True),
    Case(922, "download screen: a 30 MB file from the web of the server (https)", www="https", extra=False, big=True),
    Case(923, "download screen: a 30 MB file from cod2x.me, no www download", www="off", extra=False, big=True),
    Case(924, "download screen: a 30 MB file from cod2x.me, broken sv_wwwBaseURL", www="broken", extra=False, big=True),
]

# The download screen: "(N%)" was count * 100 / size in 32 bits, wrong above 21.47 MB
BIG_SIZE = 30 * 1024 * 1024
BIG_RATE = 3 * 1024 * 1024      # bytes per second the web servers send it with: 10 seconds
SCREEN = re.compile(r"Download screen: \S+ \((-?\d+)%\) \| time left: (.*?) \| rate: (.*?) \| \(([\d.]+) (\S+) \S+ ([\d.]+) (\S+) \S+\)")
UNITS = {"B": 1, "K": 1024, "M": 1024 ** 2, "G": 1024 ** 3}


def to_bytes(number, unit):
    return float(number) * UNITS.get(unit[:1].upper(), 1)


def check_screen(client_text):
    """The lines the client printed while the big file was downloaded (cl_downloadScreenPrint): the texts of the
    download screen, twice a second."""
    lines = [m for m in SCREEN.finditer(client_text)]
    for m in lines[::3]:
        print("        " + m.group(0), flush=True)
    check(len(lines) >= 8, "the download screen was printed while downloading (%d lines)" % len(lines))
    if not lines:
        return

    percents = [int(m.group(1)) for m in lines]
    wrong = [m.group(0) for m in lines
             if abs(int(m.group(1)) - 100.0 * to_bytes(m.group(4), m.group(5)) / to_bytes(m.group(6), m.group(7))) > 2]
    check(not wrong, "the percent is the copied size of the whole size in every line%s" % (": " + wrong[0] if wrong else ""))
    check(percents == sorted(percents) and percents[0] >= 0 and percents[-1] <= 100 and percents[-1] >= 80,
          "the percent only grows, up to above 80%% - over 21.47 MB (%s)" % percents)
    total = to_bytes(lines[-1].group(6), lines[-1].group(7))
    check(abs(total - BIG_SIZE) < 0.1 * 1024 * 1024, "the whole size is the one of the file (%s %s)" % lines[-1].group(6, 7))

    # After the first fifth: the time left and the rate must be known
    later = [m for m in lines if to_bytes(m.group(4), m.group(5)) > BIG_SIZE / 5]
    estimating = [m.group(0) for m in later if not re.match(r"\d+ \S+", m.group(2))]
    check(len(later) >= 4 and not estimating, "the time left is shown%s" % (", not: " + estimating[0] if estimating else ""))
    rates = [to_bytes(*m.group(3).split(" ")) if m.group(3) else 0 for m in later]
    check(bool(rates) and all(BIG_RATE * 0.8 < r < BIG_RATE * 1.25 for r in rates),
          "the transfer rate is shown and is about %d MB/sec (%s)" % (BIG_RATE // 1024 ** 2, sorted(set(m.group(3) for m in later))))

    # The time left from its first line on: the whole download takes 10 seconds
    seconds = [int(m.group(2).split(" ")[0]) for m in lines if re.match(r"\d+ \S+$", m.group(2))]
    check(bool(seconds) and max(seconds) <= 12 and min(seconds) <= 2 and seconds == sorted(seconds, reverse=True),
          "the time left starts under 12 seconds and only goes down (%s)" % seconds)


def add_files(case):
    """The two files of the case on the server, the zPAM iwd of cod2x.me."""
    server_zpam = os.path.join(SERVER, "main", case.zpam)
    make_iwd(server_zpam, "_test_download_zpam", "zpam%d_server" % case.number, BIG_SIZE if case.big else 0)
    if case.extra:
        make_iwd(os.path.join(SERVER, "mods", "test", case.extra_name), "_test_download_extra", "extra%d" % case.number)

    cod2x_zpam = os.path.join(COD2X_WWW, "zpam", "main", case.zpam)
    os.makedirs(os.path.dirname(cod2x_zpam), exist_ok=True)
    if case.cod2x == "same":
        shutil.copyfile(server_zpam, cod2x_zpam)
    elif case.cod2x == "other":
        make_iwd(cod2x_zpam, "_test_download_zpam", "zpam%d_cod2x" % case.number)


def udp(log_text, what, name):
    """How many times the server began / completed / aborted the UDP download of the file."""
    if what == "beginning":
        pattern = r'clientDownload: \d+ : beginning "[^"\r\n]*%s"' % re.escape(name)
    else:
        pattern = r'clientDownload: \d+ : file "[^"\r\n]*%s" %s' % (re.escape(name), what)
    return len(re.findall(pattern, log_text))


def run_case(case, index, server_pipe, server_log, client, www, cod2x, last_extra, https=None):
    print("\n%d. %s" % (index, case.title), flush=True)
    if case.www == "https" and not https:
        print("    skipped: no openssl for the certificate of the https web server", flush=True)
        return last_extra
    add_files(case)
    extra_name = case.extra_name if case.extra else last_extra
    plain_www = www
    if case.www == "https":
        www = https

    # The server: its download settings, then a map start to load the new files
    base_url = www.url + ("/missing" if case.www == "broken" else "")
    for line in ("set sv_wwwDownload %d" % (case.www != "off"), "set sv_wwwBaseURL %s" % base_url, "set sv_allowDownload %d" % case.allow):
        request(server_pipe, line)
    mark = server_log.mark()
    request(server_pipe, "devmap mp_toujane", 60)
    files = server_log.wait(r"^FILES zpam=(\S+) extra=(\S+)", mark, 60)
    check(files.group(1) == "zpam%d_server" % case.number and (not case.extra or files.group(2) == "extra%d" % case.number),
          "the server runs the scripts of the new files (%s)" % files.group(0).strip())
    time.sleep(1)

    www.clear()
    plain_www.clear()
    cod2x.clear()
    mark = server_log.mark()
    client_mark = client.log.mark()
    client.cmd("set cl_wwwDownload %d" % case.cl_www)
    client.cmd("set cl_downloadScreenPrint %d" % case.big)
    www.rate = cod2x.rate = BIG_RATE if case.big else 0
    state = client.connect("download_screen_%d.bmp" % case.number if case.big else None)
    www.rate = cod2x.rate = 0
    time.sleep(1)       # the last lines of the server
    text = server_log.since(mark)
    client_text = client.log.since(client_mark)

    zpam, new_extra = case.zpam, case.extra_name
    www_zpam, www_extra = www.downloads.count(zpam), www.downloads.count(new_extra)
    cod2x_zpam = cod2x.downloads.count(zpam)
    client_zpam = sha256(os.path.join(CLIENT, "main", zpam))
    redirects = len(re.findall(r"Redirecting client .* to \S*%s" % re.escape(zpam), text))
    failed = len(re.findall(r"reported that the http download of", text))
    refused = len(re.findall(r'"main/%s" download disabled' % re.escape(zpam), text))
    seen = "web of the server %s, cod2x.me %s" % (www.downloads, cod2x.downloads)

    in_game = case.number != 910
    check(state == ("ACTIVE" if in_game else "DISCONNECTED"), "the client is %s (%s)" % ("in the game" if in_game else "not in the game", state))
    check(not [n for n in cod2x.downloads if not n.startswith("zpam")], "cod2x.me is asked only for zPAM iwds: %s" % cod2x.downloads)
    if in_game:
        check(client_has("main", zpam, os.path.join(SERVER, "main", zpam)), "the client has the %s of the server" % zpam)
        if case.extra:
            check(client_has(os.path.join("mods", "test"), new_extra, os.path.join(SERVER, "mods", "test", new_extra)),
                  "the client has the %s of the server" % new_extra)

    if case.number == 901:
        check(www_zpam == 1 and www_extra == 1 and cod2x.downloads == [], "both files come from the web of the server, cod2x.me is not asked - %s" % seen)
        check(udp(text, "beginning", zpam) == 0 and udp(text, "beginning", new_extra) == 0, "nothing is sent by UDP")
    elif case.number == 902:
        check(cod2x_zpam == 1 and www.downloads == [], "the zPAM iwd comes from cod2x.me - %s" % seen)
        check(udp(text, "aborted", zpam) == 1 and udp(text, "completed", zpam) == 0, "its UDP download is stopped by the client")
        check(udp(text, "completed", new_extra) == 1, "the other file is sent by UDP")
    elif case.number == 903:
        check(cod2x_zpam == 1 and refused == 1, "the server refuses the zPAM iwd once, it comes from cod2x.me - %s" % seen)
    elif case.number == 904:
        check(www_zpam == 1 and cod2x_zpam == 1 and redirects == 1, "the redirect of the zPAM iwd fails, it comes from cod2x.me - %s" % seen)
        check(udp(text, "beginning", zpam) == 0 and failed == 1, "the server is told 'wwwdl done' for it: no UDP download, one 'wwwdl fail' (the other file)")
        check(www_extra == 1 and udp(text, "completed", new_extra) == 1, "the other file is sent by UDP after its redirect failed")
    elif case.number == 905:
        check(www_zpam == 1 and cod2x_zpam == 1, "the redirect fails, cod2x.me is asked once and fails - %s" % seen)
        check(failed == 2 and udp(text, "completed", zpam) == 1 and udp(text, "completed", new_extra) == 1,
              "'wwwdl fail' for both files, both are sent by UDP")
    elif case.number == 906:
        check(cod2x_zpam == 1 and www.downloads == [], "cod2x.me is asked once and fails - %s" % seen)
        check(udp(text, "aborted", zpam) == 1 and udp(text, "completed", zpam) == 1, "the UDP download is stopped, then asked again and completed")
    elif case.number == 907:
        check(cod2x_zpam == 1 and www_zpam == 2 and redirects == 2,
              "the file of cod2x.me is taken once; the server asks again, its redirect fails again - %s" % seen)
        check(udp(text, "completed", zpam) == 1, "the second time the UDP download of the server is used")
    elif case.number == 908:
        check(cod2x_zpam == 1 and www.downloads == [], "the file of cod2x.me is taken once - %s" % seen)
        check(udp(text, "aborted", zpam) == 1 and udp(text, "completed", zpam) == 1, "the second time the UDP download of the server is used")
    elif case.number == 909:
        check(www.downloads == [] and cod2x.downloads == [] and redirects == 0, "no web server is asked, the server sends no redirect - %s" % seen)
        check(udp(text, "completed", zpam) == 1 and udp(text, "completed", new_extra) == 1 and udp(text, "aborted", zpam) == 0,
              "both files are sent by UDP")
    elif case.number == 910:
        check(cod2x_zpam == 1 and refused == 2, "cod2x.me is asked once and fails, the server is asked again and refuses - %s" % seen)
        check(client_zpam is None, "the client does not have the file")
        check(re.search(r"EXE_AUTODL_SERVERDISABLED|disabled", client_text, re.I) is not None, "the client shows the error of the server")
    elif case.number in (921, 922):
        check(www_zpam == 1 and cod2x.downloads == [] and (www is plain_www or plain_www.downloads == []),
              "the file comes from the %s web of the server - %s" % ("https" if case.www == "https" else "http", seen))
        check_screen(client_text)
    elif case.number in (923, 924):
        check(cod2x_zpam == 1 and www_zpam == (case.number == 924), "the file comes from cod2x.me - %s" % seen)
        check_screen(client_text)

    client.disconnect()
    return extra_name


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "download_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the server and the client at the end")
    parser.add_argument("--only", default="", help="numbers of the cases to run, for example 4,7")
    args = parser.parse_args()
    only = [int(n) for n in args.only.split(",") if n]

    if not os.path.isfile(os.path.join(SOURCE, "CoD2MP_s.exe")):
        sys.exit("No game folder: %s" % SOURCE)
    shutil.rmtree(WORK, ignore_errors=True)
    if os.path.exists(WORK):
        sys.exit("The folder of the last run can not be deleted (a game of it still runs?): %s" % WORK)
    build_game_folder(SERVER)
    build_game_folder(CLIENT)
    os.makedirs(COD2X_WWW)

    www = fake_master.FakeMaster(SERVER, by_path=True)          # sv_wwwBaseURL, also the update check of the server
    cod2x = fake_master.FakeMaster(COD2X_WWW, by_path=True)     # cod2x.me
    certificate = make_certificate(WORK)
    https = fake_master.FakeMaster(SERVER, by_path=True, tls=certificate) if certificate else None   # sv_wwwBaseURL with https
    server_log = ConsoleLog(testlib.CONSOLE_LOG)
    client = None

    with testlib.Session("test_download", args.out, dedicated=True, keep=args.keep) as session:
        # The scripts of the gametype are in the files of the first case
        cases = [(i, c) for i, c in enumerate(CASES, 1) if not only or i in only]
        add_files(Case(900, "start"))
        server_pipe = session.start_game("+set", "net_port", str(PORT), "+set", "sv_punkbuster", "0", "+set", "sv_pure", "1",
                                         "+set", "sv_update", "0", "+set", "sv_updateUrl", www.check_url)
        server_log.wait(r"^FILES zpam=zpam900_server", 0, 60)
        try:
            client = Client(cod2x.url + "/zpam")
            last_extra = "extra_900.iwd"
            if only:
                # A case without a new extra file needs the files of the cases before it on the client
                request(server_pipe, "set sv_wwwDownload 1")
                request(server_pipe, "set sv_wwwBaseURL " + www.url)
                check(client.connect() == "ACTIVE", "the client has the test mod (a connect before the chosen cases)")
                client.disconnect()
            for index, case in cases:
                last_extra = run_case(case, index, server_pipe, server_log, client, www, cod2x, last_extra, https)
        finally:
            if client:
                client.stop(args.keep)
            if os.path.exists(CLIENT_LOG):
                shutil.copyfile(CLIENT_LOG, os.path.join(args.out, "client_console_mp.log"))
            # The screenshots of the download screen, for a look
            for name in os.listdir(CLIENT):
                if re.match(r"download_screen_\d+\.bmp$", name):
                    shutil.copyfile(os.path.join(CLIENT, name), os.path.join(args.out, name))
                    print("screenshot " + os.path.join(args.out, name), flush=True)

    www.close()
    cod2x.close()
    if https:
        https.close()
    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
