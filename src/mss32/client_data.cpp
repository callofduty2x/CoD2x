/*
 * Texts of the CoD2x features from the server: the client side of shared/server_data.cpp, the format of the commands is there.
 *
 * The client has the last version of every text and gets the changes. A change can be used only with the version it was made from. The commands
 * come all and in the order, and after a gamestate the server starts from the beginning, so the client always has it. If not, it is a bug: there is
 * a warning in the console and the text stays as it is until the next map.
 *
 * A demo has no commands from before the start of the recording, so the client writes the texts it has into it itself, as the same commands
 * (client_data_getCommands, demo.cpp). They have the number 0: the client reads them only here, and a game without CoD2x ignores them, because
 * it thinks it already has them. The changes that come later are in the demo as they came.
 *
 * The commands are read when they come (client_data_onCommand), not when the game executes them a few frames later. So what the client has is
 * what was in the messages up to now, and the texts written into a demo fit to the next message in it.
 *
 * All texts are "" in the menus, after a new gamestate and on a server that does not send them (vanilla, an old CoD2x), so the modules do not
 * have to check the server.
 *
 * The server (or the author of a demo) can be hostile, so nothing here and in the modules that parse the texts may depend on what our server
 * sends: every size, count, index and name is checked again. A text never gets into a console command or a menu script unchecked.
 */

#include "client_data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <set>

#include "shared.h"
#include "downloading.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_common.h"
#include "../shared/data_delta.h"
#include "../shared/data_format.h"

#define CLIENT_DATA_PARTS_MAX           1024    // of one delta, our server needs 45 for the longest one
#define CLIENT_DATA_MATERIALS_MAX       256     // different materials of one map, the renderer stops the game at 1024 of all
#define CLIENT_DATA_MATERIAL_NAME_MAX   53      // the renderer has 64 bytes for "materials/<name>"

// A delta that does not have all its parts yet
struct clientDataReceiving_t {
    int base = 0, version = 0;
    int count = 0;                      // of all its parts, 0 = nothing is being received
    std::vector<std::string> parts;     // the received ones, as they came: they are written into a demo again
    size_t size = 0;                    // characters of them
};

struct clientDataText_t {
    std::string text;
    int version = 0;                    // 0 = nothing from this server yet
    int changes = 0;                    // how many times the text has changed
    int updates = 0, received = 0;      // for the tests: number of the deltas and all their characters
    clientDataReceiving_t receiving;    // every channel has its own, another one can come between the parts
};

static clientDataText_t client_data_texts[SERVER_DATA_CHANNELS];

static bool client_data_warned = false;         // a change that did not fit was already reported

static std::set<std::string> client_data_materials;     // names the server has used on this map


/** The text of the channel, "" = the server did not set it. */
const std::string& client_data_get(serverDataChannel_t channel)
{
    return client_data_texts[channel].text;
}

/** True when the text was changed since the last call with the same lastChange, 0 at the beginning. */
bool client_data_isNew(serverDataChannel_t channel, int* lastChange)
{
    int changes = client_data_texts[channel].changes;
    if (*lastChange == changes)
        return false;
    *lastChange = changes;
    return true;
}

static void client_data_set(clientDataText_t* data, const std::string& text, int version)
{
    if (data->text != text) {
        data->text = text;
        data->changes++;
    }
    data->version = version;
}

/** Nothing is known from the server. */
static void client_data_clear()
{
    for (clientDataText_t& data : client_data_texts) {
        client_data_set(&data, "", 0);
        data.receiving = {};
    }
    client_data_warned = false;
    client_data_materials.clear();
}

/**
 * Material of an icon from the server, NULL = nothing to draw. The renderer never frees a material during the map and stops the game when there
 * are too many of them, so a server can not use a new name in every update.
 */
materialHandle_t* client_data_getMaterial(const char* name)
{
    if (!client_data_materials.count(name)) {
        size_t length = strlen(name);
        bool valid = length > 0 && length <= CLIENT_DATA_MATERIAL_NAME_MAX && !strstr(name, "..")
            && std::all_of(name, name + length, [](char c) { return c > ' ' && c < 0x7f && !strchr("\\:%\"", c); });
        if (!valid || client_data_materials.size() >= CLIENT_DATA_MATERIALS_MAX)
            return NULL;
        client_data_materials.insert(name);
    }
    return CG_RegisterMaterialNoMip(name, MATERIAL_TYPE_DEFAULT);
}

