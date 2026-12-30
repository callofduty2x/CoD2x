"""
End-to-end test of the teams, the scoreboard and the context menu defined by the scripts (test mod tests/mods/test_scoreboard), driven
through the control pipe of the debug game (tests/testlib.py, tools/game_pipe.py).

You are an ally of the match "5v5" of the local match server, 9 bots are in the teams. The table the client received (the
debug command "scoreboard"), the teams and player colors ("teams") and the open context menu ("contextmenu") are checked, the scoreboard is
opened (+scores) for a screenshot in every scene:
  sd         columns, order of the players, hidden values and icons of the enemies, player colors, progress, sections of the footer
  match      teams of zPAM: rows of missing players, streamers. What you get as a player, spectator, one that follows, streamer.
  overflow   a long text goes on over the empty cells to its right, up to the next value
  four       4 teams of the script, everybody is an ally in the game: order by score, relations of a team, an alliance, a player without mates,
             spectators; the items of the context menu; a removed team
  fournone   the same teams, nobody has a team in the game
  cell       columns drawn in the place of another one (the field cell): which value a player, spectator, streamer sees there, also at the end of
             the map and in a saved scoreboard; the widths, autohide, the targets, wrong fields
  rows       backgrounds of the rows: what a player, enemy, spectator, streamer gets, also at the end of the map and in a saved scoreboard, how
             they are drawn over each other; the margins of the columns; wrong fields
  fields     the script changes the fields of the columns, the wrong ones are printed
  targets    other columns, sections of the footer and widths with TAB, in a menu and at the end of the map
  fonts      font sizes of the script: the rows, headings and footer grow and shrink with them, a click hits the right player
  menu       the scoreboard in a menu (ownerdraw 506) and its context menu: items for enemies / teammates, texts, submenus, states,
             a player that leaves, a response for a player that is not there any more, a restart of the scripts
  submenu    the same in a submenu, another menu opened after it has the focus (as the ESC menu of zPAM)
  kick       the script keeps the row of a player that left
  end        the end of the map: all columns are visible, the values only for mates or enemies stay as they were
  zpam       the scoreboard of zPAM: its columns, ready-up, enemies marked as sniper / shotgun, players that left, end of the map
  names      very long names, also of a player that left, are smaller to fit in front of the columns
  short      one round in a half: the boxes of the rounds are not stretched; objective with bound keys, footer with parameters
  edge       numbers with a color code, "nan", very long texts of the script, a table that is too long to be sent
  data       how the data come to the client (the debug command "clientdata"): only the changes, a text longer than a configstring of the
             game can be, nothing when a demo is started, everything again after a new map
  snapshots  the scoreboards of the previous maps in the menu (scoreboardSaveSnapshot): buttons, data of all of them, a change of the map;
             in its own game
  hostile    data of a hostile server ("clientdata <channel> ..." is the same as its command)
  format     texts of the released formats (tests/data/scoreboard_format_<version>.json, from the servers and demos of that time) are read the same,
             what only a newer server knows is ignored. A new format has to be saved: --save-format <version>
  score, wide, dm, original
  demo       a demo recorded from the middle of the game has the scoreboard, also the saved ones, the teams and the player colors; and one recorded
             from the end of the map, started when a long text is on the way
  many       48 players, scrolled with TAB and in the submenu; in its own game with sv_maxclients 64, the other scenes have 16

Needs a debug build (the pipe, debug_screenshot and the commands exist only there): make build_win

Usage (64-bit Python, from the repo root):
  python tests/test_scoreboard.py [--out DIR] [--keep] [--scenes sd,kick,...]
Exit code 0 = all checks passed, 1 = a check failed, 2 = the game crashed.
Output: screenshots, console_mp.log, games_mp.log in DIR (default bin/windows/mods/test/scoreboard_results).
"""

import argparse
import glob
import json
import os
import re
import shutil
import sys
import time

sys.dont_write_bytecode = True
import testlib  # noqa: E402
from testlib import PLAYER_COLORS, check, request, screenshot, wait_log, wait_until  # noqa: E402

SCENES = ["sd", "fields", "targets", "fonts", "menu", "submenu", "kick", "end", "score", "zpam", "match", "overflow", "four", "fournone", "cell", "rows", "names", "short", "edge",
          "original", "wide", "dm", "hostile", "format", "data", "snapshots", "demo", "many"]
IN_SCENE = ["fields", "menu", "submenu", "kick", "end"]             # do not restart the scripts, they need the table sd
AXIS, ALLIES = "axis", "allies"
FORMATS = os.path.join(testlib.ROOT, "tests", "data")               # texts of the released formats
DEMO = "test_scoreboard"
MAIN_DEMO = os.path.join(testlib.GAME_DIR, "main", "demos", DEMO + ".dm_1")
HEAD = re.compile(r"^active (\d) columns (\d+) rounds (\d+) progress (\S+) (\S+)$")
HEADING = re.compile(r"^heading (\S+) score (\S+)$")
ROW = re.compile(r"^row (-?\d+) team (\S+) relation (\S) color (\S+) backgrounds (\S*) values(.*)$")
FOOTER_LINE = re.compile(r"^footer (\S+) (\w+) (.*)$")
TEAM = re.compile(r"^team (\S+) order (-?\d+) score (\S+) color ([\d.]+) ([\d.]+) ([\d.]+) icon (\S+) heading (.*)$")
PLAYER = re.compile(r"^player (\d+) team (\S+) color (\S+)$")
COLUMN = re.compile(r"^column (\S+) x (-?[\d.]+) width ([\d.]+)(?: cell (\S+))?(?: margin ([\d.]+))?$")
DRAWN = re.compile(r"^drawn (-?\d+) (\S+) width ([\d.]+) of ([\d.]+) full ([\d.]+) x (-?[\d.]+)$")
DRAWN_HEADING = re.compile(r"^drawn heading (\S+) x (-?[\d.]+) width ([\d.]+) line (-?[\d.]+)$")
DRAWN_BACKGROUND = re.compile(r"^drawn (-?\d+) (background .*|own row)$")
HEIGHTS = re.compile(r"^heights headings ([\d.]+) team ([\d.]+) row ([\d.]+) footer ([\d.]+)$")
CHANNEL = re.compile(r"^channel (\d+) version (\d+) size (\d+) updates (\d+) received (\d+)$")
DEF, PROGRESS, FOOTER, TABLE, CONTEXT_MENU_DEF, CONTEXT_MENU_STATES, TEAMS, TEAM_COLORS, SNAPSHOTS, SNAPSHOT = range(10)    # serverDataChannel_t
CHANNELS = SNAPSHOT + 10                                            # every saved scoreboard has its own one
DO_NOT_FIT = "of the server do not fit"                             # the warning of client_data.cpp
LONG_FOOTER = len("long,tmi,") + 9363                               # size of the text of the scene "long"
TABS = re.compile(r"^snapshots (\d+) drawn (\d+)$")
TAB = re.compile(r"^tab (\d+) selected (\d) x (-?[\d.]+) y (-?[\d.]+) text (.*)$")
MENU = re.compile(r"^menu (\S+) target (-?\d+)$")
ITEM = re.compile(r"^item (\S+) state (\w) x (-?[\d.]+) y (-?[\d.]+) width ([\d.]+) lines (\d+) icon (\S+) text (.*)$")


def table(pipe, command="scoreboard"):
    """((active, columns, rounds, team 1, team 2), [row dict]) of the last table the client received, values = {column: text}, backgrounds =
    {background: "rrggbb/alpha" or ""}. The console prints no color codes."""
    head, rows = None, []
    for line in request(pipe, command):
        m = HEAD.match(line)
        if m:
            head = tuple(int(v) if v.isdigit() else v for v in m.groups())
        m = ROW.match(line)
        if m:
            backgrounds, values = (dict(part.split("=", 1) for part in text.split("|")[1:]) for text in m.group(5, 6))
            rows.append({"client": int(m.group(1)), "team": m.group(2), "relation": m.group(3), "color": m.group(4),
                         "backgrounds": backgrounds, "values": values})
    return head, rows


def headings(pipe, command="scoreboard"):
    """[(team, score or None)] of the scoreboard from the top."""
    return [(m.group(1), None if m.group(2) == "-" else int(m.group(2))) for m in map(HEADING.match, request(pipe, command)) if m]


def teams(pipe):
    """({team: dict}, {client: (team, player color or "-")}) the client received."""
    lines = request(pipe, "teams")
    found = {m.group(1): {"order": int(m.group(2)), "score": m.group(3), "color": tuple(map(float, m.group(4, 5, 6))), "icon": m.group(7),
                          "heading": m.group(8)} for m in map(TEAM.match, lines) if m}
    return found, {int(m.group(1)): (m.group(2), m.group(3)) for m in map(PLAYER.match, lines) if m}


def channels(pipe):
    """{channel: {version, size, updates, received}} of the data from the server, received = characters of all updates."""
    return {int(m.group(1)): dict(zip(("version", "size", "updates", "received"), map(int, m.groups()[1:])))
            for m in map(CHANNEL.match, request(pipe, "clientdata")) if m}


def columns(pipe):
    """[(name, x, width)] of the drawn columns. The scoreboard has to be on the screen."""
    return [(m.group(1), float(m.group(2)), float(m.group(3))) for m in map(COLUMN.match, request(pipe, "scoreboard")) if m]


def drawn_values(pipe, names, command="scoreboard"):
    """[(client, column, width, place, full width)] of the drawn values of these columns. The scoreboard has to be on the screen."""
    return [(int(m.group(1)), m.group(2)) + tuple(map(float, m.group(3, 4, 5)))
            for m in map(DRAWN.match, request(pipe, command)) if m and m.group(2) in names]


def drawn_backgrounds(pipe, command="scoreboard"):
    """[(client, "background <name> <style> alpha <a> color <rrggbb>" or "own row")] in the order they were drawn."""
    return [(int(m.group(1)), m.group(2)) for m in map(DRAWN_BACKGROUND.match, request(pipe, command)) if m]


def heights(pipe):
    """(headings, team, row, footer) of the last drawn scoreboard."""
    return next(tuple(map(float, m.groups())) for m in map(HEIGHTS.match, request(pipe, "scoreboard")) if m)


def items(pipe):
    """(menu, clicked player, {path: item dict}) of the open context menu, the items of the submenu only when it is open. ("-", -1, {}) = closed."""
    menu, target, result = "-", -1, {}
    for line in request(pipe, "contextmenu"):
        m = MENU.match(line)
        if m:
            menu, target = m.group(1), int(m.group(2))
        m = ITEM.match(line)
        if m:
            result[m.group(1)] = {"state": m.group(2), "x": float(m.group(3)), "y": float(m.group(4)), "width": float(m.group(5)),
                                  "lines": int(m.group(6)), "icon": m.group(7), "text": m.group(8)}
    return menu, target, result


def team(rows, name):
    return [r for r in rows if r["team"] == name]


def arrow(color):
    """The value of the arrow of a player with the color (setArrow in test_scoreboard.gsc) as the command "scoreboard" prints it."""
    return "compass_friendly_w@%.2f,%.2f,%.2f*0.80" % tuple(int(color[i:i + 2], 16) / 255 for i in (0, 2, 4))


def column(rows, name):
    return [r["values"][name] for r in rows]


def scene(pipe, name, settle=0.0):
    """Starts the scene and waits for it. The same one can be in the log from before."""
    ready = "SCENE %s READY" % name
    before = read_console().count(ready)
    request(pipe, "set scr_test_case " + name)
    if not wait_until(lambda: read_console().count(ready) > before, 40):
        raise RuntimeError("the scene %s did not start" % name)
    time.sleep(settle)


def click(pipe, x, y, key=None):
    request(pipe, "click %g %g" % (x, y) + (" " + key if key else ""))
    time.sleep(0.3)


def click_item(pipe, path):
    """Clicks an item of the open context menu; the submenu of "admin/kick" is opened by the mouse first."""
    if "/" in path:
        click_item(pipe, path.split("/")[0])
    found = items(pipe)[2]
    if path not in found:
        raise RuntimeError("the context menu does not have %s: %s" % (path, list(found)))
    click(pipe, found[path]["x"], found[path]["y"])


def check_sd(pipe):
    head, rows = table(pipe)
    check(head[:2] == (1, 12), "sd: 12 columns - got %s" % (head[:2],))
    check(head[2:] == (2, "axis", "allies"), "sd: two halves, the allies are team 2 now - got %s" % (head[2:],))
    check(headings(pipe) == [(ALLIES, 9), (AXIS, 7)], "sd: the own team is first, score 9:7 - got %s" % headings(pipe))
    allies, axis = team(rows, ALLIES), team(rows, AXIS)
    check(len(allies) == 5 and len(axis) == 5, "sd: 5 allies and 5 axis - got %d, %d" % (len(allies), len(axis)))
    for name, players in (("allies", allies), ("axis", axis)):
        scores = [int(v) for v in column(players, "score")]
        check(scores == sorted(scores, reverse=True), "sd: %s are sorted by the score %s" % (name, scores))
    check("-" not in column(allies, "grenades"), "sd: the column of the team is visible for teammates")
    check(set(column(axis, "grenades")) == {"-"}, "sd: the column of the team is hidden for enemies")
    check(all(re.match(r"^\d+\.\d$", v) for v in column(rows, "hits")), "sd: a float has one decimal")
    check(sorted(r["color"] for r in allies) == sorted(PLAYER_COLORS[:5]), "sd: teammates have the colors of the script")
    check(all(r["color"] == "-" for r in axis), "sd: enemies have no color")
    check(sorted(column(axis, "mark")) == ["", "", "", "", "scoreboard_bomb"], "sd: the mark of an enemy, their arrows are not sent")
    check(all(r["values"]["mark"] == arrow(r["color"]) for r in allies), "sd: the arrows of the teammates with a color and a size - got %s" % column(allies, "mark"))
    check(set(column(rows, "secret")) == {""}, "sd: an icon only for the team of the enemy is not sent")
    check(all(r["backgrounds"] == {"left": ""} for r in rows), "sd: nobody has the background of the players that left")
    check(column(rows, "status").count("hud_status_dead") == 2, "sd: two dead players")
    check("Havran" in column(rows, "name") and all(column(rows, "name")) and all(v.isdigit() for v in column(rows, "ping")),
          "sd: the names and pings are filled in by CoD2x")
    pings = column(rows, "ping")
    check(pings.count("999") == len(rows) - 1, "sd: all but the player of this game are bots with the ping 999, like in the original - got %s" % pings)
    check(all(v.startswith("nick") for v in column(rows, "nick")), "sd: the values of the hidden column are sent for the context menu")
    found = teams(pipe)[0]
    check(found[ALLIES]["heading"] == "Wolves of Toujane" and found[AXIS]["heading"] == "Desert Foxes" and found[AXIS]["icon"] == "hudicon_german",
          "sd: the headings of the script, the icon of the game - got %s" % found)

    # A removed section comes back to its place
    places = [("score", "tmi"), ("rules", "tmi"), ("click", "m"), ("tab", "ti")]
    check(list_footers(pipe) == places, "sd: sections of the footer - got %s" % list_footers(pipe))
    scene(pipe, "footer_off")
    check(list_footers(pipe) == places[1:], "sd: a section is removed - got %s" % list_footers(pipe))
    scene(pipe, "footer_on")
    check(list_footers(pipe) == places, "sd: and is at its place again - got %s" % list_footers(pipe))

    request(pipe, "+scores")
    time.sleep(0.5)
    drawn = [c[0] for c in columns(pipe)]
    check(drawn == ["mark", "name", "medal", "score", "kills", "deaths", "hits", "grenades", "ping", "status"],
          "sd: icons in front of and behind the names, no hidden column and no empty one with autohide - got %s" % drawn)


