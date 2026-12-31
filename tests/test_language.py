"""
End-to-end test of the localized messages of scripts (src/shared/localization.cpp on the server,
src/mss32/language_message.cpp on the client), test mod tests/mods/test_language, driven through the control pipe of the
debug game (tests/testlib.py, tools/game_pipe.py).

Every case is started with scr_test_case, the text the game shows is compared (logged by the debug build):
  - hint strings of triggers (setHintString, "hint string: <text>"), with g_cod2x 7 and with 6 (the way of older servers).
    The stock hints have the key of +activate as "&&1" ("Hold USE [&&1] to plant explosives"). The game of the player puts
    the key in after the translation, so a "&&1" without a parameter must stay in the translated text.
  - game messages (iprintln, "game message (<bytes> bytes): <text>") with the name of a player, in English and Czech: the
    name given as a string (self.name, the way of the stock scripts) is the same as the player entity - without its text
    codes, "^7" after it, no spaces left from the codes
  - the CoD2x text codes of a parameter end behind it
  - the CoD2x text codes are off on servers older than 1.4.7.x, the menu Player Name shows a warning there (screenshots of
    the scoreboard and of the menu)
  - Czech, screenshots: the wrapped objective text of the scoreboard and player names in an edit field of a menu (old mods)

Needs a debug build (the pipe, the log of the texts; g_cod2x can be changed only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_language.py [--out DIR] [--keep]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: console_mp.log, games_mp.log and screenshots in DIR (default bin/windows/mods/test/language_results), of the Czech
game in DIR/czech.
"""

import argparse
import os
import re
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import check, request, screenshot, wait_log  # noqa: E402

HINT = r"hint string: (.*)"
MESSAGE = r"(?<!bold )game message \(\d+ bytes\): (.*)"

# (case, the hint as it is drawn). F is bound to +activate. Two cases in a row must have different texts (only a
# changed text is logged).
HINT_CASES = {
    7: [
        ("hint_plant", "Hold USE [F] to plant explosives"),
        ("hint_param", "P1 one=[7]"),
        ("hint_defuse", "Hold USE [F] to defuse explosives"),
        ("hint_params", "P3 a=[a] b=[2] c=[c]"),
        ("hint_plain", "Press F to buy"),
        ("hint_param_key", "P1 one=[F]"),
        ("hint_localized", "P1 one=[Press USE [F] to use]"),
        ("hint_nested", "NESTED first={Press USE [F] to use} second={b} last=c"),
        ("hint_styled", "EMPTY [F][$2x^7] end"),
        ("hint_missing", "EMPTY [F][] end"),
    ],
    6: [
        ("hint_plant", "Hold USE [F] to plant explosives"),
        ("hint_param", "P1 one=[7]"),
        ("hint_plain", "Press F to buy"),
        ("hint_localized", "P1 one=[Press USE [F] to use]"),
        ("hint_missing", "EMPTY [F][] end"),
    ],
}

# The name of the player, its codes leave a space on both sides
NAME = "$7 ^7@+Reaper $7"

# {language: {g_cod2x: (case, the game message)}}
MESSAGE_CASES = {
    "english": {
        7: [
            ("name_joined", "Reaper^7 Joined Axis"),
            ("name_joined_ent", "Reaper^7 Joined Axis"),
            ("name_connected", "Reaper^7 Connected"),
            ("name_connected_ent", "Reaper^7 Connected"),
            ("name_array", "P3 a=[Reaper^7] b=[Reaper^7] c=[x]"),
            ("name_two", "P3 a=[Reaper^7] b=[bot0^7] c=[Reaper^7]"),
            ("name_nested","P1 one=[part(Reaper^7,1)]"),
            ("name_plain", "Reaper^7 plain"),
            ("name_other", NAME + "x^7 Joined Axis"),       # not a name: only its styles end
            ("style_param", "^1red @+$2x^7^1 red"),
            ("style_vanilla", "^1red ^2x red"),
            ("style_mixed", "^1red ^2$5x^7^2 red"),
            ("style_ended", "^1red @+x@- red"),
            ("style_bar", "@4&_$*bar @=x^7@4&_$* bar"),
            ("style_extra", "P1 one=[&3a^7]$4b^7c"),
            ("style_plain", "@+x y"),
            ("fill_plain", "P1 one=[^1Allies^7 x]"),        # a placeholder in a plain parameter, like vanilla
            ("fill_text", "P1 one=[a c b]"),
            # Not filled: its own number or one before it, a nested message ("&2" left as text is a color code, ended by "^7")
            ("fill_self", "P3 a=[a] b=[&&1 &&2^7] c=[c]"),
            ("fill_nested", "P1 one=[P1 one=[&&2^7]]z"),
        ],
        6: [
            ("name_joined", NAME + " Joined Axis"),         # older servers: as before
            ("style_param", "^1red @+$2x red"),
            ("fill_plain", "P1 one=[^1Allies^7 x]"),
        ],
    },
    "czech": {
        7: [
            ("name_joined", "Hráč Reaper^7 se připojil k Ose"),
            ("name_joined_ent", "Hráč Reaper^7 se připojil k Ose"),
            ("name_connected", "Připojil se Reaper^7"),
            ("name_connected_ent", "Připojil se Reaper^7"),
            ("name_other", "Hráč " + NAME + "x^7 se připojil k Ose"),
        ],
    },
}
SCREENSHOTS = [("english", 7, "hint_plant"), ("english", 7, "hint_param"), ("english", 7, "style_bar"), ("czech", 7, "name_other")]


def console_size():
    return os.path.getsize(testlib.CONSOLE_LOG) if os.path.exists(testlib.CONSOLE_LOG) else 0


