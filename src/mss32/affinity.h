#ifndef AFFINITY_H
#define AFFINITY_H

struct dvar_s;

// Processors the game may run on (com_affinity)
enum {
    AFFINITY_ALL,
    AFFINITY_PERFORMANCE,           // without the efficiency cores
    AFFINITY_CORES_ONLY,            // one logical processor per core (no hyper-threading)
    AFFINITY_PERFORMANCE_CORES,     // both
    AFFINITY_COUNT
};

// Priority of the process (com_priority)
enum {
    AFFINITY_PRIORITY_START,        // the one the game was started with
    AFFINITY_PRIORITY_ABOVE_NORMAL,
    AFFINITY_PRIORITY_HIGH,
    AFFINITY_PRIORITY_COUNT
};

extern struct dvar_s* com_affinity;
extern struct dvar_s* com_priority;

const char* affinity_getName(int mode);
const char* affinity_getPriorityName(int priority);
bool affinity_isAvailable(int mode);
void affinity_apply(bool print);
void affinity_frame();
void affinity_init();

#endif
