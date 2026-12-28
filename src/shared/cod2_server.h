#ifndef COD2_SERVER_H
#define COD2_SERVER_H

#include "shared.h"
#include "assembly.h"
#include "cod2_shared.h"
#include "cod2_dvars.h"
#include "cod2_player.h"
#include "cod2_net.h"

#define MAX_CHALLENGES 1024
#define MAX_CLIENTS 64

#define svs_authorizeAddress 					(*((netaddr_s*)(ADDR(0x00d52770, 0x084400f0))))
#define svs_challenges 							(*((challenge_t (*)[MAX_CHALLENGES])(ADDR(0x00d3575c, 0x084230dc))))
#define svs_time 								(*((int*)(ADDR(0x00d35704, 0x08423084))))
#define svs_nextHeartbeatTime 					(*((int*)(ADDR(0x00d35754, 0x084230d4))))
#define svs_nextStatusResponseTime 				(*((int*)(ADDR(0x00d35758, 0x084230d8))))
#define svs_clients                             (*(client_t (*)[MAX_CLIENTS])(*(void**)(ADDR(0x00d3570c, 0x0842308c))))



typedef struct
{
	netaddr_s adr;
	int challenge;
	int time;
	int pingTime;
	int firstTime;
	int firstPing;
	int connected;
	int guid;
	char PBguid[33];
	char clientPBguid[33];
} challenge_t;
static_assert(sizeof(challenge_t) == 0x74, "sizeof(challenge_t)");



typedef struct
{
	playerState_t ps;
	int	num_entities;
	int	num_clients;
	int	first_entity;
	int	first_client;
	int messageSent;
	int messageAcked;
	int	messageSize;
} clientSnapshot_t;

typedef enum
{
	CS_FREE,
	CS_ZOMBIE,
	CS_CONNECTED, // SV_DirectConnect successfully called
	CS_PRIMED,
	CS_ACTIVE
} clientState_t;


typedef struct client_s
{
    clientState_t state;
    int sendAsActive;
    char const* dropReason;
    char userinfo[0x400];
    byte reliableCommandInfo[0x408][0x80];
    int reliableSequence;
    int reliableAcknowledge;
    int reliableSent;
    int messageAcknowledge;
    int gamestateMessageNum;
    int challenge;
    usercmd_t lastUsercmd;
    int lastClientCommand;
    char lastClientCommandString[0x400];
    gentity_t* gentity;
    char name[0x20];
    char downloadName[0x40];
    int download;
    int downloadSize;
    int downloadCount;
    int downloadClientBlock;
    int downloadCurrentBlock;
    int downloadXmitBlock;
    uint8_t* downloadBlocks[0x8];
    int downloadBlockSize[0x8];
    int downloadEOF;
    int downloadSendTime;
    char downloadURL[0x100];
    int wwwOk;
    int downloadingWWW;
    int clientDownloadingWWW;
    int wwwFallback;
    int deltaMessage;
    int nextReliableTime;
    int lastPacketTime;
    int lastConnectTime;
    int nextSnapshotTime;
    int rateDelayed;
    int timeoutCount;
    clientSnapshot_t frames[0x20];
    int ping;
    int rate;
    int snapshotMsec;
    int pureAuthentic;
    netchan_t netchan;
    byte netProfiling[0x38000];
    int guid;
    uint16_t scriptId;
    int bIsTestClient;
    int serverId;
    byte voicePackets[261][0x28];
    int voicePacketCount;
    bool muteList[0x40];
    bool sendVoice;
    char PBguid[0x21];
    char clientPBguid[0x21];
} client_t;
static_assert((sizeof(client_t) == 0xb1064));



// Brush contents (trace_t::contents, trace contentmask)
#define CONTENTS_SOLID		0x1
#define CONTENTS_GLASS		0x10
#define CONTENTS_WATER		0x20
#define CONTENTS_SKY		0x800
#define CONTENTS_CLIPSHOT	0x2000
#define CONTENTS_UNKNOWN	0x800000
#define CONTENTS_BODY		0x2000000	// players
#define MASK_SHOT			(CONTENTS_SOLID | CONTENTS_GLASS | CONTENTS_WATER | CONTENTS_SKY | CONTENTS_CLIPSHOT | CONTENTS_UNKNOWN | CONTENTS_BODY) // 0x2802831, what bullets hit