def check_fields(pipe, out_dir):
    """Fields of the columns changed while the round is played, and mistakes in them."""
    request(pipe, "+scores")
    time.sleep(0.5)
    before = {c[0]: c for c in columns(pipe)}
    scene(pipe, "fields", 0.5)
    after = {c[0]: c for c in columns(pipe)}
    check("ping" not in after and "secret" in after, "fields: a hidden and a shown column - got %s" % list(after))
    check(before["kills"][2] == 32 and after["kills"][2] == 50 and after["deaths"][2] == 40, "fields: a wider column, a wrong width is not used")
    log = read_console()
    for text in ('the column "score" has an unknown field .colour', "the column \"deaths\" has a wrong value .align = 'middle'",
                 "the column \"deaths\" has a wrong value .width = 'wide'", 'the column "mark" has an unknown field .playercolor',
                 "a value of the column \"name\" has a color, only an icon can have it",
                 "a value of the column \"name\" has a wrong visibility 'mates'", "a value of the column \"name\" has a size, only an icon can have it",
                 "a value of the column \"medal\" has a wrong color 'red'", "a value of the column \"medal\" has a wrong size '3'"):
        check(log.count(text) == 1, "fields: printed once: %s - got %d" % (text, log.count(text)))
    wrong = next(r["values"] for r in table(pipe)[1] if r["values"]["name"] == "Wrong")
    check(wrong["medal"] == "killiconmelee" and wrong["status"] == "hud_status_dead*0.10", "fields: the values without the wrong options - got %s" % wrong)
    screenshot(pipe, out_dir, "fields", settle=0.3)
    request(pipe, "-scores")


def check_targets(pipe, out_dir):
    """The fields showTab, showMenu, showIntermission and the widths."""
    def look(name, expected, x, width, sections):
        """The drawn columns, where they are and how many one line sections are under the players."""
        screenshot(pipe, out_dir, "targets_" + name, settle=0.5)
        drawn = columns(pipe)
        check([c[0] for c in drawn] == expected, "targets: the columns, %s - got %s" % (name, [c[0] for c in drawn]))
        place = (drawn[0][1], drawn[-1][1] + drawn[-1][2] - drawn[0][1])
        check(abs(place[0] - x) < 0.2 and abs(place[1] - width) < 0.2, "targets: x %d width %d, %s - got %s" % (x, width, name, place))
        section_heights.append(heights(pipe)[3] / sections)

    section_heights = []
    scene(pipe, "sd")
    scene(pipe, "targets", 0.5)
    check(list_footers(pipe) == [("score", "m"), ("rules", "tm"), ("click", "m"), ("tab", "ti")],
          "targets: sections of the footer, the one that is nowhere is not sent - got %s" % list_footers(pipe))
    check(read_console().count('the footer "rules" has an unknown field .colour') == 1, "targets: a wrong field of the footer is printed once")
    request(pipe, "+scores")
    look("tab", ["mark", "name", "medal", "score", "kills", "deaths", "ping", "status"], 140, 360, 2)
    request(pipe, "-scores")
    scene(pipe, "menu", 0.3)
    look("menu", ["mark", "name", "medal", "score", "kills", "deaths", "hits", "grenades", "status"], 200, 410, 3)
    request(pipe, "key ESCAPE")
    scene(pipe, "end", 0.5)
    look("intermission", ["mark", "secret", "name", "score", "kills", "deaths", "hits", "grenades", "ping", "status"], 70, 500, 1)
    check(section_heights[0] > 5 and max(section_heights) - min(section_heights) < 0.2,
          "targets: 2, 3 and 1 section of the footer are drawn - heights of one %s" % section_heights)
    check(all(v.startswith("nick") for v in column(table(pipe)[1], "nick")), "targets: the values of a column that is nowhere are sent")


def check_fonts(pipe, out_dir):
    """scoreboardSetFontSize and the field fontSize, over the game and in the menu."""
    def near(got, wanted):
        return all(abs(g - w) < 0.11 for g, w in zip(got, wanted))

    def shot(name):
        request(pipe, "+scores")
        screenshot(pipe, out_dir, name, settle=0.5)
        result = heights(pipe)
        request(pipe, "-scores")
        return result

    scene(pipe, "sd")
    default = shot("fonts_default")
    check(near(default, (17, 28, 12)), "fonts: the default heights - got %s" % (default,))
    scene(pipe, "fonts_big", 0.5)
    big = shot("fonts_big")
    check(near(big, (6 + 11 * 1.5, 11 + 17 * 1.5, 24)) and big[3] > default[3] * 1.2, "fonts: 1.5 times larger, the rows by the largest column - got %s" % (big,))
    log = read_console()
    check(log.count('the column "status" has an unknown field .fontsize') == 1 and log.count("the column \"deaths\" has a wrong value .fontsize = '7'") == 1,
          "fonts: the wrong fields are printed once")
    scene(pipe, "fonts_small", 0.5)
    small = shot("fonts_small")
    check(near(small, (17, 11 + 17 * 0.22 / 0.31, 9)) and small[3] < default[3], "fonts: smaller - got %s" % (small,))

    # Every row is where it is drawn
    scene(pipe, "menu", 0.5)
    headings_height, team_height, row_height, _ = heights(pipe)
    allies = team(table(pipe)[1], ALLIES)
    click(pipe, MENU_X, 76 + headings_height + team_height + row_height * 4.5)
    check(items(pipe)[1] == allies[4]["client"], "fonts: a click on the fifth small row - got %d, wanted %d" % (items(pipe)[1], allies[4]["client"]))
    screenshot(pipe, out_dir, "fonts_small_menu", settle=0.2)
    click(pipe, 600, 400)
    request(pipe, "key ESCAPE")
    scene(pipe, "fonts_default", 0.5)
    again = shot("fonts_default_again")
    check(near(again, default) and abs(again[3] - default[3]) < 0.11, "fonts: the default sizes again - got %s" % (again,))


def read_console():
    """console_mp.log of the running game."""
    with open(testlib.CONSOLE_LOG, encoding="utf-8", errors="replace") as f:
        return f.read()


def check_kick(pipe):
    wait_until(lambda: any(r["client"] < 0 for r in table(pipe)[1]), 5)
    rows = table(pipe)[1]
    left = [r for r in rows if r["client"] < 0]
    check([r["backgrounds"] for r in left] == [{"left": "ff3333/0.28"}], "kick: the script added a red row of the player that left - got %s" % left)
    check(left and left[0]["values"]["ping"] == "" and left[0]["values"]["score"].isdigit() and "Franta" in left[0]["values"]["name"],
          "kick: he has his name and score and no ping")
    check(left and left[0]["values"]["status"] == "scoreboard_disconnected@0.80,0.60,0.60*0.50", "kick: a colored small icon in a row of the script")


def check_end(pipe):
    wait_until(lambda: "-" not in column(table(pipe)[1], "grenades"), 5)
    rows = [r for r in table(pipe)[1] if r["client"] >= 0]
    allies, axis = team(rows, ALLIES), team(rows, AXIS)
    check("-" not in column(rows, "grenades"), "end: the column of the team is visible for all")
    check(allies and all(r["values"]["mark"] == arrow(r["color"]) for r in allies), "end: the arrows of the mates stay - got %s" % column(allies, "mark"))
    check(axis and all(v in ("", "scoreboard_bomb") for v in column(axis, "mark")), "end: no arrows of the enemies - got %s" % column(axis, "mark"))
    check("scoreboard_defuse" in column(axis, "secret"), "end: a value of the enemy in a column only for the team is visible for all")


# Places in test_scoreboard_menu.menu and _submenu.menu: scoreboard at 200 76, headings in one line 17, heading of a team 28, row 12
MENU_X = 350
MENU_FIRST_Y = 76 + 17 + 28 + 6


def check_menu(pipe, out_dir, name="menu"):
    """The menu with the scoreboard and the context menu of the players. submenu = the scoreboard is in a submenu without the focus."""
    menu = "test_scoreboard_menu"
    if name == "submenu":
        menu = "-1"                                                 # the game knows only the precached menus, not their submenus
        menus = request(pipe, "menus")
        check(any("submenu_keys (focus)" in line for line in menus) and any("submenu_table" in line for line in menus),
              "submenu: the menu with the keys is open over the one with the scoreboard and has the focus")

    def places():
        """{client: y} of the players. The own team is first."""
        rows = table(pipe)[1]
        allies, axis = team(rows, ALLIES), team(rows, AXIS)
        result = {r["client"]: MENU_FIRST_Y + 12 * i for i, r in enumerate(allies)}
        result.update({r["client"]: MENU_FIRST_Y + 12 * (len(allies) + i) + 28 for i, r in enumerate(axis)})
        return result

    def player(text):
        return next(r for r in table(pipe)[1] if text in r["values"]["name"])

    def open_menu(client):
        click(pipe, MENU_X, places()[client])
        return items(pipe)

    enemy = team(table(pipe)[1], AXIS)[0]
    opened = open_menu(enemy["client"])
    check(opened[:2] == ("player", enemy["client"]), name + ": a click opens the context menu of the player - got %s" % (opened[:2],))
    check(list(opened[2]) == ["title", "-", "sniper", "shotgun", "match"] or list(opened[2]) == ["title", "-", "sniper", "shotgun", "-", "match"],
          name + ": the items for an enemy - got %s" % list(opened[2]))
    title = opened[2]["title"]
    check(title["state"] == "i" and title["text"] == "%s (%s)" % (enemy["values"]["name"], enemy["values"]["nick"]),
          name + ": the values of the columns in a text - got %r" % title["text"])
    check(opened[2]["sniper"]["icon"] == "zpam_icon_sniper", name + ": an item has an icon")
    screenshot(pipe, out_dir, name + "_enemy", settle=0.2)
    click_item(pipe, "title")
    check(items(pipe)[0] == "player", name + ": a click on a text does nothing")
    click_item(pipe, "sniper")
    wait_log(pipe, r"CLICK sniper %d from %s$" % (enemy["client"], menu), 5)
    check(items(pipe)[0] == "-", name + ": the clicked item was sent to the script and the menu is closed")
    if name == "submenu":
        request(pipe, "key ESCAPE")
        return

    # A click elsewhere closes it and does not open another one
    open_menu(enemy["client"])
    click(pipe, 600, 400)
    check(items(pipe)[0] == "-", "menu: a click elsewhere closes it")
    click(pipe, MENU_X, places()[enemy["client"]], "MOUSE1")
    request(pipe, "key ESCAPE")
    time.sleep(0.3)
    check(items(pipe)[0] == "-" and any("test_scoreboard_menu" in line for line in request(pipe, "menus")), "menu: ESC closes only the context menu")

    # The own row: nothing for a teammate
    own = next(r["client"] for r in table(pipe)[1] if r["color"] == PLAYER_COLORS[0])
    opened = open_menu(own)
    check("praise" not in opened[2] and "sniper" not in opened[2] and "match" in opened[2], "menu: the items on yourself - got %s" % list(opened[2]))
    click(pipe, 600, 400)

    # States of one player: a hidden submenu is shown, an item is disabled for one target
    ally, other = player("Pepik")["client"], player("kubik")["client"]
    check("admin" not in open_menu(ally)[2], "menu: a hidden item is not there")
    scene(pipe, "admin")
    opened = items(pipe)
    check("admin" in opened[2] and opened[2]["praise"]["state"] == "e", "menu: the script shows it for the player in the open menu")
    scene(pipe, "nopraise")
    check(items(pipe)[2]["praise"]["state"] == "d", "menu: an item is disabled for the clicked player")
    click_item(pipe, "praise")
    check(items(pipe)[0] == "player", "menu: a click on a disabled item does nothing")
    click_item(pipe, "admin")
    opened = items(pipe)
    check(opened[2]["admin/kick"]["text"].startswith("Kick ") and opened[2]["Admin/ban"]["state"] == "d", "menu: the submenu")
    screenshot(pipe, out_dir, "menu_admin", settle=0.2)
    click_item(pipe, "admin/kick")
    wait_log(pipe, r"CLICK admin/kick %d from %s$" % (ally, menu), 5)
    check(open_menu(other)[2]["praise"]["state"] == "e", "menu: the item is enabled for another player")
    click_item(pipe, "praise")
    wait_log(pipe, r"CLICK praise %d from %s$" % (other, menu), 5)

    # Only texts, longer than a configstring of the game
    open_menu(enemy["client"])
    click_item(pipe, "match")
    opened = items(pipe)[2]
    check("match/line7" in opened and "match/reload" in opened and opened["match/line7"]["lines"] > 2 and opened["match/line7"]["state"] == "i",
          "menu: long texts are wrapped, a definition over 1024 characters is whole")
    screenshot(pipe, out_dir, "menu_match", settle=0.2)

    # Scripts started again with the same definition. "admin" is set again 0.3 s after it, for 1 s.
    open_state = items(pipe)[:2]
    ready = read_console().count("SCENE sd READY")
    request(pipe, "set scr_test_case sd")
    admin = []
    wait_until(lambda: admin.append("admin" in items(pipe)[2]) or read_console().count("SCENE sd READY") > ready, 40, 0.02)
    if any("test_scoreboard_menu" in line for line in request(pipe, "menus")):
        check(items(pipe)[:2] == open_state, "menu: it stays open after a restart of the scripts - got %s" % (items(pipe)[:2],))
        changes = [shown for i, shown in enumerate(admin) if i == 0 or shown != admin[i - 1]]
        check(changes == [True, False], "menu: an item shown by its state does not blink in the restart - got %s in %d reads" % (changes, len(admin)))
    else:
        check(items(pipe)[0] == "-", "menu: the game closed its menus in the restart, also the context menu is closed")
        scene(pipe, "menu", 0.3)
    click(pipe, 600, 400)

    # The clicked player leaves: the menu is closed, a response that is on the way is not for the next one in his slot
    leaving = player("kubik")["client"]
    open_menu(leaving)
    check(items(pipe)[1] == leaving, "menu: open for the player that leaves")
    # The number of the player in the slot: you can have connected more times, zPAM changes the first map to the _fix one
    tag = next(int(line.split()[3]) for line in parsed(pipe) if line.startswith("row %d tag " % own))
    request(pipe, "openscriptmenu %s contextmenu:player:praise:%d.%d" % (menu, own, tag))
    wait_log(pipe, r"CLICK praise %d from" % own, 5)
    scene(pipe, "leave", 1.2)
    check(items(pipe)[0] == "-", "menu: it is closed when the player leaves")
    check(all("kubik" not in v for v in column(table(pipe)[1], "name")), "menu: he is not in the table, the script did not keep him")
    count = read_console().count("CLICK praise %d " % leaving)
    request(pipe, "openscriptmenu %s contextmenu:player:praise:%d.0" % (menu, leaving))
    time.sleep(0.5)
    check(read_console().count("CLICK praise %d " % leaving) == count, "menu: a late click is not sent to the script")
    request(pipe, "key ESCAPE")


