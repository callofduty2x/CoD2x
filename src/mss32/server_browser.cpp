/*
 * Server browser (menu Join Server, ui_mp/joinserver.menu of iw_CoD2x_02): search and the names of the servers.
 *
 * Search
 * Each word of ui_browserFilterText must match the hostname, map ("mp_farmhouse" or "Beltot, France"), game type,
 * mod or address. Upper / lower case and text codes are ignored. The search and the limits on players and ping are
 * applied after the filters of the game (full, empty, gametype, ...).
 *
 * UI_BuildServerDisplayList adds every server that passed the filters of the game by UI_BinaryServerInsertion - the hook
 * skips the others. When a filter changes, the list is built again from the servers the client already knows.
 *
 * The list is built again also when the source changes (Local, Internet, Favorites). Vanilla UI_NetSource_HandleKey
 * (00533ca0) builds it before it sets the new source and for Internet not again. The list is then built again only if
 * something was in it (00534a60): after a source without a found server the Internet list stayed empty.
 *
 * Names of the servers
 * A server sends its whole name, vanilla keeps 31 bytes of it (serverInfo_t) and the list draws 19. Color codes count too:
 * "^7[^1H^7U^2N^7] ^3Budos Macska ^7| ^1Rifles Only" was "[HUN] B". The whole names are kept here by the address of the
 * server and the list draws as much as fits into the column. serverInfo_t can not be longer, the engine saves the lists
 * into a file: a server loaded from it has the 31 bytes until it answers.
 *
 * The encoding of a name is not known, server_browser_convertName guesses it: UTF-8, else Cyrillic (cp1251) or Latin.
 *
 * Bots
 * The column of the players shows "8 (12) / 64" - 8 players, 12 bots - like the web page of the master server
 * (master.cod2x.me), vanilla "20 (64)". The answer to "getinfo" has only the number of all clients, so a server with
 * clients is asked for the list of them ("getstatus", every server answers it). The list is what counts, also an empty one
 * of a server that reports clients (some mods do). Until the server answers, all clients are players.
 * The column is sorted by the players, servers with the same number by the bots.
 */

#include "server_browser.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "shared.h"
#include "charset.h"
#include "chat.h"
#include "demo_browser.h"
#include "drawing.h"
#include "language.h"
#include "text.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_menu.h"

#define FEEDER_SERVERS              2       // feeder of the list (ui/menudef.h)
#define COLUMN_HOSTNAME             2       // columns of the list
#define COLUMN_MAP                  3
#define COLUMN_PLAYERS              4
#define COLUMN_PING                 10

#define STATUS_TIMEOUT_MS           1500    // "getstatus" is sent again when the server does not answer
#define STATUS_ATTEMPTS             3

static dvar_t* ui_browserFilterText;
static dvar_t* ui_browserMinPlayers;
static dvar_t* ui_browserMaxPing;
static dvar_t* ui_browserResultCount;
static std::vector<std::wstring> server_browser_terms;

// What serverInfo_t does not have
struct serverDetails_t {
    netaddr_s adr;
    std::string hostName;           // whole
    int players = -1;               // in the player list of the last answer to "getstatus", -1 = no answer yet
    int bots = 0;
    int statusTime = 0;             // when "getstatus" was sent
    int statusAttempts = 0;         // how many times it was sent, 0 = no answer is expected
};

// The servers that answered, by their IP address and port
static std::unordered_map<uint64_t, serverDetails_t> server_browser_details;

// The numbers of players changed after the servers were put into the list
static bool server_browser_playersChanged = false;

// The list box being drawn (Item_ListBox_Paint), else NULL
static itemDef_t* server_browser_listBox = NULL;



// ======================================================================================================
// Details of the servers
// ======================================================================================================

static uint64_t server_browser_getKey(const netaddr_s& adr)
{
    uint32_t ip;
    memcpy(&ip, adr.ip, sizeof(ip));
    return ((uint64_t)adr.port << 32) | ip;
}

/** The details of the server, NULL if it did not answer. */
static serverDetails_t* server_browser_getDetails(const netaddr_s& adr)
{
    auto it = server_browser_details.find(server_browser_getKey(adr));
    return it != server_browser_details.end() ? &it->second : NULL;
}

