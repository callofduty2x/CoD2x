"""
End-to-end test of the match system (src/shared/match.cpp, gsc_match.cpp) on a dedicated server with the test mod
tests/mods/test_match, the local match server (tools/match_server, match "5v5", with a token) and bots with match logins.

  1. match create errors: unknown match (404), missing token (401), invalid match data (each error is uploaded to the
     match server), no match server, a match server slower than the 5 s timeout
  2. match create: the first map loads, the match is active, a second create is refused, sv_hideServerIp from the data
  3. matchGetData: ids, names, team tags and other values of the match data, maps and players as arrays
  4. Logins: matchPlayerIsAllowed / matchPlayerGetData of players in team 1, team 2, with an unknown login, without a login
  5. Progress: matchSetData / matchPlayerSetData / matchUploadData - what the match server receives, the error callback
     (match server answers 500), matchClearData
  6. matchRedownloadData: a player added to the match data is allowed, a changed match id / map rotation is refused
     (error uploaded, the old data stays)
  7. Map change: the match and its progress data stay
  8. matchCancel(reason) -> fast_restart, error "Match canceled" uploaded, the match functions return false afterwards
  9. match cancel (console command), matchFinish (players kicked, nothing uploaded)
 10. A client (a window, not with --keep): match create in the startup config with maps of zpam_maps_vX.iwd in main, a
     missing map is still refused

Needs a debug build (the pipe and the GSC method test_playerSetUserinfo exist only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_match.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: console_mp.log, games_mp.log, the match server log and its uploads in DIR (default
bin/windows/mods/test/match_results).
"""

import argparse
import copy
import json
import os
import re
import socket
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, match_control, match_requests, match_url, request, wait_until  # noqa: E402

TOKEN = "test-token"
TOKEN_HEADER = "X-Auth-Token: " + TOKEN
MATCH_FILE = os.path.join(testlib.ROOT, "tools", "match_server", "matches", "5v5.json")


class ConsoleLog:
    """console_mp.log of the server (logfile 2 writes every line at once); waits only see lines after a mark."""

    def __init__(self, path):
        self.path = path

    def mark(self):
        return os.path.getsize(self.path) if os.path.exists(self.path) else 0

    def since(self, mark):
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
            raise RuntimeError("timeout waiting for /%s/ in console_mp.log" % pattern)
        return found


class Server:
    """The dedicated server under test: console commands, GSC commands of the gametype, match create."""

    def __init__(self, pipe, log):
        self.pipe = pipe
        self.log = log
        self.seq = 0

    def cmd(self, line, reply_timeout=None):
        return request(self.pipe, line, reply_timeout)

    def gsc(self, command, timeout=20):
        """Runs a command of the gametype (scr_test_cmd), returns its results {key: value}."""
        self.seq += 1
        mark = self.log.mark()
        self.cmd('set scr_test_cmd "%d %s"' % (self.seq, command))
        self.log.wait(r"^DONE %d\s*$" % self.seq, mark, timeout)
        results = {}
        for m in re.finditer(r"^RESULT %d ([^=\r\n]+)=(.*?)\r?$" % self.seq, self.log.since(mark), re.MULTILINE):
            results[m.group(1)] = m.group(2)
        if "error" in results:
            raise RuntimeError("GSC command %r: %s" % (command, results["error"]))
        return results

    def create(self, match_id, header=TOKEN_HEADER, url=None):
        """match create; returns the log mark from before it."""
        mark = self.log.mark()
        line = 'match create "%s"' % (url or match_url(match_id))
        if header:
            line += ' "%s"' % header
        self.cmd(line)
        return mark

    def status_inactive(self):
        return any("No match is currently active." in line for line in self.cmd("match status"))

    def dvar(self, name):
        for line in self.cmd("!dvar " + name):
            if line.startswith("value="):
                return line[len("value="):]
        return None


def expect(results, expected, what):
    """Checks every expected key of the results, one check per key."""
    for key, value in expected.items():
        got = results.get(key)
        check(got == value, "%s: %s = %r%s" % (what, key, got, "" if got == value else " (expected %r)" % value))


def last_post(match_id, kind, count_before):
    """The body of the newest POST of the type, waiting for one more than count_before; None if none came."""
    def posts():
        return [r["body"] for r in match_requests(match_id, "POST") if r["body"] and r["body"].get("type") == kind]
    found = wait_until(lambda: len(posts()) > count_before, 10)
    return posts()[-1] if found else None


def count_posts(match_id, kind):
    return len([r for r in match_requests(match_id, "POST") if r["body"] and r["body"].get("type") == kind])