def check_submenu_scroll(pipe, out_dir):
    """48 players in the submenu without the focus: the wheel and page down scroll the list, another player is at the same place."""
    scene(pipe, "submenu", 0.3)
    x, y = MENU_X, MENU_FIRST_Y + 12 * 8                            # the ninth row, no heading comes there

    players = [r["client"] for r in team(table(pipe)[1], ALLIES)]
    for key, index, text in ((None, 8, "the ninth player was clicked"), ("MWHEELDOWN", 11, "the wheel scrolls the heading and a row"),
                             ("PGDN", 21, "page down scrolls ten rows")):
        if key:
            click(pipe, x, y, key)
        click(pipe, x, y)
        target = items(pipe)[1]
        check(target == players[index], "submenu: %s - got %d, wanted %d" % (text, target, players[index]))
        screenshot(pipe, out_dir, "submenu_many_%d" % index, settle=0.3)
        click(pipe, 600, 400)
    request(pipe, "key ESCAPE")


def check_zpam(pipe, out_dir):
    """The scoreboard of zPAM: ready-up, live round, marked enemies in the ESC menu, players that left, end of the map."""
    def shot(name):
        request(pipe, "+scores")
        screenshot(pipe, out_dir, name, settle=0.3)
        request(pipe, "-scores")

    secret = ["score", "assists", "hits", "grenades", "plants", "defuses"]
    head, rows = table(pipe)
    allies, axis = team(rows, ALLIES), team(rows, AXIS)
    check(head[:2] == (1, 13) and len(allies) == 5 and len(axis) == 5, "zpam: 13 columns, 5 allies and 5 axis - got %s" % (head[:2],))
    check(all(v.startswith("party_") for v in column(rows, "status")), "zpam: everybody has the icon of the ready-up")
    check(all("-" not in r["values"].values() for r in allies), "zpam: all values of the teammates are visible")
    check(all([n for n, v in r["values"].items() if v == "-"] == secret for r in axis), "zpam: only kills, deaths and ping of the enemies are visible")
    check(set(column(axis, "nick")) == {""}, "zpam: a hidden value of a column with autohide is empty")
    shot("zpam_1_readyup")

    scene(pipe, "zpam_live", 1.2)                                   # the table is sent once per second
    check(column(table(pipe)[1], "status").count("hud_status_dead") == 2, "zpam: two dead players in the round")

    # The menu: test_scoreboard_zpam.menu, the headings are in two lines
    scene(pipe, "zpam_menu", 0.3)
    x, first_enemy = 280, 52 + 28 + 28 + 5 * 12 + 28 + 6
    enemies = [r["client"] for r in axis]

    def marks():
        return column(team(table(pipe)[1], AXIS), "mark")

    def mark(index, action, expected):
        click(pipe, x, first_enemy + index * 12)
        found = items(pipe)[2][action]
        if index == 0:
            screenshot(pipe, out_dir, "zpam_2_menu_click", settle=0.2)
        clicked = time.monotonic()
        request(pipe, "click %g %g" % (found["x"], found["y"]))
        icon = {0: "", 1: "zpam_icon_sniper", 2: "zpam_icon_shotgun"}[expected]
        ok = wait_until(lambda: marks()[index] == icon, 3, 0.01)
        delays.append(time.monotonic() - clicked)
        check(ok, "zpam: %s on the enemy %d" % (action, index))
        wait_log(pipe, r"MARK %d %d\b" % (enemies[index], expected), 5)
        time.sleep(0.4)

    delays = []
    mark(0, "sniper", 1)
    mark(2, "shotgun", 2)
    mark(3, "sniper", 1)
    mark(3, "sniper", 0)
    check([bool(m) for m in marks()] == [True, False, True, False, False], "zpam: two marked enemies")
    check(max(delays) < 0.4, "zpam: a mark is in the table at once - %s ms after the clicks" % [int(d * 1000) for d in delays])
    screenshot(pipe, out_dir, "zpam_3_menu_marked", settle=0.2)
    request(pipe, "key ESCAPE")

    scene(pipe, "zpam_left")
    wait_until(lambda: sum(r["client"] < 0 for r in table(pipe)[1]) == 2, 5)
    rows = table(pipe)[1]
    check(sorted(r["team"] for r in rows if r["client"] < 0) == [ALLIES, AXIS], "zpam: the players that left are in the table")
    shot("zpam_4_live")

    scene(pipe, "zpam_end", 1.2)
    rows = table(pipe)[1]
    check(all("-" not in r["values"].values() for r in rows), "zpam: all values are visible at the end of the map")
    marked = [r for r in rows if r["values"]["mark"]]
    check(marked and all(r["team"] == ALLIES and r["values"]["mark"] == arrow(r["color"]) for r in marked),
          "zpam: only the arrows of the mates at the end of the map - got %s" % [(r["team"], r["values"]["mark"]) for r in marked])
    screenshot(pipe, out_dir, "zpam_5_end", settle=0.3)


def match_color(row):
    """Color the script gives to the player (test_scoreboard.gsc): the bots 0 - 3 are tc-a2 ..., 4 - 8 tc-b1 ..., you tc-a1."""
    slot = int(row["values"]["nick"][len("nick"):])
    return PLAYER_COLORS[0 if slot == 20 else slot + 1 if slot < 4 else slot - 4]


def shot_scores(pipe, out_dir, name):
    screenshot(pipe, out_dir, name + "_compass", settle=0.3)
    request(pipe, "+scores")
    screenshot(pipe, out_dir, name, settle=0.3)
    request(pipe, "-scores")


def check_view(pipe, out_dir, name, mates, sees_all=False, colors_of=None, values_of=None):
    """What you get as the viewer of the scene: mates = the teams of the mates, colors_of = the teams with player colors when they are others.
    sees_all shows the columns of everybody, but the values only for mates are there only for values_of (the mates of the followed player)."""
    rows = table(pipe)[1]
    you = next(r["client"] for r in rows if r["client"] >= 0 and r["values"]["ping"] != "999")
    colors = {client: color for client, (_, color) in teams(pipe)[1].items()}
    wrong = []
    for r in rows:
        values = r["values"]
        mate = r["team"] in mates or r["client"] == you
        visible = mate or sees_all
        for_you = r["team"] in (values_of or []) if sees_all else mate
        enemy = not mate and r["team"] not in ("spectator", "streamer")
        relation = "-" if r["client"] < 0 else "s" if sees_all else "t" if mate else "e" if enemy else "o"
        if r["relation"] != relation:
            wrong.append("%s relation %s" % (values["name"], r["relation"]))
        if values["grenades"] and (values["grenades"] != "-") != visible:
            wrong.append("%s grenades %s" % (values["name"], values["grenades"]))
        if r["client"] < 0:
            continue
        for_enemies = bool(values_of) and r["team"] not in values_of + ["spectator", "streamer"] if sees_all else enemy
        if values["mark"] != ("scoreboard_bomb" if for_enemies else ""):
            wrong.append("%s mark %r" % (values["name"], values["mark"]))
        colored = r["team"] in colors_of if colors_of is not None else mate
        if colors[r["client"]] != (match_color(r) if colored else "-"):
            wrong.append("%s color %s" % (values["name"], colors[r["client"]]))
        if values["arrow"] != (arrow(match_color(r)) if for_you else "") or bool(values["note"]) != for_you or not values["note"].startswith("a/b "[:len(values["note"])]):
            wrong.append("%s arrow %r note %r" % (values["name"], values["arrow"], values["note"]))
    check(len(rows) >= 10 and not wrong, "%s: values, relations and colors for mates %s%s - wrong: %s" % (
        name, list(mates), ", sees all" if sees_all else "", wrong))
    shot_scores(pipe, out_dir, name)


def check_click_items(pipe, out_dir, name, expected):
    """expected = {team: the only one of praise (mates) / sniper (enemies) / follow (spectators) in the menu of its last player, None = none of them}.
    The rows are placed by the headings the client has."""
    rows, y, last = table(pipe)[1], MENU_FIRST_Y - 6 - 28, {}
    for heading, _ in headings(pipe):
        y += 28
        for r in team(rows, heading):
            if r["client"] >= 0:
                last[heading] = (y + 6, r)
            y += 12
    for number, (heading, item) in enumerate(expected.items()):
        place, row = last[heading]
        click(pipe, MENU_X, place)
        _, target, found = items(pipe)
        got = [i for i in ("praise", "sniper", "follow") if i in found]
        check(target == row["client"] and got == ([item] if item else []), "%s: the item %s on a player of %s - got %s on %d" % (name, item, heading, got, target))
        if number == 0:
            screenshot(pipe, out_dir, name + "_menu", settle=0.2)
        click(pipe, 600, 400)


def check_match(pipe, out_dir):
    """Teams of zPAM: rows of the script in their own group, spectators in two groups."""
    scene(pipe, "match", 0.5)
    check(headings(pipe) == [(AXIS, 5), (ALLIES, 3), ("missing", None), ("spectator", None), ("streamer", None)],
          "match: the leading team, missing players without a score, spectators, streamers - got %s" % headings(pipe))
    rows = table(pipe)[1]
    missing = team(rows, "missing")
    check(sorted(column(missing, "name")) == ["Karel", "Lojza"] and all(r["client"] < 0 and not r["values"]["score"] for r in missing),
          "match: two missing players, only their names")
    check([len(team(rows, t)) for t in (ALLIES, AXIS, "spectator", "streamer")] == [5, 3, 1, 1], "match: the players are in their groups")
    check_view(pipe, out_dir, "match_ally", [ALLIES])
    scene(pipe, "as_axis", 0.5)
    check_view(pipe, out_dir, "match_axis", [AXIS])
    scene(pipe, "menu", 0.3)
    check_click_items(pipe, out_dir, "match_axis", {ALLIES: "sniper", "spectator": None, "streamer": None})
    request(pipe, "key ESCAPE")
    scene(pipe, "as_spectator", 0.5)
    check_view(pipe, out_dir, "match_spectator", ["spectator"], sees_all=True)
    scene(pipe, "as_streamer", 0.5)
    check(len(team(table(pipe)[1], "streamer")) == 2, "match: you are one of the streamers")
    check_view(pipe, out_dir, "match_streamer", ["streamer"], sees_all=True)
    scene(pipe, "as_follow", 0.5)                                   # from now on the game keeps following him
    check_view(pipe, out_dir, "match_follow", ["spectator"], sees_all=True, colors_of=[ALLIES], values_of=[ALLIES])
    scene(pipe, "as_streamer_follow", 0.5)
    check_view(pipe, out_dir, "match_streamer_follow", ["streamer"], sees_all=True, colors_of=[ALLIES])


def check_overflow(pipe, out_dir):
    """Texts of the rows of missing players: A has only the name, B a value hidden from you, C is too long for the whole row."""
    scene(pipe, "match", 0.5)
    scene(pipe, "overflow", 1.2)
    request(pipe, "+scores")
    screenshot(pipe, out_dir, "overflow", settle=0.5)
    places = {name: (x, width) for name, x, width in columns(pipe)}
    drawn = drawn_values(pipe, ["name"])
    scene(pipe, "objective", 0.5)
    screenshot(pipe, out_dir, "overflow_objective", settle=0.3)     # to look at: 8 lines, all inside the frame
    request(pipe, "-scores")

    left, own = places["name"][0], places["name"][1] - 5
    to_edge, to_grenades = sum(places["ping"]) - left - 5, places["grenades"][0] - left - 5
    names = [d[2:] for d in drawn if d[0] < 0]
    check(len(names) == 5, "overflow: 5 rows of missing players - got %s" % names)
    a, b, c = names[:3]
    check(abs(a[1] - to_edge) < 0.2 and own < a[0] == a[2], "overflow: a text over the empty cells is not made smaller - got %s, the column %.1f" % (a, own))
    check(abs(b[1] - to_grenades) < 0.2 and b[0] <= b[1] < b[2], "overflow: it ends in front of a hidden value - got %s, wanted %.1f" % (b, to_grenades))
    check(abs(c[1] - to_edge) < 0.2 and c[0] <= c[1] < c[2], "overflow: a longer one is made smaller to the whole row - got %s" % (c,))
    players = [d for d in drawn if d[0] >= 0]
    check(len(players) == 10 and all(abs(d[3] - own) < 0.2 for d in players if table_value(pipe, d[0], "score")),
          "overflow: the names of the players with a score have only their column - got %s" % players)