// Surface flags (trace_t::surfaceFlags)
#define SURF_SKY			0x4
#define SURF_TYPEINDEX(x)	(((x) >> 20) & 0x1f)	// surface type, index to surfaceTypes / SURF_TYPE_*

// Surface types (material names of the bullet impact effects)
enum surfaceType_e
{
	SURF_TYPE_NONE,
	SURF_TYPE_BARK,
	SURF_TYPE_BRICK,
	SURF_TYPE_CARPET,
	SURF_TYPE_CLOTH,
	SURF_TYPE_CONCRETE,
	SURF_TYPE_DIRT,
	SURF_TYPE_FLESH,
	SURF_TYPE_FOLIAGE,
	SURF_TYPE_GLASS,
	SURF_TYPE_GRASS,
	SURF_TYPE_GRAVEL,
	SURF_TYPE_ICE,
	SURF_TYPE_METAL,
	SURF_TYPE_MUD,
	SURF_TYPE_PAPER,
	SURF_TYPE_PLASTER,
	SURF_TYPE_ROCK,
	SURF_TYPE_SAND,
	SURF_TYPE_SNOW,
	SURF_TYPE_WATER,
	SURF_TYPE_WOOD,
	SURF_TYPE_ASPHALT,
	SURF_TYPECOUNT
};

// Traces a line (mins = maxs = origin) or a box from start to end against the world, static models (staticmodels = 1)
// and linked entities except passEntityNum. Only brushes / entities with contents in contentmask are hit.
// locational = 1 traces players against their hitboxes (sets partGroup), priorityMap picks the part that wins when more are hit.
// results->entityNum is ENTITYNUM_WORLD when the world or a static model is hit, ENTITYNUM_NONE when nothing is hit.
// A trace that starts inside a brush does not hit that brush - only startsolid is set (+ allsolid and fraction 0 when it also ends inside).
// 00461910    void SV_Trace(struct trace_t* results @ esi, float const* start @ ebx, float const* mins, float const* maxs, float const* end @ edi, int32_t passEntityNum, int32_t contentmask, int32_t locational, uint8_t* priorityMap, int32_t staticmodels)
inline void SV_Trace(trace_t* results, const float* start, const float* mins, const float* maxs, const float* end, int passEntityNum, int contentmask, int locational, unsigned char* priorityMap, int staticmodels) {
    WL(
        ASM_CALL(RETURN_VOID, 0x00461910, 7, ESI(results), EBX(start), PUSH(mins), PUSH(maxs), EDI(end), PUSH(passEntityNum), PUSH(contentmask), PUSH(locational), PUSH(priorityMap), PUSH(staticmodels)),
        ASM_CALL(RETURN_VOID, 0x0809d884, 10, PUSH(results), PUSH(start), PUSH(mins), PUSH(maxs), PUSH(end), PUSH(passEntityNum), PUSH(contentmask), PUSH(locational), PUSH(priorityMap), PUSH(staticmodels))
    )
}

#define SV_CMD_CAN_IGNORE 0
#define SV_CMD_RELIABLE 1

/** Sends a command string to a client. If clientNum is -1, then the command is sent to everybody */
inline void SV_GameSendServerCommand( int clientNum, int svscmd_type, const char *text ) {
    WL(
        ASM_CALL(RETURN_VOID, 0x004567b0, 0, EAX(clientNum), EDX(svscmd_type), ECX(text)),
        ASM_CALL(RETURN_VOID, 0x080917aa, 3, PUSH(clientNum), PUSH(svscmd_type), PUSH(text))
    )
};

// Set cvar on client side
inline void SV_SetClientCvar(int clientNum, const char *cvarName, const char *cvarValue) {
    SV_GameSendServerCommand(clientNum, SV_CMD_RELIABLE, va("%c %s \"%s\"", 118, cvarName, cvarValue));
}


// Get user info
inline void SV_GetUserInfo(int index, char *buffer, int bufferSize) {
    WL(
        ASM_CALL(RETURN_VOID, 0x004580b0, 0, EAX(index), EBX(buffer), EDI(bufferSize)),
        ASM_CALL(RETURN_VOID, 0x08092C04, 3, PUSH(index), PUSH(buffer), PUSH(bufferSize))
    )
}