def texts_since(position, pattern):
    """The texts logged after the position of console_mp.log."""
    with open(testlib.CONSOLE_LOG, "rb") as f:
        f.seek(position)
        return [text.strip() for text in re.findall(pattern, f.read().decode("utf-8", "replace"))]


def run_cases(pipe, out, language, protocol, cases, pattern):
    for case, expected in cases:
        position = console_size()
        request(pipe, "set scr_test_case " + case)
        found = testlib.wait_until(lambda: expected in texts_since(position, pattern), 5)
        texts = texts_since(position, pattern)
        # The hint that is drawn is the last one
        ok = found and (pattern != HINT or texts[-1] == expected)
        check(ok, "%s g_cod2x %d %-18s %r%s" % (language, protocol, case, expected, "" if ok else " - shown: %r" % texts))
        if (language, protocol, case) in SCREENSHOTS:
            screenshot(pipe, out, "%s_%d_%s" % (language, protocol, case))


def set_protocol(pipe, protocol):
    request(pipe, "set g_cod2x %d" % protocol)
    time.sleep(0.5)


def run_text_codes(pipe, out):
    """The CoD2x text codes are off on a server older than 1.4.7.x: ui_textCodes, the scoreboard and the menu Player Name."""
    for protocol, expected in ((6, "0"), (7, "1")):
        set_protocol(pipe, protocol)
        value = [line for line in request(pipe, "!dvar ui_textCodes") if line.startswith("value=")]
        check(value == ["value=" + expected], "g_cod2x %d: ui_textCodes %s%s" % (protocol, expected, "" if value == ["value=" + expected] else " - is %r" % value))

        request(pipe, "+scores")
        screenshot(pipe, out, "codes_%d_scoreboard" % protocol)
        request(pipe, "-scores")

        request(pipe, "key ESCAPE")
        time.sleep(1)
        request(pipe, "click MENU_OPTIONS")
        time.sleep(1)
        request(pipe, "click MENU_PLAYER_NAME")
        time.sleep(1)
        shown = any("COD2X_NAME_OLD_SERVER" in line for line in request(pipe, "menus"))
        check(shown == (protocol < 7), "g_cod2x %d: the menu Player Name %s the warning" % (protocol, "has" if protocol < 7 else "does not have"))
        screenshot(pipe, out, "codes_%d_menu" % protocol)
        for _ in range(2):      # the options, the menu of the game
            request(pipe, "key ESCAPE")
            time.sleep(1)


def run_overflow(pipe):
    """A long localized message must not crash the client. An older server (g_cod2x < 7) and a message with the 0x16
    marker went through the original SEH_LocalizeTextMessage, which copied a plain part into a 1024 byte stack buffer
    without a length check (a server could crash every player)."""
    for protocol, case in ((6, "overflow"), (7, "overflow"), (7, "overflow_nocount")):
        set_protocol(pipe, protocol)
        request(pipe, "set scr_test_case " + case)
        time.sleep(0.7)
        try:
            alive = request(pipe, "!dvar g_cod2x") is not None
        except RuntimeError:
            alive = False
        check(alive, "g_cod2x %d %s: the client is alive after a long localized message" % (protocol, case))


def run_old_mods(pipe, out):
    """Texts drawn as in the original game (screenshots): the objective text of the scoreboard, wrapped, has no word twice
    (in Czech, UTF-8 letters have more bytes); the names in an edit field of a menu have their colors and lines."""
    request(pipe, "set scr_test_case objective")
    time.sleep(1)
    request(pipe, "+scores")
    screenshot(pipe, out, "objective_scoreboard")
    request(pipe, "-scores")

    request(pipe, "set scr_test_case menu")
    opened = testlib.wait_until(lambda: any("test_language_params" in line for line in request(pipe, "menus")), 5)
    check(opened, "the test menu is open")
    screenshot(pipe, out, "menu_names")
    request(pipe, "set scr_test_case closemenu")
    time.sleep(1)


def run_language(language, out, keep):
    with testlib.Session("test_language", out, keep=keep) as session:
        pipe = session.start_game("+set", "loc_textLanguage", language)
        wait_log(pipe, r"READY .* with 2 bots", 90)
        request(pipe, 'set name "%s"' % NAME)
        time.sleep(1)

        for protocol, cases in MESSAGE_CASES[language].items():
            set_protocol(pipe, protocol)
            run_cases(pipe, out, language, protocol, cases, MESSAGE)

        if language == "czech":
            run_old_mods(pipe, out)

        if language == "english":
            run_text_codes(pipe, out)

            request(pipe, "unbindall")      # one key for +activate (the config is restored at the end)
            request(pipe, "bind F +activate")
            request(pipe, "set cg_cursorHints 4")
            time.sleep(1)
            for protocol, cases in HINT_CASES.items():
                set_protocol(pipe, protocol)
                run_cases(pipe, out, language, protocol, cases, HINT)

            # The name in Callback_PlayerDisconnect: "bot0^7 Disconnected"
            set_protocol(pipe, 7)
            position = console_size()
            request(pipe, "set scr_test_case name_disconnect")
            found = testlib.wait_until(lambda: any(re.fullmatch(r"\S+\^7 Disconnected", t) for t in texts_since(position, MESSAGE)), 5)
            check(found, "english g_cod2x 7 name_disconnect%s" % ("" if found else " - shown: %r" % texts_since(position, MESSAGE)))

            run_overflow(pipe)
    return session.exit_code()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "language_results"))
    parser.add_argument("--keep", action="store_true", help="leave the last game running")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    # English first, its session empties the folder
    code = run_language("english", args.out, False)
    if code != 2:
        code = max(code, run_language("czech", os.path.join(args.out, "czech"), args.keep))
    sys.exit(code)


if __name__ == "__main__":
    main()
