/*
 * Texts of the CoD2x features the server keeps the same on the clients. The client side is in mss32/client_data.cpp.
 *
 *   server_data_set(SERVER_DATA_SCOREBOARD_DEF, def);                       // for all clients, also the ones that connect later
 *   server_data_setForClient(clientNum, SERVER_DATA_SCOREBOARD_TABLE, table);
 *
 *   const std::string& def = client_data_get(SERVER_DATA_SCOREBOARD_DEF);   // on the client
 *
 * A module only sets the text it has now, it can do it in every frame. What was not changed is not sent. A new kind of data needs only a new
 * channel in serverDataChannel_t. The texts have to be escaped (data_format_escape).
 *
 * There are three independent kinds of data, a mod without a scoreboard uses only the first two (and the context menus of the scoreboard):
 *
 *   teams               the same for all: how the teams look and who is in them (gsc_teams.cpp)
 *   colors of mates     for every client: only the players the server says are his mates (playercolor.cpp)
 *   scoreboard          columns, progress and footers the same for all, the table for every client: without what he must not see. The same for
 *                       the saved ones of the previous maps, they are sent as the last ones.
 *
 * They are sent in server commands, which are reliable and keep the order, so the server knows what the client has. A client gets only the
 * difference to it (data_delta.cpp), long ones in more commands:
 *
 *   S <channel> <base> <version> <part> <parts> <delta>        base = version the delta is made from, 0 = from an empty text
 *
 * Every command is in each message to the client until he confirms it. So only a few are on the way at once, the next ones wait for the
 * confirmation. A long text comes a bit later, but it does not slow down the game, and the client is never near the 128 commands on the way the
 * game drops him for. When a text has changed more times meanwhile, only the last version is sent.
 *
 * A client that enters the game after a new map gets everything from the beginning. So he always has all what the server has and never has to ask
 * for it, also not for a demo: he writes his texts into it himself (client_data_getCommands).
 *
 * Changes after the first release. A client with an older protocol can not connect, but these do meet:
 *
 *   new client, old server or old demo          the client has to read every format that was ever released
 *   old client, server with the same protocol   (1.4.7.1 and 1.4.7.5) he has to ignore what he does not know, also in a demo of a newer server
 *
 *   always possible     a channel at the end of the enum, a record with a new type, a field at the end of a record, a new letter where the client
 *                       ignores the ones he does not know. The other side does not have it, so its default has to be right.
 *                       Another channel sent between the parts of a long text: the client receives every channel on its own.
 *   never               another meaning or order of what is there, a number or a letter of something removed used again
 *   new format version  for the definitions that start with "1": the client reads "1" and "2", an old one shows nothing of the feature
 *   new protocol        (VERSION_PROTOCOL in the makefile) the version "2", a larger SERVER_DATA_SIZE_MAX, another delta or command. The delta and
 *                       the command have no version: a changed one needs also another SERVER_DATA_COMMAND, the old one is in the demos.
 *
 * tests/data/scoreboard_format_<version>.json are texts of the released formats and what the client has to read from them (tests/test_scoreboard.py,
 * the scene "format"). These files are never changed, a new format has a new one.
 */

#include "server_data.h"

#include <memory>

#include "shared.h"
#include "cod2_common.h"
#include "cod2_dvars.h"
#include "cod2_server.h"
#include "data_delta.h"

#define SERVER_DATA_PARTS_AT_ONCE   4       // on the way to the client
#define SERVER_DATA_COMMANDS_MAX    64      // of the whole game on the way, more of them = our data wait
#define SERVER_DATA_RESTART_TIME    1000    // ms

// The same text of more clients is there only once, NULL = empty
typedef std::shared_ptr<const std::string> serverDataText_t;

// What the client has
struct serverDataSent_t {
    serverDataText_t text;
    int version = 0;                    // 0 = nothing was sent yet
    bool lost = false;                  // it is not known what he has, send it from the beginning
};

struct serverDataClient_t {
    serverDataText_t texts[SERVER_DATA_CHANNELS];       // only for him, NULL = the one for all
    serverDataSent_t sent[SERVER_DATA_CHANNELS];

    // The delta that is being sent
    int channel = 0, base = 0, version = 0;
    std::vector<std::string> parts;
    size_t part = 0;                    // the next one, behind the last one = nothing is being sent

    int lastCommand = 0;                // number of our last command on the way
};

static serverDataText_t server_data_all[SERVER_DATA_CHANNELS];
static serverDataClient_t server_data_clients[MAX_CLIENTS];
static int server_data_version = 0;     // of the last sent delta, every one has another number


static bool server_data_isSame(const serverDataText_t& a, const serverDataText_t& b)
{
    return a == b || (a && b && *a == *b);
}

static bool server_data_isSame(const serverDataText_t& a, const std::string& text)
{
    return a ? *a == text : text.empty();
}

/** Sets the text for all clients, it replaces the ones of single clients. False = it is too long, they keep the old one. */
bool server_data_set(serverDataChannel_t channel, const std::string& text)
{
    if (text.size() > SERVER_DATA_SIZE_MAX)
        return false;
    if (!server_data_isSame(server_data_all[channel], text))
        server_data_all[channel] = text.empty() ? nullptr : std::make_shared<const std::string>(text);
    for (serverDataClient_t& data : server_data_clients)
        data.texts[channel] = nullptr;
    return true;
}