def table_value(pipe, client, name):
    return next(r["values"][name] for r in table(pipe)[1] if r["client"] == client)


def check_four(pipe, out_dir, name):
    """4 teams the game does not know."""
    scene(pipe, name, 0.5)
    tail = [("reserve", None)]
    check(headings(pipe) == [("blue", 7), ("green", 5), ("red", 3), ("yellow", 0)] + tail, name + ": the teams by their score - got %s" % headings(pipe))
    check(table(pipe)[0][2:] == (2, "red", "blue"), name + ": the progress is about red and blue - got %s" % (table(pipe)[0][2:],))
    found = teams(pipe)[0]
    check(found["red"]["heading"] == "Team red" and found["red"]["color"] == (1.0, 0.3, 0.3) and found["red"]["icon"] == "hudicon_american",
          name + ": heading, color and icon of the script - got %s" % found["red"])
    check_view(pipe, out_dir, name + "_red", ["red"])
    if name == "fournone":
        return
    log = read_console()
    check('the team "red" has an unknown field .colour' in log and "the team \"green\" has a wrong value .order = 'high'" in log,
          name + ": the wrong fields are printed")

    scene(pipe, "leader", 0.8)
    check(headings(pipe)[:2] == [("green", 9), ("blue", 7)], name + ": the team with the most points is first - got %s" % headings(pipe))
    scene(pipe, "as_green", 0.5)
    check_view(pipe, out_dir, name + "_green", ["green"])
    scene(pipe, "as_red")
    scene(pipe, "alliance", 0.5)
    check_view(pipe, out_dir, name + "_alliance", ["red", "blue"])
    scene(pipe, "menu", 0.3)
    check_click_items(pipe, out_dir, name + "_alliance", {"blue": "praise", "green": "sniper", "yellow": "sniper"})
    request(pipe, "key ESCAPE")
    scene(pipe, "as_yellow", 0.5)
    check_view(pipe, out_dir, name + "_alliance_yellow", ["green", "yellow"])
    scene(pipe, "as_none", 0.5)
    check_view(pipe, out_dir, name + "_none", [])                   # no colors on the compass
    scene(pipe, "nonemates", 0.5)
    check_view(pipe, out_dir, name + "_none_mates", ["none", "green", "yellow"])    # their colors are on the compass
    scene(pipe, "as_follow", 0.5)
    check_view(pipe, out_dir, name + "_follow", ["spectator"], sees_all=True, colors_of=["red", "blue"], values_of=["red", "blue"])
    scene(pipe, "menu", 0.3)
    check_click_items(pipe, out_dir, name + "_follow", {"blue": "follow"})
    request(pipe, "key ESCAPE")

    scene(pipe, "remove", 0.5)
    rows = table(pipe)[1]
    check(not team(rows, "yellow") and len(team(rows, ALLIES)) == 2 and [r["values"]["name"] for r in team(rows, "none")] == ["Gone"],
          name + ": players of a removed team are in the ones of the game, a row in none - got %s" % headings(pipe))
    log = read_console()
    check('the team "yellow" was removed' in log and "in the unknown or removed team 'yellow'" in log, name + ": it is printed")


def check_cell(pipe, out_dir):
    """The field cell of a column: "color" is in the place of "mark", "bonus" in the one of "grenades"."""
    def places():
        """{column: (x, width, column of the place or None)} of the drawn columns."""
        return {m.group(1): (float(m.group(2)), float(m.group(3)), m.group(4)) for m in map(COLUMN.match, request(pipe, "scoreboard")) if m}

    def check_values(name, columns_of_place, wanted, command="scoreboard", empty=""):
        """The drawn values are the first ones the client has. wanted = {team: the set of (column, value) that has to be there}."""
        drawn = [d[:2] for d in drawn_values(pipe, columns_of_place, command)]
        rows = table(pipe, command)[1]
        expected, found = [], {}
        for heading, _ in headings(pipe, command):
            for r in team(rows, heading):
                values = [(c, r["values"][c]) for c in columns_of_place if r["values"][c]]
                values = [v for v in values if v[1] != "-"] or values
                if values:
                    expected.append((r["client"], values[0][0]))
                kind = (values[0][0], values[0][1].split("@")[0]) if values else ("", empty)
                found.setdefault(heading, set()).add(kind)
        check(drawn == expected and len(rows) >= 10, "cell: %s - the first value of the place is drawn in %d rows - got %s, wanted %s" % (name, len(rows), drawn, expected))
        check(found == wanted, "cell: %s - the values are %s - got %s" % (name, wanted, found))

    arrows, nothing = ("color", "compass_friendly_w"), ("", "")
    bomb, knife = ("mark", "scoreboard_bomb"), ("mark", "killiconmelee")
    icons = ["mark", "color"]

    scene(pipe, "cell", 0.5)
    request(pipe, "+scores")
    screenshot(pipe, out_dir, "cell_player", settle=0.5)
    found = places()
    check(found["color"] == found["mark"][:2] + ("mark",) and found["bonus"] == found["grenades"][:2] + ("grenades",),
          "cell: two columns in one place, the width of the first one - got %s" % found)
    check(found["mark"][1:] == (13, None) and found["grenades"][1] == 34 and found["name"][1] == 382 - 4 * 13 - 40 - 2 * 34,
          "cell: 5 columns of icons take 4 x 13, the names have the rest - got %s" % found)
    check(heights(pipe)[2] == 12, "cell: the font of a column in another place is not used")
    check_values("player", icons, {ALLIES: {arrows}, AXIS: {bomb, nothing}})

    # Texts: a hidden value (-) only when there is no other one
    values = {r["client"]: r["values"] for r in table(pipe)[1]}
    drawn = dict(d[:2] for d in drawn_values(pipe, ["grenades", "bonus"]))
    wanted = {client: "bonus" if v["grenades"] == "-" and v["bonus"] else "grenades" for client, v in values.items()}
    check(drawn == wanted and sorted(wanted.values()).count("bonus") == 1 and [v["bonus"] for v in values.values()].count("101") == 1,
          "cell: a hidden text does not cover the next one - got %s, wanted %s" % (drawn, wanted))

    for viewer, teams_of_viewer in (("axis", {ALLIES: {knife, nothing}, AXIS: {arrows}}),
                                    ("streamer", {ALLIES: {knife, nothing}, AXIS: {bomb, nothing}, "streamer": {nothing}}),
                                    ("follow", None)):
        scene(pipe, "as_" + viewer, 0.5)
        screenshot(pipe, out_dir, "cell_" + viewer, settle=0.3)
        if teams_of_viewer is None:                                 # he follows an ally: as the player at first, and his team also has the mark
            rows = table(pipe)[1]
            own = next(r["values"]["color"] for r in team(rows, ALLIES) if r["values"]["name"] == "Pepik")
            teams_of_viewer = {ALLIES: {arrows, knife}, AXIS: {bomb, nothing}, "spectator": {nothing}}
            check(own.startswith("compass"), "cell: a spectator gets the arrows of the player he follows - got %r" % own)
        check_values(viewer, icons, teams_of_viewer)

    def restart():
        """The table as at the start. The restart closes the scoreboard also when TAB is held."""
        request(pipe, "-scores")
        scene(pipe, "cell", 0.5)
        request(pipe, "+scores")
        time.sleep(0.5)
        return places()

    # Only the second column is shown with TAB
    before = restart()
    scene(pipe, "cell_tab", 0.5)
    found = places()
    check("mark" not in found and found["color"] == before["color"] and found["name"] == before["name"],
          "cell: only the second column with TAB, the place looks the same - got %s" % found)
    drawn = {d[1] for d in drawn_values(pipe, icons)}
    check(drawn == {"color"}, "cell: only its values are drawn - got %s" % drawn)
    screenshot(pipe, out_dir, "cell_tab", settle=0.3)
    request(pipe, "-scores")
    scene(pipe, "menu", 0.5)
    found = places()
    check("mark" in found and found["color"][2] == "mark", "cell: both are in the menu - got %s" % found)
    check_values("menu", icons, {ALLIES: {arrows}, AXIS: {bomb, nothing}})
    request(pipe, "key ESCAPE")
    scene(pipe, "cell_all", 0.5)

    # Wrong fields: the columns keep their own places
    request(pipe, "+scores")
    scene(pipe, "cell_wrong", 0.5)
    found = places()
    names = ["medal"] + ["wrong_" + n for n in ("later", "guest", "kind", "undefined", "footer", "self")]
    check(all(found.get(n, (0, 0, "-"))[2] is None for n in names) and len({found[n][0] for n in names if n in found}) == len(names),
          "cell: a column with a wrong cell has its own place - got %s" % found)
    log = read_console()
    for n in names[:1] + names[2:]:
        count = log.count('the column "%s" has a wrong value .cell' % n)
        check(count == 1, "cell: printed once for %s - got %d" % (n, count))
    check(log.count("has a wrong value .cell") == 6, "cell: and for no other column")

    # A place is there while one of its columns is
    before = restart()
    scene(pipe, "cell_hide", 0.5)
    found = places()
    check(found["mark"] == before["mark"] and "color" not in found, "cell: only one of the columns with autohide is empty - got %s" % found)
    scene(pipe, "cell_empty", 0.5)
    found = places()
    check("mark" not in found and "color" not in found and abs(found["name"][1] - before["name"][1] - 13) < 0.1,
          "cell: both are empty, the names have the width of the place - got %s" % found)
    request(pipe, "-scores")

    # A saved scoreboard and the end of the map: everybody sees the marks, the arrows are only for the mates
    scene(pipe, "cell", 0.5)
    at_end = {ALLIES: {arrows, knife}, AXIS: {bomb, nothing}}
    scene(pipe, "snap_one", 0.5)
    scene(pipe, "menu", 0.5)
    tab = tabs(pipe)[2][0]
    click(pipe, tab["x"], tab["y"])
    check(wait_until(lambda: tabs(pipe)[1] == tab["id"], 5), "cell: the saved scoreboard is shown")
    check_values("saved scoreboard", icons, at_end, "scoreboard drawn")
    screenshot(pipe, out_dir, "cell_snapshot", settle=0.3)
    request(pipe, "key ESCAPE")
    scene(pipe, "snap_remove")
    scene(pipe, "end", 1.0)
    check_values("end of the map", icons, at_end)
    screenshot(pipe, out_dir, "cell_end", settle=0.3)


