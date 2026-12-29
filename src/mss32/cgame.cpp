#include "cgame.h"

#include <windows.h>

#include "shared.h"
#include "chat.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_cmd.h"
#include "../shared/animation.h"
#include "../shared/game.h"



#define clientState                   (*((clientState_e*)0x00609fe0))
#define cg_thirdperson                (*((dvar_t**)0x014b5bdc))
#define cg_thirdPersonAngle           (*((dvar_t**)0x0166e024))
#define cg_thirdPersonRange           (*((dvar_t**)0x0166baa0))

dvar_t* cg_thirdPersonMode;
dvar_t* cl_hideServerIp;
bool cgame_hideServerIp = false; // cl_hideServerIp or sv_hideServerIp of the connected server, updated every frame
bool cgame_matchActive = false; // a match runs on the connected server (sv_matchActive, see match.cpp), updated every frame
static dvar_t* ui_matchActive;  // the same for the menus

int cgame_clientStateLast = -1;
static bool cgame_serverRunningLast = false;    // sv_running of the last frame (a local server)
bool cgame_demoPlayingLast = false;
int cgame_developerLast = 0;


void Cmd_Increase_Decrease() {
    const char* cmd = Cmd_Argv(0);
    
    if (Cmd_Argc() != 2) {
        Com_Printf("%s <variablename> : increase value\n", cmd);
        return;
    }

    int sign = 1;
    if (strcmp(cmd, "decrease") == 0) {
        sign = -1;
    }

    const char* dvarName = Cmd_Argv(1);
	dvar_t* dvar = Dvar_GetDvarByName(dvarName);

    if (dvar == NULL) {
        Com_Printf("%s not found\n", dvarName);
        return;
    }

    if (dvar->type == DVAR_TYPE_INT) {
        Dvar_SetInt(dvar, dvar->value.integer + sign);
    } else if (dvar->type == DVAR_TYPE_FLOAT) {
        Dvar_SetFloat(dvar, dvar->value.decimal + sign);
    } else {
        Com_Printf("%s is not an int or float\n", dvarName);
    }
}

/**
 * The text of the command echo: $(name) is replaced by the value of the dvar, bool dvars as "on" / "off", an unknown dvar
 * as "?". The ';' of a bind of the options (custom_binds.cpp) is restored.
 */
std::string cgame_getEchoText(const char* text) {
    std::string source = chat_restoreSemicolons(text);
    char out[1024];
    size_t len = 0;
    for (const char* p = source.c_str(); *p && len < sizeof(out) - 1; ) {
        const char* end = (p[0] == '$' && p[1] == '(') ? strchr(p + 2, ')') : NULL;
        if (end == NULL) {
            out[len++] = *p++;
            continue;
        }

        char name[64];
        size_t nameLen = end - (p + 2);
        if (nameLen >= sizeof(name)) nameLen = sizeof(name) - 1;
        memcpy(name, p + 2, nameLen);
        name[nameLen] = '\0';

        dvar_t* dvar = Dvar_GetDvarByName(name);
        const char* value = "";
        if (dvar == NULL)
            value = "?";
        else if (dvar->type == DVAR_TYPE_BOOL)
            value = dvar->value.boolean ? "on" : "off";
        else
            value = Dvar_ValueToString(dvar, dvar->value);

        len += snprintf(out + len, sizeof(out) - len, "%s", value);
        if (len > sizeof(out) - 1) len = sizeof(out) - 1;
        p = end + 1;
    }
    out[len] = '\0';
    return out;
}

/**
 * echo <text> - prints the text to the console and, when in game, to the game messages (only for this player), with the
 * values of the dvars (cgame_getEchoText), so a menu or bind can report a change:
 *   toggle cg_fov; echo ^3FOV is now ^1$(cg_fov)
 * The arguments are joined by one space (the tokenizer drops the original spacing).
 */