/** A part of a delta, see server_data.cpp. */
static void client_data_receive(int channel, int base, int version, int part, int count, const char* text)
{
    if (channel < 0 || channel >= SERVER_DATA_CHANNELS)         // of a newer server
        return;
    clientDataText_t* data = &client_data_texts[channel];
    clientDataReceiving_t* receiving = &data->receiving;
    if (part == 0) {
        *receiving = {};
        receiving->base = base;
        receiving->version = version;
        receiving->count = count;
    }
    // The first message of a demo can have the last parts of a delta that is already in the texts written before it
    if (receiving->count <= 0 || base != receiving->base || version != receiving->version || part != (int)receiving->parts.size())
        return;
    receiving->parts.push_back(text);
    receiving->size += receiving->parts.back().size();
    // Our server never sends a delta longer than the text. Without the limits parts without an end (also empty ones) would take all memory.
    if (receiving->size > SERVER_DATA_SIZE_MAX || receiving->parts.size() > CLIENT_DATA_PARTS_MAX) {
        *receiving = {};
        return;
    }
    if ((int)receiving->parts.size() != receiving->count)
        return;

    std::string delta;
    for (const std::string& received : receiving->parts)
        delta += received;
    *receiving = {};
    // Or a whole one that is already in them
    if (base != 0 && version <= data->version)
        return;
    data->updates++;
    data->received += (int)delta.size();
    std::string whole;
    if ((base != 0 && base != data->version) || !data_delta_apply(base ? data->text : "", delta, SERVER_DATA_SIZE_MAX, &whole)) {
        if (!client_data_warned)
            Com_Printf("^3CoD2x: data %d of the server do not fit (version %d made from %d, the client has %d)\n", channel, version, base, data->version);
        client_data_warned = true;
        return;
    }
    client_data_set(data, whole, version);
}

/** A command of the server has come, or one that was written into the demo by client_data_getCommands. */
static void client_data_onCommand(const char* command)
{
    if (command[0] != SERVER_DATA_COMMAND || command[1] != ' ')
        return;
    int channel, base, version, part, parts;
    int length = 0;
    if (sscanf(command + 2, "%d %d %d %d %d%n", &channel, &base, &version, &part, &parts, &length) != 5)
        return;
    const char* delta = command + 2 + length;
    client_data_receive(channel, base, version, part, parts, *delta == ' ' ? delta + 1 : delta);
}

/** The commands for a demo that starts now: all what the client has, also the parts of the deltas that are not whole yet. */
std::vector<std::string> client_data_getCommands()
{
    std::vector<std::string> commands;
    for (int channel = 0; channel < SERVER_DATA_CHANNELS; channel++) {
        const clientDataText_t& data = client_data_texts[channel];
        if (data.version != 0) {
            const std::vector<std::string> parts = server_data_split(data_delta_make("", data.text));
            for (size_t i = 0; i < parts.size(); i++)
                commands.push_back(server_data_makeCommand(channel, 0, data.version, (int)i, (int)parts.size(), parts[i]));
        }
        const clientDataReceiving_t& rest = data.receiving;
        for (size_t i = 0; i < rest.parts.size(); i++)
            commands.push_back(server_data_makeCommand(channel, rest.base, rest.version, (int)i, rest.count, rest.parts[i]));
    }
    return commands;
}

// Reads one command of the server from the message and stores it into clc_serverCommands, one that was already received is ignored.
// 00414380    void CL_ParseCommandString(struct msg* msg @ edx)
static void CL_ParseCommandString(msg_t* msg)
{
    // CoD2x: The texts written at the start of a demo (demo_writeCommands) have the number 0, the original ignores it
    if (demo_isPlaying) {
        msg_t copy = *msg;
        if (MSG_ReadLong(&copy) == 0)
            client_data_onCommand(MSG_ReadString(&copy));
    }
    int lastSequence = clc_serverCommandSequence;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x00414380, 0, EDX(msg));

    // CoD2x: Features that need a command when it comes, not when cgame executes it
    if (clc_serverCommandSequence != lastSequence) {
        const char* command = clc_serverCommands[clc_serverCommandSequence & 127];
        client_data_onCommand(command);
        downloading_onServerCommand(command);
    }
    // CoD2x: End
}