def check_rows(pipe, out_dir):
    """Backgrounds of the rows and margins of the columns. The values are the ones of defineRows and setBackgrounds in test_scoreboard.gsc."""
    bots = ["Pepik", "FrantaK", "kubik", "blueMoon", "zlatyBazant", "Vejvoda", "Marathon", "sn1per.", "Havran"]     # by their slots
    you = 20
    marks = {1: "ffff00/0.50", 6: "ffff00/0.50", 5: "ff8000/0.80"}
    styles = {"left": "full", "mates": "gradient 0.60", "mark": "gradient 0.40", "menu": "full"}

    def get_slot(row):
        """None = the row of the script."""
        name = row["values"]["name"]
        return None if name.startswith("Missing") else bots.index(name) if name in bots else you

    def wanted(row, mates, enemies, sees_all):
        """What the viewer gets: mates, enemies = the teams of the mates and enemies of the one whose values he sees, sees_all = also the marks of the mates."""
        slot, team_name = get_slot(row), row["team"]
        if slot is None:
            return {"left": "ff0000/1.00", "mates": "00ff00/0.35" if team_name in mates else "", "mark": "0000ff/1.00" if team_name in enemies else "", "menu": ""}
        color = PLAYER_COLORS[0 if slot == you else slot + 1 if slot < 4 else slot - 4]
        return {"left": "", "mates": color + "/0.35" if team_name in mates else "",
                "mark": marks.get(slot, "") if sees_all or team_name in enemies else "", "menu": "0066ff/0.30" if slot in (2, 6, you) else ""}

    def look(name, mates, enemies, sees_all=False, shown=("left", "mates", "mark", "menu"), command="scoreboard", own=True):
        """The backgrounds the viewer got and the drawn ones, with their order. shown = the ones that are in this scoreboard."""
        rows = table(pipe, command)[1]
        wrong = [(r["values"]["name"], r["backgrounds"], w) for r in rows for w in [wanted(r, mates, enemies, sees_all)] if r["backgrounds"] != w]
        check(len(rows) == 11 and not wrong, "rows: %s - every row has the backgrounds for the viewer - wrong (got, wanted): %s" % (name, wrong))
        expected = []
        for heading, _ in headings(pipe, command):
            for r in team(rows, heading):
                for background in shown:
                    if r["backgrounds"][background]:
                        color, alpha = r["backgrounds"][background].split("/")
                        expected.append((r["client"], "background %s %s alpha %s color %s" % (background, styles[background], alpha, color)))
                if own and get_slot(r) == you:
                    expected.append((r["client"], "own row"))
        drawn = drawn_backgrounds(pipe, command)
        check(drawn == expected, "rows: %s - drawn in the order they were added, the own row over them - got %s, wanted %s" % (name, drawn, expected))

    def near(a, b):
        return abs(a - b) < 0.16                                    # two numbers with one decimal

    scene(pipe, "rows", 0.5)
    found = [line for line in parsed(pipe) if line.startswith("def background ")]
    check(found == ["def background left style full length 0.50 alpha 0.28 targets tmi", "def background mates style gradient length 0.60 alpha 0.35 targets tmi",
                    "def background mark style gradient length 0.40 alpha 0.50 targets tmi", "def background menu style full length 0.50 alpha 0.30 targets mi"],
          "rows: the definition of the backgrounds - got %s" % found)
    request(pipe, "+scores")
    screenshot(pipe, out_dir, "rows_player", settle=0.5)
    look("a player with TAB", [ALLIES], [AXIS], shown=("left", "mates", "mark"))

    # Margins
    def check_margins(name, command="scoreboard", saved=False):
        """saved = all columns are visible, so "bonus" is always under "grenades"."""
        lines = request(pipe, command)
        places = {m.group(1): (float(m.group(2)), float(m.group(3)), m.group(5)) for m in map(COLUMN.match, lines) if m}
        heading = {m.group(1): tuple(map(float, m.group(2, 3, 4))) for m in map(DRAWN_HEADING.match, lines) if m}
        values = {}
        for m in filter(None, map(DRAWN.match, lines)):
            values.setdefault(m.group(2), []).append((float(m.group(6)), float(m.group(3)), float(m.group(4))))
        check({c: p[2] for c, p in places.items()} == {"name": "1", "medal": "2.5", "status": "0", "score": "0", "kills": "12", "grenades": None, "bonus": None, "ping": None},
              "rows: %s - the margins, a column in the place of another one has the margin of the place - got %s" % (name, places))
        check(("bonus" in values) != saved, "rows: %s - the second value of a place is drawn only when the first one is hidden" % name)
        for c, margin in (("name", 1), ("status", 0), ("grenades", 4)) + ((("bonus", 4),) if not saved else ()):
            check(values.get(c) and all(near(v[0], places[c][0] + margin) for v in values[c]),
                  "rows: %s - %s starts %d after the edge of its column - got %s in %s" % (name, c, margin, values.get(c), places[c]))
        for c, margin in (("score", 0), ("medal", 2.5)):
            check(values.get(c) and all(near(v[0] + v[1], sum(places[c][:2]) - margin) for v in values[c]),
                  "rows: %s - %s ends %.1f before the edge of its column - got %s in %s" % (name, c, margin, values.get(c), places[c]))
        check(all(near(v[0] + v[1] / 2, places["kills"][0] + places["kills"][1] / 2) for v in values["kills"]), "rows: %s - the margin does nothing in the center" % name)
        check(near(heading["name"][0], places["name"][0] + 1) and near(heading["name"][2], places["name"][0] + 1),
              "rows: %s - the heading and the vertical line are at the text - got %s" % (name, heading["name"]))
        check(near(sum(heading["score"][:2]), sum(places["score"][:2])), "rows: %s - the heading aligned to the right too - got %s" % (name, heading["score"]))
        longest = max(values["name"], key=lambda v: v[2])
        check(near(longest[2], sum(places["ping"][:2]) - places["name"][0] - 2) and longest[1] <= longest[2],
              "rows: %s - the text over the empty cells has the width without the margin - got %s in %s" % (name, longest, places))

    check_margins("TAB")
    request(pipe, "-scores")

    scene(pipe, "menu", 0.5)
    click(pipe, 600, 400)                                           # the cursor is not on a row
    screenshot(pipe, out_dir, "rows_menu", settle=0.3)
    look("a player in a menu", [ALLIES], [AXIS])
    check_margins("menu")
    check_gradient(os.path.join(out_dir, "rows_menu.png"), MENU_FIRST_Y - 6 + 12 * 5 + 28 + 12 * 5)
    request(pipe, "key ESCAPE")

    # The others: the values only for the mates of the followed player, none of them for who follows nobody
    request(pipe, "+scores")
    for who, mates, enemies, sees_all in (("axis", [AXIS], [ALLIES], False), ("spectator", [], [], True), ("streamer", [], [], True),
                                          ("follow", [ALLIES], [AXIS], True)):
        scene(pipe, "as_" + who, 0.5)
        screenshot(pipe, out_dir, "rows_" + who, settle=0.3)
        look(who, mates, enemies, sees_all, shown=("left", "mates", "mark"))
    request(pipe, "-scores")

    # A saved scoreboard and the end of the map: also the marks of the mates, as the hidden values of the columns
    scene(pipe, "rows", 0.5)
    scene(pipe, "snap_one", 0.5)
    scene(pipe, "menu", 0.5)
    tab = tabs(pipe)[2][0]
    click(pipe, tab["x"], tab["y"])
    check(wait_until(lambda: tabs(pipe)[1] == tab["id"], 5), "rows: the saved scoreboard is shown")
    time.sleep(0.3)
    look("saved scoreboard", [ALLIES], [AXIS], True, command="scoreboard drawn", own=False)
    check_margins("saved scoreboard", "scoreboard drawn", saved=True)
    screenshot(pipe, out_dir, "rows_snapshot", settle=0.3)
    request(pipe, "key ESCAPE")
    scene(pipe, "snap_remove")
    scene(pipe, "end", 1.0)
    look("end of the map", [ALLIES], [AXIS], True)
    screenshot(pipe, out_dir, "rows_end", settle=0.3)

    # Mistakes of the script: printed once, the defaults are used
    scene(pipe, "rows", 0.5)
    scene(pipe, "rows_wrong", 1.2)
    request(pipe, "+scores")
    time.sleep(0.5)
    log = read_console()
    for text in ('the column "name" has a wrong value .margin = \'-1\'', 'the column "score" has a wrong value .margin = \'25\'',
                 'the column "grenades" has a wrong value .margin = \'x\'', 'at most 4 backgrounds of the rows, "fifth" was not added',
                 "FIFTH defined 0", "not a background of the rows", 'the background "mates" has a wrong value .style = \'round\'',
                 'the background "mates" has a wrong value .length = \'2\'', 'the background "mates" has a wrong value .alpha = \'-0.5\'',
                 'the background "mates" has an unknown field .colour', 'the background "mark" has a wrong value .visibility = \'nobody\'',
                 'a value of the background "menu" has a wrong color \'red\'', 'a value of the background "menu" has a wrong visibility \'friends\'',
                 'a value of the background "menu" has a wrong alpha \'3\'', "a row has a wrong field or value .color"):
        check(log.count(text) == 1, "rows: printed once: %s - got %d" % (text, log.count(text)))
    margins = {m.group(1): m.group(5) for m in map(COLUMN.match, request(pipe, "scoreboard")) if m}
    check(margins["name"] is margins["score"] is margins["grenades"] is None, "rows: a wrong margin is the default one - got %s" % margins)
    check("def background mates style full length 0.50 alpha 0.30 targets tmi" in parsed(pipe), "rows: wrong fields of a background are the default ones")
    found = {r["values"]["name"]: r["backgrounds"]["menu"] for r in table(pipe)[1]}
    check(found["sn1per."] == "" and found["Havran"] == "ffffff/0.30", "rows: no background with a wrong color, the wrong visibility and alpha are the default ones - got %s" % found)
    request(pipe, "-scores")


def check_gradient(path, top):
    """The pixels of the row of the script in the menu: opaque red, over it an opaque blue that fades out over 0.4 of the row. top = y of the row."""
    from PIL import Image
    image = Image.open(path).convert("RGB")
    unit = image.width / 640.0
    wrong = []
    for part in (0.01, 0.1, 0.2, 0.3, 0.39, 0.45, 0.7, 0.98):       # one pixel under the top edge, there are no letters
        pixel = image.getpixel((int((200 + 410 * part) * unit), int(top * unit) + 1))
        blue = max(1 - part / 0.4, 0) * 255
        if any(abs(got - want) > 10 for got, want in zip(pixel, (255 - blue, 0, blue))):
            wrong.append((part, pixel, round(blue)))
    check(not wrong, "rows: the gradient goes linearly from the left edge to nothing at 0.4, under it the full one is on the whole row - wrong %s" % wrong)


def check_names(pipe, out_dir):
    """Names of the longest and widest letters: every drawn name fits in front of the columns."""
    def fits(what):
        drawn = drawn_values(pipe, ["name"])
        too_wide = [d for d in drawn if d[2] > d[3]]
        check(len(drawn) >= 10 and not too_wide, "names: %s - %d names drawn, too wide: %s" % (what, len(drawn), too_wide))

    names = column(table(pipe)[1], "name")
    check("@" * 24 in names and "@" * 31 in names and "W" * 31 in names, "names: 24 and 31 letters - got %s" % names)
    check(all(r["client"] >= 0 for r in table(pipe)[1]), "names: no rows of the script after the restart")
    request(pipe, "+scores")
    screenshot(pipe, out_dir, "names", settle=0.5)
    fits("all names fit")
    scene(pipe, "kick")                                             # the one with 31 x @
    check(wait_until(lambda: any(r["client"] < 0 and r["values"]["name"] == "@" * 31 for r in table(pipe)[1]), 5), "names: the player that left is in the table")
    screenshot(pipe, out_dir, "names_left", settle=0.3)
    fits("also the one of the player that left")
    request(pipe, "-scores")


def check_demo(pipe, out_dir):
    """The scoreboard of a recorded demo is the same as it was in the game."""
    def snapshots():
        """What the client has of the saved scoreboards, as lines."""
        lines = request(pipe, "scoreboard parsed")
        return lines[next((i for i, line in enumerate(lines) if line.startswith("snapshot ")), len(lines)):]

    def play(name):
        path = os.path.join(os.path.dirname(MAIN_DEMO), name + ".dm_1")     # the disconnect unloads the mod
        os.makedirs(os.path.dirname(path), exist_ok=True)
        shutil.copy2(os.path.join(testlib.TEST_DIR, "demos", name + ".dm_1"), path)
        try:
            request(pipe, "demo " + name, 60)
        except RuntimeError as e:
            print("demo: %s" % e, flush=True)                       # the mod is loaded again, the state is checked below
        check(wait_until(lambda: "demo_isPlaying=1" in " ".join(request(pipe, "!state")) and table(pipe)[1], 30), "demo: the table is in " + name)

    scene(pipe, "sd", 1)
    scene(pipe, "snap_one")
    scene(pipe, "four", 1)
    scene(pipe, "snap_two")
    scene(pipe, "alliance", 1)
    before, footer_before, teams_before, snapshots_before = table(pipe), footer(pipe), teams(pipe), snapshots()
    check(len([line for line in snapshots_before if line.endswith("received 1")]) == 2, "demo: two saved scoreboards in the game")
    versions = channels(pipe)
    # The first parts of two changes are here, the second ones would come later
    request(pipe, "clientdata %d %d %d 0 2 $first" % (FOOTER, versions[FOOTER]["version"], versions[FOOTER]["version"] + 1))
    request(pipe, "clientdata %d %d %d 0 2 $second" % (PROGRESS, versions[PROGRESS]["version"], versions[PROGRESS]["version"] + 1))
    request(pipe, "record " + DEMO)
    time.sleep(8)
    request(pipe, "stoprecord")

    # The end of the map: the players can not send commands. A text of more parts is on the way when the recording starts.
    scene(pipe, "end", 1.5)
    request(pipe, "set scr_test_case long")
    request(pipe, "record " + DEMO + "_end")
    print("demo: %s when the second one started" % request(pipe, "clientdata")[0], flush=True)
    check(wait_until(lambda: channels(pipe)[FOOTER]["size"] >= LONG_FOOTER, 10), "demo: the long text came")
    time.sleep(2)
    long_footer = channels(pipe)[FOOTER]
    scene(pipe, "footer_on", 3)                                     # a change of the long text
    end, end_teams, end_footer = table(pipe), teams(pipe), channels(pipe)[FOOTER]
    check(end_footer["version"] > long_footer["version"] and end_footer["received"] - long_footer["received"] < 500, "demo: only the change was sent")
    request(pipe, "stoprecord")

    try:
        request(pipe, "disconnect")                                 # a listen server can not play a demo
    except RuntimeError:
        pass                                                        # the game disconnects by Com_Error
    check(wait_until(lambda: "clientState=0" in " ".join(request(pipe, "!state")), 20), "demo: disconnected")
    check(not table(pipe)[1] and teams(pipe) == ({}, {}), "demo: no table and teams after the disconnect")
    play(DEMO)
    after = table(pipe)
    check(after[0] == before[0] and len(after[1]) == len(before[1]), "demo: the same columns, progress and players")
    got = teams(pipe)
    check(got[0] == teams_before[0] and len(got[0]) == 9, "demo: the same teams - got %s, in the game %s" % (got[0], teams_before[0]))
    mates = sorted(client for client, (name, _) in teams_before[1].items() if name in ("red", "blue"))
    check(got[1] == teams_before[1] and mates == sorted(client for client, (_, color) in got[1].items() if color != "-") and len(mates) > 1,
          "demo: the same players in them and the player colors of the mates %s - got %s, in the game %s" % (mates, got[1], teams_before[1]))
    check(footer(pipe) == footer_before, "demo: the footer is translated as in the game - got %r, in the game %r" % (footer(pipe), footer_before))
    check(snapshots() == snapshots_before, "demo: the saved scoreboards are the same - got %d lines, in the game %d" % (len(snapshots()), len(snapshots_before)))
    data = channels(pipe)
    check(all(data[c]["version"] == versions[c]["version"] for c in data if c != TABLE), "demo: the texts have their versions from the game")
    unfinished = request(pipe, "clientdata")[0]
    check(unfinished.startswith("receiving %d " % len("$first$second")), "demo: the parts of two changes that were not whole are there - got %s" % unfinished)
    request(pipe, "+scores")
    screenshot(pipe, out_dir, "demo", settle=0.3)
    request(pipe, "-scores")

    play(DEMO + "_end")
    check(wait_until(lambda: all(channels(pipe)[FOOTER][v] == end_footer[v] for v in ("version", "size")), 10),
          "demo: the text that was on the way and its later change are in the second demo - got %s, in the game %s" % (channels(pipe)[FOOTER], end_footer))
    wait_until(lambda: len(table(pipe)[1]) == len(end[1]), 2)
    check(table(pipe)[0] == end[0] and len(table(pipe)[1]) == len(end[1]) and teams(pipe)[0] == end_teams[0], "demo: the scoreboard of the end of the map")
    check(snapshots() == snapshots_before, "demo: the saved scoreboards are in the second one too")
    screenshot(pipe, out_dir, "demo_end", settle=0.3)


def footer(pipe):
    """The first section of the text under the players, translated."""
    return next((m.group(3) for m in map(FOOTER_LINE.match, request(pipe, "scoreboard")) if m), "")


