#include "affinity.h"

#include <windows.h>

#include "shared.h"
#include "registry.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"

/*
 * Processors and priority of the game process.
 *  - com_affinity:     which processors, AFFINITY_* (a mode the computer does not have is taken as all processors).
 *                      Up to 1.4.6.8 it was the number of processors (-1 = all, 0 = not changed), so the value saved by
 *                      those versions is set back to all processors once after the upgrade.
 *  - com_priority:     priority of the process, AFFINITY_PRIORITY_*. It replaces r_autopriority of the engine, which set
 *                      the idle priority while the window was not active (removed in window.cpp).
 * The values that give the most stable FPS on a computer are found by the command fpstune (fpstune.cpp).
 */

#define AFFINITY_CORES          512     // cores of all processor groups, the information of more does not fit
#define AFFINITY_OLD_VERSION    "1.4.6.8"   // last version with the old meaning of com_affinity

dvar_t* com_affinity = NULL;
dvar_t* com_priority = NULL;

// SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX of a processor core (not complete in older MinGW headers)
typedef struct {
    DWORD relationship;
    DWORD size;
    BYTE flags;
    BYTE efficiencyClass;       // higher = faster core (performance / efficiency cores)
    BYTE reserved[20];
    WORD groupCount;
    DWORD_PTR mask;             // logical processors of the core
    WORD group;
    WORD reserved2[3];
} affinity_core_t;

typedef BOOL (WINAPI *affinity_getLogicalProcessorInformationEx_t)(int relationship, void* buffer, PDWORD length);
typedef BOOL (WINAPI *affinity_getProcessGroupAffinity_t)(HANDLE process, PUSHORT groupCount, PUSHORT groupArray);

static const char* affinity_names[AFFINITY_COUNT] = { "all processors", "performance cores", "no hyper-threading", "perf. cores, no hyper-threading" };
static const char* affinity_priorityNames[AFFINITY_PRIORITY_COUNT] = { "normal", "above normal", "high" };
static DWORD affinity_startPriority;    // priority class the game was started with, 0 = not read yet


const char* affinity_getName(int mode)
{
    return affinity_names[mode];
}

const char* affinity_getPriorityName(int priority)
{
    // The priority the game was started with: normal, unless a launcher or the player changed it
    if (priority == AFFINITY_PRIORITY_START) {
        switch (affinity_startPriority) {
            case 0:
            case NORMAL_PRIORITY_CLASS:         return "normal";
            case IDLE_PRIORITY_CLASS:           return "low (as started)";
            case BELOW_NORMAL_PRIORITY_CLASS:   return "below normal (as started)";
            case ABOVE_NORMAL_PRIORITY_CLASS:   return "above normal (as started)";
            case HIGH_PRIORITY_CLASS:           return "high (as started)";
            default:                            return "realtime (as started)";
        }
    }
    return affinity_priorityNames[priority];
}

/** Processors of the mode (AFFINITY_*), 0 when the computer does not have such a choice (it would be the same as all processors). */
static DWORD_PTR affinity_getMask(int mode)
{
    DWORD_PTR processMask = 0, systemMask = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask) || !systemMask) {
        return 0;
    }
    if (mode == AFFINITY_ALL) {
        return systemMask;
    }

    // Available since Windows 7
    HMODULE kernel32 = GetModuleHandleA("kernel32.dll");
    affinity_getLogicalProcessorInformationEx_t getInformation = (affinity_getLogicalProcessorInformationEx_t)(void*)
        GetProcAddress(kernel32, "GetLogicalProcessorInformationEx");
    static BYTE buffer[AFFINITY_CORES * 64];
    DWORD length = sizeof(buffer);
    if (!getInformation || !getInformation(0 /* RelationProcessorCore */, buffer, &length)) {
        return 0;
    }

    // With more than 64 logical processors Windows splits them into processor groups. The masks of the process and of the
    // cores are per group: only the cores of the group of the process are used (the process is in one group, otherwise
    // SetProcessAffinityMask fails anyway).
    WORD group = 0;
    affinity_getProcessGroupAffinity_t getGroups = (affinity_getProcessGroupAffinity_t)(void*)GetProcAddress(kernel32, "GetProcessGroupAffinity");
    if (getGroups) {
        USHORT groups[4];
        USHORT groupCount = 4;
        if (!getGroups(GetCurrentProcess(), &groupCount, groups) || groupCount != 1) {
            return 0;
        }
        group = groups[0];
    }

    int maxClass = -1, minClass = 256;
    bool threads = false;       // a core has more logical processors
    for (DWORD offset = 0; offset + sizeof(affinity_core_t) <= length; ) {
        const affinity_core_t* core = (const affinity_core_t*)(buffer + offset);
        if (core->group == group) {
            if (core->efficiencyClass > maxClass) maxClass = core->efficiencyClass;
            if (core->efficiencyClass < minClass) minClass = core->efficiencyClass;
            if (core->mask & (core->mask - 1)) threads = true;
        }
        if (!core->size) break;
        offset += core->size;
    }

    bool performance = mode == AFFINITY_PERFORMANCE || mode == AFFINITY_PERFORMANCE_CORES;
    bool single = mode == AFFINITY_CORES_ONLY || mode == AFFINITY_PERFORMANCE_CORES;
    if ((performance && maxClass == minClass) || (single && !threads)) {
        return 0;
    }

    DWORD_PTR mask = 0;
    int count = 0;
    for (DWORD offset = 0; offset + sizeof(affinity_core_t) <= length; ) {
        const affinity_core_t* core = (const affinity_core_t*)(buffer + offset);
        DWORD_PTR coreMask = core->group == group ? core->mask & systemMask : 0;
        if (coreMask && (!performance || core->efficiencyClass == maxClass)) {
            mask |= single ? (coreMask & (~coreMask + 1)) : coreMask;   // the lowest processor of the core
            count++;
        }
        if (!core->size) break;
        offset += core->size;
    }

    // The game has a main and a render thread
    return count >= 2 && mask != systemMask ? mask : 0;
}