// Kick player from the server, returns guid
inline int SV_KickClient(void* client) {
    const char* playerName = NULL;
    int playerNameLen = 0;
    int result;
    WL(
        ASM_CALL(RETURN(result), 0x004521b0, 0, EDI(client), EAX(playerName), EBX(playerNameLen)),
        ASM_CALL(RETURN(result), 0x0808C316, 3, PUSH(client), PUSH(playerName), PUSH(playerNameLen))
    );
    return result;
}

// Kick player from the server with message
inline void SV_DropClient(client_t* client, char const* reason) {
    WL(
        ASM_CALL(RETURN_VOID, 0x00454750, 1, EAX(client), PUSH(reason)),
        ASM_CALL(RETURN_VOID, 0x0808f02e, 2, PUSH(client), PUSH(reason))
    );
}

// Throws away the bones of all models the server has calculated and gives it its empty memory for new ones. The game does it before every
// server frame (inlined in the Windows build).
// 00456e50    int32_t SV_ResetSkeletonCache()
inline void SV_ResetSkeletonCache() {
    ASM_CALL(RETURN_VOID, ADDR(0x00456e50, 0x08091edc), 0);
}

#define MAX_CONFIGSTRINGS 2048
#define sv_configstrings (*((char* (*)[MAX_CONFIGSTRINGS])(ADDR(0x00cd6598, 0x08440618))))

// The configstring of the index, "" when it is not set (inlined in the Windows build)
// 08092a1c    char* SV_GetConfigstring(int32_t index)
inline const char* SV_GetConfigstring(int index) {
    const char* string = sv_configstrings[index];
    return string ? string : "";
}

// Sets the configstring of the index and sends the change to the clients (when it is different and the server runs)
// 00457ce0    void SV_SetConfigstring(int32_t index, char const* val)
inline void SV_SetConfigstring(int index, const char* val) {
    ASM_CALL(RETURN_VOID, ADDR(0x00457ce0, 0x08092780), 2, PUSH(index), PUSH(val));
}

// Returns 1 if the map exists on the server
inline int SV_MapExists(const char* mapName)
{
    int ret;
    WL(
        ASM_CALL(RETURN(ret), 0x00457870, 0, ECX(mapName)),
        ASM_CALL(RETURN(ret), 0x08092302, 1, PUSH(mapName))
    );
    return ret;
}


// Entity states of the snapshots of all clients, a ring: SV_BuildClientSnapshot copies the entities of a snapshot to
// svs_snapshotEntities[svs_nextSnapshotEntities++ % svs_numSnapshotEntities], the snapshot keeps the index of its first one.
struct entityState_s;
#define svs_numSnapshotEntities     (*((int*)ADDR(0x00d35710, 0x08423090)))
#define svs_nextSnapshotEntities    (*((int*)ADDR(0x00d35718, 0x08423098)))
#define svs_snapshotEntities        (*((struct entityState_s**)ADDR(0x00d35720, 0x084230a0)))

// Collision map of the loaded map (cm): the fields of the visibility between the parts of the map (PVS).
// A cluster is a group of leafs of the BSP tree, the map file says for every cluster which clusters can be seen from it.
#define cm_leafs            (*((char**)ADDR(0x00b01428, 0x08188de8)))       // cLeaf_t, 0x2c bytes each, int16 cluster at 0x28
#define cm_numClusters      (*((int*)ADDR(0x00b01484, 0x08188e44)))
#define cm_clusterBytes     (*((int*)ADDR(0x00b01488, 0x08188e48)))         // bytes of the visibility of one cluster
#define cm_visibility       (*((uint8_t**)ADDR(0x00b0148c, 0x08188e4c)))    // cm_clusterBytes for every cluster, a bit per cluster
#define cm_vised            (*((int*)ADDR(0x00b01490, 0x08188e50)))         // 0 = the map has no visibility, everything is seen

// Traces a line (mins = maxs = origin) or a box from start to end against the brushes of the map only (model 0), no
// entities and no static models: the first part of SV_Trace. results->fraction is 1 when nothing is hit; entityNum is not set.
// 0041d6b0    void CM_BoxTrace(struct trace_t* results, float const* start, float const* end, float const* mins, float const* maxs, int32_t model, int32_t brushmask)
inline void CM_BoxTrace(trace_t* results, const float* start, const float* end, const float* mins, const float* maxs, int model, int brushmask) {
    ASM_CALL(RETURN_VOID, ADDR(0x0041d6b0, 0x0805b894), 7, PUSH(results), PUSH(start), PUSH(end), PUSH(mins), PUSH(maxs), PUSH(model), PUSH(brushmask));
}