/** True if the server is in a list of the server browser. */
static bool server_browser_isKnown(const netaddr_s& adr)
{
    uint64_t key = server_browser_getKey(adr);
    for (int source = 0; source <= 2; source++) {
        const serverInfo_t* server;
        for (int i = 0; (server = LAN_GetServerPtr(i, source)) != NULL; i++) {
            if (server->adr.type == adr.type && server_browser_getKey(server->adr) == key)
                return true;
        }
    }
    return false;
}

static void server_browser_sendGetStatus(serverDetails_t& details)
{
    details.statusTime = com_frameTime;
    details.statusAttempts++;
    NET_OutOfBandPrint(NS_CLIENT, details.adr, "getstatus");
}

/** A server answered "getinfo" with the info string. Servers that are in no list are ignored. */
void server_browser_infoResponse(const netaddr_s& adr, const char* info)
{
    if (!server_browser_isKnown(adr))
        return;

    serverDetails_t& details = server_browser_details[server_browser_getKey(adr)];
    details.adr = adr;
    details.hostName = Info_ValueForKey(info, "hostname");
    details.statusAttempts = 0;
    if (atoi(Info_ValueForKey(info, "clients")) > 0) {
        server_browser_sendGetStatus(details);
    } else if (details.players != 0 || details.bots != 0) {
        details.players = 0;
        details.bots = 0;
        server_browser_playersChanged = true;
    }
}

/** True if the client of a server is a bot, the same rule as isBot of the web page of the master server. */
static bool server_browser_isBot(const char* name, int ping)
{
    return _strnicmp(name, "bot", 3) == 0 || ping <= 0 || ping >= 999;
}

/** Counts the players in the answer to "getstatus": the info string and a line <score> <ping> "<name>" for each client. */
static void server_browser_statusResponse(serverDetails_t& details, const char* text, int length)
{
    std::string status(text, strnlen(text, length));
    int players = 0;
    int bots = 0;
    for (size_t line = status.find('\n'); line != std::string::npos; line = status.find('\n', line + 1)) {
        int score, ping, nameStart = 0;
        if (sscanf(status.c_str() + line + 1, "%d %d \"%n", &score, &ping, &nameStart) < 2 || nameStart == 0)
            continue;
        if (server_browser_isBot(status.c_str() + line + 1 + nameStart, ping))
            bots++;
        else
            players++;
    }
    if (players != details.players || bots != details.bots) {
        details.players = players;
        details.bots = bots;
        server_browser_playersChanged = true;
    }
}

/** Number of players and bots of the server. */
static void server_browser_getPlayers(const serverInfo_t* server, int* players, int* bots)
{
    const serverDetails_t* details = server_browser_getDetails(server->adr);
    bool isKnown = details && details->players >= 0; // the player list
    *players = isKnown ? details->players : server->clients;
    *bots = isKnown ? details->bots : 0;
}

// 004b4af0    uint32_t CL_ServerStatusResponse(struct netaddr_s from, struct msg* msg)
static void CL_ServerStatusResponse(netaddr_s from, msg_t* msg)
{
    // CoD2x: the answer to the "getstatus" of the server browser. The original function must not get it: it would print a
    // server that was asked by /serverstatus before into the console again
    serverDetails_t* details = server_browser_getDetails(from);
    if (details && details->statusAttempts > 0) {
        details->statusAttempts = 0;
        server_browser_statusResponse(*details, (const char*)msg->data + msg->readcount, msg->cursize - msg->readcount);
        return;
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004b4af0, 6, PUSH_STRUCT(from, 5), PUSH(msg));
}


// 004154e0    int32_t LAN_CompareServers(int32_t s1 @ eax, int32_t sortKey @ ecx, int32_t source @ edx, int32_t sortDir, int32_t s2)
static int LAN_CompareServers(int s1, int sortKey, int source, int sortDir, int s2)
{
    // CoD2x: by the number of players, then bots, then the ping
    if (sortKey == COLUMN_PLAYERS) {
        const serverInfo_t* server1 = LAN_GetServerPtr(s1, source);
        const serverInfo_t* server2 = LAN_GetServerPtr(s2, source);
        if (!server1 || !server2)
            return 0;
        int players1, bots1, players2, bots2;
        server_browser_getPlayers(server1, &players1, &bots1);
        server_browser_getPlayers(server2, &players2, &bots2);
        int diff = players1 != players2 ? players1 - players2 : bots1 - bots2;
        if (diff != 0)
            return sortDir ? -diff : diff;
        sortKey = COLUMN_PING;
        sortDir = 0;
    }
    // CoD2x: End

    // Call the original function
    int ret;
    ASM_CALL(RETURN(ret), 0x004154e0, 2, EAX(s1), ECX(sortKey), EDX(source), PUSH(sortDir), PUSH(s2));
    return ret;
}