/** True when the computer has the choice of the mode (AFFINITY_*): it differs from all processors. */
bool affinity_isAvailable(int mode)
{
    return affinity_getMask(mode) != 0;
}

/** Sets the priority of the process by com_priority. */
static void affinity_applyPriority(bool print)
{
    static const DWORD classes[AFFINITY_PRIORITY_COUNT] = { 0, ABOVE_NORMAL_PRIORITY_CLASS, HIGH_PRIORITY_CLASS };

    if (!affinity_startPriority) {
        affinity_startPriority = GetPriorityClass(GetCurrentProcess());
    }

    int priority = com_priority->value.integer;
    DWORD priorityClass = classes[priority] ? classes[priority] : affinity_startPriority;
    if (priorityClass && GetPriorityClass(GetCurrentProcess()) != priorityClass) {
        if (!SetPriorityClass(GetCurrentProcess(), priorityClass)) {
            Com_Printf("CPU Priority: error setting priority: %lu\n", GetLastError());
        } else if (print) {
            Com_Printf("CPU Priority: set to %s.\n", affinity_getPriorityName(priority));
        }
    }
}

/** Sets the processors and the priority of the process by the cvars. */
void affinity_apply(bool print)
{
    int mode = com_affinity->value.integer;
    DWORD_PTR mask = affinity_getMask(mode);
    if (!mask) {
        mode = AFFINITY_ALL;
        mask = affinity_getMask(AFFINITY_ALL);
    }
    if (mask && SetProcessAffinityMask(GetCurrentProcess(), mask)) {
        if (print) Com_Printf("CPU Affinity: set to %s (mask 0x%08X).\n", affinity_names[mode], (unsigned int)mask);
    } else {
        Com_Printf("CPU Affinity: error setting affinity: %lu\n", GetLastError());
    }

    affinity_applyPriority(print);
}

/** Called every frame on frame start. */
void affinity_frame() {
    static bool firstFrame = true;

    // The config is executed after affinity_init: the value of com_affinity saved by an old version is known now
    if (firstFrame) {
        firstFrame = false;
        if (com_affinity->value.integer != AFFINITY_ALL &&
            (registry_previous_version[0] == '\0' || version_compare(registry_previous_version, AFFINITY_OLD_VERSION) <= 0)) {
            Dvar_SetInt(com_affinity, AFFINITY_ALL);
            com_affinity->modified = true;
            Com_Printf("CPU Affinity: com_affinity set to %i (%s) after the upgrade from version %s.\n", AFFINITY_ALL,
                affinity_names[AFFINITY_ALL], registry_previous_version[0] ? registry_previous_version : "unknown");
        }
    }

    // The cvars can be changed by config or in game
    if (com_affinity->modified || com_priority->modified) {
        com_affinity->modified = false;
        com_priority->modified = false;
        affinity_apply(true);
    }
}

/** Called only once on game start before common initialization. Used to initialize variables, cvars, etc. */
void affinity_init() {
    com_affinity = Dvar_RegisterInt("com_affinity", AFFINITY_ALL, 0, AFFINITY_COUNT - 1, (dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    com_priority = Dvar_RegisterInt("com_priority", AFFINITY_PRIORITY_START, 0, AFFINITY_PRIORITY_COUNT - 1, (dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));

    com_affinity->modified = false;
    com_priority->modified = false;
    affinity_apply(true);
}
