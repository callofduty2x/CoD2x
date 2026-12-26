/*
 * Player names on the server:
 *   - what a name can have: ClientCleanName, when a player connects or changes the name
 *   - where the codes of a name ("^1", "$1", "@+", ...) are removed: the names are colored only on the scoreboard, so the
 *     chat, the messages of scripts and the message about a dropped player get them without the codes
 * The client does the same for the texts it makes itself (killfeed, crosshair, ...), see text.cpp.
 */

#include "player_name.h"

#include "cod2_common.h"
#include "cod2_server.h"
#include "localization.h"


// ======================================================================================================
// What a name can have
// ======================================================================================================

// The first "&&" followed by a digit in the text, NULL if there is none. It is a parameter of a localized message
// ("&&1 killed &&2"): SEH_LocalizeTextMessage looks for it also in the player names of the message, so a name with "&&2"
// takes the place of the second parameter and the message is shown wrong.
static char* player_name_findMessageParameter(char* text)
{
    for (char* p = text; *p; p++) {
        if (p[0] == '&' && p[1] == '&' && p[2] >= '0' && p[2] <= '9')
            return p;
    }
    return NULL;
}

// Makes sure a player name has no parameter of a localized message:
//   "Tom&&1"   -> "Tom&1"    one '&' is removed, the light color "&1" stays
// A name without its codes never has one, strip_text_codes removes also the "&2" of "&&2" ("&^1&^12" -> "&").
static void player_name_removeMessageParameters(char* name)
{
    while (char* parameter = player_name_findMessageParameter(name))
        memmove(parameter, parameter + 1, strlen(parameter + 1) + 1);
}

// 004fe010    char* ClientCleanName(char* out @ eax, char* in @ edx, int32_t outSize)
// 080f8b2c    char* ClientCleanName(char* in, char* out, int32_t outSize)
// Hooked in ClientUserinfoChanged. Cleans the name a player set: no leading spaces, at most 3 spaces in a row,
// "UnnamedPlayer" for a name without a visible character.
void ClientCleanName(const char* in, char* out, int outSize)
{
    // CoD2x: '%' in a name is sent as the fullwidth percent sign (shared_replacePercentSigns). The client does it in its
    // userinfo command, here it is done for the userinfo of the connect packet, where the engine leaves the '%'.
    char percent[1024];
    if (shared_replacePercentSigns(in, percent, sizeof(percent)))
        in = percent;
    // CoD2x: End

    // Call the original function
    WL(
        ASM_CALL(RETURN_VOID, 0x004fe010, 1, EAX(out), EDX(in), PUSH(outSize)),
        ASM_CALL(RETURN_VOID, 0x080f8b2c, 3, PUSH(in), PUSH(out), PUSH(outSize))
    );

    // CoD2x: what must not be in a name
    // A longer name was cut to the size by bytes: the start of a cut UTF-8 character is removed
    if ((int)strlen(in) >= outSize && shared_isUtf8(in))
        shared_removeCutUtf8(out);

    // The bytes 0x14 - 0x18 are the markers of localized messages (localization.h, SEH_LocalizeTextMessage), the text after
    // a 0x14 in a name would be read as the name of a localized text. They are replaced like the engine does for the texts of
    // scripts (Scr_ConstructMessageString). A '%' left (a name that is not UTF-8) is a '.' like in every reliable command
    // (MSG_WriteReliableCommandToBuffer), so the name is the same no matter how it got here.
    for (char* p = out; *p; p++) {
        if ((*p >= LOCALIZATION_MARKER_LOCALIZED && *p <= LOCALIZATION_MARKER_CLOSE) || *p == '%')
            *p = '.';
    }

    // "&&1" is never meant to be in a name, a player could break the game messages with it
    player_name_removeMessageParameters(out);

    // A name of codes only ("$1", "@+") shows nothing: it is not a name, like the empty one of vanilla
    char cleanName[64];
    strip_text_codes(out, cleanName, sizeof(cleanName));
    if (!cleanName[0])
        snprintf(out, outSize, "UnnamedPlayer");
    // CoD2x: End
}

// 004fe010    char* ClientCleanName(char* out @ eax, char* in @ edx, int32_t outSize)
void ClientCleanName_Win32(int32_t outSize)
{
    char* out;
    const char* in;
    ASM( movr, out, "eax" );
    ASM( movr, in, "edx" );
    ClientCleanName(in, out, outSize);
}

#if COD2X_WIN32
/**
 * The name of a player as a server keeps it and shows it on the scoreboard (the preview of the name in the menu):
 * by the rules of a CoD2x server, or of a vanilla / older CoD2x server (no "^0", "&&1" stays).
 */
void player_name_clean(const char* name, char* out, int outSize, bool cod2xRules)
{
    if (cod2xRules) {
        ClientCleanName(name, out, outSize);
        return;
    }

    // The original ClientCleanName of this game keeps "^0" (player_name_patch), a vanilla server removes it
    char vanilla[64];
    size_t length = 0;
    for (const char* p = name; *p && length < sizeof(vanilla) - 2; ) {
        if (p[0] == '^' && p[1] == '0') {
            p += 2;
            continue;
        }
        if (p[0] == '^' && p[1])
            vanilla[length++] = *p++;
        vanilla[length++] = *p++;
    }
    vanilla[length] = '\0';
    const char* in = vanilla;
    ASM_CALL(RETURN_VOID, 0x004fe010, 1, EAX(out), EDX(in), PUSH(outSize));
}
#endif


