#ifndef COD2_CLIENT_H
#define COD2_CLIENT_H

#include "cod2_shared.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_weapon.h"
#include "cod2_net.h"

#define cg         			(*((cg_t *)0x014ee080))
#define cg_entities         (*((centity_t (*)[1024])0x015E2A80))
#define clientInfo          (*((clientInfo_t (*)[64])0x015CF994)) // client side info

#define clientState                   (*((clientState_e*)0x00609fe0))
#define clc_serverAddress             (*((struct netaddr_s*)0x00609ff4)) // address of the server the client connects / is connected to (needs cod2_net.h)
#define cl_serverId                   (*((int*)0x0098fdf8)) // sv_serverid of the gamestate, sent in every packet to the server
#define clc_reliableSequence          (*((int*)0x0060a118)) // number of the last command added for the server (CL_AddReliableCommand)
#define clc_reliableAcknowledge       (*((int*)0x0060a11c)) // number of the last of them the server has run, from the header of its last message
#define clc_serverCommandSequence     (*((int*)0x0062a124)) // number of the last command received from the server
#define clc_serverCommands            ((char (*)[1024])0x0062a12c) // [128] received commands, index = sequence & 127
#define cl_recording                  (*((int*)0x0064a16c)) // a demo is being recorded
#define demo_isPlaying                (*((int*)0x0064a170))
#define sv_cheats                     (*((dvar_t**)0x00c5c5cc))

#define com_playerProfile (*(dvar_t **)(0x00c23f1c))

// Field of view dvars of cgame (CG_GetViewFov)
#define cg_fov                        (*((dvar_t**)0x0166bb78)) // horizontal fov at 4:3 when not zoomed
#define cg_fovScale                   (*((dvar_t**)0x0166ba88)) // multiplier of every fov
#define cg_fovMin                     (*((dvar_t**)0x014b5bb8)) // the scaled fov is never lower

#define cl_downloadName               ((char*)0x00966db0) // www download: the URL; UDP download: the local name "main/file.iwd" (256 bytes)
#define cl_downloadTempName           ((char*)0x00966eb0) // www download: full path of the .tmp file; UDP download: "main/file.iwd.tmp" (256 bytes)
#define cl_downloadLocalName          ((char*)0x00966fb0) // www download: "main/file.iwd" after the rename (64 bytes)
#define cl_wwwDlFlags                 (*((int*)0x00966ff4)) // flags of the redirect from the server
#define cl_downloadingWWW             (*((int*)0x00966ff8)) // the running download is a www download
#define clc_realTime                  (*((int*)0x0068a520))
#define legacyHacks                   (*((legacyHacks_t**)0x005cf444))
#define cl_wwwDlDisconnected          (*((int*)0x00966dac)) // the server disconnected the client for the www download
#define cl_download                   (*((int*)0x00966ffc)) // file handle of the download from the server
#define dl_running                    (*((int*)0x019a1c00)) // CL_Frame calls CL_WWWDownload when this is above 0
#define dl_isMotd                     (*((bool*)0x014b2cd0)) // the running www download is the message of the day
#define autoupdateStarted             (*((int*)0x00609fcc))

// Language (SEH_InitLanguage). loc_language is the index into g_languages: 0 english, 1 french, 2 german,
// 3 italian, 4 spanish, 5 british, 6 russian, 7 polish, 8 korean, 9 taiwanese, 10 japanese, 11 chinese,
// 12 thai, 13 leet, 14 czech. Languages 8..12 are multi-byte (two bytes per character, see SEH_ReadCharFromString).
#define loc_language                  (*((dvar_t**)0x011972ec))
#define loc_isMultiByteLanguage       (*((int32_t*)0x011972f8)) // g_currentAsian
#define LANGUAGE_COUNT                15

struct languageInfo_t {
    const char* name;   // "english", "czech", ...
    int32_t hasAssets;  // localized_<name>_iw*.iwd files were found (FS_LanguageHasAssets)
};
#define g_languages                   ((languageInfo_t*)0x005d8840) // [LANGUAGE_COUNT]

// Edit field of the console and the chat (CoD4 field_t): the edit state and the text
struct field_t {
    int32_t cursor;
    int32_t scroll;         // the first byte drawn
    int32_t drawWidth;
    int32_t widthInPixels;
    float charHeight;
    int32_t fixedSize;
    char buffer[256];
};
#define FIELD_MAX_LEN                 255 // Field_CharEvent: no more bytes

// Overstrike mode of the edit fields (insert key; the menus turn it on when an edit field is edited): a typed character
// replaces the one at the cursor. Non-zero = overstrike.
#define key_overstrikeMode            (**((int32_t**)0x005cdd28))

// Window of the game (Windows)
#define win_hwnd                      (*((HWND*)0x00d7713c))
#define win_isActivated               (*((int*)0x00d77144)) // the window is in front and not minimized (WM_ACTIVATE)
#define win_isMinimized               (*((int*)0x00d77148))

// Clock and FPS limiter of Com_Frame (Windows)
#define com_maxfps                    (*((dvar_t**)0x00c28b10)) // int, 0 = no limit
#define com_frameTime                 (*((int*)0x00c28b14)) // Sys_Milliseconds of the frame, from Com_EventLoop
#define com_frameLastTime             (*((int*)0x00c28b30)) // com_frameTime of the last frame (static lastTime in Com_Frame of ET)
#define sys_timeBase                  (*((int*)0x00d76ae0)) // timeGetTime of the first Sys_Milliseconds, Sys_Milliseconds = timeGetTime - sys_timeBase (inlined in ~40 places)


