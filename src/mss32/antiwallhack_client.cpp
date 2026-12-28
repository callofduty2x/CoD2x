#include "antiwallhack_client.h"

#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "drawing.h"
#include "../shared/antiwallhack.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_math.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_entity.h"
#include "../shared/cod2_player.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_server.h"


// Debug build: always allowed. Release: it shows the enemies through the walls, so only with cheats or in a demo.
#if DEBUG
#define ANTIWALLHACK_CLIENT_ALWAYS_ALLOWED  true
#define ANTIWALLHACK_CLIENT_CHEAT_FLAG      0
#else
#define ANTIWALLHACK_CLIENT_ALWAYS_ALLOWED  false
#define ANTIWALLHACK_CLIENT_CHEAT_FLAG      DVAR_CHEAT
#endif

#define ANTIWALLHACK_CLIENT_SOUNDS      6       // last places a hidden player was heard at that are drawn
#define ANTIWALLHACK_CLIENT_SOUND_TIME  300     // ms a new sound is marked

// Tag of our debug lines and texts. The engine removes only the drawings with the tag 1 (of the server, every server frame),
// ours are removed by us every client frame. 3 is the tag nothing has (antiwallhack_frame).
#define ANTIWALLHACK_CLIENT_TAG         4
#define ANTIWALLHACK_CLIENT_TAG_NONE    3

// 1 = what this client got from the server about the other players is drawn through the walls (needs developer 1, the
// renderer draws debug lines only with it):
//   green box    all the data of the player: he is where the box is, the client draws him
//   orange box   only his sounds (sv_antiWallhack of the server hides him): the box is where he was at his last sound,
//                with the time since then; the crosses and the line are the places of his sounds before
//   white cross  a sound right now
//   no box       the server sends nothing about the player
// The text on the screen counts the three groups.
static dvar_t* cg_antiWallhack_debug;

// What was received of a player
struct antiwallhackClientPlayer_t {
    bool soundOnly;                                     // the last state was the copy for sounds
    int eventSequence;                                  // of the last state
    int soundTime;                                      // com_frameTime of his last new event
    int soundCount;                                     // places in sounds[], the newest is the last one
    vec3_t sounds[ANTIWALLHACK_CLIENT_SOUNDS];
};
static antiwallhackClientPlayer_t antiwallhack_client_players[MAX_CLIENTS];
static int antiwallhack_client_counts[3];               // players with all the data, with sounds only, not sent
static bool antiwallhack_client_active;

static const vec4_t antiwallhack_client_colFull   = { 0, 1, 0, 1 };
static const vec4_t antiwallhack_client_colSound  = { 1, 0.55f, 0, 1 };
static const vec4_t antiwallhack_client_colTrail  = { 0.7f, 0.4f, 0, 1 };
static const vec4_t antiwallhack_client_colNow    = { 1, 1, 1, 1 };


/**
 * Removes the debug texts with the tag and the debug lines with the tag whose duration ran out (it is counted down by one),
 * then gives all the texts and lines that are left to the renderer.
 */
static void antiwallhack_client_flush(int tag)
{
    // 004123f0    void CL_FlushDebugData(int32_t fromServer)
    ASM_CALL(RETURN_VOID, 0x004123f0, 1, PUSH(tag));
}

/**
 * Text above a player: his name without the color codes (a debug text does not know them) and what was received.
 * The text is in the world, so it is made bigger with the distance to stay readable.
 */
static void antiwallhack_client_drawLabel(const float* place, const float* color, const char* name, const char* what)
{
    char text[128];
    int length = 0;
    for (const char* c = name; *c && length < 32; c++) {
        if (c[0] == '^' && c[1] >= '0' && c[1] <= '9') {
            c++;
            continue;
        }
        text[length++] = *c;
    }
    snprintf(text + length, sizeof(text) - length, ": %s", what);

    vec3_t label, delta;
    VectorSet(label, place[0], place[1], place[2] + 84);
    VectorSubtract(place, cg.snap->ps.origin, delta);
    float distance = VectorLength(delta);

    CL_AddDebugString(label, color, 0.4f * (distance > 200 ? distance / 200 : 1), text, ANTIWALLHACK_CLIENT_TAG);
}

/** Draws the edges of a box standing at the place: half of its width and its height. */
static void antiwallhack_client_drawBox(const float* origin, float half, float height, const float* color)
{
    vec3_t corners[8];
    for (int i = 0; i < 8; i++)
        VectorSet(corners[i], origin[0] + ((i & 1) ? half : -half), origin[1] + ((i & 2) ? half : -half), origin[2] + ((i & 4) ? height : 0));

    // 12 edges: corners that differ in one axis
    for (int i = 0; i < 8; i++)
        for (int axis = 0; axis < 3; axis++)
            if (!(i & (1 << axis)))
                CL_AddDebugLine(corners[i], corners[i | (1 << axis)], color, 1, 0, ANTIWALLHACK_CLIENT_TAG);
}