void cgame_cmdEcho() {
    char text[1024] = "";
    for (int i = 1; i < Cmd_Argc(); i++) {
        if (i > 1) strncat(text, " ", sizeof(text) - strlen(text) - 1);
        strncat(text, Cmd_Argv(i), sizeof(text) - strlen(text) - 1);
    }

    std::string out = cgame_getEchoText(text);
    Com_Printf("%s\n", out.c_str());
    if (clientState == CLIENT_STATE_ACTIVE)
        CG_GameMessage(out.c_str());
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void cgame_init() {

    // Register USERINFO cvar that is automatically appended to the client's userinfo string sent to the server
    Dvar_RegisterInt("protocol_cod2x", APP_VERSION_PROTOCOL, APP_VERSION_PROTOCOL, APP_VERSION_PROTOCOL, (enum dvarFlags_e)(DVAR_USERINFO | DVAR_ROM));
    
    // Add another mode to thirdperson
    cg_thirdPersonMode = Dvar_RegisterInt("cg_thirdPersonMode", 0, 0, 1, (enum dvarFlags_e)(DVAR_CHEAT | DVAR_CHANGEABLE_RESET));

    // Hide IP addresses for streaming - the server address on the scoreboard and IP addresses in all drawn texts
    // (console, menus, the connect command while typing), see text_hideIpAddresses in text.cpp.
    // The server can enforce the same with sv_hideServerIp while the client is connected, no matter this setting.
    cl_hideServerIp = Dvar_RegisterBool("cl_hideServerIp", false, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));

    ui_matchActive = Dvar_RegisterBool("ui_matchActive", false, (enum dvarFlags_e)0);

    Cmd_AddCommand("increase", Cmd_Increase_Decrease);
    Cmd_AddCommand("decrease", Cmd_Increase_Decrease);
    Cmd_AddCommand("echo", cgame_cmdEcho);
}


/** Called every frame on frame start. */
void cgame_frame() {

    if (clientState != cgame_clientStateLast) {
        logger_add("Client state changed from %d:%s to %d:%s", cgame_clientStateLast, get_client_state_name(cgame_clientStateLast), clientState, get_client_state_name(clientState));
        Com_DPrintf("Client state changed from %d:%s to %d:%s\n", cgame_clientStateLast, get_client_state_name(cgame_clientStateLast), clientState, get_client_state_name(clientState));
    }


    // Player disconnected from the server, reset the cvar
    // A local server (listen server) keeps its protocol while it runs: the cvar is shared, the server and its scripts read
    // it also while its own client connects (SV_SpawnServer sets it before). It is reset when the server stops.
    bool serverRunning = sv_running && sv_running->value.boolean;
    if (g_cod2x->value.integer > 0 && clientState <= CLIENT_STATE_CONNECTED && !serverRunning &&
        (clientState != cgame_clientStateLast || cgame_serverRunningLast)) {
        Dvar_SetInt(g_cod2x, 0);
        g_cod2x->modified = true;
    }
    cgame_serverRunningLast = serverRunning;
    // Player just connected to 1.3 server (g_cod2x == 0)
    // Set the cvar modified so the text is printed in the console again below
    if (g_cod2x->value.integer == 0 && clientState != cgame_clientStateLast && clientState == CLIENT_STATE_ACTIVE && cgame_clientStateLast <= CLIENT_STATE_PRIMED) {
        g_cod2x->modified = true;
    }
    // Cvar changed (by server, init or disconenct), apply the appropriate bug fixes
    if (g_cod2x->modified) {
        g_cod2x->modified = false;

        Com_Printf("---------------------------------------------------------------------------------\n");
        if (g_cod2x->value.integer == 0) {
            Com_Printf("CoD2x: Changes turned off, using legacy CoD2 1.3\n");
        } else {
            Com_Printf("CoD2x: Changes turned on, using changes according to server version 1.4.%d.x\n", g_cod2x->value.integer);          
            if (g_cod2x->value.integer != APP_VERSION_PROTOCOL)
                Com_Printf("CoD2x: ^3Server is running older version 1.4.%d.x, your version is %s\n", g_cod2x->value.integer, APP_VERSION);
        }
        Com_Printf("---------------------------------------------------------------------------------\n");

        // Fix animation time from crouch to stand since version 1.4.3.x
        animation_changeFix(g_cod2x->value.integer >= 3);

        // A name with '%' is sent again since version 1.4.7.x, as the percent sign the server takes
        chat_serverChanged();
    }


    // Demo playback state changed
    if (demo_isPlaying != cgame_demoPlayingLast) {
        dvar_t* developer = Dvar_GetDvarByName("developer");

        // Demo playback started
        if (demo_isPlaying) {
            // Enable cheats and developer mode for demo playback
            Dvar_SetBool(sv_cheats, true);
            cgame_developerLast = developer->value.integer;
            Dvar_SetInt(developer, 2);

        // Demo playback stopped
        } else {
            Dvar_SetInt(developer, cgame_developerLast);
        }
    }
    cgame_demoPlayingLast = demo_isPlaying;


    // IP addresses are hidden if the client enables cl_hideServerIp or the connected server sets sv_hideServerIp
    bool connected = clientState >= CLIENT_STATE_CONNECTED;
    cgame_hideServerIp = cl_hideServerIp->value.boolean ||
        (connected && Info_ValueForKey(CL_GetConfigString(CS_SERVERINFO), "sv_hideServerIp")[0] == '1');

    // Which settings of teammates are used (head.cpp, xray.cpp) and their page in the menu. Older servers do not send it: no match.
    cgame_matchActive = connected && Info_ValueForKey(CL_GetConfigString(CS_SERVERINFO), "sv_matchActive")[0] == '1';
    if (ui_matchActive->value.boolean != cgame_matchActive)
        Dvar_SetBool(ui_matchActive, cgame_matchActive);


    cgame_clientStateLast = clientState;
}


