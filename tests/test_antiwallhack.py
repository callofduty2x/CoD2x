"""
End-to-end test of the anti-wallhack visibility test (src/shared/antiwallhack.cpp), test mod tests/mods/test_antiwallhack,
driven through the control pipe of the debug game (tests/testlib.py, tools/game_pipe.py).

The server tests for every pair of players if the viewer can see the target (sv_antiWallhack_debug 1). The console
command antiwallhack_status prints the result of every pair, how many players sv_antiWallhack 1 sent in the snapshots
and how many it hid, and what your client has of the other players.

basic - the bots are placed, the result is read:
  front     the 2 bots stand in a row in front of you      -> you see both, both see you, they are in your snapshots
  behind    the 2 bots stand in the streets behind houses  -> you see none of them, none sees you, they are hidden
  front     back in front of you                            -> visible again
the snapshots once more without the overlay (sv_antiWallhack_debug 0), as on a real server, and
  frozen    your client keeps a hidden bot as a copy that is not drawn and stays where the bot was when it got hidden
            (its sounds are played there), while the bot moves on the server; seen again, the bot is where it really is

move - two fast runs in real time, every server frame is logged by the server (sv_antiWallhack_debug 4): the result of the
test ("seen" / "held" / "hidden") and "now" - the plain line of sight between the players without any margin. The test has
to say seen before the line of sight opens, never after:
  bot_moves   you stand in the main street, the bot goes in a straight line out of a side street in front of you
  you_walk    the bot stands in the side street behind the corner of a house, you walk forward along the main street
              past that corner and stop

     time  test    now  you at              bot at
    12350  hidden  0    400 1300 -3         970 1161 -22
    12400  seen    0    400 1300 -3         970 1171 -22      <- the test says seen
    ...
    12650  seen    1    400 1300 -3         970 1218 -22      <- the line of sight opens, 250 ms / 47 units later

pixels (only with --only pixels, slow) - the same two corners in steps of 10 units, compared with what is really on the
screen: a screenshot with the bot and one without it (the bot is moved to the sky), the pixels that differ are the bot.
The test must say "visible" in every step with such pixels:
  bot_peeks   you stand, the bot comes out of a side street
  you_peek    the bot stands in the side street, you walk along the main street past its corner

    step  bot at             you at            test                        pixels of the bot
      14  970 1040 -17       400 1300 6        hidden                      0
      15  970 1050 -17       400 1300 6        visible eye 1 point 8 side 0  0
      ...
      19  970 1090 -17       400 1300 6        visible eye 0 point 4 side 1  38

perf (only with --only perf) - the cost of the test: bots are added (--bots, default 9 = 10 players = 90 pairs) in two
teams and all the players are put to the team deathmatch spawnpoints of the map (--map, default mp_toujane), the same
ones every run. Measured for --seconds twice, with the bots standing and with the bots running forward and back, and
printed (console command antiwallhack_perf): average time of a server frame, the part of the poses, traces, and the
pairs by the step of the test that ended them. The times are of the debug build (no optimization), compare them only
with each other.

     scenario        ms    poses    traces   seen  team   pvs  unch   box  rays   game frame
     stand        0.320    0.060       641    5.0 112.0  84.0  10.0  17.0  12.0   0.380 ms, the test adds 84 %

Needs a debug build (the pipe) and Pillow: make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_antiwallhack.py [--out DIR] [--keep] [--only basic|move|pixels|perf] [--verbose]
  python tests/test_antiwallhack.py --only perf [--bots N] [--seconds N] [--map MAP]
  python tests/test_antiwallhack.py --scan 1344 --step 192      no checks: the grid of visible / hidden places around you
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots, console_mp.log and games_mp.log in DIR (default bin/windows/mods/test/antiwallhack_results).
"""

import argparse
import math
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request  # noqa: E402

HOLD_TIME = 0.3         # seconds a target stays visible after the last ray that reached it (ANTIWALLHACK_HOLD_TIME)
PIXEL_DIFF = 40         # a pixel differs when one of its channels differs by more (0 - 255)
PIXEL_MIN = 4           # the bot is on the screen when that many pixels differ
SKY = (-184, 1277, 3000)  # where a bot is out of every picture: high above the first street of mp_toujane