def list_footers(pipe):
    """[(name, targets)] of the sections, targets = letters of TAB, menu, intermission."""
    return [m.group(1, 2) for m in map(FOOTER_LINE.match, request(pipe, "scoreboard")) if m]


def check_columns(count, players):
    def run(pipe):
        head, rows = table(pipe)
        check(head[:2] == (1 if count else 0, count), "%d columns - got %s" % (count, head[:2]))
        check(len(rows) == players, "%d players - got %d" % (players, len(rows)))
        print("data: %s" % channels(pipe), flush=True)
    return run


def check_short(pipe):
    """The objective has the names of the bound keys and its new lines, the footer is a localizedMessage() with parameters."""
    check_columns(3, 10)(pipe)
    lines = request(pipe, "scoreboard")
    objective = [re.sub(r"\^\d", "", line[len("objective "):]) for line in lines if line.startswith("objective ")]
    check(len(objective) == 3 and re.match(r"^Press [^\[{]+ to ready up\.$", objective[0]) is not None
          and re.match(r"^Hold [^\[{]+ to aim\.$", objective[1]) is not None and objective[2] == "Third line",
          "short: the objective with the bound keys in 3 lines - got %s" % objective)
    text = footer(pipe)
    check("Pepik" in text and "30" in text and "&&" not in text and "MP_" not in text,
          "short: the footer is translated with its parameters - got %r" % text)


def check_edge(pipe):
    """Unusual values and mistakes of the script do not stop the server or drop the player."""
    def values(number):
        return column(team(table(pipe)[1], number), "value")

    check(values(ALLIES) == ["nan", "inf", "10.5", "10", "9.0"], "edge: numbers in color are sorted as numbers, nan and inf as texts - got %s" % values(ALLIES))
    check(values(AXIS) == ["abc", "12", "8", "-1.5", ""], "edge: a player without a value is the last - got %s" % values(AXIS))
    long_value = max(column(table(pipe)[1], "long0"), key=len)
    check(long_value == "ř" * 127, "edge: a too long value is cut at a whole letter - got %d characters, the end %a" % (len(long_value), long_value[-3:]))
    log = read_console()
    check(log.count("has a wrong value .align = 'wrongwrong") == 1, "edge: a very long wrong value is printed once")
    check('the item "lost/item" is not shown' in log, "edge: an item without its parent is printed")

    scene(pipe, "huge", 1.2)
    check("the values are too long to be sent" in read_console(), "edge: a too long table is printed")
    check(len(table(pipe)[1]) == 10 and "77" not in values(ALLIES), "edge: the player is in the game and has the last table")
    scene(pipe, "small")
    check(wait_until(lambda: values(ALLIES)[2:3] == ["77"], 5), "edge: the next table that fits is sent - got %s" % values(ALLIES))

    scene(pipe, "teams", 0.5)
    found, players = teams(pipe)
    last = [client for client, (name, _) in players.items() if name == "team63"]
    check(len(found) == 68 and found.get("team63", {}).get("heading") == "Team number 63" and len(last) == 1,
          "edge: 64 teams of the script and the 4 of the game - got %d, in the last one %s" % (len(found), last))
    check(len(team(table(pipe)[1], "team63")) == 1, "edge: the player of the last team is in the table")
    print("edge: %d characters of the teams" % channels(pipe)[TEAMS]["size"], flush=True)


def check_data(pipe, out_dir):
    """Only what has changed is sent, and everything again after a new map."""
    warnings = read_console().count(DO_NOT_FIT)                     # of the scene "hostile"
    scene(pipe, "sd", 1.5)
    start = channels(pipe)
    scene(pipe, "fields", 1.5)
    after = channels(pipe)
    size, received = after[DEF]["size"], after[DEF]["received"] - start[DEF]["received"]
    print("data: first %s, after the fields %s" % (start, after), flush=True)
    check(after[DEF]["version"] != start[DEF]["version"] and 0 < received < size / 3,
          "data: only the changed fields of the definition are sent - got %d characters of %d" % (received, size))
    check(after[PROGRESS] == start[PROGRESS] and after[FOOTER] == start[FOOTER], "data: what has not changed is not sent")

    request(pipe, "set scr_test_case long")
    check(wait_until(lambda: channels(pipe)[FOOTER]["size"] == LONG_FOOTER, 10),
          "data: a text over 8192 characters came in more parts - got %d" % channels(pipe)[FOOTER]["size"])
    check("clientState=8" in " ".join(request(pipe, "!state")) and len(table(pipe)[1]) == 11,
          "data: the player is in the game, the row of the script is in the table")

    # The client writes what he has into the demo
    before = channels(pipe)
    request(pipe, "record " + DEMO + "_data")
    time.sleep(3)
    after = channels(pipe)
    check({c: v for c, v in after.items() if c != TABLE} == {c: v for c, v in before.items() if c != TABLE},
          "data: nothing is sent again when a demo is started")
    request(pipe, "stoprecord")
    check(read_console().count(DO_NOT_FIT) == warnings, "data: all changes fit to what the client has")

    # Parts of more texts mixed, as a newer server can send them, also of a channel the client does not know
    first, second = after[FOOTER]["version"] + 1000000, after[FOOTER]["version"] + 1000001
    for part in ("%d 0 %d 0 3 x,tmi," % (FOOTER, first), "57 0 %d 0 2 new" % second, "%d 0 %d 0 2 12,allies," % (PROGRESS, second),
                 "%d 0 %d 1 3 mixed+" % (FOOTER, first), "57 0 %d 1 2 new" % second, "%d 0 %d 1 2 axis||" % (PROGRESS, second)):
        request(pipe, "clientdata " + part)
    now = channels(pipe)
    check(now[PROGRESS]["version"] == second and now[FOOTER]["version"] == after[FOOTER]["version"],
          "data: a text that came between the parts of another one is used, the other one waits - got %s" % now)
    # The unfinished one is written into a demo too, its parts are shorter than the ones of our server
    request(pipe, "record " + DEMO + "_parts")
    time.sleep(1.5)
    request(pipe, "stoprecord")
    check("clientState=8" in " ".join(request(pipe, "!state")), "data: a demo started between short parts")
    request(pipe, "clientdata %d 0 %d 2 3 parts" % (FOOTER, first))
    got = ["".join(line[5:] for line in request(pipe, "clientdata %d" % channel) if line.startswith("text ")) for channel in (FOOTER, PROGRESS)]
    check(got == ["x,tmi,mixed+parts", "12,allies,axis||"] and channels(pipe)[FOOTER]["version"] == first and len(now) == CHANNELS,
          "data: the other one is whole after its last part - got %s" % got)
    request(pipe, "clientdata again")
    check(wait_until(lambda: channels(pipe)[FOOTER]["size"] == LONG_FOOTER and channels(pipe)[PROGRESS]["version"] < 1000000, 10),
          "data: the right texts again")
    after = channels(pipe)

    # A bug: a change made from a version the client does not have
    version = after[DEF]["version"]
    for number in range(3):
        request(pipe, "clientdata %d %d %d 0 1 $x" % (DEF, version + 1000000, version + 1000001 + number))
    check(wait_until(lambda: read_console().count(DO_NOT_FIT) == warnings + 1, 3) and channels(pipe)[DEF]["version"] == version,
          "data: a change that does not fit is not used and reported once")

    ready = read_console().count("SCENE sd READY")
    try:
        request(pipe, "map mp_toujane", 90)
    except RuntimeError as e:
        print("data: %s" % e, flush=True)                           # the pipe can lose the answer while the map is loaded
    check(wait_until(lambda: read_console().count("SCENE sd READY") > ready, 90), "data: a new map")
    # The old bots are in their slots for a while, so not all of them can join again
    players = 1 + int(re.findall(r"^READY .* with (\d+) bots", read_console(), re.M)[-1])
    wait_until(lambda: len(table(pipe)[1]) == players, 5)
    head, rows = table(pipe)
    check(head[:2] == (1, 12) and len(rows) == players > 1 and channels(pipe)[FOOTER]["size"] == start[FOOTER]["size"],
          "data: the new map has its own scoreboard - got %s, %d players, footer %d" % (head[:2], len(rows), channels(pipe)[FOOTER]["size"]))
    screenshot(pipe, out_dir, "data", settle=0.3)


def tabs(pipe):
    """(snapshots of the server, the drawn one or 0, [{id, selected, x, y, text}] of the drawn buttons)."""
    lines = request(pipe, "scoreboard tabs")
    head = next(m for m in map(TABS.match, lines) if m)
    found = [{"id": int(m.group(1)), "selected": m.group(2) == "1", "x": float(m.group(3)), "y": float(m.group(4)), "text": m.group(5)}
             for m in map(TAB.match, lines) if m]
    return int(head.group(1)), int(head.group(2)), found


def check_snapshots(pipe, out_dir):
    """scoreboardSaveSnapshot: the scoreboards of the previous maps in the menu."""
    def drawn():
        """What a snapshot has to keep: columns, progress, headings and the rows without the client numbers."""
        head = table(pipe, "scoreboard drawn")
        lines = request(pipe, "scoreboard drawn")
        return (head[0], headings(pipe, "scoreboard drawn"), [(r["team"], r["values"], r["backgrounds"]) for r in head[1]],
                [line for line in lines if FOOTER_LINE.match(line)])

    def select(number):
        """Clicks the button and waits for its scoreboard, returns the id."""
        tab = tabs(pipe)[2][number]
        click(pipe, tab["x"], tab["y"])
        check(wait_until(lambda: tabs(pipe)[1] == tab["id"], 5), "snapshots: a click on %r shows it" % tab["text"])
        check([t["id"] for t in tabs(pipe)[2] if t["selected"]] == [tab["id"]], "snapshots: only the button %r is selected" % tab["text"])
        return tab["id"]

    scene(pipe, "sd", 1.5)
    scene(pipe, "menu", 0.3)
    check(tabs(pipe) == (0, 0, []), "snapshots: no buttons when nothing is saved - got %s" % (tabs(pipe),))
    request(pipe, "key ESCAPE")

    # The first map: a player leaves after it was saved, then the second one has other teams and columns
    first = drawn()
    scene(pipe, "snap_one")
    scene(pipe, "leave")
    scene(pipe, "four", 1.0)
    second = drawn()
    scene(pipe, "snap_two")
    check(wait_until(lambda: sum(line.startswith("snapshot ") and line.endswith("received 1") for line in parsed(pipe)) == 2, 3),
          "snapshots: the client has the data of all of them before a player clicks one")
    scene(pipe, "menu", 0.3)
    count, shown, buttons = tabs(pipe)
    print("snapshots: %s" % buttons, flush=True)
    check(count == 2 and shown == 0 and [b["selected"] for b in buttons] == [False, False, True] and buttons[2]["id"] == 0,
          "snapshots: two saved maps and the current one, which is selected")
    check(buttons[0]["text"].endswith("13:7") and buttons[1]["text"] == "Score" and "Toujane" in buttons[2]["text"],
          "snapshots: the texts of the buttons - got %s" % [b["text"] for b in buttons])
    screenshot(pipe, out_dir, "snapshots_current", settle=0.3)

    select(0)
    screenshot(pipe, out_dir, "snapshots_first", settle=0.3)
    got = drawn()
    check(got[0] == first[0] and got[1] == first[1] and got[3] == first[3], "snapshots: columns, progress, teams and footer of the first map - got %s, wanted %s"
          % (got[:2], first[:2]))
    lines = parsed(pipe)
    lines = lines[lines.index("snapshot 1 label Toujane+~5e313~3a7 received 1"):next(i for i, line in enumerate(lines) if line.startswith("snapshot 2 "))]
    colors = re.findall(r"^team (allies|axis) .* color (\S+) .* game 1$", "\n".join(lines), re.M)
    check(colors == [("allies", "4040bf"), ("axis", "999999")], "snapshots: the colors of the nations of the saved map (g_TeamColor_*) - got %s" % colors)
    check([r[1]["name"] for r in got[2]] == [r[1]["name"] for r in first[2]] and len(got[2]) == 10, "snapshots: all players, also the one that left")
    marks, wanted = ([(r[0], r[1]["mark"]) for r in found[2]] for found in (got, first))
    check(marks == wanted and any("compass" in mark for _, mark in marks),
          "snapshots: the values only for mates or enemies as they were - got %s, wanted %s" % (marks, wanted))
    enemies = [r[1]["grenades"] for r in got[2] if r[0] == AXIS]
    check(any(r[1]["grenades"] == "-" for r in first[2] if r[0] == AXIS) and "-" not in enemies,
          "snapshots: the hidden values of the enemies are there - got %s" % enemies)
    print("snapshots: a snapshot has %d characters, the list %d" % (channels(pipe)[SNAPSHOT]["size"], channels(pipe)[SNAPSHOTS]["size"]), flush=True)
    click(pipe, MENU_X, MENU_FIRST_Y)
    check(items(pipe)[0] == "-", "snapshots: a click on a player of a previous map does nothing")

    select(1)
    got = drawn()
    check(got[0] == second[0] and got[1] == second[1] and len(got[2]) == len(second[2]), "snapshots: the second map - got %s" % (got[:2],))
    screenshot(pipe, out_dir, "snapshots_second", settle=0.3)
    updates = channels(pipe)[SNAPSHOT]["updates"]
    select(0)
    time.sleep(0.5)
    check(channels(pipe)[SNAPSHOT]["updates"] == updates, "snapshots: what the client has is not sent again")

    # The scoreboard over the game is always the current one, the menu starts with it too
    request(pipe, "key ESCAPE")
    request(pipe, "+scores")
    time.sleep(0.5)
    check(tabs(pipe) == (2, 0, []) and drawn()[1] == second[1], "snapshots: TAB shows the current map without buttons - got %s" % (tabs(pipe),))
    request(pipe, "-scores")
    scene(pipe, "menu", 0.3)
    check(tabs(pipe)[1] == 0 and tabs(pipe)[2][2]["selected"], "snapshots: the menu opens with the current map")

    # The same name again, while it is shown
    old = select(0)
    scene(pipe, "snap_again")
    count, shown, buttons = tabs(pipe)
    check(count == 2 and shown == 0 and buttons[0]["text"] == "Toujane again" and buttons[0]["id"] != old,
          "snapshots: the replaced one is not shown any more, its button has the new text - got %s" % (buttons,))
    select(0)
    check(drawn()[1] == second[1], "snapshots: the replaced one has the new data")
    request(pipe, "key ESCAPE")

    # A real change of the map
    ready = read_console().count("SCENE four READY")
    try:
        request(pipe, "map mp_toujane", 90)
    except RuntimeError as e:
        print("snapshots: %s" % e, flush=True)
    check(wait_until(lambda: read_console().count("SCENE four READY") > ready, 90), "snapshots: a new map")
    scene(pipe, "menu", 0.5)
    count, shown, buttons = tabs(pipe)
    check(count == 2 and shown == 0 and "Toujane" in buttons[2]["text"], "snapshots: they stay after a change of the map - got %s" % buttons)
    select(1)
    check(drawn()[1] == second[1] and len(drawn()[2]) == len(second[2]), "snapshots: and have their data")

    scene(pipe, "snap_many")
    count, shown, buttons = tabs(pipe)
    check(count == 10 and [b["text"] for b in buttons[:-1]] == ["Long name of a map %d" % i for i in range(3, 13)],
          "snapshots: at most 10, the oldest ones are removed - got %s" % [b["text"] for b in buttons])
    check(all(200 < b["x"] < 610 for b in buttons), "snapshots: all buttons are in the menu - got %s" % [b["x"] for b in buttons])
    select(9)
    screenshot(pipe, out_dir, "snapshots_many", settle=0.3)
    scene(pipe, "snap_remove")
    check(tabs(pipe) == (0, 0, []) and drawn()[1] == headings(pipe), "snapshots: after the removal the current one is shown - got %s" % (tabs(pipe),))

    # Data our server never sends
    inject(pipe, SNAPSHOTS, "|".join("%s,Map" % i for i in ["-1", "0", "x", "", "5"] + list(range(100, 200))))
    check(wait_until(lambda: tabs(pipe)[0] == 10, 3), "snapshots: wrong and too many in the list - got %s" % (tabs(pipe),))
    for text in (";;;;;", "5", "5;1", "999;1|c,a;x;x;x;x", "5;garbage;-1|||;,,,|;-7.9,?,?|;zz|p,1.1", "5;" + ";".join(["|,;~zz" * 3000] * 5), ""):
        inject(pipe, SNAPSHOT, text)
    click(pipe, tabs(pipe)[2][0]["x"], tabs(pipe)[2][0]["y"])
    inject(pipe, SNAPSHOT, "5;1|w,382,382|c,a,t,40,c,A,1,,,tmi,;2,allies,nobody|a|O5;f,tmi,Text;"
           + "|".join("%d.1,nobody,,,%s" % (i, "x" * 200) for i in range(150)) + ";1|t,allies,,,,,0,s|p,0.0")
    time.sleep(0.5)
    check("clientState=8" in " ".join(request(pipe, "!state")) and tabs(pipe)[2], "snapshots: the game runs with wrong data")
    screenshot(pipe, out_dir, "snapshots_wrong", settle=0.3)
    request(pipe, "key ESCAPE")
    request(pipe, "clientdata again")
    check(wait_until(lambda: tabs(pipe)[0] == 0, 5), "snapshots: the right list again")


