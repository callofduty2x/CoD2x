#ifndef TEAMS_FORMAT_H
#define TEAMS_FORMAT_H

// Teams defined by the scripts (GSC teamsAdd, ..., see gsc_teams.cpp): the data between the server and the client (mss32/teams.cpp). The texts
// are escaped, see data_format.cpp.
//
// The texts of the channels (server_data.h):
//
//   SERVER_DATA_TEAMS              the same for all, records separated by '|', their fields by ',', the first field is the type
//       1                          version of the format, always the first
//       t,<name>,<heading>,<icon>,<color>,<score>,<order>,<show empty>[,g]      a team. The first ones are always allies, axis, none, spectator.
//             heading, icon, color (rrggbb): "" = the one of the game
//             score: "" = not shown   order: the lower ones are higher in the scoreboard
//             show empty: the heading without players: "" = no, s = always, p = when another team with "p" has some (allies and axis)
//             g: only in a snapshot of the scoreboard, the color is the one of the game on that map: the own color of the player goes first
//       p,<client>.<team>,<client>.<team>,...       teams of the connected players, team = number of the record t (0 = the first one)
//
//   SERVER_DATA_TEAM_COLORS        every client has his own: player colors of his mates (playercolor.h)
//       <client>.<rrggbb>,<client>.<rrggbb>,...
//
// Who is a mate of whom is known only to the server. It tells every client only the result for him: the colors here, the hidden values and the
// relations to the players in the table of the scoreboard (scoreboard_format.h).

#define TEAMS_MAX       (64 + 4)    // one of the script for every client (MAX_CLIENTS) and the 4 ones of the game

#endif