// https://github.com/id-Software/Enemy-Territory/blob/40342a9e3690cb5b627a433d4d5cbf30e3c57698/src/game/q_shared.h#L1621
enum clientState_e{
	CLIENT_STATE_DISCONNECTED,    // not talking to a server
	CLIENT_STATE_CINEMATIC,       // playing a cinematic or a static pic, not connected to a server
	CLIENT_STATE_AUTHORIZING,     // not used any more, was checking cd key
	CLIENT_STATE_CONNECTING,      // sending request packets to the server
	CLIENT_STATE_CHALLENGING,     // sending challenge packets to the server
	CLIENT_STATE_CONNECTED,       // netchan_t established, getting gamestate
	CLIENT_STATE_LOADING,         // only during cgame initialization, never during main loop
	CLIENT_STATE_PRIMED,          // got gamestate, waiting for first frame
	CLIENT_STATE_ACTIVE,          // game views should be displayed       
};

inline const char* get_client_state_name(int state) {
    switch (state) {
        case CLIENT_STATE_DISCONNECTED: return "DISCONNECTED";
        case CLIENT_STATE_CINEMATIC: return "CINEMATIC";
        case CLIENT_STATE_AUTHORIZING: return "AUTHORIZING";
        case CLIENT_STATE_CONNECTING: return "CONNECTING";
        case CLIENT_STATE_CHALLENGING: return "CHALLENGING";
        case CLIENT_STATE_CONNECTED: return "CONNECTED";
        case CLIENT_STATE_LOADING: return "LOADING";
        case CLIENT_STATE_PRIMED: return "PRIMED";
        case CLIENT_STATE_ACTIVE: return "ACTIVE";
        default: return "UNKNOWN";
    }
}

// Download state shown on the loading screen
struct legacyHacks_t {
    int  pad[4];
    int  downloadSize;      // 0x10, 0 if not known
    int  downloadCount;     // 0x14, bytes received
    int  downloadTime;      // 0x18, clc_realTime when the download started
    char downloadName[64];  // 0x1c
};

// Adds a command that is sent to the server reliably.
// 0040c000    void CL_AddReliableCommand(char* cmd)
inline void CL_AddReliableCommand(const char* cmd) {
    ASM_CALL(RETURN_VOID, 0x0040c000, 1, PUSH(cmd));
}

// Downloads the next file of the list, or finishes with CL_DownloadsComplete if the list is empty.
// 0040de70    char* CL_NextDownload()
inline void CL_NextDownload() {
    ASM_CALL(RETURN_VOID, 0x0040de70);
}

// Clears all the download state and cancels the running www download.
// 0040cc70    int32_t CL_ClearStaticDownload()
inline void CL_ClearStaticDownload() {
    ASM_CALL(RETURN_VOID, 0x0040cc70);
}

typedef struct {
	entityState_t	currentState;
	entityState_t	nextState;
	int				currentValid;
	int				pad[2];
	vec3_t			lerpOrigin;
	vec3_t			lerpAngles;
	int				pad2[8];
} centity_t; //size=548, dw=137


typedef struct {
	int				pad[3];
	playerState_t	ps;
} snapshot_t;


typedef struct
{
	int x;
	int y;
	int width;
	int height;
	float fov_x;
	float fov_y;
	vec3_t vieworg;
	vec3_t viewaxis[3];
	int time;
	int rdflags;
	byte areamask[8];
} refdef_t;


typedef struct {
    int field_0;
    int x;
    int y;
    int yaw;
    int field_10;
    int lastFireEndTime;
    int field_18;
} compassWeaponFire_t;
static_assert((sizeof(compassWeaponFire_t) == 0x1c));

typedef struct
{
	int clientFrame;
	int clientNum;
    int isDemoPlaying;
    int cubeMapIndex;
    int cubeMap;
    int isMainMenuClosed;
    int latestSnapshotNum;
    int latestSnapshotTime;

	snapshot_t *snap;
	snapshot_t *nextSnap;

	byte padding00[0xe8];

	float zoomTransition;

	byte padding0[0x25A9C];

	int time;
	int unk[3];
	int in_thirdperson;

	playerState_t predictedPlayerState;

	byte padding5[552];

	int bPositionToADS; // the weapon is moving to ADS (1) / back to the hip (0), CoD4 name (cg.playerEntity.bPositionToADS)

	byte padding6[216];

	refdef_t refdef;
	vec3_t refdefViewAngles;
	int padding2[2314];
	char objectiveText[1024]; // objective of the player (GSC setClientCvar("cg_objectiveText", ...)), a localized message, "" = none
	int padding2a[462];
	int showScores; // the scoreboard is on the screen (+scores)
	int scoreFadeTime; // cg.time when it was closed, it fades out
	int scoreboardScroll; // first shown item of the scoreboard (a heading or a row), moved by the keys (page up / down, mouse wheel)
	int scoreboardOverflow; // the last scoreboard did not fit, only then the keys scroll it down
	int padding2b[546];
	int crosshairClientNum;
	int crosshairClientTime;
	int padding3[3];
	int crosshairClientHealth;
	int padding4[173];
	vec3_t kick_angles; //0x02c098

	int padding2222[333];

	//02c5d8
	compassWeaponFire_t compassWeaponFireEndTime[64]; // len 0x1c * 64 = 1792 / 4 = 448

	byte padding1[818376];
} cg_t;
static_assert((sizeof(cg_t) == 0xf49a0));
static_assert(offsetof(cg_t, zoomTransition) == 0x0110);
static_assert(offsetof(cg_t, predictedPlayerState) == 0x025bc4);
static_assert(offsetof(cg_t, bPositionToADS) == 0x028494);
static_assert(offsetof(cg_t, refdef) == 0x028570);
static_assert(offsetof(cg_t, objectiveText) == 0x02a9fc);
static_assert(offsetof(cg_t, showScores) == 0x02b534);
static_assert(offsetof(cg_t, scoreFadeTime) == 0x02b538);
static_assert(offsetof(cg_t, scoreboardScroll) == 0x02b53c);
static_assert(offsetof(cg_t, scoreboardOverflow) == 0x02b540);
static_assert(offsetof(cg_t, kick_angles) == 0x02c098);
static_assert(offsetof(cg_t, compassWeaponFireEndTime) == 0x02c5d8);
static_assert(offsetof(cg_t, padding1) == 0x02ccd8);