def escape(text):
    """data_format_escape of a text of ASCII letters."""
    return "".join("+" if c == " " else c if c.isalnum() or c in "_-^&.{}@#" else "~%02x" % ord(c) for c in text)


def inject(pipe, channel, text):
    """Gives the client a whole text of the channel as if the server had sent it."""
    inject.version += 1
    inject.last = (channel, inject.version, len(text))
    chunks = [text[i:i + 900] for i in range(0, len(text), 900)] or [""]
    for part, chunk in enumerate(chunks):
        request(pipe, "clientdata %d 0 %d %d %d %s" % (channel, inject.version, part, len(chunks), chunk))


inject.version, inject.last = 1000000, None


def check_hostile(pipe, out_dir):
    """Data our server never sends: the client must not crash, freeze, take all memory or run the commands of the server."""
    def draw_count():
        return next(int(line.split()[1]) for line in request(pipe, "scoreboard count", 60) if line.startswith("drawn"))

    def check_alive(what, limit=60):
        """The scoreboard with the data is drawn 10 times, one frame may take the limit in ms."""
        count, start = draw_count(), time.time()
        drawn = wait_until(lambda: draw_count() >= count + 10, 20)
        frame = (time.time() - start) * 1000 / max(draw_count() - count, 1)
        state = " ".join(request(pipe, "!state"))
        channel, version, size = inject.last
        now = channels(pipe)[channel]
        check((now["version"], now["size"]) == (version, size), "hostile: %s - the data were there all the time, %d characters" % (what, size))
        check(drawn and "clientState=8" in state and frame < limit, "hostile: %s - the game runs, a frame takes %.0f ms" % (what, frame))

    def receiving():
        line = next(line for line in request(pipe, "clientdata") if line.startswith("receiving"))
        return int(line.split()[1]), int(line.split()[3])

    scene(pipe, "sd", 1.5)
    request(pipe, "+scores")

    # Texts longer than the buffers of the engine, also with 0x16, which gives a text to the original translation
    for what, text in (("a long key", "\x14" + "A" * 9000), ("a long text with 0x16", "\x14KEY\x15\x16" + "B" * 9000), ("only markers", "\x17" * 3000),
                       ("0x16 at the end", "\x17" + "C" * 9000 + "\x16")):
        inject(pipe, FOOTER, "x,tmi," + escape(text))
        check_alive("footer: " + what)
        inject(pipe, TEAMS, "1|t,allies,%s,,,1,0,s|t,axis,,,,1,0,s|p,0.0,1.1" % escape(text))
        check_alive("heading of a team: " + what)

    # Nine parameters that have the placeholders of all others, in every cell
    everything = "\x14" + "&&1&&2&&3&&4&&5&&6&&7&&8&&9"
    inject(pipe, TABLE, "|".join("%d.1,t,,,%s" % (i, escape(everything * 10)) for i in range(64)))
    check_alive("placeholders in each other")

    # One word without a width, and one without a space
    inject(pipe, FOOTER, "x,tmi," + escape("^1") * 19000)
    check_alive("38000 characters of color codes")
    inject(pipe, FOOTER, "x,tmi," + "^1ab" * 9900)
    check_alive("a word of 39600 characters")
    inject(pipe, TABLE, "0.1,t,,," + ":".join(["^1" * 1200] * 16))
    check_alive("long values of codes")

    # Too many records
    inject(pipe, TABLE, "|".join(["-1.0,,allies,,a"] * 2500))
    rows = len(table(pipe)[1])
    check(rows == 64 + 64, "hostile: 2500 rows are cut - got %d" % rows)
    inject(pipe, FOOTER, "|".join(["x,tmi,text"] * 3500))
    footers = len(list_footers(pipe))
    check(footers == 16, "hostile: 3500 sections of the footer are cut - got %d" % footers)
    inject(pipe, PROGRESS, "12,allies,axis|%s|%s" % (",".join(["icon"] * 500), ",".join(["O50", "T1", "1a", "2z"] * 2500)))
    check_alive("too many rows, footers and events")
    inject(pipe, PROGRESS, "-5,,|,|1a")
    inject(pipe, PROGRESS, "99999999999,a,b|x|0~,1\x7f,O-7,O99999999999,T,T9,H,H")
    inject(pipe, TEAMS, "1|p,0.0,63.68,64.0,-1.-1|" + "|".join("t,t%d,,,,,," % i for i in range(300)) + "|p,1.67,2.68,99999999999.3")
    count = len(teams(pipe)[0])
    check(count == 68, "hostile: 300 teams are cut - got %d" % count)
    check_alive("wrong numbers")
    inject(pipe, TEAMS, "1|t,allies,,,,,0,s|p," + ",".join("%d.0" % i for i in range(8)))
    inject(pipe, TEAM_COLORS, "0.ff0000,1.zzzzzz,2.ff,3.00ff00.1,4,x.0000ff,64.ff0000,-1.ff0000,99999999999.ff0000,,.,5.0000ff")
    colors = [color for _, color in teams(pipe)[1].values()]
    check(colors == ["ff0000", "-", "-", "00ff00", "-", "0000ff", "-", "-"], "hostile: wrong player colors are not used - got %s" % colors)
    check_alive("wrong player colors")
    # No "//", the engine cuts the command there (a comment)
    sizes = ["x/0/ff0000", "x/-5/", "x/99999999999/zz", "x/y/00ff00", "/500/ff0000", "x/", "x/500", "x/500/0000ff/1", "/", "/1/"]
    inject(pipe, TABLE, "|".join("%d.1,t,,,%s" % (i, ":".join([size] * 12)) for i, size in enumerate(sizes)))
    check_alive("wrong sizes and colors of icons")

    # Columns in the place of itself, of a later one, of one that has no place, of another kind, of one that is not there
    cells = ["", "0", "3", "0", "1", "4", "99999999999", "-1", "x", "0.5"]
    kinds = "iiiitittii"
    inject(pipe, DEF, "1|w,382,382" + "".join("|c,c%d,%s,20,c,,1,220,220,tmi,,%s" % (i, kinds[i], cell) for i, cell in enumerate(cells)))
    got = [int(line.rsplit(" cell ", 1)[1]) if " cell " in line else -1 for line in parsed(pipe) if line.startswith("def column c")][:len(cells)]
    check(got == [-1, 0, -1, 0, -1, -1, -1, -1, 0, 0], "hostile: wrong places of columns are not used - got %s" % got)
    check_alive("wrong places of columns")

    # Backgrounds and margins: at most 4, all numbers in their limits
    records = ["b", "b,full,f,500,300,tmi", "b,low,g,-5,-1,tmi", "b,high,g,99999,99999,tmi,x", "b,fifth,f,500,300,tmi", "b,sixth,f,500,300,tmi"]
    margins = ["", "-5", "99999", "x", "1500"]
    inject(pipe, DEF, "1|w,382,382|" + "|".join(records) + "".join("|c,m%d,t,20,l,,1,220,220,tmi,,,%s" % (i, m) for i, m in enumerate(margins)))
    wrong = ["zzzzzz:ff0000.-5:00ff00.99999:0000ff.x:ff0000:ff0000", ":" * 3000, ".:..:ff:ff0000.500.500", "ff0000." + "9" * 300, "00ff00:00ff00:00ff00:00ff00"]
    inject(pipe, TABLE, "|".join("%d.1,t,,%s,a:b:c:d:e" % (i, text) for i, text in enumerate(wrong * 3)))
    lines = parsed(pipe)
    got = [line for line in lines if line.startswith("def background ")]
    check(got == ["def background - style - length 0.10 alpha 0.00 targets ", "def background full style full length 0.50 alpha 0.30 targets tmi",
                  "def background low style gradient length 0.10 alpha 0.00 targets tmi", "def background high style gradient length 1.00 alpha 1.00 targets tmi"],
          "hostile: 4 backgrounds with the numbers in their limits - got %s" % got)
    got = [re.search(r" margin (\S+)", line).group(1) for line in lines if line.startswith("def column m")]
    check(got == ["4", "0", "20", "0", "1.5"], "hostile: the margins are in their limits - got %s" % got)
    got = table(pipe)[1][0]["backgrounds"]
    check(got == {"-": "", "full": "ff0000/0.00", "low": "00ff00/1.00", "high": "0000ff/0.00"}, "hostile: the values of the backgrounds too - got %s" % got)
    check_alive("wrong backgrounds")

    # Names of materials
    inject(pipe, FOOTER, "")
    inject(pipe, DEF, "1|w,382,382|f,50,50|c,name,t,0,l,,1,50,50,tmi,|c,icon,i,20,c,,1,50,50,tmi,")        # small, so most rows are on the screen
    for i in range(4):
        inject(pipe, TABLE, "|".join("%d.1,t,,,a:hostile_%d_%d" % (j, i, j) for j in range(64)) + "|" +
               "|".join("-1.0,,allies,,a:hostile_row_%d_%d" % (i, j) for j in range(64)))
        inject(pipe, TEAMS, "1|t,allies,,,,,0,s|p," + ",".join("%d.0" % j for j in range(64)))
        check_alive("new materials", 500)                           # it looks for the files of all of them
    materials = receiving()[1]
    check(materials == 256, "hostile: at most 256 different materials - got %d" % materials)
    inject(pipe, TABLE, "0.1,t,,,a:%s|1.1,t,,,a:~2e~2e~2fmain|2.1,t,,,a:~5cx|3.1,t,,,a:~25s~25n" % ("m" * 9000))
    check_alive("wrong names of materials")
    check(receiving()[1] == materials, "hostile: wrong names of materials are not used - got %d" % receiving()[1])

    # Parts without an end
    inject.version += 1
    largest = 0
    for part in range(100):
        request(pipe, "clientdata %d 0 %d %d 1000000 %s" % (FOOTER, inject.version, part, "x" * 900))
        largest = max(largest, receiving()[0])
    check(39000 < largest <= 40000 and receiving()[0] == 0, "hostile: parts without an end are thrown away - got at most %d characters" % largest)
    for wrong in ("0 0 5 -1 0 x", "0 0 5 0 -1 x", "-1 0 5 0 1 x", "99999 0 5 0 1 x", "0 77 5 0 1 $AB", "3 0 5 0 1 $zzzzzzzz$AB", "3 0 5 0 1 $", "x x x x x x"):
        request(pipe, "clientdata " + wrong)
    request(pipe, "clientdata again")
    check(wait_until(lambda: len(table(pipe)[1]) == 10 and channels(pipe)[TABLE]["version"] < 1000000, 5), "hostile: the table is right again")
    request(pipe, "-scores")

    # Items of a context menu that would run a menu script of the server, and one without a name
    request(pipe, "set hostile_test 0")
    scene(pipe, "sd", 1.5)
    scene(pipe, "menu", 1.0)
    evil = '" ; exec "set hostile_test 1" ; play "'
    paths = ["", evil, "a/b/c", "/x", "x/", "a\nb", "ok"]
    inject(pipe, CONTEXT_MENU_DEF, "1|m,player" + "".join("|i,%s,Item+%d,,a,e" % (escape(path), i) for i, path in enumerate(paths)) +
           "|m,%s|i,ok2,Text,,a,e" % escape(evil))
    inject(pipe, CONTEXT_MENU_STATES, ",".join("%d.e" % i for i in range(6)) + ",6.d,-1.e,99999.e," + ",".join(["6.e"] * 4000))
    click(pipe, MENU_X, MENU_FIRST_Y)
    menu, _, found = items(pipe)
    check(menu == "player" and list(found) == ["ok"], "hostile: only the item with a right name is in the menu - got %s %s" % (menu, list(found)))
    check(found.get("ok", {}).get("state") == "e", "hostile: the others keep their numbers for the states - got %s" % found)
    click_item(pipe, "ok")
    check_alive("the context menu")
    check(any('"0' in line for line in request(pipe, "hostile_test")), "hostile: no command of the server was run")

    # The right data for the next scenes
    request(pipe, "clientdata again")
    scene(pipe, "sd", 1.5)
    check(len(table(pipe)[1]) == 10 and all(data["version"] < 1000000 for data in channels(pipe).values()), "hostile: all data are right again")


