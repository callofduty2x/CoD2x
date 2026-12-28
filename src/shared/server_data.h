#ifndef SERVER_DATA_H
#define SERVER_DATA_H

// Texts of the CoD2x features the server keeps the same on the clients (mss32/client_data.cpp), see server_data.cpp

#include <string>
#include <vector>

// What is sent. The number is a part of the protocol: new ones only at the end, a client ignores the ones it does not know. What else can be changed
// is in server_data.cpp.
enum serverDataChannel_t {
    SERVER_DATA_SCOREBOARD_DEF,         // scoreboard_format.h
    SERVER_DATA_SCOREBOARD_PROGRESS,
    SERVER_DATA_SCOREBOARD_FOOTER,
    SERVER_DATA_SCOREBOARD_TABLE,
    SERVER_DATA_CONTEXT_MENU_DEF,       // context_menu_format.h
    SERVER_DATA_CONTEXT_MENU_STATES,
    SERVER_DATA_TEAMS,                  // teams_format.h
    SERVER_DATA_TEAM_COLORS,
    SERVER_DATA_SCOREBOARD_SNAPSHOTS,   // scoreboard_format.h
    SERVER_DATA_SCOREBOARD_SNAPSHOT,    // the first one of 10, every saved scoreboard has its own
    SERVER_DATA_SCOREBOARD_SNAPSHOT_LAST = SERVER_DATA_SCOREBOARD_SNAPSHOT + 9,
    SERVER_DATA_CHANNELS
};

#define SERVER_DATA_COMMAND         'S'         // server command, the game uses B - K, a - i, n - v
#define SERVER_DATA_SIZE_MAX        40000       // characters of one text
#define SERVER_DATA_PART_SIZE       900         // characters of the delta in one command (a command has at most 1023)

std::vector<std::string> server_data_split(const std::string& delta);
std::string server_data_makeCommand(int channel, int base, int version, int part, int parts, const std::string& text);

bool server_data_set(serverDataChannel_t channel, const std::string& text);
bool server_data_setForClient(int clientNum, serverDataChannel_t channel, const std::string& text);
bool server_data_isRestarting(int restartTime);

void server_data_sendAgain(int clientNum);
void server_data_onClientDisconnect(int clientNum);
void server_data_serverFrame();

#endif