def player_entry(data, uuid):
    for p in data.get("players", []):
        if p.get("uuid") == uuid:
            return p
    return {}


# ---------------------------------------------------------------------------------------------------------------------

def test_create_errors(s, match):
    print("--- match create errors", flush=True)

    mark = s.create("nope")
    s.log.wait(r"Match creating error, invalid status of downloading data: 404", mark)
    check(s.status_inactive(), "unknown match (404): no match")

    mark = s.create("5v5", header=None)
    s.log.wait(r"Match creating error, invalid status of downloading data: 401", mark)
    check(s.status_inactive(), "missing token (401): no match")

    invalid = []
    data = copy.deepcopy(match); del data["matchId"]
    invalid.append(("invalid-nomatchid", json.dumps(data), "Missing or invalid 'matchId'"))
    data = copy.deepcopy(match); data["maps"] = ["mp_toujane", "mp_nonexistent"]
    invalid.append(("invalid-map", json.dumps(data), "Map 'mp_nonexistent' does not exist on the server"))
    data = copy.deepcopy(match); data["maps"] = ["mp_toujane"] * 6
    invalid.append(("invalid-toomanymaps", json.dumps(data), "Too many maps (max 5)"))
    data = copy.deepcopy(match); data["team2"]["players"] = []
    invalid.append(("invalid-noplayers", json.dumps(data), "Team 2 has no players"))
    data = copy.deepcopy(match); del data["team1"]["name"]
    invalid.append(("invalid-teamname", json.dumps(data), "Invalid team name"))
    invalid.append(("invalid-json", "this is not json", "Missing or invalid 'matchId'"))
    for match_id, body, message in invalid:
        match_control("PUT", match_id, "data", body)
        mark = s.create(match_id)
        s.log.wait(r"Match creating error, failed to parse match data", mark)
        error = last_post(match_id, "error", 0)
        check(error is not None and error.get("error") == "Failed to parse match data" and error.get("errorMessage") == message,
              "%s: error uploaded %s" % (match_id, json.dumps(error)))
        check(s.status_inactive(), "%s: no match" % match_id)

    with socket.socket() as sock:       # a free port, nobody listens on it after it is closed
        sock.bind(("127.0.0.1", 0))
        free_port = sock.getsockname()[1]
    mark = s.create("5v5", url="http://127.0.0.1:%d/match/5v5" % free_port)
    s.log.wait(r"Match creating error while downloading data", mark)
    check(s.status_inactive(), "no match server: no match")

    # Slower than the timeout of match_frame (5 s): the late answer is ignored
    match_control("PUT", "slow", "data", json.dumps(match))
    match_control("PUT", "slow", "response", {"delay": 7})
    mark = s.create("slow")
    found = s.log.wait(r"Match (\w+) timed out", mark, 10)
    check(found.group(1) == "downloading", "slow match server: 'Match %s timed out'" % found.group(1))
    time.sleep(3)   # the answer comes after 7 s
    check(s.status_inactive() and "Loading first map" not in s.log.since(mark), "slow match server: the late answer is ignored")
    match_control("DELETE", "slow", "response")


def test_create(s):
    print("--- match create 5v5", flush=True)
    gets = len(match_requests("5v5", "GET"))
    mark = s.create("5v5")
    s.log.wait(r"Match started successfully", mark, 30)
    s.log.wait(r"^READY map=mp_toujane activated=1", mark, 30)
    check(True, "match 5v5 started on mp_toujane")
    check(re.search(r"^EVENT onStartGameType activated=1 map=mp_toujane", s.log.since(mark), re.MULTILINE) is not None,
          "onStartGameType: the match is activated")
    new = match_requests("5v5", "GET")[gets:]
    check(len(new) == 1 and new[0]["token"] == TOKEN and new[0]["status"] == 200, "match data downloaded once with the token: %s" % new)
    check(s.dvar("sv_hideServerIp") == "1", "hideServerIp: sv_hideServerIp = %s" % s.dvar("sv_hideServerIp"))
    check(s.dvar("sv_matchActive") == "1", "sv_matchActive in the match: %s" % s.dvar("sv_matchActive"))

    mark = s.create("5v5")
    s.log.wait(r"Match is already in progress, cancel it first", mark)
    check(True, "second match create refused")


