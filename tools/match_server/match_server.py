"""
Local match server for CoD2x matches (src/shared/match.cpp) - manual testing and automated tests.

The game uses one URL per match (`match create "<url>" ["Header: value|Header2: value"]`):
  GET  <url>   the match data (on "match create", and again on a redownload - GSC matchRedownloadData)
  POST <url>   the progress of the match ({"type": "data", ...}, GSC matchUploadData) or an error
               ({"type": "error", "error": ..., "errorMessage": ...}: bad match data, canceled match, server error)

Here the URL is http://127.0.0.1:<port>/match/<id> and the match data is the file matches/<id>.json next to this
script (or in --matches DIR). The file is read again on every GET, so editing it while a match runs tests the
redownload (e.g. a player added to a team; the match id and the maps must stay the same).
Every POST is printed and saved as <out>/<id>/<number>_<type>.json, the last data upload also as <out>/<id>/last_data.json.

  GET  /                the matches and their URLs

Control API for automated tests (no token needed, nothing is saved):
  PUT    /control/<id>/data       serve this body as the match data of <id> instead of the file (also a new id; sent as
                                  it is, invalid match data too)
  DELETE /control/<id>/data       serve the file again
  PUT    /control/<id>/response   {"getStatus": 500, "postStatus": 500, "delay": 6.5} - answer GET / POST of <id> with
                                  this status (without the normal body) and / or after delay seconds
  DELETE /control/<id>/response   normal answers again
  GET    /control/<id>/requests   every request of <id> so far: [{"method", "status", "token", "body"}] (body parsed JSON
                                  of a POST, else null)
  DELETE /control/<id>/requests   forget them

Usage (Python 3, standard library only):
  python tools/match_server/match_server.py                         http://127.0.0.1:28999/match/<id>
  python tools/match_server/match_server.py --port 28998 --token secret --out D:/uploads
In the game (server console):
  match create "http://127.0.0.1:28999/match/5v5"
  match create "http://127.0.0.1:28999/match/5v5" "X-Auth-Token: secret"        with --token secret
In the game (client of a player in the match, before connecting):
  match login tc-a1

Matches (matches/*.json):
  5v5      a cup match: two maps (mp_toujane, mp_burgundy), two teams of 5 players + 1 substitute (logins tc-a1 .. tc-a6,
           tc-b1 .. tc-b6), team tags, extra player / team / match values, hideServerIp
"""

import argparse
import http.server
import json
import os
import re
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
MATCH_URL = re.compile(r"^/match/([A-Za-z0-9_.-]+)/?$")
CONTROL_URL = re.compile(r"^/control/([A-Za-z0-9_.-]+)/(data|response|requests)/?$")


class MatchServer(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, matches_dir, out_dir, token):
        super().__init__(address, Handler)
        self.matches_dir = matches_dir
        self.out_dir = out_dir
        self.token = token
        self.lock = threading.Lock()
        self.uploads = {}       # match id -> number of saved uploads
        self.data = {}          # match id -> match data set by the control API (instead of the file)
        self.responses = {}     # match id -> {"getStatus", "postStatus", "delay"}
        self.requests = {}      # match id -> list of requests

    def match_file(self, match_id):
        return os.path.join(self.matches_dir, match_id + ".json")

    def match_ids(self):
        files = [f[:-5] for f in os.listdir(self.matches_dir) if f.endswith(".json")]
        with self.lock:
            return sorted(set(files) | set(self.data))

    def match_data(self, match_id):
        """The match data of the id (control API first, then the file), None if there is none."""
        with self.lock:
            if match_id in self.data:
                return self.data[match_id]
        if os.path.isfile(self.match_file(match_id)):
            with open(self.match_file(match_id), "r", encoding="utf-8") as f:
                return f.read()
        return None

    def record(self, match_id, entry):
        with self.lock:
            self.requests.setdefault(match_id, []).append(entry)

    def save_upload(self, match_id, kind, body):
        """Saves a POST body as <out>/<id>/<number>_<type>.json (and last_data.json), returns the path."""
        folder = os.path.join(self.out_dir, match_id)
        with self.lock:
            os.makedirs(folder, exist_ok=True)
            number = self.uploads.get(match_id, 0) + 1
            self.uploads[match_id] = number
            path = os.path.join(folder, "%03d_%s.json" % (number, kind))
            with open(path, "w", encoding="utf-8") as f:
                f.write(body)
            if kind == "data":
                with open(os.path.join(folder, "last_data.json"), "w", encoding="utf-8") as f:
                    f.write(body)
        return path