typedef void* materialHandle_t;
typedef void* fontHandle_t;

#define CHAT_MESSAGE_SIZE 271 // a line of the chat with its color codes

// Materials and fonts registered by cgame (CG_Init, CG_RegisterGraphics)
typedef struct
{
	materialHandle_t* whiteMaterial; // "white"
	byte padding1[8];
	materialHandle_t* chatBackgroundShader;
	byte padding2[20];
	materialHandle_t* lagometerMaterial; // "lagometer"
	byte padding3[548];
	materialHandle_t* shaderObjective; // yellow star icon
	materialHandle_t* shaderObjectiveFriendly; // green friendly arrow icon
	materialHandle_t* shaderObjectiveFriendlyChat; // red exclamation mark icon
	byte padding4[8];
	fontHandle_t* smallDevFont; // "fonts/smallDevFont"
	fontHandle_t* bigDevFont; // "fonts/bigDevFont", font of the developer texts (CG_DrawBigDevString)
} cgMedia_t;

// Data of cgame that are kept for the whole map, not only for a snapshot (CG_Init clears them)
typedef struct
{
	byte padding1[139296];
	int localServer; // the server runs in this process
	char gametype[32]; // "sd"
	char szHostName[256]; // sv_hostname
	byte padding2[4];
	char mapname[64]; // "maps/mp/mp_toujane.bsp"
	byte padding3[20852];
	char chatMessages[8][CHAT_MESSAGE_SIZE]; // ring buffer of cg_chatHeight lines
	int chatRingTimestamps[8]; // cg.time when the line was added
	int chatRingWriteIndex;
	int chatRingReadIndex;
	cgMedia_t media;
	byte padding4[1412];
	float menu_hud_compass_w; // size and position of the compass
	float menu_hud_compass_h;
	float menu_hud_compass_y;
	byte padding5[9664];
} cgs_t;
static_assert(sizeof(cgs_t) == 0x2a954);
static_assert(offsetof(cgs_t, localServer) == 0x22020);
static_assert(offsetof(cgs_t, gametype) == 0x22024);
static_assert(offsetof(cgs_t, szHostName) == 0x22044);
static_assert(offsetof(cgs_t, mapname) == 0x22148);
static_assert(offsetof(cgs_t, chatMessages) == 0x272fc);
static_assert(offsetof(cgs_t, chatRingTimestamps) == 0x27b74);
static_assert(offsetof(cgs_t, chatRingWriteIndex) == 0x27b94);
static_assert(offsetof(cgs_t, chatRingReadIndex) == 0x27b98);
static_assert(offsetof(cgs_t, media.whiteMaterial) == 0x27b9c);
static_assert(offsetof(cgs_t, media.chatBackgroundShader) == 0x27ba8);
static_assert(offsetof(cgs_t, media.lagometerMaterial) == 0x27bc0);
static_assert(offsetof(cgs_t, media.shaderObjective) == 0x27de8);
static_assert(offsetof(cgs_t, media.bigDevFont) == 0x27e00);
static_assert(offsetof(cgs_t, menu_hud_compass_h) == 0x2838c);
static_assert(offsetof(cgs_t, menu_hud_compass_y) == 0x28390);

#define cgs (*((cgs_t*)0x014c3700))


// Adds a debug text drawn in the world by the local client (does nothing when the renderer is not initialized - dedicated server).
// The text has no duration - it is removed by the next CL_FlushDebugData of the same side: the next server frame
// (CL_FlushDebugData(1) in SV_Frame) when fromServer is 1, the next client frame when fromServer is 0. Max 256 texts.
// 00412230    void CL_AddDebugString(float const* xyz @ ebx, float const* color @ edi, float scale, char const* text, int32_t fromServer)
inline void CL_AddDebugString(float const* xyz, float const* color, float scale, char const* text, int fromServer) {
    ASM_CALL(RETURN_VOID, 0x00412230, 3, EBX(xyz), EDI(color), PUSH(scale), PUSH(text), PUSH(fromServer));
}

// Adds a 1 pixel wide debug line drawn by the local client (does nothing when the renderer is not initialized - dedicated server).
// duration is the number of frames the line stays: server frames (CL_FlushDebugData(1) in SV_Frame) when fromServer is 1,
// client frames when fromServer is 0. The line is drawn at least once, duration 0 = one frame.
// 00412300    void CL_AddDebugLine(float const* start @ ebx, float const* end @ edi, float const* color @ esi, int32_t depthTest, int32_t duration, int32_t fromServer)
inline void CL_AddDebugLine(float const* xyz_start, float const* xyz_end, float const* color, int duration, int depthTest, int fromServer) {
    ASM_CALL(RETURN_VOID, 0x00412300, 3, EBX(xyz_start), EDI(xyz_end), ESI(color), PUSH(depthTest), PUSH(duration), PUSH(fromServer));
}