static int LAN_CompareServers_Win32(int sortDir, int s2)
{
    int s1;
    int sortKey;
    int source;
    ASM( movr, s1, "eax" );
    ASM( movr, sortKey, "ecx" );
    ASM( movr, source, "edx" );

    return LAN_CompareServers(s1, sortKey, source, sortDir, s2);
}

/** Sorts the displayed servers, the same server stays selected. Called when the numbers of players changed and instead of
 *  the qsort of UI_BuildServerDisplayList: that one sorts the list again while the servers answer, but it leaves the
 *  selection on the same row - on another server. */
static void server_browser_sort()
{
    int selected = ui_currentServer;
    int selectedServer = selected >= 0 && selected < ui_numDisplayServers ? ui_displayServers[selected] : -1;

    std::stable_sort(ui_displayServers, ui_displayServers + ui_numDisplayServers, [](int32_t s1, int32_t s2) {
        return LAN_CompareServers(s1, ui_serverSortKey, ui_netSource->value.integer, ui_serverSortDir, s2) < 0;
    });

    if (selectedServer >= 0)
        ui_currentServer = (int)(std::find(ui_displayServers, ui_displayServers + ui_numDisplayServers, selectedServer) - ui_displayServers);
}



// ======================================================================================================
// Texts of the list
// ======================================================================================================

/** Code page of a name that is not UTF-8. The server does not tell it: Cyrillic letters are next to each other
 *  ("\xd1\xe5\xf0\xe2\xe5\xf0"), accented Latin letters are mostly alone between ASCII letters ("Kl\xe1nja"). A symbol of
 *  cp1252 inside of a word is a letter of cp1250 ("Za\xbf\xf3\xb3\xe6" is "Zażółć", not "Za¿ó³æ"). */
static UINT server_browser_getCodePage(const char* name)
{
    char text[SERVER_BROWSER_TEXT_MAX];
    strip_text_codes(name, text, sizeof(text));

    int letters = 0, neighbours = 0;
    bool previous = false;
    for (const uint8_t* p = (const uint8_t*)text; *p; p++) {
        bool letter = *p >= 0xC0;
        if (letter) {
            letters++;
            if (previous || p[1] >= 0xC0)
                neighbours++;
        }
        previous = letter;
    }
    if (neighbours * 2 > letters)
        return 1251;

    auto isLetter = [](uint8_t c) { return c >= 0xC0 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    for (const uint8_t* p = (const uint8_t*)text; *p; p++) {
        if (strchr("\x9d\x9f\xb3\xb9\xbe\xbf", *p) && p != (const uint8_t*)text && isLetter(p[-1]) && isLetter(p[1])) // ť ź ł ą ľ ż
            return 1250;
    }

    UINT codePage = language_getTextCodePage();
    return codePage == 1251 ? 1252 : codePage;
}

/** A name of an unknown encoding (a server, a player) in the encoding of the texts. */
std::string server_browser_convertName(const std::string& name)
{
    char converted[SERVER_BROWSER_TEXT_MAX];
    if (shared_isUtf8(name.c_str())) {
        // The asian languages and thai have the texts in their code page
        if (!charset_isUtf8() && chat_utf8ToCodePage(name.c_str(), converted, sizeof(converted), true))
            return converted;
        return name;
    }
    if (!charset_isUtf8())
        return name;

    wchar_t wide[SERVER_BROWSER_TEXT_MAX];
    if (MultiByteToWideChar(server_browser_getCodePage(name.c_str()), 0, name.c_str(), -1, wide, SERVER_BROWSER_TEXT_MAX) &&
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, converted, sizeof(converted), NULL, NULL))
        return converted;
    return name;
}