void CG_RegisterItems() {
    if (strlen(CL_GetConfigString(CS_ITEMS)) >= 0x108u) {
        Com_Error(ERR_DROP, "CG_RegisterItems: overflowed");
    }

    // Call the original function
    ((void(*)())0x004d5270)();
}



void CG_OffsetThirdPersonView( void ) {

    // Use the original function if not connected to cod2x server, unless the player is in the new third person mode
    if (g_cod2x->value.integer < 3 && cg_thirdPersonMode->value.integer != 1) {
        // Call the original function
        ((void(*)())0x004ce890)();
        return;
    }

	vec3_t forward, right, up;
	vec3_t view;
	vec3_t focusAngles;
	trace_t trace;
	static vec3_t mins = { -4, -4, -4 };
	static vec3_t maxs = { 4, 4, 4 };
	vec3_t focusPoint;
	float focusDist;

    cg.refdef.vieworg[2] += cg.predictedPlayerState.viewHeightCurrent;

	VectorCopy( cg.refdefViewAngles, focusAngles );

    if (cg.predictedPlayerState.pm_type > 5) {
        focusAngles[1] = cg.predictedPlayerState.stats[1];
        cg.refdefViewAngles[1] = cg.predictedPlayerState.stats[1];
    }

	if ( focusAngles[PITCH] > 45 ) {
		focusAngles[PITCH] = 45;        // don't go too far overhead
	}

	AngleVectors( focusAngles, forward, NULL, NULL );
	VectorMA( cg.refdef.vieworg, 512, forward, focusPoint );

	VectorCopy( cg.refdef.vieworg, view );
	view[2] += 8;
	cg.refdefViewAngles[PITCH] *= 0.5;
    cg.refdefViewAngles[YAW] -= cg_thirdPersonAngle->value.decimal;
        
	AngleVectors( cg.refdefViewAngles, forward, right, up );
	VectorMA( view, -cg_thirdPersonRange->value.decimal, forward, view );

    // CoD2x: New mode that rotates around head without collision
    if (cg_thirdPersonMode->value.integer == 1) {
        VectorCopy( view, cg.refdef.vieworg );
        cg.refdefViewAngles[PITCH] *= 1.2;
        return;
    }
    // CoD2x: end

	// trace a ray from the origin to the viewpoint to make sure the view isn't
	// in a solid block.  Use an 8 by 8 block to prevent the view from near clipping anything
	CG_TraceCapsule( &trace, cg.refdef.vieworg, mins, maxs, view, cg.predictedPlayerState.clientNum, 0x811 );

	if ( trace.fraction != 1.0 ) {

        vec3_t diff;   
        vec3_t endpos;
        VectorSubtract( view, cg.refdef.vieworg, diff );
        VectorMA( cg.refdef.vieworg, trace.fraction, diff, endpos );
		VectorCopy( endpos, view );

		view[2] += ( 1.0 - trace.fraction ) * 32;

		// try another trace to this position, because a tunnel may have the ceiling
		// close enogh that this is poking out
		CG_TraceCapsule( &trace, cg.refdef.vieworg, mins, maxs, view, cg.predictedPlayerState.clientNum, 0x811 );
        
        VectorSubtract( view, cg.refdef.vieworg, diff );
        VectorMA( cg.refdef.vieworg, trace.fraction, diff, endpos );
		VectorCopy( endpos, view );
	}

	VectorCopy( view, cg.refdef.vieworg );

	// select pitch to look at focus point from vieword
	VectorSubtract( focusPoint, cg.refdef.vieworg, focusPoint );
	focusDist = sqrt( focusPoint[0] * focusPoint[0] + focusPoint[1] * focusPoint[1] );
	if ( focusDist < 1 ) {
		focusDist = 1;  // should never happen
	}
    cg.refdefViewAngles[PITCH] = -180 / M_PI * atan2( focusPoint[2], focusDist );
}