static void CL_ParseCommandString_Win32()
{
    msg_t* msg;
    ASM( movr, msg, "edx" );

    CL_ParseCommandString(msg);
}

// 004d1b80    void CG_ServerCommand()
static void CG_ServerCommand()
{
    // CoD2x: Data of the CoD2x features, already read by client_data_onCommand
    if (Cmd_Argv(0)[0] == SERVER_DATA_COMMAND && Cmd_Argv(0)[1] == '\0')
        return;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004d1b80);
}

// 00413bd0    void CL_ParseGamestate(struct msg* msg @ eax)
static void CL_ParseGamestate_Win32()
{
    msg_t* msg;
    ASM( movr, msg, "eax" );

    // CoD2x: Another server, map or demo. The server sends the texts from the beginning, but only the ones it has.
    client_data_clear();
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x00413bd0, 0, EAX(msg));
}

#if DEBUG
/** An escaped text without "^": the console does not print the color codes. The escape is one the client reads the same. */
static std::string client_data_hideColors(const std::string& escaped)
{
    std::string out;
    for (char letter : escaped)
        out += letter == '^' ? std::string("~5e") : std::string(1, letter);
    return out;
}

/** The text as it can be printed into the console by the commands for the tests: escaped, with the color codes, "-" = empty. */
std::string client_data_getPrintable(const std::string& text)
{
    return text.empty() ? "-" : client_data_hideColors(data_format_escape(text));
}

/**
 * Console command "clientdata" (debug builds): what came from the server, for the tests. "clientdata <channel>" prints the text of the channel.
 * "clientdata <channel> <base> <version> <part> <parts> <delta>" is the same as this command from the server: data our server never sends.
 * "clientdata again": the right data after them, the client forgets all and the listen server sends everything from the beginning.
 */
static void client_data_cmdPrint()
{
    if (Cmd_Argc() >= 6) {
        client_data_receive(atoi(Cmd_Argv(1)), atoi(Cmd_Argv(2)), atoi(Cmd_Argv(3)), atoi(Cmd_Argv(4)), atoi(Cmd_Argv(5)), Cmd_Argv(6));
        return;
    }
    if (strcmp(Cmd_Argv(1), "again") == 0) {
        client_data_clear();
        server_data_sendAgain(0);          // the player of a listen server
        return;
    }
    if (Cmd_Argc() == 2) {
        int channel = atoi(Cmd_Argv(1));
        if (channel < 0 || channel >= SERVER_DATA_CHANNELS)
            return;
        std::string text = client_data_hideColors(client_data_texts[channel].text);
        for (size_t i = 0; i < text.size(); i += 900)
            Com_Printf("text %s\n", text.substr(i, 900).c_str());
        return;
    }
    int receiving = 0;
    for (const clientDataText_t& data : client_data_texts)
        receiving += (int)data.receiving.size;
    Com_Printf("receiving %d materials %d\n", receiving, (int)client_data_materials.size());
    for (int i = 0; i < SERVER_DATA_CHANNELS; i++) {
        const clientDataText_t& data = client_data_texts[i];
        Com_Printf("channel %d version %d size %d updates %d received %d\n", i, data.version, (int)data.text.size(), data.updates, data.received);
    }
}
#endif

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void client_data_init()
{
    #if DEBUG
    Cmd_AddCommand("clientdata", client_data_cmdPrint);
    #endif
}

/** Called every frame, before the modules that use the data. */
void client_data_frame()
{
    if (clientState < CLIENT_STATE_CONNECTED)
        client_data_clear();
}

/** Called before the entry point is called. Used to patch the memory. */
void client_data_patch()
{
    patch_call(0x004d216f, (unsigned int)CG_ServerCommand);             // CG_ExecuteNewServerCommands
    patch_call(0x0041450e, (unsigned int)CL_ParseCommandString_Win32);  // CL_ParseServerMessage
    patch_call(0x0041451d, (unsigned int)CL_ParseGamestate_Win32);      // CL_ParseServerMessage
}