/** Sets the text for one client, "" = the one for all. False = it is too long, he keeps the old one. */
bool server_data_setForClient(int clientNum, serverDataChannel_t channel, const std::string& text)
{
    if (text.size() > SERVER_DATA_SIZE_MAX)
        return false;
    serverDataText_t& own = server_data_clients[clientNum].texts[channel];
    if (server_data_isSame(own, text))
        return true;
    own = nullptr;
    if (text.empty())
        return true;
    // Teammates have the same one, then also the delta is made only once
    for (const serverDataClient_t& data : server_data_clients) {
        if (data.texts[channel] && *data.texts[channel] == text) {
            own = data.texts[channel];
            return true;
        }
    }
    own = std::make_shared<const std::string>(text);
    return true;
}

/**
 * True for the first second after map_restart(true), restartTime = svs_time of it, 0 = none. The scripts set their values again in the first
 * frames. Until then the modules do not set the new texts, so what the players have open does not blink.
 */
bool server_data_isRestarting(int restartTime)
{
    int elapsed = svs_time - restartTime;
    return restartTime && elapsed >= 0 && elapsed < SERVER_DATA_RESTART_TIME;
}

/** The client gets all texts from the beginning. */
void server_data_sendAgain(int clientNum)
{
    for (serverDataSent_t& sent : server_data_clients[clientNum].sent) {
        sent.text = nullptr;
        sent.lost = sent.version != 0;
    }
}

void server_data_onClientDisconnect(int clientNum)
{
    server_data_clients[clientNum] = {};
}


/** The delta of the two texts, the last ones are kept: a team has the same change. */
static const std::string& server_data_getDelta(const serverDataText_t& old, const serverDataText_t& text)
{
    static struct {
        serverDataText_t old, text;
        std::string delta;
    } cache[8];
    static int next = 0;

    for (const auto& entry : cache) {
        if (entry.old == old && entry.text == text)
            return entry.delta;
    }
    auto& entry = cache[next];
    next = (next + 1) % (int)(sizeof(cache) / sizeof(cache[0]));
    entry.old = old;
    entry.text = text;
    entry.delta = data_delta_make(old ? *old : "", text ? *text : "");
    return entry.delta;
}

/** The parts of the delta, one for each command. An empty delta has one too. */
std::vector<std::string> server_data_split(const std::string& delta)
{
    std::vector<std::string> parts;
    for (size_t i = 0; i == 0 || i < delta.size(); i += SERVER_DATA_PART_SIZE)
        parts.push_back(delta.substr(i, SERVER_DATA_PART_SIZE));
    return parts;
}

/** The command with one part of a delta, text = the part. */
std::string server_data_makeCommand(int channel, int base, int version, int part, int parts, const std::string& text)
{
    return va("%c %d %d %d %d %d ", SERVER_DATA_COMMAND, channel, base, version, part, parts) + text;
}

/** Prepares the delta of the first channel the client does not have in the last version, false = he has everything. */
static bool server_data_prepare(serverDataClient_t* data)
{
    for (int number = 0; number < SERVER_DATA_CHANNELS; number++) {
        // The two of the teams first, the other modules need them. Then by the numbers, so the saved scoreboards do not delay the current one.
        int i = number < 2 ? SERVER_DATA_TEAMS + number : number <= SERVER_DATA_TEAM_COLORS ? number - 2 : number;
        const serverDataText_t& text = data->texts[i] ? data->texts[i] : server_data_all[i];
        serverDataSent_t& sent = data->sent[i];
        if (!sent.lost && server_data_isSame(sent.text, text)) {
            sent.text = text;           // one object for the whole team, see server_data_getDelta
            continue;
        }
        data->channel = i;
        data->base = sent.text ? sent.version : 0;
        data->version = ++server_data_version;
        data->parts = server_data_split(server_data_getDelta(sent.text, text));
        data->part = 0;
        sent = { text, data->version, false };
        return true;
    }
    return false;
}

static void server_data_sendPart(int clientNum, serverDataClient_t* data)
{
    std::string command = server_data_makeCommand(data->channel, data->base, data->version, (int)data->part, (int)data->parts.size(),
        data->parts[data->part]);
    SV_GameSendServerCommand(clientNum, SV_CMD_RELIABLE, command.c_str());
    data->part++;
}

/** Called after every game frame of the server, after the modules have set their texts. */
void server_data_serverFrame()
{
    for (int i = 0; i < sv_maxclients->value.integer; i++) {        // svs_clients has only this many
        const client_t* client = &svs_clients[i];
        serverDataClient_t* data = &server_data_clients[i];
        if (client->state != CS_ACTIVE) {
            // He is loading a map, his game forgets the texts and ignores the commands that are on the way
            server_data_sendAgain(i);
            data->parts.clear();
            data->part = 0;
            data->lastCommand = 0;
            continue;
        }
        if (client->bIsTestClient || client->reliableAcknowledge < data->lastCommand
            || client->reliableSequence - client->reliableAcknowledge > SERVER_DATA_COMMANDS_MAX)
            continue;

        for (int sent = 0; sent < SERVER_DATA_PARTS_AT_ONCE; sent++) {
            if (data->part == data->parts.size() && !server_data_prepare(data))
                break;
            server_data_sendPart(i, data);
            data->lastCommand = client->reliableSequence;
        }
    }
}
