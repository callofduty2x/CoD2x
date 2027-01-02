"""
Lost device: the Direct3D device is recovered (Alt+Tab in fullscreen) while static models are in view, in the debug game
with the test mod tests/mods/test_devicelost (tests/testlib.py, tools/game_pipe.py).

The device is not really lost, the desktop of the user is left alone: the debug command debug_deviceLost (window.cpp) sets
the flag of the renderer in a windowed game, and the renderer runs the whole recovery in that frame (everything released,
IDirect3DDevice9::Reset, everything created again).

Checks:
  - the game recovers the device in views with static models again and again and does not crash (the frame that was
    prepared before the recovery was drawn with the emptied static model cache: gfx_d3d_mp_x86_s.dll+0x0005EF40,
    Com_Memcpy called by RB_TessStaticModelCached)
  - the picture after the recoveries is the one before them (screenshots)

Usage (64-bit Python, from the repo root):
  python tests/test_devicelost.py [--out DIR] [--keep] [--rounds N]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
"""

import argparse
import os
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, dvar, request  # noqa: E402

# Views of the player of the base (its spawn on mp_toujane): yaw, the pitch is 0
YAWS = [0, 45, 90, 135, 180, 225, 270, 315]
RECOVERED = "Finished recovering lost device."


def picture_difference(a, b):
    """Mean difference of two screenshots per channel (0 - 255), None without Pillow. Only the upper half: the world with
    the static models, under it are the game messages of the start of the map, which fade out."""
    try:
        from PIL import Image, ImageChops, ImageStat
    except ImportError:
        return None
    with Image.open(a) as first, Image.open(b) as second:
        if first.size != second.size:
            return 255.0
        box = (0, 0, first.size[0], first.size[1] // 2)
        stat = ImageStat.Stat(ImageChops.difference(first.convert("RGB").crop(box), second.convert("RGB").crop(box)))
    return sum(stat.mean) / 3


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "devicelost_results"))
    parser.add_argument("--keep", action="store_true", help="leave the game running")
    parser.add_argument("--rounds", type=int, default=3, help="how many times every view is recovered")
    args = parser.parse_args()

    with testlib.Session("test_devicelost", args.out, keep=args.keep) as session:
        pipe = session.start_game()
        testlib.wait_log(pipe, r"READY ", 90)
        console = testlib.ConsoleLog(testlib.CONSOLE_LOG)
        check(dvar(pipe, "r_fullscreen") == "0", "the game runs in a window")
        check(dvar(pipe, "r_smc_enable") == "1", "the static model cache is on")
        request(pipe, "look 0 %d" % YAWS[0])
        testlib.screenshot(pipe, args.out, "01_before")

        recovered = 0
        for _ in range(args.rounds):
            for yaw in YAWS:
                request(pipe, "look 0 %d" % yaw)
                time.sleep(0.3)     # the static models of the view are in the cache
                mark = console.mark()
                request(pipe, "debug_deviceLost")
                console.wait(RECOVERED.replace(".", r"\."), mark, 20)
                request(pipe, "!ping")      # a frame after the recovery was drawn
                recovered += 1
        total = args.rounds * len(YAWS)
        check(recovered == total, "the device was recovered %d times of %d" % (recovered, total))

        request(pipe, "look 0 %d" % YAWS[0])
        testlib.screenshot(pipe, args.out, "02_after")
        difference = picture_difference(os.path.join(args.out, "01_before.png"), os.path.join(args.out, "02_after.png"))
        if difference is not None:
            check(difference < 0.5, "the picture after the recoveries is the one before them (difference %.2f of 255)" % difference)

    sys.exit(session.exit_code())


if __name__ == "__main__":
    main()