inline void CL_AddDebugCrossPoint(float const* center, float size, float const* color, int duration, int depthTest, int pernament) {
	vec3_t start, end;

	// X axis line
	VectorSet(start, -size, 0, 0);
	VectorAdd(start, center, start);
	VectorSet(end, size, 0, 0);
	VectorAdd(end, center, end);
	CL_AddDebugLine(start, end, color, duration, depthTest, pernament);

	// Y axis line
	VectorSet(start, 0, -size, 0);
	VectorAdd(start, center, start);
	VectorSet(end, 0, size, 0);
	VectorAdd(end, center, end);
	CL_AddDebugLine(start, end, color, duration, depthTest, pernament);

	// Z axis line
	VectorSet(start, 0, 0, -size);
	VectorAdd(start, center, start);
	VectorSet(end, 0, 0, size);
	VectorAdd(end, center, end);
	CL_AddDebugLine(start, end, color, duration, depthTest, pernament);
}

// Builds MD5 string from CD key and stores it in the provided output buffer.
inline void CL_BuildMd5StrFromCDKey(char* out) {
    ASM_CALL(RETURN_VOID, 0x0040cfc0, 1, PUSH(out));
}

// Builds MD5 string from the provided buffer and length, returning a pointer to the result.
// The MD5 is computed twice, each time using different seeds for the MD5 algorithm.
inline char* CL_BuildMD5(const char* buffer, int len) {
	char* ret;
	ASM_CALL(RETURN(ret), 0x004bc1d0, 0, EAX(buffer), EDX(len));
	return ret;
}

// Gets a config string by index.
inline const char* CL_GetConfigString(int idx) {
    const char* ret;
    ASM_CALL(RETURN(ret), 0x004020d0, 0, EAX(idx));
    return ret;
}


inline int CG_GetShaderConfigString(int index, char* buffer, int bufferSize) {
    int ret;
    ASM_CALL(RETURN(ret), 0x004c5310, 2, EAX(index), PUSH(buffer), PUSH(bufferSize));
    return ret;
}



inline int CG_CalcMuzzlePoint(const vec3_t pos, int clientNum, int32_t sourceEntityNum) {
    int result;
    ASM_CALL(RETURN(result), 0x004d7930, 1, EDI(pos), EBX(clientNum), PUSH(sourceEntityNum)); // CG_CalcMuzzlePoint
    return result;
}

// Converts the character of a color code ('0' .. '9' of ^0 .. ^9) to RGBA:
// '0' .. '7' from the vanilla color table, '8' / '9' the allies / axis team color,
// any other character gives the default color of ^7.
// 004032e0    void CL_LookupColor(char c @ edx, float* color @ eax)
inline void CL_LookupColor(int32_t c, float* color) {
    ASM_CALL(RETURN_VOID, 0x004032e0, 0, EDX(c), EAX(color));
}

// Ends the current console line: finishes the line in the message window of the channel
// (Con_UpdateNotifyLine with lineFeed 1), moves to the next line of the console buffer and clears it.
// 00404340    void Con_Linefeed(int32_t channel @ ecx, int32_t duration @ edx)
inline void Con_Linefeed(int32_t channel, int32_t duration) {
    ASM_CALL(RETURN_VOID, 0x00404340, 0, ECX(channel), EDX(duration));
}

// Puts the current console line into the on-screen message window of the channel:
// 0 = mini console, 1 = game messages, 2 = bold game messages, 3 = subtitles (other channels are ignored).
// lineFeed is 1 when the line is finished, duration is how long the line stays on screen.
// 004042c0    void Con_UpdateNotifyLine(int32_t lineFeed @ eax, int32_t channel @ ecx, int32_t duration @ edx)
inline void Con_UpdateNotifyLine(int32_t lineFeed, int32_t channel, int32_t duration) {
    ASM_CALL(RETURN_VOID, 0x004042c0, 0, EAX(lineFeed), ECX(channel), EDX(duration));
}

// Localizes the text (a localization reference like "WEAPON_KAR98K", or a text with references). Returns a static buffer.
// 004ab700    char* SEH_LocalizeTextMessage(char* pszInputBuffer, char* pszMessageType, int32_t errType)
inline const char* SEH_LocalizeTextMessage(const char* pszInputBuffer, const char* pszMessageType, int32_t errType) {
    const char* ret;
    ASM_CALL(RETURN(ret), 0x004ab700, 3, PUSH(pszInputBuffer), PUSH(pszMessageType), PUSH(errType));
    return ret;
}

// Prints a line to the game messages of this client (the killfeed area, like iprintln / server command 'e'), not to
// the console. Only while in game (cgame loaded).
// 004bf650    void CG_GameMessage(char* msg @ ecx)
inline void CG_GameMessage(const char* msg) {
    ASM_CALL(RETURN_VOID, 0x004bf650, 0, ECX(msg));
}

// Prints a line to the bold game messages of this client (the center of the screen, like iprintlnbold / server command
// 'g'), split at '\n'. Only while in game (cgame loaded).
// 004bf770    void CG_BoldGameMessage(char* msg @ ecx)
inline void CG_BoldGameMessage(const char* msg) {
    ASM_CALL(RETURN_VOID, 0x004bf770, 0, ECX(msg));
}

