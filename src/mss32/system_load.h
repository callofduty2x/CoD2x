#ifndef SYSTEM_LOAD_H
#define SYSTEM_LOAD_H

#define SYSTEM_LOAD_NAME    32

// Load of the computer in a time window, measured by the thread of system_load.cpp
typedef struct {
    int id;                             // id of the request (system_load_request), 0 = the regular measurement
    int windowMsec;                     // length of the window
    int cores;                          // logical processors the game may run on
    int selfHardFaults;                 // pages the game had to read from the disk (swapped out memory, mapped files)
    int othersMsec;                     // processor time of all other programs together
    char cpuName[SYSTEM_LOAD_NAME];     // other program with the most processor time (all its processes together), "" = none
    int cpuMsec;                        // its processor time
    char gpuName[SYSTEM_LOAD_NAME];     // other program with the highest 3D load of the graphics card, "" = none (older than Windows 10)
    int gpuPercent;                     // its load
} system_load_t;

/** Keeps the measuring running, it stops alone some seconds after the last call. Called every frame it is needed. */
void system_load_keepAlive();

/** Asks for the load of the last msec milliseconds (measured at once by the thread). Returns the id of the request. */
int system_load_request(int msec);

/** Gets the result of the request, id 0 = the regular measurement of the last second. False when it is not ready. */
bool system_load_get(int id, system_load_t* load);


#define SYSTEM_LOAD_SUSPECTS    6
#define SYSTEM_LOAD_STARTED     4

// Something measured in every interval of a recording, compared with the frame time the game lost in the same interval
typedef struct {
    char name[SYSTEM_LOAD_NAME];        // program
    float correlation;                  // of its use with the lost time: 0 = nothing in common, 1 = the same course
    int lostPercent;                    // part of the lost time that was lost while it was active
    int timePercent;                    // part of the time it was active
    float average;                      // average use (programs: processors, 1.0 = one processor all the time)
} system_load_suspect_t;

// Result of a recording (system_load_recordStart)
typedef struct {
    int intervals;                      // intervals measured
    int periodMsec;                     // length of an interval
    int costUsec;                       // processor time one measurement takes (on the measuring thread)
    int costListUsec;                   // of that the list of the processes from Windows
    int suspectCount;
    system_load_suspect_t suspects[SYSTEM_LOAD_SUSPECTS];   // programs, highest correlation first
    int cores;                          // logical processors of the computer
    system_load_suspect_t interrupts;   // interrupt routines of the drivers, average: processors
    system_load_suspect_t pageFaults;   // memory pages of the game read from the disk, average: pages per second
    system_load_suspect_t fileReads;    // files read by the game, average: KB per second
    int hardFaults;                     // pages in total
    int foregroundPercent;              // part of the time a window of another program was in front
    char foregroundName[SYSTEM_LOAD_NAME];
    char startedName[SYSTEM_LOAD_STARTED][SYSTEM_LOAD_NAME];    // programs started while recording, most often first
    int startedCount[SYSTEM_LOAD_STARTED];
} system_load_record_t;

/** Starts a recording: the load is measured in short intervals and compared with the lost time (system_load_recordAddLost). */
void system_load_recordStart();

void system_load_recordStop();

/** Frame time the game lost right now, in microseconds. Called by the main thread for every late frame. */
void system_load_recordAddLost(int usec);

/** Result of the running or the last recording, renewed about once a second. False when there is none yet. */
bool system_load_recordGet(system_load_record_t* record);

void system_load_unload();

#endif
