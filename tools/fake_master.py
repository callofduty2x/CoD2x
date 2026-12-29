"""
Fake master server of CoD2x (master.cod2x.me) for tests and manual testing: a local http server that records every
request of the game, answers it with what the test tells it to, and has files to download.

Every request is recorded, also one that is answered with 404. Answers:
  POST /api/updater/check       the update check (src/shared/updater_https.cpp); {"update": {"available": "0"}} until
                                set_update() or answer() sets another one
  POST /api/telemetry/...       {} (error and crash reports, language files)
  any path set with answer()    that status and body
  GET  /<file>                  the file of the folder files_dir (zPAM iwd files of a manifest, a CoD2x update), 404
                                if it is not there
  anything else                 404

The game asks the real master server; only what has a setting for another url can be tested with this one:
  update check of a server      +set sv_updateUrl http://127.0.0.1:<port>/api/updater/check   (debug builds; the zPAM
                                files of its answer can be on http then)
  zPAM iwds of a client         +set cl_zpamUrl http://127.0.0.1:<port>/zpam   (debug builds, in place of
                                https://cod2x.me/zpam; FakeMaster(folder, by_path=True), tests/test_download.py)
  everything else               the urls are constants of the source code (shared.h, error.cpp, exception.cpp ...),
                                the port 8080 is the one of their commented local variants

In a test (Python 3.6+, standard library only; tests/test_zpam.py is the model):
  sys.path.insert(0, os.path.join(ROOT, "tools"))
  import fake_master
  master = fake_master.FakeMaster(files_dir)                # a free port, master.url = "http://127.0.0.1:<port>"
  master.set_update(zpam=["zpam412.iwd", "zpam_maps_v7.iwd"], block=["zpam411.iwd"])      # files of files_dir
  ... start a server with +set sv_updateUrl <master.check_url> ...
  master.checks[-1]["zpam"]                                 # what the server sent with its last update check
  master.downloads                                          # ["zpam412.iwd"]
  master.answer(fake_master.CHECK, status=500)              # the master server fails
  master.answer(fake_master.CHECK, "<html>maintenance</html>")
  master.requests_to("/api/telemetry/cod2x-errors")         # [{"method", "path", "body", "raw", "status"}]
  master.rate = 3 * 1024 * 1024                             # slow mode: answers are sent with 3 MB per second
  fake_master.FakeMaster(folder, tls=("cert.pem", "key.pem"))    # an https server, master.url = "https://127.0.0.1:<port>"
  master.close()

Standalone, every request is printed:
  python tools/fake_master.py                               http://127.0.0.1:8080
  python tools/fake_master.py --port 8081 --files D:/zpam --zpam zpam412.iwd,zpam_maps_v7.iwd --block zpam411.iwd
  python tools/fake_master.py --check answer.json           the file is the answer of the update check, read again
                                                            on every check
  python tools/fake_master.py --check-status 500            the update check fails
"""

import argparse
import hashlib
import http.server
import json
import os
import socketserver
import ssl
import sys
import threading
import time

CHECK = "/api/updater/check"
TELEMETRY = "/api/telemetry/"


def file_entry(path, url):
    """A file of the zPAM manifest of the update check: its name, url, size and sha256."""
    with open(path, "rb") as f:
        data = f.read()
    return {"name": os.path.basename(path), "url": url, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}


