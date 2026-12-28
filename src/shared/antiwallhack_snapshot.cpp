#include "antiwallhack.h"

#include <string.h>

#include "shared.h"
#include "antiwallhack_internal.h"
#include "cod2_entity.h"
#include "cod2_player.h"
#include "cod2_server.h"


// What a client has of another player, [client that gets the snapshots][player] (antiwallhack_filterSnapshot)
struct antiwallhackSent_t {
    bool frozen;                // the last snapshot had the frozen copy of the player, not his entity
    bool revealed;              // this snapshot has his entity again after the copy
    bool flip;                  // the teleport bit of his entity is sent flipped
    int snapshot;               // number of the last snapshot of the client the player was in (antiwallhack_snapshotNum)
    entityState_t state;        // the frozen copy
};
static antiwallhackSent_t antiwallhack_sent[MAX_CLIENTS][MAX_CLIENTS];
static int antiwallhack_snapshotNum[MAX_CLIENTS];   // by client: snapshots built for him, the number of the one being built

// The snapshot that is being built
static int antiwallhack_snapshotClient = -1;    // client that gets it, -1 = none
static int antiwallhack_snapshotFirst;          // index of its first entity state in svs_snapshotEntities
static struct { int index; int num; } antiwallhack_snapshotPatches[MAX_CLIENTS];   // players whose state is changed: place in the snapshot, client number
static int antiwallhack_snapshotPatchCount;


/** Another map is loaded: no client has anything of the last one. */
void antiwallhack_snapshotReset()
{
    memset(antiwallhack_sent, 0, sizeof(antiwallhack_sent));
}

/**
 * The snapshot of a client is about to be built (SV_BuildClientSnapshot). clientNum is the client that gets it.
 */
void antiwallhack_snapshotBegin(int clientNum)
{
    antiwallhack_snapshotClient = clientNum;
    antiwallhack_snapshotPatchCount = 0;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS)
        return;

    antiwallhack_snapshotNum[clientNum]++;

    // A client that is not in the game yet (or a new one in the slot) has got nothing from this server
    if (svs_clients[clientNum].state != CS_ACTIVE)
        memset(antiwallhack_sent[clientNum], 0, sizeof(antiwallhack_sent[clientNum]));
}

/**
 * Hides the players the client can not see in his snapshot (sv_antiWallhack 1), so a wallhack has nothing to draw.
 * eNums is the list SV_AddEntitiesVisibleFromPoint made for the snapshot: its count, then the entity numbers.
 * viewerNum is the player whose eyes the client looks through (himself, or the player a spectator follows).
 *
 * A hidden player is not taken out of the snapshot: his sounds (steps, shots, reloads) are events of his entity, and
 * the client plays them only for an entity it has (and not for one that has just come back). The client gets a copy of
 * his entity instead, frozen at the place of his last sound (antiwallhackSent_t):
 *   - the copy is made when he gets hidden, and again every time he has a new event - that is all a wallhack reads from
 *     it: where he was when he last made a sound, which the sound itself tells every player
 *   - it has only his place, his events and his weapon: no angles, stance, lean, animations, health or weapons
 *   - not drawn (EF_NODRAW), not solid (the client would predict a collision with it), not moving (TR_STATIONARY)
 * When he is seen again the client gets his real entity with the teleport bit flipped, so it does not draw him for a
 * moment at the place of the copy. The client plays no events of an entity in that snapshot, so his new events are
 * given one snapshot later (the copy of the snapshot has the event number the client knows).
 *
 * Only the pairs the engine is about to send are tested, when it sends them: nothing is computed for a player the map
 * visibility of the engine left out already, for a client that gets no snapshot in this frame, or for a viewer who is
 * dead or a spectator (he gets everybody). A killcam is not built here (archived snapshots), it shows everybody.
 *
 * The entity states are copied to the snapshot after this function, so what has to be changed in them is only noted
 * here and done by antiwallhack_snapshotEnd.
 */