class Handler(http.server.BaseHTTPRequestHandler):
    server: MatchServer

    def _send(self, status, body):
        data = body.encode("utf-8") if isinstance(body, str) else json.dumps(body, indent=2).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def _body(self):
        length = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(length).decode("utf-8", "replace")

    def _path(self):
        return self.path.split("?")[0]

    # ---- the game's requests

    def _match(self, method, body):
        """GET / POST of a match URL: checks, test responses, records the request. Returns the match id to answer
        normally, or None when it was answered already."""
        m = MATCH_URL.match(self._path())
        if not m:
            self._send(404, {"error": "unknown URL, use /match/<id>", "matches": self.server.match_ids()})
            return None
        match_id = m.group(1)
        token = self.headers.get("X-Auth-Token")
        parsed = None
        if method == "POST":
            try:
                parsed = json.loads(body)
            except ValueError:
                pass
        entry = {"method": method, "status": 200, "token": token, "body": parsed}
        self.server.record(match_id, entry)

        with self.server.lock:
            response = dict(self.server.responses.get(match_id, {}))
        if response.get("delay"):
            time.sleep(float(response["delay"]))

        status = None
        if self.server.token is not None and token != self.server.token:
            status, reply = 401, {"error": "missing or wrong X-Auth-Token"}
        elif self.server.match_data(match_id) is None:
            status, reply = 404, {"error": "no match '%s'" % match_id, "matches": self.server.match_ids()}
        elif response.get(method.lower() + "Status"):
            status, reply = int(response[method.lower() + "Status"]), {"error": "test response"}
        if status is not None:
            entry["status"] = status
            print("[%s] %s answered %d" % (match_id, method, status), flush=True)
            self._send(status, reply)
            return None
        return match_id

    def do_GET(self):
        path = self._path()
        if path == "/":
            host = "http://%s:%d" % self.server.server_address[:2]
            self._send(200, {m: host + "/match/" + m for m in self.server.match_ids()})
            return
        if path.startswith("/control/"):
            self._control("GET", None)
            return
        match_id = self._match("GET", None)
        if match_id is not None:
            self._send(200, self.server.match_data(match_id))

    def do_POST(self):
        body = self._body()
        match_id = self._match("POST", body)
        if match_id is None:
            return
        try:
            data = json.loads(body)
            kind = data.get("type") if isinstance(data, dict) else None
        except ValueError:
            data, kind = None, None
        if kind not in ("data", "error"):
            path = self.server.save_upload(match_id, "invalid", body)
            print("[%s] POST invalid JSON or type, saved %s" % (match_id, path), flush=True)
            self._send(400, {"error": "expected JSON with type 'data' or 'error'"})
            return
        path = self.server.save_upload(match_id, kind, body)
        if kind == "error":
            print("[%s] ERROR %s: %s" % (match_id, data.get("error"), data.get("errorMessage")), flush=True)
        else:
            players = data.get("players") or []
            info = ", ".join("%s=%s" % (k, v) for k, v in data.items() if k not in ("type", "players"))
            print("[%s] data: %s, %d players (%s)" % (match_id, info, len(players), os.path.basename(path)), flush=True)
        self._send(200, {"status": "ok"})

    # ---- control API

    def do_PUT(self):
        self._control("PUT", self._body())

    def do_DELETE(self):
        self._control("DELETE", None)

    def _control(self, method, body):
        m = CONTROL_URL.match(self._path())
        if not m:
            self._send(404, {"error": "unknown URL, use /control/<id>/data|response|requests"})
            return
        match_id, what = m.groups()
        server = self.server
        if method == "PUT" and what == "data":
            with server.lock:
                server.data[match_id] = body    # served as sent, also invalid match data (tests of the errors)
            print("[%s] control: data set" % match_id, flush=True)
            self._send(200, {"status": "ok"})
        elif method == "PUT" and what == "response":
            try:
                value = json.loads(body)
            except ValueError as e:
                self._send(400, {"error": "invalid JSON: %s" % e})
                return
            with server.lock:
                server.responses[match_id] = value
            print("[%s] control: %s set" % (match_id, what), flush=True)
            self._send(200, {"status": "ok"})
        elif method == "DELETE":
            with server.lock:
                {"data": server.data, "response": server.responses, "requests": server.requests}[what].pop(match_id, None)
            print("[%s] control: %s reset" % (match_id, what), flush=True)
            self._send(200, {"status": "ok"})
        elif method == "GET" and what == "requests":
            with server.lock:
                self._send(200, list(server.requests.get(match_id, [])))
        else:
            self._send(405, {"error": "%s is not allowed on %s" % (method, what)})

    def log_message(self, fmt, *args):
        print("%s %s" % (self.address_string(), fmt % args), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=28999)
    parser.add_argument("--host", default="127.0.0.1", help="address to listen on (default only this computer)")
    parser.add_argument("--matches", default=os.path.join(HERE, "matches"), help="folder with <id>.json match data")
    parser.add_argument("--out", default=os.path.join(HERE, "uploads"), help="folder for the saved uploads")
    parser.add_argument("--token", help="require the header X-Auth-Token with this value")
    args = parser.parse_args()

    try:
        server = MatchServer((args.host, args.port), os.path.abspath(args.matches), os.path.abspath(args.out), args.token)
    except OSError as e:
        print("Can not listen on %s:%d: %s" % (args.host, args.port, e), file=sys.stderr)
        return 1
    print("Match server on http://%s:%d/match/<id>, matches: %s, uploads: %s" % (
        args.host, args.port, ", ".join(server.match_ids()) or "(none)", server.out_dir), flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