// ======================================================================================================
// Names without codes
// ======================================================================================================

// 0044a8d0    void I_CleanStr(char* string @ eax)
// Hooked only in G_Say, for the player name in front of a chat message. Vanilla I_CleanStr removes
// single "^1" codes, but a double "^^11" turns into "^1" and colors the name.
void I_CleanStr(char* name)
{
    // CoD2x: player names are colored only on the scoreboard - all codes are removed, also the double
    // ones and the extended colors and styles, so the name shows in the team color for every player.
    // The letters of other languages and emoji are kept (vanilla removes every byte 0x80+).
    shared_cleanPlayerName(name);
    // Call the original function
    //ASM_CALL(RETURN_VOID, ADDR(0x0044a8d0, 0x080b7e54), WL(0, 1), WL(EAX, PUSH)(name));
    // CoD2x: End
}

// 0044a8d0    void I_CleanStr(char* string @ eax)
void I_CleanStr_Win32() {
    char* name;
    ASM( movr, name, "eax" );
    I_CleanStr(name);
}


// The message about a dropped player (timed out, kicked, ...) sent to all players in SV_DropClient:
// SV_SendServerCommand(NULL, SV_CMD_CAN_IGNORE, "%c \"\x15%s^7 %s%s\"", 'e', name, "\x14" or "", reason)
void SV_DropClient_SendServerCommand(client_t* cl, int type, const char* format, int cmd, const char* name, const char* separator, const char* reason)
{
    // CoD2x: player names are colored only on the scoreboard
    char cleanName[64];
    strip_text_codes(name, cleanName, sizeof(cleanName));
    // CoD2x: End

    SV_GameSendServerCommand(-1, type, va(format, cmd, cleanName, separator, reason)); // the same as SV_SendServerCommand(NULL, ...)
}

// 0045a670    void SV_SendServerCommand(struct client_s* cl @ eax, int32_t type, char const* fmt, ...)
void SV_DropClient_SendServerCommand_Win32(int type, const char* format, int cmd, const char* name, const char* separator, const char* reason)
{
    client_t* cl;
    ASM( movr, cl, "eax" );
    SV_DropClient_SendServerCommand(cl, type, format, cmd, name, separator, reason);
}


// The disconnect message for the dropped player when the reason is not a key of a .str file, in SV_DropClient:
// SV_SendServerCommand(cl, SV_CMD_RELIABLE, "%c \"%s^7 %s\" PB", 'w', name, reason) - the client shows it as it is
void SV_DropClient_SendServerCommandToClient(client_t* cl, int type, const char* format, int cmd, const char* name, const char* reason)
{
    int clientNum = (int)(cl - &svs_clients[0]);

    // CoD2x: a localized message (kick with &"KEY") is sent without the name and "PB", the client translates it and shows
    // it as "Server disconnected - <reason>" like the reason of a key
    if (localization_getNestedDepth(reason) > 0) {
        SV_GameSendServerCommand(clientNum, type, va("%c \"%s\"", cmd, reason));
        return;
    }
    // CoD2x: End

    SV_GameSendServerCommand(clientNum, type, va(format, cmd, name, reason));
}

// 0045a670    void SV_SendServerCommand(struct client_s* cl @ eax, int32_t type, char const* fmt, ...)
void SV_DropClient_SendServerCommandToClient_Win32(int type, const char* format, int cmd, const char* name, const char* reason)
{
    client_t* cl;
    ASM( movr, cl, "eax" );
    SV_DropClient_SendServerCommandToClient(cl, type, format, cmd, name, reason);
}


/** Called before the entry point is called. Used to patch the memory. */
void player_name_patch()
{
    // Allow black (^0) in player names - ClientCleanName removed it, so "^0Name" showed in the default color
    patch_byte(ADDR(0x004fe056, 0x080f8ba2), 0xeb); // from '7503 jne' (Linux '7505 jne') to 'eb jmp'

    // Both calls in ClientUserinfoChanged
    patch_call(ADDR(0x004fe1e0, 0x080f8d80), (unsigned int)WL(ClientCleanName_Win32, ClientCleanName));
    patch_call(ADDR(0x004fe21f, 0x080f8de5), (unsigned int)WL(ClientCleanName_Win32, ClientCleanName));

    // Player names without color codes - they are colored only on the scoreboard
    patch_call(ADDR(0x00502883, 0x080ff799), (unsigned int)WL(I_CleanStr_Win32, I_CleanStr)); // G_Say
    // Scr_ConstructMessageString (iprintln, ... with a player entity or the name of a player) is reimplemented in localization.cpp
    patch_call(ADDR(0x0045488b, 0x0808f197), (unsigned int)WL(SV_DropClient_SendServerCommand_Win32, SV_DropClient_SendServerCommand)); // SV_DropClient

    // A localized reason of a kick (gsc_player_kick) is translated by the dropped player
    patch_call(ADDR(0x00454902, 0x0808f23c), (unsigned int)WL(SV_DropClient_SendServerCommandToClient_Win32, SV_DropClient_SendServerCommandToClient)); // SV_DropClient
}