class FakeMaster:
    def __init__(self, files_dir=None, port=0, host="127.0.0.1", verbose=False, by_path=False, tls=None):
        """Starts the server in a thread. port 0 = a free one. by_path: a file is found by its whole path under
        files_dir (GET /main/zpam412.iwd is files_dir/main/zpam412.iwd), as on a web server of sv_wwwBaseURL -
        default by its name only. tls: (certificate file, key file) for an https server."""
        self.files_dir = files_dir
        self.by_path = by_path
        self.verbose = verbose
        self.rate = 0           # slow mode: bytes per second an answer is sent with, 0 = at once
        self.requests = []      # every request: {"method", "path", "body" (parsed JSON or None), "raw" (bytes), "status"}
        self.downloads = []     # names of the files that were asked for with GET
        self.answers = {}       # path -> (status, body as bytes or a function returning bytes)
        self.lock = threading.Lock()
        master = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, format, *args):
                pass

            def do_GET(self):
                master.handle(self, "GET")

            def do_POST(self):
                master.handle(self, "POST")

            def do_PUT(self):
                master.handle(self, "PUT")

        class ThreadingServer(socketserver.ThreadingMixIn, http.server.HTTPServer):
            daemon_threads = True

        self.server = ThreadingServer((host, port), Handler)
        if tls:
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(tls[0], tls[1])
            self.server.socket = context.wrap_socket(self.server.socket, server_side=True)
        self.url = "%s://%s:%d" % ("https" if tls else "http", host, self.server.server_address[1])
        self.check_url = self.url + CHECK
        self.set_update()
        thread = threading.Thread(target=self.server.serve_forever)
        thread.daemon = True
        thread.start()

    # ---- what the test sets ----

    def answer(self, path, body=None, status=200):
        """Answers the requests of the path with this status and body: a dict or list is sent as JSON, a str or bytes
        as it is, a function is called for every request and returns one of them. None with status 200 = the default
        answer of the path again."""
        with self.lock:
            if body is None and status == 200:
                self.answers.pop(path, None)
            else:
                self.answers[path] = (status, body)

    def set_update(self, zpam=(), block=(), update=None):
        """Sets the answer of the update check. zpam: names of files of files_dir, the current zPAM (manifest);
        block: zPAM versions that must not be loaded; update: the "update" object, for example
        {"available": "1", "url": master.url + "/libCoD2x.so", "version": "1.4.9.9"} - default no update."""
        answer = {"update": update or {"available": "0"}}
        if zpam or block:
            files = [file_entry(os.path.join(self.files_dir, name), "%s/%s" % (self.url, name)) for name in zpam]
            answer["zpam"] = {"files": files, "block": list(block)}
        self.answer(CHECK, answer)

    def clear(self):
        """Forgets the recorded requests and downloads."""
        with self.lock:
            del self.requests[:]
            del self.downloads[:]

    # ---- what the test reads ----

    def requests_to(self, path):
        """The recorded requests of the path."""
        with self.lock:
            return [r for r in self.requests if r["path"] == path]

    @property
    def checks(self):
        """What the update checks sent (the parsed JSON of each)."""
        return [r["body"] for r in self.requests_to(CHECK)]

    def close(self):
        self.server.shutdown()
        self.server.server_close()

    # ---- the server ----

    def handle(self, handler, method):
        path = handler.path.split("?")[0]
        raw = handler.rfile.read(int(handler.headers.get("Content-Length") or 0))
        try:
            body = json.loads(raw.decode("utf-8")) if raw else None
        except ValueError:
            body = None
        with self.lock:
            answer = self.answers.get(path)

        if answer:
            status, data = answer
            if callable(data):
                data = data()
        elif path.startswith(TELEMETRY):
            status, data = 200, {}
        else:
            status, data = self.read_file(path) if method == "GET" else (404, None)

        content_type = "application/octet-stream"
        if isinstance(data, (dict, list)):
            data, content_type = json.dumps(data).encode(), "application/json"
        elif isinstance(data, str):
            data, content_type = data.encode("utf-8"), "text/html"
        data = data or b""

        with self.lock:
            self.requests.append({"method": method, "path": path, "body": body, "raw": raw, "status": status})
        if self.verbose:
            print("%s %s %s -> %d%s" % (time.strftime("%H:%M:%S"), method, path, status,
                                        "\n    " + raw.decode("utf-8", "replace") if raw else ""), flush=True)

        handler.send_response(status)
        handler.send_header("Content-Type", content_type)
        handler.send_header("Content-Length", str(len(data)))
        handler.end_headers()
        rate = self.rate
        try:
            if not rate:
                handler.wfile.write(data)
            else:
                # Slow mode: a tenth of the rate every tenth of a second
                step = max(1, rate // 10)
                start = time.time()
                for sent in range(0, len(data), step):
                    handler.wfile.write(data[sent:sent + step])
                    handler.wfile.flush()
                    time.sleep(max(0, start + (sent + step) / float(rate) - time.time()))
        except (OSError, ssl.SSLError):
            pass    # the game closed the connection

    def read_file(self, path):
        """A file of files_dir, by its name only (by_path: by its path). The name is recorded also when it is not there."""
        name = os.path.basename(path)
        with self.lock:
            self.downloads.append(name)
        parts = [p for p in path.split("/") if p] if self.by_path else [name]
        file_path = os.path.join(self.files_dir, *parts) if self.files_dir and name and ".." not in parts else ""
        if not os.path.isfile(file_path):
            return 404, None
        with open(file_path, "rb") as f:
            return 200, f.read()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--files", default=None, help="folder with the files to download")
    parser.add_argument("--zpam", default="", help="names of the files of the zPAM manifest (in --files), comma separated")
    parser.add_argument("--block", default="", help="blocked zPAM versions, comma separated")
    parser.add_argument("--check", default=None, help="JSON file used as the answer of the update check")
    parser.add_argument("--check-status", type=int, default=200, help="status of the update check, for example 500")
    args = parser.parse_args()

    master = FakeMaster(args.files, args.port, verbose=True)
    if args.check:
        def read_answer():
            with open(args.check, "rb") as f:
                return f.read()
        master.answer(CHECK, read_answer, args.check_status)
    elif args.check_status != 200:
        master.answer(CHECK, status=args.check_status)
    else:
        master.set_update([n for n in args.zpam.split(",") if n], [n for n in args.block.split(",") if n])

    print("Fake master server: %s  (server: +set sv_updateUrl %s)" % (master.url, master.check_url), flush=True)
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        pass
    master.close()


if __name__ == "__main__":
    sys.exit(main())