// The text of a localization reference ("EXE_DISCONNECTED") in the language of the game, NULL if it is not found.
// The text is in the string table. Called only with loc_translate on and a reference of 2+ characters.
// 004ad2a0    char* SEH_StringEd_GetString(char* pszReference @ eax)
inline const char* SEH_StringEd_GetString(const char* pszReference) {
    ASM_CALL_RETURN(const char*, 0x004ad2a0, 0, EAX(pszReference));
}

// The text of a localization reference, or the reference itself when it is not found (with loc_warnings
// "^1UNLOCALIZED(^7<reference>^1)^7"). The text is in the string table or in a static buffer of 1024 bytes.
// 004ab560    char* SEH_SafeTranslateString(char* pszReference @ esi)
inline const char* SEH_SafeTranslateString(const char* pszReference) {
    ASM_CALL_RETURN(const char*, 0x004ab560, 0, ESI(pszReference));
}

// The keys of the client by their number (qkey_t in Quake 3)
struct qkey_t {
    int32_t down;
    int32_t repeats;                // > 1 while the key is held
    const char* binding;            // the command, NULL or "" for none
};
#define KEY_COUNT                     256
#define playerKeys                    (*((qkey_t**)0x005cdd30)) // [KEY_COUNT]

// Name of the key: "F", "MOUSE1" as bind writes it into the config. With translate the reference of its localized name for a
// key with a longer name ("KEY_MOUSE1", see SEH_StringEd_GetString). A key without a name is "0x1f". In a static buffer.
// 0040afb0    char* Key_KeynumToString(int32_t keynum @ eax, int32_t translate @ edi)
inline const char* Key_KeynumToString(int32_t keynum, int32_t translate) {
    ASM_CALL_RETURN(const char*, 0x0040afb0, 0, EAX(keynum), EDI(translate));
}

// Binds the key to a copy of the command, "" removes the bind. The config is saved in the next frame (dvar_modifiedFlags).
// Nothing is done for the key -1.
// 0040b0b0    void Key_SetBinding(int32_t keynum @ eax, char* binding @ ecx)
inline void Key_SetBinding(int32_t keynum, const char* binding) {
    ASM_CALL(RETURN_VOID, 0x0040b0b0, 0, EAX(keynum), ECX(binding));
}

// The names of the keys bound to the command ("+attack") in the language of the game into keyBinding (256 bytes):
// "MOUSE1", "MOUSE1 or F" for two keys, the text of KEY_UNBOUND for none. Returns the number of the keys.
// The keys are the ones of the last Controls_GetConfig (menu_binds.cpp).
// 005406b0    int32_t CL_GetKeyBindingLocalizedString(char* command @ ecx, char* keyBinding @ esi)
inline int32_t CL_GetKeyBindingLocalizedString(const char* command, char* keyBinding) {
    ASM_CALL_RETURN(int32_t, 0x005406b0, 0, ECX(command), ESI(keyBinding));
}

// Returns white with the alpha of a fade out: 1 until the last fadeMsec of totalMsec after startMsec, then down to 0.
// Returns NULL when totalMsec is over or startMsec is 0. The color is a static buffer.
// 004c2860    float* CG_FadeColor(int32_t startMsec @ edx, int32_t totalMsec @ ecx, int32_t fadeMsec)
inline float* CG_FadeColor(int32_t startMsec, int32_t totalMsec, int32_t fadeMsec) {
    float* ret;
    ASM_CALL(RETURN(ret), 0x004c2860, 1, EDX(startMsec), ECX(totalMsec), PUSH(fadeMsec));
    return ret;
}

#define hud_fade_compass              (*((dvar_t**)0x0166e060)) // seconds the compass stays on the screen, 0 = always
#define cg_compassFadeTime            (*((int32_t*)0x0151a640)) // cg.time the compass was shown last (cg + 0x2c5c0)

// Alpha of a part of the HUD: 0 when the HUD is hidden (hud_enable 0, no snapshot to draw), 1 when the fade cvar is 0, else the fade out of
// durationMsec after startMsec (the last 700 ms).
// 004c3800    float CG_FadeHudMenu(struct dvar_s* fadeDvar, int32_t startMsec @ edx, int32_t durationMsec)
inline float CG_FadeHudMenu(struct dvar_s* fadeDvar, int32_t startMsec, int32_t durationMsec) {
    float ret;
    ASM_CALL(RETURN_ST0_FLOAT(ret), 0x004c3800, 2, EDX(startMsec), PUSH(fadeDvar), PUSH(durationMsec));
    return ret;
}

// Draws the "Connection Interrupted" text (CGAME_CONNECTIONINTERUPTED, centered at y 100) and the blinking net_disconnect icon
// (48x48 at 296, 416, shown every other 512 ms) when the oldest user command of the command buffer (current - 127) is newer than the
// last snapshot - the server did not acknowledge any command for a long time. Does nothing otherwise.
// 004c7ac0    void CG_DrawDisconnect()
inline void CG_DrawDisconnect() {
    ASM_CALL(RETURN_VOID, 0x004c7ac0);
}

// 1 after Con_OneTimeInit
#define con_initialized (*((int32_t*)0x005e1780))

// Registers the con_* cvars, sets up the message windows (notify_buffer) and the size of the console buffer. The original calls it
// only from the first print that is not hidden by cl_noprint, CoD2x at the latest after CL_Init (console_setup).
// 004044a0    int32_t Con_OneTimeInit()
inline void Con_OneTimeInit() {
    ASM_CALL(RETURN_VOID, 0x004044a0, 0);
}

