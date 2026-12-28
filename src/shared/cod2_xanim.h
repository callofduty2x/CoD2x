#ifndef COD2_XANIM_H
#define COD2_XANIM_H

#include "shared.h"
#include "assembly.h"
#include "cod2_math.h"
#include "cod2_player.h"

// Models and skeletons (xanim). Layouts are the same in the Windows exe and the Linux server (CoD2rev_Server xanim_public.h),
// checked in the Windows exe in DObjGetBoneInfo (0x00487f90), DObjDumpInfo (0x00486a10) and SV_DObjCreateSkelForBones (0x00456fc0).

#define DOBJ_MAX_SUBMODELS 8

// Incremented by SV_RunFrame and by every client packet (SV_PacketEvent) - a skeleton of a server DObj
// is valid only while DObj_s::timeStamp is equal to it
#define sv_skelTimeStamp            (*((int*)ADDR(0x00d355b0, 0x0849f630)))

// Bone of a posed skeleton, in the space of the entity (origin and angles of the entity are not applied)
struct DObjAnimMat
{
    float quat[4];      // x, y, z, w
    float trans[3];
    float transWeight;  // 2 / |quat|^2
};
static_assert(sizeof(DObjAnimMat) == 0x20, "sizeof(DObjAnimMat)");

struct DSkelPartBits_s
{
    int anim[4];
    int control[4];
    int skel[4];
};

struct DSkel_t
{
    DSkelPartBits_s partBits;
    DObjAnimMat Mat[1];     // DObj_s::numBones matrices
};
static_assert(offsetof(DSkel_t, Mat) == 0x30, "offsetof(DSkel_t, Mat)");

// Hit box of a bone, in the space of the bone - traced by DObjTraceline when radiusSquared is not 0
struct XBoneInfo
{
    float bounds[2][3]; // mins, maxs
    float offset[3];    // center of the box
    float radiusSquared;
};
static_assert(sizeof(XBoneInfo) == 0x28, "sizeof(XBoneInfo)");

struct XBoneHierarchy
{
    unsigned short* names;      // script strings, numBones items
    uint8_t parentList[1];      // for bones from numRootBones up: offset back to the parent (bone index - parent index)
};

struct XModelParts_s
{
    short numBones;
    short numRootBones;
    XBoneHierarchy* hierarchy;
    short* quats;
    float* trans;
    uint8_t* partClassification;    // hit location of each bone, 0 = same as the parent
    // DSkel_t skel follows
};
static_assert(offsetof(XModelParts_s, partClassification) == 0x10, "offsetof(XModelParts_s, partClassification)");

struct XModelLodInfo_s
{
    float dist;
    const char* filename;
    short numsurfs;
    unsigned short* surfNames;
    void* surfs;
};

struct XModel
{
    XModelParts_s* parts;
    XModelLodInfo_s lodInfo[4];
    void* collSurfs;
    int numCollSurfs;
    int contents;
    XBoneInfo* boneInfo;    // parts->numBones items
    float mins[3];
    float maxs[3];
    short numLods;
    short collLod;
    void* xskins;
    int memUsage;
    const char* name;
    char flags;
    bool bad;
};
static_assert(offsetof(XModel, boneInfo) == 0x60, "offsetof(XModel, boneInfo)");
static_assert(offsetof(XModel, name) == 0x88, "offsetof(XModel, name)");
static_assert(sizeof(XModel) == 0x90, "sizeof(XModel)");

struct DObj_s
{
    XAnimTree_s* tree;
    DSkel_t* skel;                      // valid only when timeStamp == sv_skelTimeStamp (server DObj)
    int timeStamp;
    unsigned short* animToModel;
    unsigned short duplicateParts;      // script string: 16 bytes of part bits, then pairs (bone index + 1, parent bone index + 1), 0 ends
    int locked;
    uint8_t numModels;
    uint8_t numBones;
    uint8_t ignoreCollision;            // bit per model
    XModel* models[DOBJ_MAX_SUBMODELS];
    uint8_t modelParents[DOBJ_MAX_SUBMODELS];   // bone index the model is attached to, 0xff = none
    uint8_t matOffset[DOBJ_MAX_SUBMODELS];
    float mins[3];
    float maxs[3];
};
static_assert(offsetof(DObj_s, numModels) == 0x18, "offsetof(DObj_s, numModels)");
static_assert(offsetof(DObj_s, models) == 0x1c, "offsetof(DObj_s, models)");
static_assert(sizeof(DObj_s) == 0x64, "sizeof(DObj_s)");


// Returns the DObj (models, animation tree and skeleton) of the server entity, NULL if the entity has no model.
// 004356e0    struct DObj_s* Com_GetServerDObj(int32_t handle @ eax)
inline DObj_s* Com_GetServerDObj(int handle) {
    DObj_s* ret;
    ASM_CALL(RETURN(ret), ADDR(0x004356e0, 0x08062bc4), WL(0, 1), WL(EAX, PUSH)(handle));
    return ret;
}

#endif
