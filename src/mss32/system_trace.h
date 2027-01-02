#ifndef SYSTEM_TRACE_H
#define SYSTEM_TRACE_H

#include <windows.h>

#define SYSTEM_TRACE_NAME       32
#define SYSTEM_TRACE_TOP        5

enum {
    SYSTEM_TRACE_THREAD_MAIN,
    SYSTEM_TRACE_THREAD_RENDER,
    SYSTEM_TRACE_THREADS
};

// A program that ran on the processor of a thread of the game while the thread was ready to run
typedef struct {
    char name[SYSTEM_TRACE_NAME];
    int usec;                           // time inside late frames the thread did not run because of it
    int count;
} system_trace_program_t;

// A driver (routines that run in interrupts, nothing else runs on that processor meanwhile)
typedef struct {
    char name[SYSTEM_TRACE_NAME];
    int totalMsec;                      // on all processors, the whole recording
    int lateUsec;                       // on the processor of the main thread while it was running, inside late frames
    int longestUsec;
    int longCount;                      // routines of SYSTEM_TRACE_LONG_USEC and more
} system_trace_driver_t;

typedef struct {
    DWORD error;                        // Windows error of the start, 0 = ok
    int events;                         // events read, in thousands
    int eventsLost;                     // events Windows dropped because they were not read fast enough
    int costMsec;                       // processor time reading the events took (known after the stop)
    system_trace_program_t programs[SYSTEM_TRACE_THREADS][SYSTEM_TRACE_TOP];    // by usec, name "" = end
    int waitUsec[SYSTEM_TRACE_THREADS];         // time inside late frames the thread waited on its own (for a lock, the disk ...)
    int pageInUsec[SYSTEM_TRACE_THREADS];       // of that waiting for memory pages read from the disk
    system_trace_driver_t drivers[SYSTEM_TRACE_TOP];                            // by lateUsec, then totalMsec
} system_trace_result_t;

/** Starts the kernel trace of thread switches and interrupt routines (needs SYS_IS_ELEVATED). False when it could not be started (see error of the result). */
bool system_trace_start(DWORD mainThreadId, DWORD renderThreadId);

/** Not in DllMain when the process ends, the DLLs it needs are shut down already. */
void system_trace_stop();

/** A late frame of the main thread, times of QueryPerformanceCounter. The events of that time are counted for it. */
void system_trace_addFrame(LONGLONG start, LONGLONG end);

void system_trace_get(system_trace_result_t* result);

/** Stops a trace session left by a game that crashed or was closed while recording. */
void system_trace_init();

void system_trace_unload();

#endif