def test_get_data(s, match):
    print("--- matchGetData", flush=True)
    t1, t2 = match["team1"], match["team2"]
    results = s.gsc("get match_id team1_id team2_id team1_name team2_name team1_tag team2_tag playersCount demoUploadURL "
                    "hideServerIp maps team1_player_uuids team1_player_names team2_player_uuids team2_player_names unknownKey")
    expect(results, {
        "match_id": match["matchId"],
        "team1_id": t1["id"], "team2_id": t2["id"],
        "team1_name": t1["name"], "team2_name": t2["name"],
        "team1_tag": t1["tag"], "team2_tag": t2["tag"],
        "playersCount": str(match["playersCount"]),
        "demoUploadURL": match["demoUploadURL"],
        "hideServerIp": "true",
        "maps": ",".join(match["maps"]),
        "team1_player_uuids": ",".join(p["uuid"] for p in t1["players"]),
        "team1_player_names": ",".join(p["name"] for p in t1["players"]),
        "team2_player_uuids": ",".join(p["uuid"] for p in t2["players"]),
        "team2_player_names": ",".join(p["name"] for p in t2["players"]),
        "unknownKey": "",
    }, "matchGetData")


def test_logins(s):
    print("--- logins", flush=True)
    mark = s.log.mark()
    s.gsc("bots tc-a1 tc-b1 nobody -")
    keys = "uuid name team team_name country debug"
    expect(s.gsc("player tc-a1 " + keys), {"allowed": "1", "uuid": "tc-a1", "name": "A1", "team": "team1", "team_name": "Team A",
                                          "country": "CZ", "debug": ""}, "tc-a1 (team 1)")
    expect(s.gsc("player tc-b1 " + keys), {"allowed": "1", "uuid": "tc-b1", "name": "B1", "team": "team2", "team_name": "Team B",
                                          "country": "DE"}, "tc-b1 (team 2)")
    expect(s.gsc("player nobody " + keys), {"allowed": "0", "uuid": "nobody", "team": "", "team_name": "",
                                           "debug": "Player's UUID is not part of any team"}, "unknown login")
    expect(s.gsc("player - " + keys), {"allowed": "0", "uuid": "", "team": "",
                                      "debug": "Player did not login with /match login <uuid>"}, "no login")
    connects = len(re.findall(r"^EVENT onConnecting ", s.log.since(mark), re.MULTILINE))
    check(connects == 4, "onConnecting for each bot: %d" % connects)


