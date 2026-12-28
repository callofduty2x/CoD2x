#ifndef SCOREBOARD_FORMAT_H
#define SCOREBOARD_FORMAT_H

// Scoreboard defined by the scripts (GSC scoreboardAddColumnText, ..., see gsc_scoreboard.cpp): the data between the server and the client
// (mss32/scoreboard.cpp). The texts are escaped, see data_format.cpp. Without a definition the client shows the scoreboard of the game.
// The teams, who is in them, their scores and the player colors are not here, they have their own channels (teams_format.h).
//
// The texts of the channels (server_data.h):
//
//   SERVER_DATA_SCOREBOARD_DEF         records separated by '|', their fields by ',', the first field is the type
//       1                              version of the format, always the first
//       w,<TAB>,<intermission>         widths in units of the 640x480 screen, in a menu it is as wide as the menu item
//       o,own                          order of the teams that have the same field order: own, score, fixed
//       m,<menu>                       context menu of a clicked player (context_menu_format.h)
//       f,<teams>,<footer>             font sizes of the headings of the teams and of the footer, thousandths
//       c,<id>,<type>,<width>,<align>,<heading>,<heading row>,<heading size>,<size>,<targets>,<flags>[,<cell>[,<margin>]]     a column
//             type: t = text, i = icon, another one = the column is not shown   width: 0 = the rest of the scoreboard   align: l / c / r
//             heading size, size: fonts of the heading and of the values, thousandths
//             targets: where it is shown, letters of scoreboardTarget_e, "" = nowhere (values for the context menu)
//             flags: l = line under the heading, a = hidden when it is empty
//             cell: number of a column before it (from 0) whose place it is drawn in, only when it does not have its own. A row shows there the first
//             value that is not empty (a "-" only when there is no other), the other column goes first. The place looks as the other column says.
//             margin: from the edge of the column to its content, thousandths, only when it is not the default. The cell before it can be "" then.
//       b,<id>,<style>,<length>,<alpha>,<targets>      a background of the rows, a later one is drawn over the ones before it
//             style: f = the whole row, g = fades out from the left edge, another one = not drawn   length: of the fade to the width of the row
//             length, alpha: thousandths      targets: as of a column
//   SERVER_DATA_SCOREBOARD_PROGRESS    "" = not shown, else  <rounds of a half>,<team 1>,<team 2>|<icon>,<icon>,...|<event>,<event>,...
//       <rounds of a half> is -1 when the row is not shown and only the teams are needed (the order "fixed")
//       The teams have the numbers 1 and 2 for the whole match, <team 1> and <team 2> are their names now: allies and axis swap at the half time.
//       1, 2, 0        round won by the team / a draw, a letter behind it is the icon (a = the first one of the list)
//       H              half time
//       O<n>           start of an overtime with <n> rounds of a half
//       T<team>        timeout of the team, a letter behind it is the icon
//   SERVER_DATA_SCOREBOARD_FOOTER      sections of the text under the players, from the top, separated by '|'
//       <name>,<targets>,<markdown text>       targets: as of a column
//   SERVER_DATA_SCOREBOARD_TABLE       <row>|<row>...      rows in the order they are shown, every client has his own
//       <client>.<tag>,<relation>,<team>,<backgrounds>,<value>:<value>...      a row
//       client       client number, -1 = a row made by the script (scoreboardAddRow)
//       tag          number of the player in the slot, for the context menu (context_menu_format.h)
//       relation     what the player is for this viewer, the field "who" of the context menu: t = his mate or himself, e = enemy,
//                    o = other (spectator, streamer), s = the viewer sees everything (spectator), "" = a row made by the script
//       team         name of the team of a row made by the script, "" = a player (the teams channel has his team)
//       backgrounds  "" = none, else <rrggbb>[.<alpha>]:<rrggbb>[.<alpha>]...  one for each background, "" = this one is not in the row.
//                    The alpha (thousandths) is there only when it is not the one of the background.
//       value        one for each column, "-" = hidden from this player. Icon: name of the material, "^1name" in the color of the code.
//                    With a color or a size of the script <name>/<size>/<rrggbb>: size in thousandths of an icon of the column, color "" = none.
//                    The size is always there, "//" would be a comment in a server command.
//   SERVER_DATA_SCOREBOARD_SNAPSHOTS   saved scoreboards of the previous maps, the same for all:  <id>,<label>|<id>,<label>...
//       id           never used again, a snapshot saved again has another one
//   SERVER_DATA_SCOREBOARD_SNAPSHOT    and the 9 channels behind it: one of them, in no order, "" = none. Every client has his own ones.
//       <id>;<def>;<progress>;<footer>;<table>;<teams>      the texts of the other channels as they were when it was saved
//       In its table the players have the client number -1 and the tag 1 (a row of the script has 0) and the name of their team. Its teams do not
//       have the players.

// Where the scoreboard is drawn. A column and a section of the footer have a flag for each one (.showTab, .showMenu, .showIntermission).
enum scoreboardTarget_e {
    SCOREBOARD_TARGET_TAB,
    SCOREBOARD_TARGET_MENU,
    SCOREBOARD_TARGET_INTERMISSION,     // end of the map
    SCOREBOARD_TARGET_COUNT
};
#define SCOREBOARD_TARGET_LETTERS   "tmi"       // in the data

#define SCOREBOARD_COLUMNS_MAX      32          // also the ones that are not shown
#define SCOREBOARD_FOOTERS_MAX      16
#define SCOREBOARD_SNAPSHOTS_MAX    10          // every one has its channel
#define SCOREBOARD_SCRIPT_ROWS_MAX  64          // rows made by the script, the other ones are the players
#define SCOREBOARD_EVENTS_MAX       200         // of the progress
#define SCOREBOARD_EVENT_ICONS_MAX  26          // a - z
#define SCOREBOARD_HALF_ROUNDS_MAX  50          // rounds of a half
#define SCOREBOARD_WIDTH_DEFAULT    382
#define SCOREBOARD_WIDTH_MIN        300
#define SCOREBOARD_WIDTH_MAX        620

// From the edge of a column to its content, thousandths of a unit of the 640x480 screen
#define SCOREBOARD_COLUMN_MARGIN        4000
#define SCOREBOARD_COLUMN_MARGIN_MAX    20000

// Backgrounds of the rows, the numbers in thousandths
#define SCOREBOARD_BACKGROUNDS_MAX              4
#define SCOREBOARD_BACKGROUND_ALPHA             300
#define SCOREBOARD_BACKGROUND_LENGTH            500
#define SCOREBOARD_BACKGROUND_LENGTH_MIN        100

// Font sizes in thousandths, the defaults of the parts
#define SCOREBOARD_FONT_PLAYERS     220         // as in the original
#define SCOREBOARD_FONT_HEADINGS    210
#define SCOREBOARD_FONT_TEAMS       310
#define SCOREBOARD_FONT_FOOTER      200
#define SCOREBOARD_FONT_MIN         50
#define SCOREBOARD_FONT_MAX         1000

// Size of one icon in thousandths of an icon of its column
#define SCOREBOARD_ICON_SIZE_MIN    100
#define SCOREBOARD_ICON_SIZE_FULL   1000

#endif