def inject_all(pipe, texts):
    """Gives the client the texts of all channels ({number: text}, the missing ones are empty). The server can send its own ones meanwhile."""
    for _ in range(3):
        versions = {}
        for channel in range(CHANNELS):
            inject(pipe, channel, texts.get(channel, ""))
            versions[channel] = inject.version
        time.sleep(0.2)                                             # they are read in the next frame
        if {channel: data["version"] for channel, data in channels(pipe).items()} == versions:
            return True
    return False


def parsed(pipe):
    """All what the client has read from the texts, as lines."""
    return (request(pipe, "scoreboard parsed") + request(pipe, "contextmenu parsed") +
            [line for line in request(pipe, "teams") if line.startswith("player ")])


def save_format(pipe, version):
    """Saves the texts of the server in some scenes and what the client has read from them. Only for a new format, the saved ones never change."""
    path = os.path.join(FORMATS, "scoreboard_format_%s.json" % version)
    if os.path.exists(path):
        raise RuntimeError("%s exists, texts of a released format are never changed" % path)
    samples = []

    def save(name):
        texts = {channel: "".join(line[5:] for line in request(pipe, "clientdata %d" % channel) if line.startswith("text "))
                 for channel in range(CHANNELS)}
        if not inject_all(pipe, texts):                             # so it is really read from what is saved
            raise RuntimeError("%s: the server has sent new data" % name)
        samples.append({"scene": name, "texts": texts, "parsed": parsed(pipe)})
        request(pipe, "clientdata again")
        time.sleep(1.5)

    for name in ("sd", "score", "zpam", "match", "four", "rows"):
        scene(pipe, name, 1.5)
        if name == "sd":
            scene(pipe, "nopraise", 0.5)
            scene(pipe, "snap_one", 0.5)
            scene(pipe, "snap_two", 0.5)
        save(name)
        if name == "match":
            scene(pipe, "as_spectator", 0.5)
            save("match as a spectator")
    scene(pipe, "sd", 1.5)
    scene(pipe, "kick", 1.5)
    save("kick")
    os.makedirs(FORMATS, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(samples, f, indent=1)
        f.write("\n")
    print("saved %s" % path, flush=True)


def check_format(pipe, out_dir):
    """Texts of the released formats are read as when they were released, and the client ignores what only a newer server knows."""
    scene(pipe, "sd", 1.5)
    files = sorted(glob.glob(os.path.join(FORMATS, "scoreboard_format_*.json")))
    check(len(files) > 0, "format: there are texts of the released formats")
    for path in files:
        with open(path, encoding="utf-8") as f:
            samples = json.load(f)
        for sample in samples:
            what = "format: %s, scene %s" % (os.path.basename(path), sample["scene"])
            check(inject_all(pipe, {int(channel): text for channel, text in sample["texts"].items()}), what + " - the client has the texts")
            lines = parsed(pipe)
            wrong = ["%r, wanted %r" % pair for pair in zip(lines, sample["parsed"]) if pair[0] != pair[1]]
            check(lines == sample["parsed"], what + " - %d lines are read as before - %s" % (len(sample["parsed"]), wrong[:3] or len(lines)))

    # New records, fields behind the known ones, new letters and types. The column "bar" is not shown, its values are skipped.
    newer = {
        DEF: "1|w,400,410,9|z,new,1|o,own|c,name,t,0,l,Name,1,210,220,tmi,,new|c,bar,p,60,c,Bar,1,210,220,tmi,l|c,score,t,30,c,Score,1,210,220,tmi,lq,,2000,new"
             "|b,glow,z,500,300,tmi,new|b,own,f,500,300,tmi,new",
        PROGRESS: "12,allies,axis,new|icon|1a,X5,2,T1,H,1|new",
        FOOTER: "rules,tmiq,Text,new",
        TABLE: "0.1,t,,ff0000:00ff00.500.new:0000ff,Pepik:50:7,new|1.1,q,,,Karel:55:9|-1.0,,allies,,Franta:60:8",
        TEAMS: "1|q,new|t,allies,,,,3,0,s,,new|t,axis,,,,4,0,s|p,0.0,1.1",
        TEAM_COLORS: "0.ff0000.new,1.00ff00",
        SNAPSHOTS: "1,Map,new",
    }
    check(inject_all(pipe, newer), "format: the client has the texts of a newer server")
    head, rows = table(pipe)
    check(head == (1, 3, 2, "allies", "axis"), "format: new records are ignored - got %s" % (head,))
    check([r["values"]["name"] + r["values"]["score"] for r in rows] == ["Pepik7", "Karel9", "Franta8"],
          "format: the values are in the right columns - got %s" % [r["values"] for r in rows])
    sections = [line for line in parsed(pipe) if line.startswith("progress section")][:2]      # then the ones of the snapshot
    check([line.split("events")[1] for line in sections] == [" 1a 2- timeout:2:1-", " 1-"], "format: a new event is ignored - got %s" % sections)
    found, players = teams(pipe)
    check([t["score"] for t in found.values()] == ["3", "4"] and players == {0: ("allies", "ff0000"), 1: ("axis", "00ff00")},
          "format: the teams and the player colors - got %s %s" % (found, players))
    request(pipe, "+scores")
    time.sleep(0.5)
    drawn = [name for name, _, _ in columns(pipe)]
    check(drawn == ["name", "score"], "format: a column of a new type is not drawn - got %s" % drawn)
    drawn = drawn_backgrounds(pipe)
    check([text for _, text in drawn if text != "own row"] == ["background own full alpha 0.50 color 00ff00"],
          "format: a background of a new style is not drawn, the other one is - got %s" % drawn)
    screenshot(pipe, out_dir, "format_newer", settle=0.3)

    before = {channel: data["version"] for channel, data in channels(pipe).items()}
    request(pipe, "clientdata 57 0 2000000 0 1 new")
    time.sleep(0.5)
    check({channel: data["version"] for channel, data in channels(pipe).items()} == before, "format: a new channel is ignored, the client does not ask again")

    # Another version of the definitions: nothing of the feature, the original scoreboard is drawn
    check(inject_all(pipe, {**newer, **{c: "2" + newer[c][1:] for c in (DEF, TEAMS)}}), "format: the client has the texts of the version 2")
    check(table(pipe)[0][0] == 0 and teams(pipe)[0] == {}, "format: definitions of a newer version are not used - got %s" % (table(pipe)[0],))
    screenshot(pipe, out_dir, "format_original", settle=0.3)
    check("clientState=8" in " ".join(request(pipe, "!state")), "format: the game runs")
    request(pipe, "-scores")

    # The context menu
    request(pipe, "clientdata again")
    time.sleep(1.5)
    scene(pipe, "sd", 1.5)
    scene(pipe, "menu", 1.0)
    inject(pipe, CONTEXT_MENU_DEF, "1|z,new|m,player,new|i,first,First,,a,e,new|i,who,Who,,q,e|i,state,State,,a,q|i,last,Last,,a,e")
    inject(pipe, CONTEXT_MENU_STATES, "3.d.-1.new")
    click(pipe, MENU_X, MENU_FIRST_Y)
    found = items(pipe)[2]
    check({path: item["state"] for path, item in found.items()} == {"first": "e", "state": "q", "last": "d"},
          "format: an item for unknown players is not in the menu, the others are - got %s" % found)
    request(pipe, "key ESCAPE")
    request(pipe, "key ESCAPE")
    request(pipe, "clientdata again")
    time.sleep(1.5)


def check_dm(pipe):
    """The footer is a localizedMessage() in another one."""
    check_columns(5, 10)(pipe)
    text = footer(pipe)
    check("100" in text and "&&" not in text and "MP_" not in text and "CGAME_" not in text,
          "dm: the footer is translated with the nested message - got %r" % text)


def check_wide(pipe):
    """The columns keep the widths of the script, the names get the rest of the 540."""
    check_columns(12, 10)(pipe)
    request(pipe, "+scores")
    time.sleep(0.5)
    widths = {name: width for name, _, width in columns(pipe)}
    expected = 540 - 7 * 30 - 20 - 30 - 34 - 26
    check(abs(widths["name"] - expected) < 0.2 and widths["medal"] == 20 and widths["weapon"] == 34,
          "wide: the names have the rest of the width %d - got %s" % (expected, widths))


CHECKS = {"sd": check_sd, "kick": check_kick, "end": check_end, "score": check_columns(3, 10), "short": check_short, "wide": check_wide,
          "edge": check_edge, "many": check_columns(12, 48), "dm": check_dm, "original": check_columns(0, 0)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", default=os.path.join(testlib.TEST_DIR, "scoreboard_results"))
    parser.add_argument("--keep", action="store_true", help="do not quit the game at the end")
    parser.add_argument("--scenes", default=",".join(SCENES), help="scenes to run, sd is always the first")
    parser.add_argument("--mode", default="1280x960", help="resolution (r_mode), 4:3 for the clicks of the scene menu")
    parser.add_argument("--save-format", metavar="VERSION", help="only save the texts of the server into tests/data/scoreboard_format_VERSION.json")
    args = parser.parse_args()
    wanted = args.scenes.split(",")
    scenes = [s for s in wanted if s not in ("sd", "snapshots", "many")]
    # The clicks are counted for a 4:3 picture: the wide r_aspectRatio of the player's config would draw the menus narrower.
    # The colors of the screenshots are compared as they are drawn: the r_gamma of the player's config would change them.
    mode = ["+set", "r_mode", args.mode, "+set", "r_aspectRatio", "auto", "+set", "r_gamma", "1"]

    if args.save_format:
        with testlib.Session("test_scoreboard", args.out, match_server=True, keep=args.keep) as session:
            pipe = session.start_game(*mode)
            wait_log(pipe, r"SCENE sd READY", 90)
            save_format(pipe, args.save_format)
        return session.exit_code()

    sessions = []
    if scenes or "sd" in wanted:
        with testlib.Session("test_scoreboard", args.out, match_server=True, keep=args.keep and not {"snapshots", "many"} & set(wanted)) as session:
            sessions.append(session)
            run_scenes(session, session.start_game(*mode), ["sd"] + scenes)
    if "snapshots" in wanted:                                       # it changes the map too, and with every change fewer bots join again
        with testlib.Session("test_scoreboard", os.path.join(args.out, "snapshots"), match_server=True, keep=args.keep and "many" not in wanted) as session:
            sessions.append(session)
            run_scenes(session, session.start_game(*mode), ["sd", "snapshots"])
    if "many" in wanted:
        with testlib.Session("test_scoreboard", os.path.join(args.out, "many"), match_server=True, keep=args.keep) as session:
            sessions.append(session)
            # A command after the cfg of the mod, which sets 16
            run_scenes(session, session.start_game("+set", "scr_test_table", "many", "+sv_maxclients", "64", *mode), ["many"])

    if not args.keep:
        for path in glob.glob(MAIN_DEMO.replace(".dm_1", "*.dm_1")):
            os.remove(path)                                         # the game has it open until it quits
    code = sessions[-1].exit_code()
    return 2 if any(s.crashed for s in sessions) else code


def run_scenes(session, pipe, scenes):
    """The scenes in one game, the first one is the table the mod starts with."""
    own_checks = {"fields": check_fields, "targets": check_targets, "fonts": check_fonts, "menu": check_menu, "submenu": lambda pipe, out_dir: check_menu(pipe, out_dir, "submenu"),
                  "zpam": check_zpam, "names": check_names, "data": check_data, "demo": check_demo, "match": check_match, "overflow": check_overflow,
                  "cell": check_cell, "rows": check_rows, "hostile": check_hostile, "format": check_format, "snapshots": check_snapshots,
                  "four": lambda pipe, out_dir: check_four(pipe, out_dir, "four"),
                  "fournone": lambda pipe, out_dir: check_four(pipe, out_dir, "fournone")}
    for number, name in enumerate(scenes):
        if name in ("fields", "targets", "fonts", "data", "snapshots", "demo", "hostile", "format", "match", "overflow", "four", "fournone", "cell", "rows"):
            pass                                                    # they start their scenes
        elif number:
            # In the scenes of the table sd nobody has left yet and the fields are not changed
            if name in IN_SCENE and scenes[number - 1] in ("fields", "targets", "fonts", "menu"):
                scene(pipe, "sd")
            scene(pipe, name)
        else:
            wait_log(pipe, r"SCENE %s READY" % name, 90)
        if name in own_checks:
            own_checks[name](pipe, session.out_dir)
            continue
        CHECKS[name](pipe)

        if name != "end":
            request(pipe, "+scores")
        screenshot(pipe, session.out_dir, "%02d_%s" % (number + 1, name), settle=0.5)
        if name == "many":
            for _ in range(20):
                request(pipe, "key MWHEELDOWN")
            screenshot(pipe, session.out_dir, "%02d_%s_scrolled" % (number + 1, name), settle=0.5)
        if name != "end":
            request(pipe, "-scores")
        if name == "many":
            check_submenu_scroll(pipe, session.out_dir)


if __name__ == "__main__":
    sys.exit(main())