def test_progress(s, match):
    print("--- progress uploads", flush=True)
    expect(s.gsc("set team1_score 3 team2_score 1"), {"ok": "1"}, "matchSetData")
    expect(s.gsc("get team1_score team2_score"), {"team1_score": "3", "team2_score": "1"}, "matchGetData after matchSetData")
    expect(s.gsc("pset tc-a1 kills 5 deaths 2"), {"ok": "1"}, "matchPlayerSetData")
    s.gsc("pset tc-b1 kills 1")
    expect(s.gsc("player tc-a1 kills deaths"), {"kills": "5", "deaths": "2"}, "matchPlayerGetData after matchPlayerSetData")

    before = count_posts("5v5", "data")
    expect(s.gsc("upload"), {"ok": "1", "result": "done"}, "matchUploadData")
    data = last_post("5v5", "data", before) or {}
    t1 = match["team1"]
    expect(data, {"match_id": match["matchId"], "team1_id": t1["id"], "team1_name": t1["name"], "team1_tag": t1["tag"],
                  "playersCount": str(match["playersCount"]), "team1_score": "3", "team2_score": "1"}, "uploaded data")
    check(re.match(r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d", data.get("start_time", "")) is not None, "uploaded start_time %r" % data.get("start_time"))
    a1 = player_entry(data, "tc-a1")
    expect(a1, {"key": "UUID_tc-a1", "name": "A1", "team": "team1", "team_name": "Team A", "country": "CZ", "kills": "5", "deaths": "2"},
           "uploaded player tc-a1")
    check(re.match(r"^\d{4}-\d\d-\d\dT", a1.get("first_time", "")) is not None, "uploaded player tc-a1: first_time %r" % a1.get("first_time"))
    expect(player_entry(data, "tc-b1"), {"team": "team2", "kills": "1"}, "uploaded player tc-b1")

    # The match server fails: the error callback gets the reason
    match_control("PUT", "5v5", "response", {"postStatus": 500})
    expect(s.gsc("upload"), {"ok": "1", "result": "error:Invalid status: 500"}, "matchUploadData, match server answers 500")
    match_control("DELETE", "5v5", "response")

    # matchClearData: nothing is left to upload
    expect(s.gsc("clear"), {"ok": "1"}, "matchClearData")
    before = count_posts("5v5", "data")
    s.gsc("upload")
    data = last_post("5v5", "data", before) or {}
    check(data.get("players") == [] and "team1_score" not in data, "uploaded data after matchClearData: %s" % json.dumps(data))
    s.gsc("set team1_score 3 team2_score 1")


def test_redownload(s, match):
    print("--- matchRedownloadData", flush=True)
    s.gsc("bots tc-a7")
    expect(s.gsc("player tc-a7 team"), {"allowed": "0", "team": ""}, "tc-a7 before it is added to the match data")

    data = copy.deepcopy(match)
    data["team1"]["players"].append({"uuid": "tc-a7", "name": "A7 late"})
    match_control("PUT", "5v5", "data", json.dumps(data))
    expect(s.gsc("redownload"), {"ok": "1"}, "matchRedownloadData")
    allowed = wait_until(lambda: s.gsc("player tc-a7 team name") .get("allowed") == "1", 10)
    expect(s.gsc("player tc-a7 team name"), {"allowed": "1", "team": "team1", "name": "A7 late"},
           "tc-a7 after the redownload%s" % ("" if allowed else " (never allowed)"))

    refused = [("matchId", "other-match", "Match ID does not match the original one"),
               ("maps", ["mp_toujane", "mp_carentan"], "Map rotation does not match the original one"),
               ("maps", ["mp_toujane"], "Number of maps does not match the original one")]
    for key, value, message in refused:
        changed = copy.deepcopy(data)
        changed[key] = value
        changed["team1"]["players"] = match["team1"]["players"]     # tc-a7 removed, must not be applied
        match_control("PUT", "5v5", "data", json.dumps(changed))
        before = count_posts("5v5", "error")
        s.gsc("redownload")
        error = last_post("5v5", "error", before)
        check(error is not None and error.get("error") == "Match redownloading error" and error.get("errorMessage") == message,
              "redownload with another %s refused: %s" % (key, json.dumps(error)))
        expect(s.gsc("player tc-a7"), {"allowed": "1"}, "tc-a7 still allowed (old match data kept)")

    match_control("DELETE", "5v5", "data")
    s.gsc("redownload")
    gone = wait_until(lambda: s.gsc("player tc-a7").get("allowed") == "0", 10)
    check(gone, "redownload of the original data: tc-a7 not allowed any more")


def test_map_change(s):
    print("--- map change", flush=True)
    mark = s.log.mark()
    s.cmd("map mp_burgundy", reply_timeout=60)
    s.log.wait(r"^READY map=mp_burgundy activated=1", mark, 60)
    text = s.log.since(mark)
    check(re.search(r"^EVENT onStopGameType fromScript=0 bComplete=1 shutdown=0 source=map activated=1", text, re.MULTILINE) is not None,
          "onStopGameType: source=map, match active")
    check("Match started successfully" not in text, "the match is not started again")
    expect(s.gsc("get match_id team1_score"), {"match_id": "test-5v5", "team1_score": "3"}, "after the map change")


def test_cancel_gsc(s):
    print("--- matchCancel", flush=True)
    before = count_posts("5v5", "error")
    mark = s.log.mark()
    expect(s.gsc("cancel test reason"), {"ok": "1"}, "matchCancel(reason)")
    s.log.wait(r"^READY map=mp_burgundy activated=0", mark, 60)
    text = s.log.since(mark)
    check(re.search(r"^EVENT onStopGameType fromScript=0 bComplete=1 shutdown=0 source=fast_restart activated=1", text, re.MULTILINE) is not None,
          "onStopGameType: source=fast_restart, match still active")
    check("Match ended." in text, "'Match ended.' printed")
    error = last_post("5v5", "error", before)
    check(error is not None and error.get("error") == "Match canceled" and error.get("errorMessage") == "Match was canceled. Reason: test reason",
          "cancel uploaded: %s" % json.dumps(error))
    check(s.status_inactive(), "match status: no match")
    check(s.dvar("sv_hideServerIp") == "0", "sv_hideServerIp restored: %s" % s.dvar("sv_hideServerIp"))
    check(s.dvar("sv_matchActive") == "0", "sv_matchActive after the cancel: %s" % s.dvar("sv_matchActive"))
    expect(s.gsc("activated"), {"activated": "0"}, "matchIsActivated after the cancel")
    expect(s.gsc("get match_id"), {"match_id": "0"}, "matchGetData without a match (false)")
    expect(s.gsc("set a b"), {"ok": "0"}, "matchSetData without a match")
    expect(s.gsc("upload"), {"ok": "0"}, "matchUploadData without a match")
    expect(s.gsc("redownload"), {"ok": "0"}, "matchRedownloadData without a match")
    expect(s.gsc("cancel"), {"ok": "0"}, "matchCancel without a match")
    expect(s.gsc("finish"), {"ok": "0"}, "matchFinish without a match")


def start_match(s, what):
    mark = s.create("5v5")
    s.log.wait(r"^READY map=mp_toujane activated=1", mark, 60)
    check(True, "%s: match 5v5 started again" % what)


def test_cancel_console(s):
    print("--- match cancel (console)", flush=True)
    start_match(s, "match cancel")
    before = count_posts("5v5", "error")
    mark = s.log.mark()
    s.cmd("match cancel")
    s.log.wait(r"^READY map=mp_toujane activated=0", mark, 60)
    error = last_post("5v5", "error", before)
    check(error is not None and error.get("errorMessage") == "Match was canceled. Reason: console command",
          "match cancel uploaded: %s" % json.dumps(error))


def test_finish(s):
    print("--- matchFinish", flush=True)
    start_match(s, "matchFinish")
    s.gsc("bots tc-a1 tc-b1")
    before = count_posts("5v5", "error")
    mark = s.log.mark()
    expect(s.gsc("finish"), {"ok": "1"}, "matchFinish")
    s.log.wait(r"^READY map=mp_toujane activated=0", mark, 60)
    check("Match finished successfully." in s.log.since(mark), "'Match finished successfully.' printed")
    expect(s.gsc("removebots"), {"removed": "0"}, "the players were kicked")
    time.sleep(1)
    check(count_posts("5v5", "error") == before, "matchFinish uploads no error")


def test_client_startup(match, out_dir):
    """A client creates the match in its startup config, before any map is loaded: only the stock IWD files are loaded in
    the menu, the maps are in zpam_maps_vX.iwd in main (not loaded there). Returns the session."""
    print("--- client: match create in the startup config, maps of zPAM", flush=True)
    maps = dict(match, maps=["mp_toujane_fix", "mp_burgundy_fix"])
    missing = dict(match, maps=["mp_toujane_fix", "mp_nonexistent"])

    with testlib.Session("test_match", out_dir, match_server=True, match_token=TOKEN) as session:
        match_control("PUT", "zpam-maps", "data", json.dumps(maps))
        match_control("PUT", "zpam-missing", "data", json.dumps(missing))
        startup_cfg = os.path.join(testlib.TEST_DIR, "test_match_startup.cfg")
        with open(startup_cfg, "w") as f:
            f.write('match create "%s" "%s"\n' % (match_url("zpam-maps"), TOKEN_HEADER))

        if os.path.exists(testlib.CONSOLE_LOG):
            os.remove(testlib.CONSOLE_LOG)      # the log of the previous session
        log = ConsoleLog(testlib.CONSOLE_LOG)
        s = Server(session.start_game("+exec", "test_match_startup.cfg"), log)
        found = log.wait(r"^READY map=(\w+) activated=1|failed to parse match data", 0, 60)
        os.remove(startup_cfg)
        check(found.group(1) == "mp_toujane_fix", "startup config: the match started on mp_toujane_fix (%s)" % found.group(0))
        check(count_posts("zpam-maps", "error") == 0, "startup config: no error uploaded")

        # Back in the menu: the files of the listen server are loaded again, only the missing map is refused
        s.cmd("match cancel")
        s.log.wait(r"^READY map=mp_toujane_fix activated=0", 0, 60)
        try:
            s.cmd("disconnect")
        except RuntimeError:
            pass    # the server of the game is shut down with Com_Error ("command aborted")
        time.sleep(2)
        mark = s.create("zpam-missing")
        s.log.wait(r"Match creating error, failed to parse match data", mark)
        error = last_post("zpam-missing", "error", 0) or {}
        check(error.get("errorMessage") == "Map 'mp_nonexistent' does not exist on the server",
              "menu: only the missing map is refused: %s" % json.dumps(error))
        check(s.status_inactive(), "menu: no match")

    return session


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "match_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the server at the end")
    args = parser.parse_args()

    with open(MATCH_FILE, "r", encoding="utf-8") as f:
        match = json.load(f)

    log = ConsoleLog(testlib.CONSOLE_LOG)
    with testlib.Session("test_match", args.out, match_server=True, match_token=TOKEN, dedicated=True, keep=args.keep) as session:
        s = Server(session.start_game(), log)
        check(s.status_inactive(), "no match at the start")

        test_create_errors(s, match)
        test_create(s)
        test_get_data(s, match)
        test_logins(s)
        test_progress(s, match)
        test_redownload(s, match)
        test_map_change(s)
        test_cancel_gsc(s)
        test_cancel_console(s)
        test_finish(s)

    # The kept (or crashed) server still uses the ports and the log
    if not args.keep and not session.crashed:
        session = test_client_startup(match, os.path.join(args.out, "client"))

    return session.exit_code()


if __name__ == "__main__":
    sys.exit(main())