// Writes 3 cells with the red, green and blue of color (0..255) into the console buffer, on the control
// channels channel, channel + 1 and channel + 2 (10 = color of the following killfeed name, 13 = killfeed icon color).
// 004052d0    void CL_AddConsoleInfoColor(int32_t channel @ eax, float const* color @ esi)
inline void CL_AddConsoleInfoColor(int32_t channel, const float* color) {
    ASM_CALL(RETURN_VOID, 0x004052d0, 0, EAX(channel), ESI(color));
}

// Adds a material name to the killfeed icons hudMsgIconMaterials (a copy of the name, nothing is loaded) if it is not
// there yet. The killfeed icon cell (channel 18) holds the index into this table, the renderer draws the material of it.
// The table is not bounds checked, the cells hold 8 bits.
// 00403810    char* CL_RegisterHudMsgIconMaterial(char const* name)
inline void CL_RegisterHudMsgIconMaterial(const char* name) {
    ASM_CALL(RETURN_VOID, 0x00403810, 1, PUSH(name));
}

// Draws a message window of the console (game messages, bold game messages, subtitles, mini console) at x, y in
// virtual 640x480 coordinates. mode: 0 / 1 = lines from old to new going down / up, 2 = from new to old going up
// (game messages), 3 = subtitles. charHeight is the line height (and the font size), scale multiplies the font size.
// 00406a20    void Con_DrawMessageWindow(struct notifyBufferItem* msgwnd, int32_t x, int32_t y @ eax, int32_t mode @ ecx, int32_t charHeight, enum horizontalAlign_e horzAlign, enum verticalAlign_e vertAlign, float alpha, float scale)
inline void Con_DrawMessageWindow(void* msgwnd, int32_t x, int32_t y, int32_t mode, int32_t charHeight, int32_t horzAlign, int32_t vertAlign, float alpha, float scale) {
    ASM_CALL(RETURN_VOID, 0x00406a20, 7, PUSH(msgwnd), PUSH(x), EAX(y), ECX(mode), PUSH(charHeight), PUSH(horzAlign), PUSH(vertAlign), PUSH(alpha), PUSH(scale));
}

// Sets the camera of the effects system (FxHelper::AdjustCamera): the position, the frustum planes the effects are culled by
// and the scale of the field of view, from the refdef (with the near plane of the renderer). The effects drawn by the renderer
// R_RenderScene (FX_DrawScheduledEffects) face this camera. CG_DrawActiveFrame sets it once per frame from cg.refdef.
// 00402650    void CL_FX_AdjustCamera(struct refdef_t* refdef @ esi)
inline void CL_FX_AdjustCamera(const refdef_t* refdef) {
    ASM_CALL(RETURN_VOID, 0x00402650, 0, ESI(refdef));
}

// Traces a capsule (mins, maxs) from start to end against the world (CM_Trace) and then the entities, skipping the entity skipNumber.
// mask is the contents mask (0x811 = solid, used for the camera). result->fraction is 1 if nothing was hit, entityNum is the hit entity
// (0x3fe = world, 0x3ff = none).
// 004de690    int32_t CG_TraceCapsule(struct trace_t* result, vec3_t& start, vec3_t& mins, vec3_t& maxs, vec3_t& end, int32_t skipNumber, int32_t mask)
inline void CG_TraceCapsule(trace_t* result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int skipNumber, int mask) {
    ASM_CALL(RETURN_VOID, 0x004de690, 7, PUSH(result), PUSH(start), PUSH(mins), PUSH(maxs), PUSH(end), PUSH(skipNumber), PUSH(mask));
}

// Traces 8192 units from the view along the view direction (skipping the followed player, mask 0x2000001). If a player (entity < 64)
// is hit, sets cg.crosshairClientNum to it and cg.crosshairClientTime to cg.time, otherwise leaves both as they are.
// Called only by CG_DrawCrosshairNames, the name is then shown until 150 ms after crosshairClientTime.
// 004c9700    void CG_ScanForCrosshairEntity()
inline void CG_ScanForCrosshairEntity() {
    ASM_CALL(RETURN_VOID, 0x004c9700, 0);
}

// Index of the binoculars weapon: the first weapon (1 .. bg_iNumWeapons) with weaponDef weaponType 3, 0 if there is none.
// 004f1d30    uint32_t BG_GetBinocularWeaponIndex()
inline uint32_t BG_GetBinocularWeaponIndex() {
    ASM_CALL_RETURN(uint32_t, 0x004f1d30, 0);
}

// Model (DObj) of the client entity, NULL if it has none. Inlined in the Windows build:
// objBuf[clientObjMap[cent->dobj * 0x480 + number]], index 0 = no model.
inline void* Com_GetClientDObj(int handle, int localClientNum) {
    uint16_t index = ((uint16_t*)0x00c5bc80)[localClientNum * 0x480 + handle];
    return index ? (void*)(0x00c29c00 + index * 0x64) : NULL;
}

// Animation state of the client game (cg + 0x2cd18). CG_DrawActiveFrame (004cfea3) points level_bgs to it while cgame code runs and
// sets level_bgs back to NULL when the frame is done - code outside the cgame frame that poses player models (CG_DObjGetWorldTagPos,
// traces against players) must do the same, BG_Player_DoControllers reads level_bgs.
#define cg_bgs                        ((bgs_t*)((char*)&cg + 0x2cd18))

