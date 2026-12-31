"""
Slide bug investigation / demonstration.

The player runs forward and jumps. In the "air" case a tiny horizontal knockback (finishPlayerDamage) hits him while
he is in the air; in the "control" case nothing hits him. We log the horizontal speed every frame and look at the
speed right after he lands.

Mechanism: the air hit sets PMF_TIME_KNOCKBACK. When that timer runs out (still in the air) PM_DropTimers clears
PMF_ALL_TIMES, so PMF_TIME_LAND is gone too: the jump land slowdown (velocity x0.65 + extra friction) never runs and
the player keeps his run speed on the ground and slides. The control keeps PMF_TIME_LAND and is slowed on landing.

Vanilla: air landing speed >> control landing speed. With the fix they are about equal.

Run: [COD2X_GAME_DIR=...] python tests/test_slide.py [--out DIR] [--keep]
"""
import os
import re
import sys
import time
import argparse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import testlib
from testlib import Session, request, check, wait_log


def games_mark():
    return os.path.getsize(testlib.GAMES_LOG) if os.path.exists(testlib.GAMES_LOG) else 0


def games_since(mark):
    if not os.path.exists(testlib.GAMES_LOG):
        return ""
    with open(testlib.GAMES_LOG, "rb") as f:
        f.seek(mark)
        return f.read().decode("utf-8", "replace")


def speeds(text):
    """[(time, hspeed, z)] from the SPEED lines (games_mp.log prefixes a ' M:SS ' time)."""
    return [(int(t), int(s), int(z)) for t, s, z in re.findall(r'SPEED (\d+) (\d+) (-?\d+)', text)]


def scenario(pipe, case, settle=3.5):
    """Runs forward, jumps, then releases input so the player coasts through the landing; for 'air' the mod hits the
    player in the air. Returns the new games log text."""
    mark = games_mark()
    time.sleep(1.0)                                 # stand still, let the previous slide stop
    request(pipe, "set scr_test_case " + case)
    time.sleep(0.3)
    request(pipe, "move forward 1500")              # run forward
    time.sleep(0.55)                                # build up run speed
    request(pipe, "move jump")                      # jump while running
    time.sleep(0.35)                                # now in the air
    request(pipe, "release")                        # stop running: coast through the landing to see the slowdown
    time.sleep(settle)
    return games_since(mark)


def scenario_ground(pipe, settle=3.0):
    """Standing still, the mod hits the player with a knockback. Confirms the normal on-ground skid is unchanged."""
    mark = games_mark()
    time.sleep(1.0)
    request(pipe, "set scr_test_case ground")
    time.sleep(settle)
    return games_since(mark)


def analyse_ground(name, text):
    s = speeds(text)
    hit = re.search(r'HIT (\d+)', text)
    if not s or not hit:
        print("  %s: no data" % name, flush=True)
        return None
    ht = int(hit.group(1))
    after = [(t - ht, sp) for t, sp, z in s if t >= ht][:16]
    peak = max((sp for _, sp in after), default=0)
    dist = 0.0
    prev = 0
    for dt, sp in after:
        dist += sp * (dt - prev) / 1000.0
        prev = dt
    print("  %s: peak %d u/s, skid ~%d units  (%s)" % (name, peak, dist, " ".join("%d" % sp for _, sp in after[:10])), flush=True)
    return {"peak": peak, "dist": dist}


def analyse(name, text, ground_z):
    s = speeds(text)
    if not s:
        print("  %s: no SPEED samples" % name, flush=True)
        return None
    # the run speed just before the jump: max speed while still on the ground at the start
    air_i = next((i for i, (t, sp, z) in enumerate(s) if z > ground_z + 20), None)
    if air_i is None:
        print("  %s: the player did not get airborne (ran into something?)" % name, flush=True)
        for t, sp, z in s[:20]:
            print("      %d : %d : %d" % (t, sp, z), flush=True)
        return None
    run_speed = max((sp for t, sp, z in s[:air_i]), default=0)
    # landing: first sample after being airborne that is back near the ground
    land_i = next((i for i in range(air_i, len(s)) if s[i][2] <= ground_z + 6), None)
    if land_i is None:
        print("  %s: never came back to the ground" % name, flush=True)
        return None
    after = s[land_i:land_i + 16]
    land_t = s[land_i][0]
    # coasting after landing: how long until the speed drops below 40, and the distance slid (sum speed*dt)
    stop_ms = None
    dist = 0.0
    prev_t = land_t
    for t, sp, z in after:
        dist += sp * (t - prev_t) / 1000.0
        prev_t = t
        if sp < 40 and stop_ms is None:
            stop_ms = t - land_t
    if stop_ms is None:
        stop_ms = after[-1][0] - land_t
    print("  %s: run_speed~%d, landed at t=%d" % (name, run_speed, land_t), flush=True)
    print("    coast after landing (dt:speed): " + "  ".join("%d:%d" % (t - land_t, sp) for t, sp, z in after), flush=True)
    print("    -> stops ~%d ms after landing, slid ~%d units" % (stop_ms, dist), flush=True)
    return {"run": run_speed, "stop_ms": stop_ms, "dist": dist}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(testlib.GAME_DIR, "mods", "test", "out_slide"))
    ap.add_argument("--keep", action="store_true")
    args = ap.parse_args()

    with Session("test_slide", args.out, keep=args.keep) as s:
        pipe = s.start_game()
        wait_log(pipe, r"SLIDEREADY \d+ z=-?\d+", 60)
        m = re.search(r"SLIDEREADY \d+ z=(-?\d+)", games_since(0))
        ground_z = int(m.group(1))
        print("ready, ground z = %d" % ground_z, flush=True)

        ground = analyse_ground("GROUND standing hit", scenario_ground(pipe))
        control = analyse("CONTROL run+jump", scenario(pipe, "control"), ground_z)
        air = analyse("AIR   run+jump+hit", scenario(pipe, "air"), ground_z)

        if control and air:
            print("\nSUMMARY: control slides ~%d units / stops in ~%d ms | air slides ~%d units / stops in ~%d ms"
                  % (control["dist"], control["stop_ms"], air["dist"], air["stop_ms"]), flush=True)
            # Fixed: an air hit lands like a normal jump (the land slowdown still runs). Bug present: it slides clearly
            # farther. The control is the same run+jump without a hit.
            check(air["dist"] <= control["dist"] * 1.4,
                  "air hit landing slide is within a normal landing (slide bug fixed): %d vs %d units"
                  % (air["dist"], control["dist"]))

    sys.exit(s.exit_code())


if __name__ == "__main__":
    main()