/** The whole name of the server in the encoding of the texts. */
static std::string server_browser_getDisplayName(const serverInfo_t* server)
{
    std::string name;
    const serverDetails_t* details = server_browser_getDetails(server->adr);
    if (details) {
        name = details->hostName;
    } else {
        // Only the 31 bytes, without a UTF-8 character or a code the end cut
        name.assign(server->hostName, strnlen(server->hostName, sizeof(server->hostName)));
        for (size_t i = name.length() > 3 ? name.length() - 3 : 0; i < name.length(); i++) {
            if (shared_isCutUtf8((const uint8_t*)name.c_str() + i))
                name.resize(i);
        }
        while (!name.empty() && name.back() == '^')
            name.pop_back();
    }
    return server_browser_convertName(name);
}

/** Cuts the text to the width (units of the menu), a text that is longer ends with "...". */
void server_browser_fitText(std::string& text, float width, fontHandle_t* font, float scale)
{
    if (UI_TextWidth(text.c_str(), 0, font, scale) <= width)
        return;

    // Places where the text can be cut: behind a character, not inside of a text code or a UTF-8 character
    int cuts[SERVER_BROWSER_TEXT_MAX];
    int count = 0;
    for (const char* p = text.c_str(); *p && count < SERVER_BROWSER_TEXT_MAX; ) {
        int codeLen = shared_getTextCodeLength(p);
        if (codeLen) {
            p += codeLen;
            continue;
        }
        p += charset_isUtf8() ? charset_getUtf8Length(p) : 1;
        if (p[-1] != ' ') // no space before the "..."
            cuts[count++] = (int)(p - text.c_str());
    }

    // The longest one that fits
    int low = 0, high = count;
    while (low < high) {
        int mid = (low + high) / 2;
        if (UI_TextWidth((text.substr(0, cuts[mid]) + "...").c_str(), 0, font, scale) <= width)
            low = mid + 1;
        else
            high = mid;
    }
    text = text.substr(0, low > 0 ? cuts[low - 1] : 0) + "...";
}


// 00540d40    void Item_ListBox_Paint(void* dc, void* item)
static void Item_ListBox_Paint(displayContextDef_t* dc, itemDef_t* item)
{
    // CoD2x: the servers told their players after they were sorted by them
    static int sortTime = 0;
    // With a player limit, server_browser_frame needs the change to rebuild the list first.
    if (server_browser_playersChanged && item->special == FEEDER_SERVERS && !ui_browserMinPlayers->value.integer &&
        com_frameTime - sortTime > 500) {
        server_browser_playersChanged = false;
        sortTime = com_frameTime;
        server_browser_sort();
    }

    // UI_FeederItemText needs the width of the column and the font
    server_browser_listBox = item;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x00540d40, 2, PUSH(dc), PUSH(item));

    // CoD2x: UI_FeederItemText needs the width of the column and the font
    server_browser_listBox = NULL;
    text_setLiteral(false); // set for the last drawn text of the list of demos

    // The selected server moved to another row: the original function moves the highlighted row and scrolls the list with
    // it (sub_537a60), but not when the row is scrolled out of the view
    if (item->special == FEEDER_SERVERS && ui_currentServer >= 0)
        item->cursorPos = ui_currentServer;
    // CoD2x: End
}

// 00537600    char* UI_FeederItemText(int32_t column @ eax, int32_t index @ ecx, float feederID, void** handle)
static const char* UI_FeederItemText(int column, int index, float feederID, void** handle)
{
    // CoD2x: the list of demos
    if (feederID == FEEDER_DEMOS) {
        *handle = NULL;
        return demo_browser_itemText(server_browser_listBox, column, index);
    }
    // CoD2x: End

    // Call the original function
    const char* text;
    ASM_CALL(RETURN(text), 0x00537600, 2, EAX(column), ECX(index), PUSH(feederID), PUSH(handle));

    // CoD2x: the whole name of the server, texts cut to the width of the column, the bots are not counted as players
    if (feederID != FEEDER_SERVERS || index < 0 || index >= ui_numDisplayServers || !server_browser_listBox)
        return text;
    const serverInfo_t* server = LAN_GetServerPtr(ui_displayServers[index], ui_netSource->value.integer);
    const listBoxDef_t* listBox = (const listBoxDef_t*)server_browser_listBox->listBoxData;
    if (!server || !listBox || column >= listBox->numColumns)
        return text;

    if (column == COLUMN_PLAYERS) {
        static char count[32]; // drawn after the return
        int players, bots;
        server_browser_getPlayers(server, &players, &bots);
        if (bots > 0)
            snprintf(count, sizeof(count), "%i (%i) / %i", players, bots, server->maxClients);
        else
            snprintf(count, sizeof(count), "%i / %i", players, server->maxClients);
        return count;
    }

    if (column == COLUMN_HOSTNAME || column == COLUMN_MAP) {
        static std::string name; // drawn after the return
        // Without a ping the list shows the address
        name = column == COLUMN_HOSTNAME && server->ping > 0 ? server_browser_getDisplayName(server) : text;
        float scale = server_browser_listBox->textScale;
        fontHandle_t* font = UI_GetFontHandle(server_browser_listBox->textFont, scale);
        // The text starts 5 units behind the left side of the column (Item_ListBox_Paint)
        server_browser_fitText(name, (float)listBox->columnInfo[column].width - 5.0f, font, scale);
        return name.c_str();
    }
    // CoD2x: End

    return text;
}