// Handle of the entity model for Com_GetClientDObj (centity_t field at 0x220)
#define centity_dobj(cent)     (*(int*)((char*)(cent) + 0x220))

// Tag name "j_head" (script string), used for the icons over the head
#define scr_const_j_head    (*((uint16_t*)0x019439b6))

// Script string index of an existing string (like a bone name "j_spine4"), 0 if the string is not in the
// script string table - a bone of a loaded model always is. Windows only.
// 00477410    uint32_t SL_FindString(char* str @ edx)
inline uint32_t SL_FindString(const char* str) {
    ASM_CALL_RETURN(uint32_t, 0x00477410, 0, EDX(str));
}

// View angles the client sends to the server (pitch, yaw, roll) - CL_AdjustAngles / CL_MouseMove change them, CL_CreateCmd
// puts them into the usercmd. The player looks at SHORT2ANGLE(cmd.angles + ps.delta_angles), so they differ from
// cg.predictedPlayerState.viewangles by the delta angles of the player state.
#define cl_viewangles                 ((float*)0x0098fdec)

// Key catchers - who gets key and char events (CL_KeyEvent, CL_CharEvent)
#define cls_keyCatchers               (*((int*)0x0096b654))
#define KEYCATCH_CONSOLE              0x1
#define KEYCATCH_UI                   0x8     // a menu
#define KEYCATCH_MESSAGE              0x10    // chat field (chatmodepublic / chatmodeteam)

/**
 * Sets the key catchers (KEYCATCH_*): who gets the key and char events. The console stays when it is open; without
 * KEYCATCH_UI the menus lose the keys. UI_SetActiveMenu(0) closes all menus and takes KEYCATCH_UI away.
 */
// 00415830    void CL_SetKeyCatchers(int32_t catchers @ eax)
inline void CL_SetKeyCatchers(int catchers) {
    ASM_CALL(RETURN_VOID, 0x00415830, 0, EAX(catchers));
}

enum sysEventType_e {
    SE_NONE = 0,    // end of the queue
    SE_KEY = 1,     // value = key number, value2 = down (1) / up (0)
    SE_CHAR = 2,    // value = character typed (console, chat field, menu edit field)
    SE_MOUSE = 3,   // ignored by Com_EventLoop in CoD2 (the cursor is moved by Mouse_Loop)
    SE_CONSOLE = 4, // ptr = Z_Malloc'ed text executed with Cbuf_AddText
    SE_PACKET = 5,
};

// Adds an event to the system event queue (256 events), handled by Com_EventLoop at the start of the next frame
// exactly like Windows input: SE_KEY goes to CL_KeyEvent (binds, menus, console), SE_CHAR to CL_CharEvent.
// time 0 = now (Sys_Milliseconds). value2 / len / ptr are 0 for keys and chars.
// 00465b70    int32_t Sys_QueEvent(int32_t time @ eax, enum sysEventType_e type, int32_t value, int32_t value2, int32_t len, void* ptr)
inline void Sys_QueEvent(int32_t time, int32_t type, int32_t value, int32_t value2, int32_t len, void* ptr) {
    ASM_CALL(RETURN_VOID, 0x00465b70, 5, EAX(time), PUSH(type), PUSH(value), PUSH(value2), PUSH(len), PUSH(ptr));
}

// Key number of a key name as used by bind: one character is itself ("a", "1"), "0x1f" is hex, otherwise the
// keynames table (005cdd38) case-insensitively - "ENTER", "ESCAPE", "TAB", "SPACE", "MOUSE1", "UPARROW", "F1" ...
// Returns -1 if the name is unknown.
// 0040aed0    int32_t Key_StringToKeynum(char* str @ edi)
inline int32_t Key_StringToKeynum(const char* str) {
    ASM_CALL_RETURN(int32_t, 0x0040aed0, 0, EDI(str));
}

// Position of the tag (bone, like scr_const_j_head) of the entity model in the world. Returns 0 if the model has no such tag.
// 004cce70    int32_t CG_DObjGetWorldTagPos(int32_t tagName @ eax, void* dobj @ ecx, struct centity_t* cent, float* pos)
inline int32_t CG_DObjGetWorldTagPos(int32_t tagName, void* dobj, centity_t* cent, float* pos) {
    int32_t ret;
    ASM_CALL(RETURN(ret), 0x004cce70, 2, EAX(tagName), ECX(dobj), PUSH(cent), PUSH(pos));
    return ret;
}

// Sets the dvar to the integer (a latched dvar gets the latched value). A dvar that does not exist is created as a string
// dvar with DVAR_EXTERNAL (the ui_* dvars of the menus). Not in the Linux server.
// 00438e20    struct dvar_s* Dvar_SetIntByName(char* name, int32_t value)
inline struct dvar_s* Dvar_SetIntByName(const char* name, int value) {
    struct dvar_s* ret;
    ASM_CALL(RETURN(ret), 0x00438e20, 2, PUSH(name), PUSH(value));
    return ret;
}

// Lagometer of the cgame (cg_draw.c of Quake 3): two ring buffers of LAG_SAMPLES samples
//  - frame samples, one per rendered frame: cg.time - cg.latestSnapshotTime (CG_AddLagometerFrameInfo, inlined in CG_DrawActiveFrame)
//  - snapshot samples, one per snapshot: snap->ping and snap->snapFlags, -1 = dropped (CG_AddLagometerSnapshotInfo)
#define LAG_SAMPLES                 128
#define SNAPFLAG_RATE_DELAYED       1       // the snapshot was delayed by the rate of the client