# mp_toujane: a side street (x 970, going south from y 1100) joins the main street (y 1277 .. 1470), a house stands in
# their corner (x 394 .. 778, y under 1085) - found with --scan 1344 --step 192
PEEK_STEP = 10
PEEKS = {
    # you stand in the main street and look at the corner, the bot walks up the side street into the main street
    "bot_peeks": [((970, y, 40), (400, 1300, 10)) for y in range(900, 1281, PEEK_STEP)],
    # the bot stands in the side street, you walk along the main street to its corner and look at the bot
    "you_peek": [((970, 950, 40), (x, 1300, 10)) for x in range(560, 1001, PEEK_STEP)],
}


def log_text():
    if not os.path.exists(testlib.GAMES_LOG):
        return ""
    with open(testlib.GAMES_LOG, "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def run(pipe, case, timeout=10):
    """scr_test_case <case> of the gametype, waits until it is done. Returns its lines of games_mp.log (None on timeout)."""
    before = len(log_text())
    request(pipe, "set scr_test_case " + case)
    done = testlib.wait_until(lambda: ("CASE %s READY" % case) in log_text()[before:], timeout, 0.02)
    return log_text()[before:] if done else None


def status(pipe):
    """antiwallhack_status as {(viewer, target): "hidden" | "visible held" | "visible eye E point P side S" | "visible teammate"}."""
    pairs = {}
    for line in request(pipe, "antiwallhack_status"):
        m = re.search(r"antiwallhack_status: (\d+) -> (\d+) (.+)", line)
        if m:
            pairs[(int(m.group(1)), int(m.group(2)))] = m.group(3).strip()
    return pairs


def snapshots(pipe):
    """antiwallhack_status: the other players sent to you (client 0) in your snapshots since its last call, and left out."""
    for line in request(pipe, "antiwallhack_status"):
        m = re.search(r"snapshots of 0: (\d+) players sent, (\d+) hidden", line)
        if m:
            return int(m.group(1)), int(m.group(2))
    return -1, -1


def client_has(pipe):
    """antiwallhack_status: what your client has of the other players, {player: (drawn, its place, place on the server)}."""
    number = r"(-?\d+)"
    pattern = r"client has (\d+): drawn ([01]) at %s %s %s, events \d+, on the server at %s %s %s" % ((number,) * 6)
    found = {}
    for line in request(pipe, "antiwallhack_status"):
        m = re.search(pattern, line)
        if m:
            values = [int(v) for v in m.groups()]
            found[values[0]] = (values[1], tuple(values[2:5]), tuple(values[5:8]))
    return found


def run_frozen(pipe, out_dir):
    """sv_antiWallhack 1: your client keeps a hidden bot as a copy that is not drawn and does not move with the bot (its
    sounds are played at that copy), and gets the bot back where it really is when it is seen again."""
    request(pipe, "set sv_antiWallhack 1")
    run(pipe, "behind")
    time.sleep(HOLD_TIME + 0.5)
    before = client_has(pipe)
    check(len(before) == 2 and all(not drawn for drawn, _, _ in before.values()),
          "frozen: your client has the 2 hidden bots, not drawn (%s)" % before)

    # The bot moves 60 units along its street, still hidden, without a sound: the copy stays
    run(pipe, "bot 0 970 833 40")
    time.sleep(0.5)
    after = client_has(pipe)
    bot = min(after) if after else None
    if bot is not None and bot in before:
        drawn, has, server = after[bot]
        check(not drawn and has == before[bot][1], "frozen: the copy of the bot that moved stays where it was (%s -> %s)" % (before[bot][1], has))
        check(math.dist(has, server) > 40, "frozen: the bot is somewhere else on the server (%s, copy at %s)" % (server, has))
    else:
        check(False, "frozen: your client still has the bot (%s)" % after)

    # cg_antiWallhack_debug: what your client got, orange boxes of the copies and then green boxes of the players
    request(pipe, "set cg_antiWallhack_debug 1")
    testlib.screenshot(pipe, out_dir, "client_behind_only_sounds", settle=0.3)

    run(pipe, "front")
    time.sleep(0.5)
    testlib.screenshot(pipe, out_dir, "client_front_all_data", settle=0.3)
    request(pipe, "set cg_antiWallhack_debug 0")
    front = client_has(pipe)
    check(len(front) == 2 and all(drawn and math.dist(has, server) < 2 for drawn, has, server in front.values()),
          "frozen: seen again, the bots are drawn where they are (%s)" % front)
    request(pipe, "set sv_antiWallhack 0")


def run_case(pipe, out_dir, number, case, expected):
    """Moves the bots and checks the pairs between you (client 0) and the bots."""
    check(run(pipe, case) is not None, "case %s: the bots are moved" % case)
    time.sleep(HOLD_TIME + 0.5)

    pairs = status(pipe)
    bots = sorted(target for viewer, target in pairs if viewer == 0)
    check(len(bots) == 2, "case %s: antiwallhack_status knows you and the 2 bots (%s)" % (case, pairs))
    for bot in bots:
        check(pairs.get((0, bot), "").startswith(expected), "case %s: you -> bot %d is %s" % (case, bot, expected))
        check(pairs.get((bot, 0), "").startswith(expected), "case %s: bot %d -> you is %s" % (case, bot, expected))

    # sv_antiWallhack 1: the hidden bots are left out of your snapshots, the visible ones are sent
    request(pipe, "set sv_antiWallhack 1")
    request(pipe, "antiwallhack_status")
    time.sleep(0.5)
    sent, left_out = snapshots(pipe)
    if expected == "hidden":
        check(sent == 0 and left_out > 0, "case %s: sv_antiWallhack 1 hides the bots in your snapshots (%d sent, %d hidden)" % (case, sent, left_out))
    else:
        check(sent > 0 and left_out == 0, "case %s: sv_antiWallhack 1 sends you the bots (%d sent, %d hidden)" % (case, sent, left_out))

    testlib.screenshot(pipe, out_dir, "%02d_%s_%s" % (number, case, expected), settle=0.3)
    request(pipe, "set sv_antiWallhack 0")


def grab(pipe, out_dir, name):
    """A screenshot of the next frame as a Pillow image (the file is deleted)."""
    from PIL import Image
    grab.count += 1     # a new file name every time: the "wrote" line of an older one would be found in the console
    relative = os.path.relpath(os.path.join(out_dir, "%s_%d.bmp" % (name, grab.count)), testlib.GAME_DIR).replace("\\", "/")
    request(pipe, "debug_screenshot " + relative)
    testlib.wait_log(pipe, r"debug_screenshot: (wrote|failed) " + re.escape(relative), 15)
    path = os.path.join(testlib.GAME_DIR, relative)
    with Image.open(path) as image:
        image = image.convert("RGB")
    os.remove(path)
    return image


grab.count = 0


def bot_pixels(without, with_bot):
    """Number of pixels that differ between the two pictures and their box (None when there are none)."""
    from PIL import ImageChops
    r, g, b = ImageChops.difference(without, with_bot).split()
    mask = ImageChops.lighter(ImageChops.lighter(r, g), b).point(lambda value: 255 if value > PIXEL_DIFF else 0)
    return sum(mask.histogram()[1:]), mask.getbbox()


def grab_still(pipe, out_dir, name):
    """A screenshot of a view that does not change any more: after you were moved you fall to the ground and the view
    settles. Taken again until two in a row are the same."""
    last = grab(pipe, out_dir, name)
    for _ in range(20):
        time.sleep(0.15)
        image = grab(pipe, out_dir, name)
        if bot_pixels(last, image)[0] == 0:
            return image
        last = image
    check(False, "the view of %s does not stop changing" % name)
    return last


def look_at(eye, target):
    """Yaw and pitch (whole degrees) from the place to the middle of a player standing at the target."""
    dx, dy, dz = target[0] - eye[0], target[1] - eye[1], (target[2] + 36) - (eye[2] + 60)
    return round(math.degrees(math.atan2(dy, dx))), round(-math.degrees(math.atan2(dz, math.hypot(dx, dy))))


def peek(pipe, out_dir, name, steps):
    """One peek: the list of (place of the bot, your place). See the module comment."""
    print("\npeek %s: %d steps of %d units" % (name, len(steps), PEEK_STEP), flush=True)
    print("    step  %-18s %-18s %-27s pixels of the bot" % ("bot at", "you at", "test"), flush=True)

    rows = []           # (step, state, pixels)
    last_you = None
    without = None
    for number, (bot_at, you_at) in enumerate(steps):
        # You: only when the place changes, you fall to the ground there. The picture without the bot is taken again.
        if you_at != last_you:
            yaw, pitch = look_at(you_at, steps[-1][0])
            run(pipe, "air 0 %d %d %d" % SKY)
            run(pipe, "you %d %d %d %d %d" % (you_at + (yaw, pitch)))
            without = grab_still(pipe, out_dir, "%s_%02d_without" % (name, number))
            last_you = you_at

        new = run(pipe, "bot 0 %d %d %d" % bot_at)
        time.sleep(HOLD_TIME + 0.2)     # a bot in the sky is seen, it is held visible for a while
        pairs = status(pipe)
        with_bot = grab(pipe, out_dir, "%s_%02d_with" % (name, number))

        bot = min([target for viewer, target in pairs if viewer == 0], default=None)
        state = pairs.get((0, bot), "no result (the bot is dead?)")
        pixels, box = bot_pixels(without, with_bot)
        rows.append((number, state, pixels))

        bot_stands = re.search(r"BOT \S+ \(\w+\) stands at \(([-\d.]+), ([-\d.]+), ([-\d.]+)\)", new or "")
        you_stand = re.search(r"YOU stand at \(([-\d.]+), ([-\d.]+), ([-\d.]+)\)", new or "")
        fmt = lambda m: " ".join(str(round(float(v))) for v in m.groups()) if m else "?"     # noqa: E731
        print("    %4d  %-18s %-18s %-27s %d%s" % (number, fmt(bot_stands), fmt(you_stand), state, pixels,
                                                    "  box %s" % (box,) if pixels else ""), flush=True)

        # The pictures of the steps around the first pixels of the bot are kept
        if pixels >= PIXEL_MIN and not any(p >= PIXEL_MIN for _, _, p in rows[:-1]):
            without.save(os.path.join(out_dir, "%s_step%02d_without_bot.png" % (name, number)))
            with_bot.save(os.path.join(out_dir, "%s_step%02d_first_pixels.png" % (name, number)))

    first_visible = next((n for n, state, _ in rows if state.startswith("visible")), None)
    first_pixels = next((n for n, _, pixels in rows if pixels >= PIXEL_MIN), None)
    missed = [n for n, state, pixels in rows if pixels >= PIXEL_MIN and not state.startswith("visible")]

    check(rows[0][1] == "hidden" and rows[0][2] < PIXEL_MIN, "peek %s: at the start the bot is hidden and not on the screen" % name)
    check(first_pixels is not None, "peek %s: the bot comes on the screen (step %s)" % (name, first_pixels))
    check(not missed, "peek %s: the test says visible in every step with the bot on the screen (wrong steps: %s)" % (name, missed))
    if first_visible is not None and first_pixels is not None:
        lead = (first_pixels - first_visible) * PEEK_STEP
        check(lead >= 0, "peek %s: visible %d units before the first pixels (step %d, pixels in step %d)" %
              (name, lead, first_visible, first_pixels))

    # The overlay in the first step the test says visible
    if first_visible is not None:
        bot_at, you_at = steps[first_visible]
        yaw, pitch = look_at(you_at, steps[-1][0])
        run(pipe, "you %d %d %d %d %d" % (you_at + (yaw, pitch)))
        run(pipe, "bot 0 %d %d %d" % bot_at)
        request(pipe, "set sv_antiWallhack_debug 2")
        testlib.screenshot(pipe, out_dir, "%s_step%02d_first_visible_overlay" % (name, first_visible), settle=0.5)
        request(pipe, "set sv_antiWallhack_debug 1")


def run_peeks(pipe, out_dir):
    try:
        import PIL  # noqa: F401
    except ImportError:
        check(False, "peek needs Pillow to compare the screenshots: pip install pillow")
        return

    # No HUD and no overlay in the pictures; the second bot out of them
    request(pipe, "set sv_antiWallhack_debug 1")
    request(pipe, "set cg_draw2D 0")
    run(pipe, "air 0 %d %d %d" % SKY)
    run(pipe, "air 1 %d %d %d" % (SKY[0], SKY[1] + 200, SKY[2]))
    time.sleep(0.5)

    # Two pictures of the same view must not differ, or the pixels of the bot can not be told
    first = grab(pipe, out_dir, "noise_a")
    time.sleep(0.5)
    noise, _ = bot_pixels(first, grab(pipe, out_dir, "noise_b"))
    check(noise < PIXEL_MIN, "peek: two screenshots of the same view do not differ (%d pixels)" % noise)

    for name, steps in PEEKS.items():
        peek(pipe, out_dir, name, steps)
    request(pipe, "set cg_draw2D 1")


def console_size():
    return os.path.getsize(testlib.CONSOLE_LOG) if os.path.exists(testlib.CONSOLE_LOG) else 0


def frames_since(position):
    """The antiwallhack_frame lines of you (client 0) and the first bot written to console_mp.log since the position:
    a list of (time, state, now, your place, place of the bot)."""
    with open(testlib.CONSOLE_LOG, "r", encoding="utf-8", errors="replace") as f:
        f.seek(position)
        text = f.read()
    number = r"([-\d.]+)"
    pattern = (r"antiwallhack_frame: (\d+) 0 -> (\d+) (seen|held|hidden) now ([01]) viewer %s %s %s target %s %s %s"
               % ((number,) * 6))
    found = [m.groups() for m in re.finditer(pattern, text)]
    if not found:
        return []
    bot = min(int(g[1]) for g in found)
    return [(int(g[0]), g[2], int(g[3]), tuple(float(v) for v in g[4:7]), tuple(float(v) for v in g[7:10]))
            for g in found if int(g[1]) == bot]


def track(pipe, out_dir, name, action, verbose):
    """One run of moving players: the frames are logged while action() runs, then checked. See the module comment."""
    position = console_size()
    request(pipe, "set sv_antiWallhack_debug 4")
    time.sleep(0.2)     # some frames before the movement
    action()
    request(pipe, "set sv_antiWallhack_debug 2")
    frames = frames_since(position)

    seen = next((i for i, f in enumerate(frames) if f[1] != "hidden"), None)
    now = next((i for i, f in enumerate(frames) if f[2]), None)
    late = [f[0] for f in frames if f[2] and f[1] == "hidden"]

    print("\nmove %s: %d server frames" % (name, len(frames)), flush=True)
    print("     time  test    now  %-19s bot at" % "you at", flush=True)
    place = lambda p: "%d %d %d" % tuple(round(v) for v in p)     # noqa: E731
    for i, (when, state, line_of_sight, you, bot) in enumerate(frames):
        near = seen is not None and seen - 2 <= i <= (now if now is not None else seen) + 2
        if not (verbose or near or i in (0, len(frames) - 1)):
            continue
        note = ""
        if i == seen:
            note = "<- the test says seen"
        if i == now and seen is not None:
            moved = max(math.dist(you, frames[seen][3]), math.dist(bot, frames[seen][4]))
            note += "<- the line of sight opens, %d ms / %d units later" % (when - frames[seen][0], moved)
        print("    %5d  %-6s  %d    %-19s %-18s %s" % (when, state, line_of_sight, place(you), place(bot), note), flush=True)

    check(len(frames) > 20, "move %s: the server logged the frames (%d)" % (name, len(frames)))
    if not frames:
        return
    check(frames[0][1] == "hidden" and not frames[0][2], "move %s: at the start the bot is hidden, no line of sight" % name)
    check(now is not None, "move %s: the line of sight opens" % name)
    check(not late, "move %s: the test never says hidden with an open line of sight (frames: %s)" % (name, late))
    if seen is not None and now is not None:
        check(seen < now, "move %s: the test says seen %d ms before the line of sight opens" % (name, frames[now][0] - frames[seen][0]))

    testlib.screenshot(pipe, out_dir, "move_%s_end_overlay" % name, settle=0.3)


def run_moves(pipe, out_dir, verbose):
    request(pipe, "set sv_antiWallhack_debug 2")
    run(pipe, "air 1 %d %d %d" % (SKY[0], SKY[1] + 200, SKY[2]))

    # The bot goes up the side street into the main street, as fast as a player runs
    yaw, pitch = look_at((400, 1300, 10), (970, 1200, -20))
    run(pipe, "bot 0 970 900 40")
    run(pipe, "you 400 1300 10 %d %d" % (yaw, pitch))
    time.sleep(1.0)
    track(pipe, out_dir, "bot_moves", lambda: run(pipe, "move 0 970 900 -20 970 1280 -23 190"), verbose)

    # You walk forward along the main street past the corner of the house and stop, the bot stands in the side street
    # behind that corner. At the end you turn to the bot for the picture.
    run(pipe, "bot 0 970 950 40")
    run(pipe, "you 560 1300 10 0 0")
    time.sleep(1.0)

    def walk():
        request(pipe, "move forward 2400")
        time.sleep(2.8)
        request(pipe, "aim bot0 chest")

    track(pipe, out_dir, "you_walk", walk, verbose)


def measure(pipe, seconds):
    """antiwallhack_perf of the next seconds: its lines and its numbers (the "data" line and the pairs by result)."""
    request(pipe, "antiwallhack_perf")
    time.sleep(seconds)
    lines = [line.strip().split("antiwallhack_perf: ", 1)[-1] for line in request(pipe, "antiwallhack_perf") if "antiwallhack_perf:" in line]
    data = {}
    for line in lines:
        if line.startswith("data "):
            data.update((key, float(value)) for key, value in re.findall(r"(\w+)=([-\d.]+)", line))
        m = re.match(r"(last ray|real eye|moved eye|held|hidden|pvs|unchanged|team|occluded)\s+([\d.]+)", line)
        if m:
            data["pairs_" + m.group(1).replace(" ", "_")] = float(m.group(2))
    data["pairs_seen"] = sum(data.get("pairs_" + key, 0) for key in ("last_ray", "real_eye", "moved_eye", "held"))
    return lines, data


def run_perf(pipe, bots, seconds, verbose):
    """Cost of the test with many players, see the module comment."""
    request(pipe, "set sv_antiWallhack_debug 1")    # no overlay and no logs in the measured time
    print("\nperf: you and %d bots, %d seconds for each scenario (run = the bots run at 190 units / s)" % (bots, seconds), flush=True)
    print("    %-8s %8s %8s %9s  %5s %5s %5s %5s %5s %5s   %s" % ("scenario", "ms", "poses", "traces", "seen", "team", "pvs", "unch",
                                                                  "box", "rays", "game frame"), flush=True)
    for scenario, speed in (("stand", 0), ("run", 190)):
        placed = run(pipe, "perf %d %d" % (bots, speed), timeout=40)
        check(placed is not None, "perf %s: %d bots are spread over the map" % (scenario, bots))
        time.sleep(1.0)     # the players fall to the ground
        lines, data = measure(pipe, seconds)
        if verbose:
            for line in lines:
                print("        " + line, flush=True)

        ok = data.get("frames", 0) >= 20 and abs(data.get("players", 0) - (bots + 1)) < 0.5
        check(ok, "perf %s: the frames of all the %d players are measured (%s)" % (scenario, bots + 1, data))
        if not ok:
            continue
        game = "%.3f ms, the test adds %.0f %%" % (data["game"], data["ms"] / data["game"] * 100) if data.get("game") else ""
        print("    %-8s %8.3f %8.3f %9.0f  %5.1f %5.1f %5.1f %5.1f %5.1f %5.1f   %s" % (
            scenario, data["ms"], data["poses"], data["traces"], data["pairs_seen"], data.get("pairs_team", 0), data.get("pairs_pvs", 0),
            data.get("pairs_unchanged", 0), data.get("pairs_occluded", 0), data.get("pairs_hidden", 0), game), flush=True)

    run(pipe, "perf %d 0" % bots, timeout=40)     # the bots stop


def scan(pipe, radius, step, height):
    """Moves the first bot over a grid around you and prints for every place: V = you see it, H = hidden, x = it died there,
    and the height it ended at. To find places behind walls and to look for wrongly hidden places on a map."""
    m = re.search(r"READY .* at \(([-\d.]+), ([-\d.]+), ([-\d.]+)\)", log_text())
    cx, cy, cz = int(float(m.group(1))), int(float(m.group(2))), int(float(m.group(3)))
    print("you stand at %d %d %d, the columns are x from %d by %d" % (cx, cy, cz, cx - radius, step), flush=True)

    for y in range(cy + radius, cy - radius - 1, -step):
        row = []
        for x in range(cx - radius, cx + radius + 1, step):
            new = run(pipe, "%d %d %d" % (x, y, cz + height)) or ""
            bots = re.findall(r"BOT \S+ \((\w+)\) stands at \([-\d.]+, [-\d.]+, ([-\d.]+)\)", new)
            pairs = status(pipe)
            bot = min([target for viewer, target in pairs if viewer == 0], default=None)
            state = "?" if bot is None else pairs[(0, bot)][0].upper()
            if bots and bots[0][0] != "playing":
                state = "x"
            row.append("%s%5d" % (state, int(float(bots[0][1])) if bots else 0))
        print("y=%6d  %s" % (y, " ".join(row)), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "antiwallhack_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    parser.add_argument("--only", choices=["basic", "move", "pixels", "perf"], help="run only this part (default: basic and move)")
    parser.add_argument("--bots", type=int, default=9, help="perf: number of bots, you are one more player (default 9, at most 15)")
    parser.add_argument("--seconds", type=int, default=5, help="perf: seconds measured in each run (default 5)")
    parser.add_argument("--map", default="", help="perf: the map to measure on (default the one of the mod, mp_toujane)")
    parser.add_argument("--verbose", action="store_true", help="move: print every server frame, perf: print antiwallhack_perf")
    parser.add_argument("--scan", type=int, metavar="RADIUS", help="no checks: print the grid of places around you where a bot is visible / hidden")
    parser.add_argument("--step", type=int, default=96, help="grid step of --scan in units (default 96)")
    parser.add_argument("--height", type=int, default=40, help="height above you the bot of --scan is dropped from (default 40)")
    args = parser.parse_args()

    with testlib.Session("test_antiwallhack", args.out, keep=args.keep) as session:
        pipe = session.start_game()
        ready = testlib.wait_until(lambda: re.search(r"READY .* with 2 bots", log_text()), 90)
        check(bool(ready), "the player is spawned and the 2 bots stand")
        if ready and args.scan:
            scan(pipe, args.scan, args.step, args.height)
        elif ready:
            if args.only in (None, "basic"):
                # The renderer draws the overlay (debug lines) only with developer 1 or 2
                developer = [line for line in request(pipe, "!dvar developer") if line.startswith("value=")]
                check(developer in (["value=1"], ["value=2"]), "developer is on, the overlay is drawn (%s)" % developer)

                request(pipe, "set sv_antiWallhack_debug 2")
                run_case(pipe, session.out_dir, 1, "front", "visible")
                run_case(pipe, session.out_dir, 2, "behind", "hidden")
                run_case(pipe, session.out_dir, 3, "front", "visible")

                # As on a real server: no overlay, a pair is tested only when a snapshot with the target is built
                request(pipe, "set sv_antiWallhack_debug 0")
                request(pipe, "set sv_antiWallhack 1")
                for case, hidden in (("behind", True), ("front", False)):
                    run(pipe, case)
                    time.sleep(HOLD_TIME + 0.5)
                    request(pipe, "antiwallhack_status")
                    time.sleep(0.5)
                    sent, left_out = snapshots(pipe)
                    check((sent == 0 and left_out > 0) if hidden else (sent > 0 and left_out == 0),
                          "no overlay, case %s: the bots are %s (%d sent, %d hidden)" % (case, "hidden" if hidden else "sent", sent, left_out))
                request(pipe, "set sv_antiWallhack 0")
                run_frozen(pipe, session.out_dir)
                request(pipe, "set sv_antiWallhack_debug 2")

            if args.only in (None, "move"):
                run_moves(pipe, session.out_dir, args.verbose)

            if args.only == "pixels":
                run_peeks(pipe, session.out_dir)

            if args.only == "perf":
                if args.map:
                    # Another map than the one of the mod: the scripts start again and say READY once more
                    before = len(re.findall(r"READY .* with 2 bots", log_text()))
                    request(pipe, "devmap " + args.map, 60)
                    loaded = testlib.wait_until(lambda: len(re.findall(r"READY .* with 2 bots", log_text())) > before, 120)
                    check(bool(loaded), "perf: the map %s is loaded" % args.map)
                run_perf(pipe, args.bots, args.seconds, args.verbose)

    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