/**
 * Returns "ip:port" of the server the client is connected to - drawn in the bottom right corner of the scoreboard.
 * When the client enables cl_hideServerIp or the server enables sv_hideServerIp (for example while a streamed match
 * is running), an empty string is returned so the IP address is not drawn and streams do not leak the server address.
 * The server can always hide it, the client can hide it on any server. The hostname in the bottom left corner stays visible.
 */
// 004120f0    char* CL_GetServerIPAddress()
const char* CL_GetServerIPAddress() {
    // CoD2x: Hide the server IP address if the client or the server requests it
    if (cgame_hideServerIp) {
        return "";
    }
    // CoD2x: End

    // Call the original function
    const char* ret;
    ASM_CALL(RETURN(ret), 0x004120f0);
    return ret;
}


/**
 * Console commands "demo" and "timedemo". The original disconnects from the server and reads the demo up to its gamestate
 * in this one call, so no frame sees the client disconnected: cgame_frame did not reset g_cod2x, and a demo without it
 * (vanilla, older CoD2x) was played with the protocol of the server the player had been on.
 */
// 0040c710    void cmd_demo()
static void cmd_demo() {
    // CoD2x: the protocol is 0 until the demo sets its own (CL_SystemInfoChanged). Not when the original only prints
    // its usage or refuses the demo on a listen server: the client stays where it is.
    if (Cmd_Argc() == 2 && !(sv_running && sv_running->value.boolean) && g_cod2x->value.integer != 0)
        Dvar_SetInt(g_cod2x, 0);
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040c710);
}


/**
 * The system info of the server came (connect, map change, a changed cvar): the original sets its cvars on the client, but not
 * during demo playback. So g_cod2x was 0 in a demo until the server sent it again (SV_ClientBegin, the next round start).
 */
// 004139e0    void CL_SystemInfoChanged()
static void CL_SystemInfoChanged() {
    // Call the original function
    ASM_CALL(RETURN_VOID, 0x004139e0, 0);

    // CoD2x: a demo is played with the protocol of the server it was recorded on. Not there (vanilla, older CoD2x) = stays as it is.
    if (demo_isPlaying) {
        int protocol = atoi(Info_ValueForKey(CL_GetConfigString(CS_SYSTEMINFO), "g_cod2x"));
        if (protocol > 0)
            Dvar_SetInt(g_cod2x, protocol < APP_VERSION_PROTOCOL ? protocol : APP_VERSION_PROTOCOL);
    }
    // CoD2x: End
}


/** Called before the entry point is called. Used to patch the memory. */
void cgame_patch() {

    patch_call(0x00413dc5, (unsigned int)CL_SystemInfoChanged); // CL_ParseGamestate
    patch_call(0x004016f6, (unsigned int)CL_SystemInfoChanged); // CL_ConfigstringModified
    patch_int32(0x00411442 + 1, (int32_t)&cmd_demo); // command "demo"
    patch_int32(0x00411451 + 1, (int32_t)&cmd_demo); // command "timedemo"

    patch_call(0x004cfb27, (unsigned int)CG_OffsetThirdPersonView);

    // Hook the function that returns the server address drawn at the bottom of the scoreboard,
    // so it can be hidden by the client cvar cl_hideServerIp or the serverinfo cvar sv_hideServerIp
    patch_call(0x004d9387, (unsigned int)CL_GetServerIPAddress); // 004d9387  e8648df3ff  call CL_GetServerIPAddress (inside CG_DrawScoreboard)


    // Cvar "snaps" max value change from 30 to 40
    patch_int32(0x00411067 + 1, 40); // 00411067  bb1e000000         mov     ebx, 30

    // Cvar cl_maxpackets max value change from 100 to 125
    patch_int32(0x00410c64 + 1, 125); // 00410c64  bb64000000         mov     ebx, 100


    // Make "RECORDING %s" message smaller
    patch_float(0x004147e0 + 1, 0.2f); // 004147e0  68abaaaa3e push    0.333333343


    patch_jump(0x004d0c6b, (unsigned int)CG_RegisterItems);
    patch_call(0x004bff65, (unsigned int)CG_RegisterItems); 
}