static const char* UI_FeederItemText_Win32(float feederID, void** handle)
{
    int column;
    int index;
    ASM( movr, column, "eax" );
    ASM( movr, index, "ecx" );

    return UI_FeederItemText(column, index, feederID, handle);
}



// ======================================================================================================
// Search
// ======================================================================================================

/** The text without the text codes (^1, $1, ...) and in lower case, letters of all languages. */
void server_browser_normalize(const char* text, wchar_t* out, int size)
{
    char stripped[SERVER_BROWSER_TEXT_MAX];
    strip_text_codes(text, stripped, sizeof(stripped));

    // The texts of the asian languages and thai are in their code page: compared as bytes, only A-Z in lower case
    UINT codePage = charset_isUtf8() ? CP_UTF8 : 28591; // ISO 8859-1: a character has the value of its byte
    if (!MultiByteToWideChar(codePage, 0, stripped, -1, out, size))
        out[0] = L'\0';

    if (codePage == CP_UTF8) {
        CharLowerBuffW(out, (DWORD)wcslen(out));
    } else {
        for (wchar_t* p = out; *p; p++) {
            if (*p >= L'A' && *p <= L'Z')
                *p += L'a' - L'A';
        }
    }
}

/** True if the text contains the filter (already normalized). */
bool server_browser_contains(const char* text, const wchar_t* filter)
{
    wchar_t normalized[SERVER_BROWSER_TEXT_MAX];
    server_browser_normalize(text, normalized, SERVER_BROWSER_TEXT_MAX);
    return wcsstr(normalized, filter) != NULL;
}

/** Split the search once per edit. A word can match a different column than the previous word. */
static void server_browser_updateSearch()
{
    wchar_t filter[SERVER_BROWSER_TEXT_MAX];
    server_browser_normalize(ui_browserFilterText->value.string, filter, SERVER_BROWSER_TEXT_MAX);
    server_browser_terms.clear();
    std::wistringstream words(filter);
    for (std::wstring word; words >> word; )
        server_browser_terms.push_back(word);
}

/** True if the server of the current list (ui_netSource) matches the filters. */
static bool server_browser_isFound(int num)
{
    int minPlayers = ui_browserMinPlayers->value.integer;
    int maxPing = ui_browserMaxPing->value.integer;
    if (!minPlayers && !maxPing && server_browser_terms.empty())
        return true;

    const serverInfo_t* server = LAN_GetServerPtr(num, ui_netSource->value.integer);
    if (!server)
        return false;

    if (maxPing && (server->ping <= 0 || server->ping > maxPing))
        return false;
    if (minPlayers) {
        int players, bots;
        server_browser_getPlayers(server, &players, &bots);
        if (players < minPlayers)
            return false;
    }
    if (server_browser_terms.empty())
        return true;

    // Normalize each field only once, with spaces so a word cannot span two fields.
    std::wstring fields;
    auto append = [&](const char* value) {
        wchar_t normalized[SERVER_BROWSER_TEXT_MAX];
        server_browser_normalize(value, normalized, SERVER_BROWSER_TEXT_MAX);
        fields += normalized;
        fields += L' ';
    };
    append(server_browser_getDisplayName(server).c_str());
    append(server->mapName);
    append(UI_GetMapDisplayName(server->mapName));
    append(server->gameType);
    append(server->game);
    append(NET_AdrToString(server->adr));
    for (const auto& word : server_browser_terms) {
        if (fields.find(word) == std::wstring::npos)
            return false;
    }
    return true;
}