/** Called every client frame. */
void antiwallhack_client_frame()
{
    bool allowed = ANTIWALLHACK_CLIENT_ALWAYS_ALLOWED || demo_isPlaying || sv_cheats->value.boolean;
    bool wasActive = antiwallhack_client_active;
    antiwallhack_client_active = allowed && cg_antiWallhack_debug->value.integer && clientState == CLIENT_STATE_ACTIVE && cg.snap;

    // Removes the drawings of the last frame: the engine removes only the ones of the server (tag 1)
    if (wasActive || antiwallhack_client_active)
        antiwallhack_client_flush(ANTIWALLHACK_CLIENT_TAG);

    if (!antiwallhack_client_active) {
        memset(antiwallhack_client_players, 0, sizeof(antiwallhack_client_players));
        return;
    }

    memset(antiwallhack_client_counts, 0, sizeof(antiwallhack_client_counts));

    for (int clientNum = 0; clientNum < MAX_CLIENTS; clientNum++)
    {
        antiwallhackClientPlayer_t* player = &antiwallhack_client_players[clientNum];
        const centity_t* cent = &cg_entities[clientNum];
        const entityState_t* state = &cent->nextState;

        // Our own player (or the followed one) is not an entity of the snapshot
        if (clientNum == cg.snap->ps.clientNum || !clientInfo[clientNum].infoValid)
            continue;

        // Not in the snapshot, or dead
        if (!(cent->currentValid & 1) || state->eType != ET_PLAYER || (state->eFlags & EF_DEAD)) {
            if (clientInfo[clientNum].team == TEAM_AXIS || clientInfo[clientNum].team == TEAM_ALLIES)
                antiwallhack_client_counts[2]++;
            memset(player, 0, sizeof(*player));
            continue;
        }

        // The copy the server sends of a hidden player is not drawn, a real player always is
        bool soundOnly = (state->eFlags & EF_NODRAW) != 0;
        const float* place = soundOnly ? state->pos.trBase : cent->lerpOrigin;
        char text[64];

        if (!soundOnly)
        {
            antiwallhack_client_counts[0]++;
            memset(player, 0, sizeof(*player));

            float height = (state->eFlags & EF_PRONE) ? 30 : (state->eFlags & EF_CROUCHING) ? 50 : 70;
            antiwallhack_client_drawBox(place, 15, height, antiwallhack_client_colFull);
            antiwallhack_client_drawLabel(place, antiwallhack_client_colFull, clientInfo[clientNum].name, "ALL DATA");
            continue;
        }
        antiwallhack_client_counts[1]++;

        // A new copy: he made a sound (the first one is only where he got hidden)
        if (!player->soundOnly || player->eventSequence != state->eventSequence)
        {
            if (player->soundOnly)
                player->soundTime = com_frameTime;
            if (player->soundCount == ANTIWALLHACK_CLIENT_SOUNDS) {
                memmove(player->sounds[0], player->sounds[1], sizeof(vec3_t) * (ANTIWALLHACK_CLIENT_SOUNDS - 1));
                player->soundCount--;
            }
            VectorCopy(state->pos.trBase, player->sounds[player->soundCount]);
            player->soundCount++;
            player->soundOnly = true;
            player->eventSequence = state->eventSequence;
        }

        // The places of his sounds before, the oldest first
        for (int s = 0; s + 1 < player->soundCount; s++) {
            CL_AddDebugCrossPoint(player->sounds[s], 4, antiwallhack_client_colTrail, 1, 0, ANTIWALLHACK_CLIENT_TAG);
            CL_AddDebugLine(player->sounds[s], player->sounds[s + 1], antiwallhack_client_colTrail, 1, 0, ANTIWALLHACK_CLIENT_TAG);
        }

        antiwallhack_client_drawBox(place, 15, 70, antiwallhack_client_colSound);
        if (player->soundTime && com_frameTime - player->soundTime < ANTIWALLHACK_CLIENT_SOUND_TIME)
        {
            vec3_t middle;
            VectorSet(middle, place[0], place[1], place[2] + 35);
            CL_AddDebugCrossPoint(middle, 24, antiwallhack_client_colNow, 1, 0, ANTIWALLHACK_CLIENT_TAG);
        }

        if (player->soundTime)
            snprintf(text, sizeof(text), "ONLY SOUNDS, last %.1f s ago", (com_frameTime - player->soundTime) / 1000.0f);
        else
            snprintf(text, sizeof(text), "ONLY SOUNDS, none since he got hidden");
        antiwallhack_client_drawLabel(place, antiwallhack_client_colSound, clientInfo[clientNum].name, text);
    }

    // Gives the new drawings to the renderer, nothing has this tag so nothing is removed
    antiwallhack_client_flush(ANTIWALLHACK_CLIENT_TAG_NONE);
}

/** Draws one line of the text of the anti-wallhack on the screen, under the lines before it. */
static void antiwallhack_client_drawLine(const char* text, int line)
{
    UI_DrawText(text, INT_MAX, fontConsole, 8.0f, 150.0f + line * (UI_TextHeight(fontConsole, 0.2f) + 2.0f),
        HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP, 0.2f, colWhite, TEXT_STYLE_SHADOWED);
}

/**
 * Text of the anti-wallhack on the screen, called after all 2D drawing of a frame:
 *   - the cost of the test of the listen server in real time (sv_antiWallhack_debug 2, antiwallhack_hudLine)
 *   - what this client got from the server about the other players (cg_antiWallhack_debug):
 *       received players: 3 all data, 4 only sounds, 1 nothing
 */
void antiwallhack_client_draw()
{
    int line = 0;
    for (; antiwallhack_hudLine(line); line++)
        antiwallhack_client_drawLine(antiwallhack_hudLine(line), line);

    if (!antiwallhack_client_active)
        return;

    char text[128];
    snprintf(text, sizeof(text), "received players: ^2%i all data^7, ^3%i only sounds^7, %i nothing", antiwallhack_client_counts[0],
        antiwallhack_client_counts[1], antiwallhack_client_counts[2]);
    antiwallhack_client_drawLine(text, line);
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void antiwallhack_client_init()
{
    cg_antiWallhack_debug = Dvar_RegisterInt("cg_antiWallhack_debug", 0, 0, 1, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET | ANTIWALLHACK_CLIENT_CHEAT_FLAG));
}