// Material of the collision map. The structs of the collision map are not in the Binary Ninja database yet, the names
// are the ones of CoD4 (dmaterial_t, cbrushside_t, cbrush_t).
struct dmaterial_t {
    char material[64];
    int surfaceFlags;
    int contentFlags;
};
static_assert(sizeof(dmaterial_t) == 0x48);

// Side of a brush that is not one of the 6 sides of its box
struct cbrushside_t {
    void* plane;
    int materialNum;            // index to cm_materials
};
static_assert(sizeof(cbrushside_t) == 0x8);

// Brush of the collision map: a box (mins, maxs) cut by its sides
struct cbrush_t {
    float mins[3];
    int contents;
    float maxs[3];
    int numsides;
    cbrushside_t* sides;
    int16_t axialMaterialNum[6];    // index to cm_materials for the 6 sides of the box
};
static_assert(sizeof(cbrush_t) == 0x30);
static_assert(offsetof(cbrush_t, numsides) == 0x1c);
static_assert(offsetof(cbrush_t, axialMaterialNum) == 0x24);

// Collision data of the map (clipMap_t), for what CM_BoxSightTrace returns
#define cm_materials        (*((dmaterial_t**)ADDR(0x00b01410, 0x08188dd0)))
#define cm_aabbTrees        (*((uint8_t**)ADDR(0x00b01470, 0x08188e30)))    // collision trees of patches and terrain, 0x20 each: material index @0x18
#define cm_numBrushes       (*((int*)ADDR(0x00b0147c, 0x08188e3c)))
#define cm_brushes          (*((cbrush_t**)ADDR(0x00b01480, 0x08188e40)))

// Is the line (mins = maxs = origin) or box from start to end blocked by the map (model 0)? Returns 0 when it is free,
// else a number of what blocks it: brush index + 1, or the number of brushes + index of the patch / terrain collision tree + 1.
// Unlike CM_BoxTrace it stops at the first thing found (not the nearest) and fills no trace_t: no fraction, no surface flags.
// oldHitNum is the number returned for this line last time (0 = none): when it is a brush, that brush is tested first and
// its number returned at once if it still blocks, without walking the tree.
// 0041e7f0    int32_t CM_BoxSightTrace(int32_t oldHitNum, float const* start, float const* end, float const* mins, float const* maxs, int32_t model, int32_t brushmask)
inline int CM_BoxSightTrace(int oldHitNum, const float* start, const float* end, const float* mins, const float* maxs, int model, int brushmask) {
    int ret;
    ASM_CALL(RETURN(ret), ADDR(0x0041e7f0, 0x0805cefe), 7, PUSH(oldHitNum), PUSH(start), PUSH(end), PUSH(mins), PUSH(maxs), PUSH(model), PUSH(brushmask));
    return ret;
}

// Leaf of the BSP tree the point is in, searched from the node num down (0 = the whole map).
// 0041b250    int32_t CM_PointLeafnum_r(int32_t num @ ecx, float const* p @ edi)
inline int CM_PointLeafnum_r(const float* p, int num) {
    int ret;
    ASM_CALL(RETURN(ret), ADDR(0x0041b250, 0x08058b90), WL(0, 2), WL(EDI, PUSH)(p), WL(ECX, PUSH)(num));
    return ret;
}

// Cluster of the leaf, -1 for a leaf inside a solid or outside of the map (CM_LeafCluster, inlined in the Windows build).
inline int CM_LeafCluster(int leafnum) {
    return *(int16_t*)(cm_leafs + leafnum * 0x2c + 0x28);
}

// Visibility of the cluster: bit c is set when the cluster c can be seen from it. A map without visibility has all
// bits set (CM_ClusterPVS, inlined in the Windows build).
inline uint8_t* CM_ClusterPVS(int cluster) {
    if (cluster < 0 || cluster >= cm_numClusters || !cm_vised)
        return cm_visibility;
    return cm_visibility + cluster * cm_clusterBytes;
}
#endif