void antiwallhack_filterSnapshot(int viewerNum, int* eNums)
{
    int clientNum = antiwallhack_snapshotClient;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS || viewerNum < 0 || viewerNum >= MAX_CLIENTS)
        return;

    bool enabled = antiwallhack_isEnabled();
    if (enabled && antiwallhack_playerFrame[viewerNum] != antiwallhack_frameNum)
        antiwallhack_updatePlayer(viewerNum);
    bool viewerValid = enabled && antiwallhack_players[viewerNum].valid;

    antiwallhack_snapshotFirst = svs_nextSnapshotEntities;

    for (int i = 0; i < eNums[0]; i++)
    {
        int num = eNums[1 + i];
        if (num < 0 || num >= MAX_CLIENTS || num == viewerNum)
            continue;

        antiwallhackSent_t* sent = &antiwallhack_sent[clientNum][num];
        const entityState_t* real = &g_entities[num].s;

        // He was not in the last snapshot of the client (he left the game and came back, a killcam was shown): the
        // client dropped his entity and the copy with it, and gets him as a new entity
        if (sent->snapshot != antiwallhack_snapshotNum[clientNum] - 1)
            sent->frozen = false;
        sent->snapshot = antiwallhack_snapshotNum[clientNum];

        bool visible = true;
        if (viewerValid)
        {
            if (antiwallhack_playerFrame[num] != antiwallhack_frameNum)
                antiwallhack_updatePlayer(num);
            if (antiwallhack_players[num].valid)
                visible = antiwallhack_pairFrame[viewerNum][num] == antiwallhack_frameNum
                    ? antiwallhack_visible[viewerNum][num] : antiwallhack_testPair(viewerNum, num, NULL);
        }

        sent->revealed = false;
        if (!visible)
        {
            // The copy: when he gets hidden, and at every new event of his
            if (!sent->frozen || real->eventSequence != sent->state.eventSequence)
            {
                // Only what the client needs to play his sounds: where he is, the events, and his weapon (the sounds of a
                // weapon are picked by it). His angles, stance, lean, animations, health and weapons are not in the copy.
                entityState_t* copy = &sent->state;
                memset(copy, 0, sizeof(*copy));
                copy->number = real->number;
                copy->eType = real->eType;
                copy->clientNum = real->clientNum;
                copy->eFlags = ((real->eFlags & EF_TELEPORT_BIT) | EF_NODRAW) ^ (sent->flip ? EF_TELEPORT_BIT : 0);
                copy->pos.trType = TR_STATIONARY;
                VectorCopy(real->pos.trBase, copy->pos.trBase);
                copy->apos.trType = TR_STATIONARY;
                copy->otherEntityNum = ENTITYNUM_NONE;
                copy->attackerEntityNum = ENTITYNUM_NONE;
                copy->groundEntityNum = ENTITYNUM_NONE;
                copy->eventSequence = real->eventSequence;
                memcpy(copy->events, real->events, sizeof(copy->events));
                memcpy(copy->eventParms, real->eventParms, sizeof(copy->eventParms));
                copy->weapon = real->weapon;
                sent->frozen = true;
            }
            antiwallhack_debugCountSnapshot(clientNum, true);
        }
        else
        {
            if (sent->frozen) {
                sent->frozen = false;
                sent->revealed = true;
                sent->flip = !sent->flip;
            }
            if (viewerValid)
                antiwallhack_debugCountSnapshot(clientNum, false);
        }

        if ((sent->frozen || sent->revealed || sent->flip) && antiwallhack_snapshotPatchCount < MAX_CLIENTS) {
            antiwallhack_snapshotPatches[antiwallhack_snapshotPatchCount].index = i;
            antiwallhack_snapshotPatches[antiwallhack_snapshotPatchCount].num = num;
            antiwallhack_snapshotPatchCount++;
        }
    }
}

/**
 * The snapshot of the client is built: the entity states of the players noted by antiwallhack_filterSnapshot are
 * changed in it (they are copies made for this client only).
 */
void antiwallhack_snapshotEnd()
{
    int clientNum = antiwallhack_snapshotClient;
    antiwallhack_snapshotClient = -1;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS || svs_numSnapshotEntities <= 0)
        return;

    for (int p = 0; p < antiwallhack_snapshotPatchCount; p++)
    {
        int num = antiwallhack_snapshotPatches[p].num;
        antiwallhackSent_t* sent = &antiwallhack_sent[clientNum][num];
        entityState_t* state = &svs_snapshotEntities[(antiwallhack_snapshotFirst + antiwallhack_snapshotPatches[p].index) % svs_numSnapshotEntities];
        if (state->number != num)
            continue;

        if (sent->frozen) {
            *state = sent->state;
            continue;
        }
        if (sent->flip)
            state->eFlags ^= EF_TELEPORT_BIT;
        if (sent->revealed)
            state->eventSequence = sent->state.eventSequence;
    }
    antiwallhack_snapshotPatchCount = 0;
}