// 005364f0    void UI_BinaryServerInsertion(int32_t num)
static void UI_BinaryServerInsertion(int num)
{
    // CoD2x: only the servers that match the search text
    if (!server_browser_isFound(num))
        return;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x005364f0, 1, PUSH(num));
}



// ======================================================================================================
// Module
// ======================================================================================================

/** Called every frame on frame start. */
void server_browser_frame()
{
    static int lastSource = -1;

    // The server browser is only in the main menu
    if (ui_netSource == NULL || clientState != CLIENT_STATE_DISCONNECTED)
        return;

    // A getstatus reply can change whether the server passes the player limit. Batch the replies like the sort.
    static int filterTime = 0;
    bool filtersChanged = ui_browserFilterText->modified || ui_browserMinPlayers->modified ||
                          ui_browserMaxPing->modified || ui_netSource->value.integer != lastSource;
    bool playersChanged = ui_browserMinPlayers->value.integer && server_browser_playersChanged && com_frameTime - filterTime > 500;
    if (filtersChanged || playersChanged) {
        if (ui_browserFilterText->modified || lastSource == -1)
            server_browser_updateSearch();
        ui_browserFilterText->modified = false;
        ui_browserMinPlayers->modified = false;
        ui_browserMaxPing->modified = false;
        lastSource = ui_netSource->value.integer;
        server_browser_playersChanged = false;
        filterTime = com_frameTime;

        // Keep the selected server when a reply adds or removes other rows.
        int selected = !filtersChanged && ui_currentServer >= 0 && ui_currentServer < ui_numDisplayServers
                       ? ui_displayServers[ui_currentServer] : -1;
        UI_BuildServerDisplayList(1);
        if (selected >= 0) {
            auto end = ui_displayServers + ui_numDisplayServers;
            auto row = std::find(ui_displayServers, end, selected);
            if (row != end)
                ui_currentServer = (int)(row - ui_displayServers);
        }
    }

    static int lastCount = -1;
    if (ui_numDisplayServers != lastCount) {
        lastCount = ui_numDisplayServers;
        Dvar_SetString(ui_browserResultCount, ("(" + std::to_string(lastCount) + ")").c_str());
    }

    // The servers that did not answer "getstatus"
    static int checkTime = 0;
    if (com_frameTime - checkTime > 500) {
        checkTime = com_frameTime;
        for (auto& [key, details] : server_browser_details) {
            if (details.statusAttempts > 0 && com_frameTime - details.statusTime > STATUS_TIMEOUT_MS) {
                if (details.statusAttempts < STATUS_ATTEMPTS)
                    server_browser_sendGetStatus(details);
                else
                    details.statusAttempts = 0;
            }
        }
    }
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void server_browser_init()
{
    ui_browserFilterText = Dvar_RegisterString("ui_browserFilterText", "", (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));
    ui_browserMinPlayers = Dvar_RegisterInt("ui_browserMinPlayers", 0, 0, 64, DVAR_CHANGEABLE_RESET);
    ui_browserMaxPing = Dvar_RegisterInt("ui_browserMaxPing", 0, 0, 999, DVAR_CHANGEABLE_RESET);
    ui_browserResultCount = Dvar_RegisterString("ui_browserResultCount", "", DVAR_ROM);
}

/** Called before the entry point is called. Used to patch the memory. */
void server_browser_patch()
{
    patch_call(0x00536a85, (unsigned int)UI_BinaryServerInsertion); // UI_BuildServerDisplayList
    patch_call(0x0040ed27, (unsigned int)CL_ServerStatusResponse);  // CL_ConnectionlessPacket
    patch_call(0x00533e53, (unsigned int)LAN_CompareServers_Win32); // sub_533e30, comparison of the sort
    patch_call(0x00536529, (unsigned int)LAN_CompareServers_Win32); // UI_BinaryServerInsertion
    patch_call(0x00536752, (unsigned int)server_browser_sort);      // UI_BuildServerDisplayList - qsort (sub_57ac90)
    patch_call(0x0054200f, (unsigned int)Item_ListBox_Paint);       // Item_Paint (sub_541940)
    patch_call(0x00541304, (unsigned int)UI_FeederItemText_Win32);  // Item_ListBox_Paint - a list with columns
}