typedef struct {
    int frameSamples[LAG_SAMPLES];
    int frameCount;
    int snapshotFlags[LAG_SAMPLES];
    int snapshotSamples[LAG_SAMPLES];
    int snapshotCount;
} lagometer_t;
static_assert(sizeof(lagometer_t) == 0x608, "sizeof(lagometer_t)");

#define lagometer                   (*((lagometer_t*)0x0166e108))

#define cg_drawLagometer            (*((dvar_t**)0x0166bb7c))           // bool
#define cg_nopredict                (*((dvar_t**)0x0166bafc))           // bool
#define cg_synchronousClients       (*((dvar_t**)0x0166bb08))           // bool, dvar g_synchronousClients of the server

// Colors of the engine (q_shared.c)
#define colorRed                    ((float*)0x0059cf68)
#define colorGreen                  ((float*)0x0059cf78)
#define colorBlue                   ((float*)0x0059cf98)
#define colorYellow                 ((float*)0x0059cfb8)

// Last valid snapshot of the client (cl.snap, clSnapshot_t), written by CL_ParseSnapshot
#define cl_snap_snapFlags           (*((int*)0x0096b66c))
#define cl_snap_serverTime          (*((int*)0x0096b670))               // server time the snapshot is valid for
#define cl_snap_messageNum          (*((int*)0x0096b674))               // sequence number of the server message
#define cl_snap_ping                (*((int*)0x0096b67c))               // time since the newest command the server got was sent, 999 = not known
#define cl_snap_ps                  (*((playerState_t*)0x0096b684))

// Handle of the render thread (r_smp_backend), NULL = none (renderThreadHandle of win_glimp.c in Quake 3)
#define renderThreadHandle          (*((HANDLE*)0x00d528e8))


// ======================================================================================================
// Server browser
// ======================================================================================================

// A server in the lists of the server browser (serverInfo_t of Quake 3), only the fields CoD2x knows are named
struct serverInfo_t {
    netaddr_s adr;                  // 0x00
    uint8_t netType;                // 0x14
    uint8_t clients;                // 0x15 players with bots
    uint8_t maxClients;             // 0x16
    char field_17[0x11];            // 0x17 flags, limits of the ping
    int16_t ping;                   // 0x28 0 or less if the server did not answer
    char hostName[32];              // 0x2a the first 31 bytes, see server_browser.cpp
    char mapName[32];               // 0x4a "mp_toujane"
    char game[24];                  // 0x6a fs_game
    char gameType[18];              // 0x82
};
static_assert(offsetof(serverInfo_t, ping) == 0x28, "serverInfo_t::ping");
static_assert(offsetof(serverInfo_t, hostName) == 0x2a, "serverInfo_t::hostName");
static_assert(offsetof(serverInfo_t, mapName) == 0x4a, "serverInfo_t::mapName");
static_assert(offsetof(serverInfo_t, gameType) == 0x82, "serverInfo_t::gameType");
static_assert(sizeof(serverInfo_t) == 0x94, "sizeof(serverInfo_t)");

#define ui_netSource                (*((dvar_t**)0x0196ffec))           // list of the server browser: 0 = local, 1 = internet, 2 = favorites
#define ui_displayServers           ((int32_t*)0x019800dc)              // servers the server browser shows: their indexes in the list
#define ui_numDisplayServers        (*((int32_t*)0x0199395c))
#define ui_serverSortKey            (*((int32_t*)0x019800c8))           // column the list is sorted by
#define ui_serverSortDir            (*((int32_t*)0x019800cc))           // 0 = ascending, 1 = descending
#define ui_currentServer            (*((int32_t*)0x019800d8))           // selected row of the list

// Returns the server with the index num from the list source (values of ui_netSource), NULL if the index or the list is
// not valid.
// 00415400    void* LAN_GetServerPtr(int32_t n @ eax, int32_t source @ ecx)
inline serverInfo_t* LAN_GetServerPtr(int32_t n, int32_t source) {
    ASM_CALL_RETURN(serverInfo_t*, 0x00415400, 0, EAX(n), ECX(source));
}

// Returns the name of the map the menus show ("mp_farmhouse" -> "Beltot, France"), or the given name if the map is not
// in the list of maps of the client.
// 00532cd0    char* UI_GetMapDisplayName(char* map)
inline const char* UI_GetMapDisplayName(const char* map) {
    ASM_CALL_RETURN(const char*, 0x00532cd0, 1, PUSH(map));
}

// Returns the name of the gametype the menus show, a reference of a localized string ("sd" -> "MPUI_SEARCH_AND_DESTROY"), or the given
// name if the gametype is not in the list of gametypes of the client.
// 00532d90    char* UI_GetGameTypeDisplayName(char* gametype @ edi)
inline const char* UI_GetGameTypeDisplayName(const char* gametype) {
    ASM_CALL_RETURN(const char*, 0x00532d90, 0, EDI(gametype));
}

// Fills the displayed list of the server browser with the known servers of ui_netSource that pass the filters:
// force 1 = clears the list and adds all servers again, 0 = adds only the new ones, at most once in a while,
// 2 = like 0 but always at once.
// 005365c0    void UI_BuildServerDisplayList(int32_t force @ eax)
inline void UI_BuildServerDisplayList(int32_t force) {
    ASM_CALL(RETURN_VOID, 0x005365c0, 0, EAX(force));
}

#endif