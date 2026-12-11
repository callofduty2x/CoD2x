#include "frame_limiter.h"

#include <windows.h>

#include "shared.h"
#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"

/*
 * FPS limiter of Com_Frame (com_frameSleepType).
 *
 * The game waits for the next frame in a loop: Com_EventLoop() gives the time (Sys_Milliseconds = timeGetTime -
 * sys_timeBase), and while less than 1000 / com_maxfps ms have passed since the last frame, it calls Sleep(0). Two
 * things make the frames uneven:
 *  - timeGetTime moves only on the clock interrupt of Windows (timer resolution, 0.5 - 1 ms), so the ms the frame
 *    waits for is seen up to one interrupt late
 *  - Sleep(0) gives the processor to any other thread that waits, which may run for a whole time slice
 *
 * CoD2x can replace both:
 *  - the clock: timeGetTime of the game (its import, used by Sys_Milliseconds and its ~40 inlined copies) returns a
 *    clock made from QueryPerformanceCounter, so a new ms is seen at once. It starts at the value timeGetTime had, so
 *    the time continues without a jump; when it is turned off, timeGetTime is held until it reaches the last value.
 *  - the wait: Sleep(0) of the loop waits for the next ms without giving the processor away (SPIN), or first sleeps on
 *    a high resolution waitable timer (Windows 10 1803+) until shortly before the frame is due (SLEEP).
 * With FRAME_LIMITER_GAME the game runs exactly as before (Sleep(0), timeGetTime).
 *
 * In every mode the time the frame waited in the loop is measured (frame_limiter_takeWaitMsec): the loop is a busy loop,
 * so for the lagometer it would look like processor work of the game. The moment the loop lets the frame go is the start
 * of the frame (frame_limiter_getFrameStart): the frame time at that point is the time the FPS limit holds, before the
 * frame of the own server (SV_Frame on a listen server, every 50 ms) and the drawing add their own changes.
 */

dvar_t* com_frameSleepType = NULL;

#define FRAME_LIMITER_IAT_TIMEGETTIME   0x00593344  // import of timeGetTime in CoD2MP_s.exe
#define FRAME_LIMITER_LOAD_SLEEP        0x00434fe6  // Com_Frame: mov ebp, [Sleep] - ebp is called as Sleep(0) in the limiter loop
#define FRAME_LIMITER_CALL_CBUF_EXECUTE 0x0043501a  // Com_Frame: call Cbuf_Execute, the first call after the limiter loop
#define FRAME_LIMITER_CBUF_EXECUTE      0x00420c20
#define FRAME_LIMITER_SLEEP_MARGIN_MS   0.3         // SLEEP: wakes up this long before the frame is due, then waits like SPIN
#define FRAME_LIMITER_SLEEP_MIN_MS      0.5         // SLEEP: shorter waits are not slept

// Not defined in older MinGW headers
#define FRAME_LIMITER_CREATE_WAITABLE_TIMER_HIGH_RESOLUTION     0x2

typedef DWORD (WINAPI *timeGetTime_t)(void);
typedef HANDLE (WINAPI *CreateWaitableTimerExW_t)(LPSECURITY_ATTRIBUTES lpTimerAttributes, LPCWSTR lpTimerName, DWORD dwFlags, DWORD dwDesiredAccess);


static timeGetTime_t frame_limiter_timeGetTimeOriginal = NULL;  // NULL = not patched
static uint8_t frame_limiter_loadSleepOriginal[6];
static int frame_limiter_mode = FRAME_LIMITER_GAME;             // the mode in use
static bool frame_limiter_firstFrame = true;
static HANDLE frame_limiter_timer = NULL;                       // high resolution waitable timer, NULL = not supported

// The precise clock: frame_limiter_msBase at frame_limiter_ticksBase, the time is read also by other threads of the game
static LONGLONG frame_limiter_frequency;
static LONGLONG frame_limiter_ticksBase;
static DWORD frame_limiter_msBase;
static volatile bool frame_limiter_precise = false;
static volatile DWORD frame_limiter_holdMs;                     // after the precise clock: the last value it gave
static volatile bool frame_limiter_hold = false;                // ... timeGetTime is held until it reaches it

// The wait of the frame in the limiter loop: start of the first Sleep of the frame (0 = none yet) and end of the last one
static LONGLONG frame_limiter_waitFirst = 0;
static LONGLONG frame_limiter_waitLast = 0;
static LONGLONG frame_limiter_frameStart = 0;                   // QPC when the limiter loop let the frame go, 0 = not known


/** Time of the precise clock in ms, with the part of the ms. */
static double frame_limiter_getPreciseMs(DWORD* whole) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    double ms = (double)(now.QuadPart - frame_limiter_ticksBase) * 1000.0 / (double)frame_limiter_frequency;
    DWORD elapsed = (DWORD)ms;
    *whole = frame_limiter_msBase + elapsed;
    return ms - elapsed;
}

/** Replaces timeGetTime in the import table of the game. */
static DWORD WINAPI frame_limiter_timeGetTime() {
    if (frame_limiter_precise) {
        DWORD whole;
        frame_limiter_getPreciseMs(&whole);
        return whole;
    }

    DWORD now = frame_limiter_timeGetTimeOriginal();
    if (frame_limiter_hold) {
        if ((int)(now - frame_limiter_holdMs) < 0) {
            return frame_limiter_holdMs;
        }
        frame_limiter_hold = false;
    }
    return now;
}

/** Waits until the precise clock moves to the next ms (at most 1 ms), without giving the processor away. */
static void frame_limiter_spin() {
    DWORD start;
    frame_limiter_getPreciseMs(&start);
    DWORD now = start;
    while (now == start) {
        YieldProcessor();
        frame_limiter_getPreciseMs(&now);
    }
}

/** Waits once in the limiter loop, see frame_limiter_sleep. */
static void frame_limiter_wait(DWORD msec) {
    if (!frame_limiter_precise) {
        Sleep(msec);
        return;
    }

    if (frame_limiter_mode == FRAME_LIMITER_SLEEP && frame_limiter_timer != NULL) {
        // The same frame time as Com_Frame
        int frameMsec = 1;
        if (com_maxfps->value.integer > 0) {
            frameMsec = 1000 / com_maxfps->value.integer;
            if (frameMsec == 0) frameMsec = 1;
        }
        DWORD due = (DWORD)(com_frameLastTime + frameMsec + sys_timeBase);   // in the clock of timeGetTime
        DWORD now;
        double part = frame_limiter_getPreciseMs(&now);
        double remaining = (int)(due - now) - part;

        if (remaining - FRAME_LIMITER_SLEEP_MARGIN_MS >= FRAME_LIMITER_SLEEP_MIN_MS) {
            LARGE_INTEGER time;
            time.QuadPart = -(LONGLONG)((remaining - FRAME_LIMITER_SLEEP_MARGIN_MS) * 10000.0);  // relative, 100 ns
            if (SetWaitableTimer(frame_limiter_timer, &time, 0, NULL, NULL, FALSE)) {
                WaitForSingleObject(frame_limiter_timer, INFINITE);
                return;
            }
        }
    }

    frame_limiter_spin();
}

/** Replaces Sleep(0) in the limiter loop of Com_Frame: the loop checks the time again after it. */
static void WINAPI frame_limiter_sleep(DWORD msec) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (frame_limiter_waitFirst == 0) {
        frame_limiter_waitFirst = now.QuadPart;
    }

    frame_limiter_wait(msec);

    QueryPerformanceCounter(&now);
    frame_limiter_waitLast = now.QuadPart;
}

// 00420c20    int32_t Cbuf_Execute()
// Called by Com_Frame right after the limiter loop
static void Cbuf_Execute()
{
    // CoD2x: start of the frame
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    frame_limiter_frameStart = now.QuadPart;
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, FRAME_LIMITER_CBUF_EXECUTE);
}

/** Starts or stops the precise clock, the time continues without a jump back. */
static void frame_limiter_setPrecise(bool precise) {
    if (precise == frame_limiter_precise) {
        return;
    }
    if (precise) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        frame_limiter_msBase = frame_limiter_timeGetTime();  // the clock the game sees now (it may be held)
        frame_limiter_ticksBase = now.QuadPart;
        frame_limiter_hold = false;
        MemoryBarrier();
        frame_limiter_precise = true;
    } else {
        DWORD last;
        frame_limiter_getPreciseMs(&last);
        frame_limiter_holdMs = last;
        frame_limiter_hold = true;
        MemoryBarrier();
        frame_limiter_precise = false;
    }
}

static void frame_limiter_apply() {
    int mode = com_frameSleepType->value.integer;

    if (mode == FRAME_LIMITER_SLEEP && frame_limiter_timer == NULL) {
        Com_Printf("Frame limiter: high resolution timers need Windows 10 1803 or newer, waiting without sleeping.\n");
    }
    frame_limiter_mode = mode;
    frame_limiter_setPrecise(mode != FRAME_LIMITER_GAME);
}


/** Name of a value of com_frameSleepType. */
const char* frame_limiter_getName(int mode) {
    switch (mode) {
        case FRAME_LIMITER_GAME:    return "Sleep (original)";
        case FRAME_LIMITER_SPIN:    return "precise";
        default:                    return "precise + sleep";
    }
}

/** Time the last frame waited in the limiter loop of Com_Frame (from its first wait to the end of its last one), in ms. */
float frame_limiter_takeWaitMsec() {
    float msec = 0;
    if (frame_limiter_waitFirst && frame_limiter_frequency > 0) {
        msec = (float)((double)(frame_limiter_waitLast - frame_limiter_waitFirst) * 1000.0 / (double)frame_limiter_frequency);
    }
    frame_limiter_waitFirst = 0;
    frame_limiter_waitLast = 0;
    return msec;
}

/** QPC ticks of the moment the FPS limit of Com_Frame let the current frame go, 0 = not known. */
long long frame_limiter_getFrameStart() {
    return frame_limiter_frameStart;
}

/** Called every frame on frame start. */
void frame_limiter_frame() {
    if (frame_limiter_timeGetTimeOriginal == NULL) {
        return;
    }
    // The cvar can be changed by config, in game or by fpstune
    if (frame_limiter_firstFrame || com_frameSleepType->modified) {
        frame_limiter_firstFrame = false;
        com_frameSleepType->modified = false;
        frame_limiter_apply();
    }
}

/** Called only once on game start after common initialization. Used to initialize variables, cvars, etc. */
void frame_limiter_init() {
    com_frameSleepType = Dvar_RegisterInt("com_frameSleepType", FRAME_LIMITER_GAME, 0, FRAME_LIMITER_COUNT - 1, (dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));

    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    frame_limiter_frequency = frequency.QuadPart;

    // Available since Windows 10 1803, older systems refuse the flag
    CreateWaitableTimerExW_t pCreateWaitableTimerExW = (CreateWaitableTimerExW_t)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "CreateWaitableTimerExW");
    if (pCreateWaitableTimerExW != NULL) {
        frame_limiter_timer = pCreateWaitableTimerExW(NULL, NULL, FRAME_LIMITER_CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }

    // Patched here and not before the entry point: the import table is surely filled, and until a mode is set the
    // replacement returns timeGetTime itself, so the time of the game continues as it was
    frame_limiter_timeGetTimeOriginal = *(timeGetTime_t*)FRAME_LIMITER_IAT_TIMEGETTIME;
    patch_int32(FRAME_LIMITER_IAT_TIMEGETTIME, (int32_t)(uintptr_t)frame_limiter_timeGetTime);

    // mov ebp, [Sleep]  ->  mov ebp, frame_limiter_sleep; nop
    uint8_t code[6] = { 0xBD, 0, 0, 0, 0, 0x90 };
    uint32_t address = (uint32_t)(uintptr_t)frame_limiter_sleep;
    memcpy(&code[1], &address, 4);
    memcpy(frame_limiter_loadSleepOriginal, (void*)FRAME_LIMITER_LOAD_SLEEP, sizeof(frame_limiter_loadSleepOriginal));
    patch_copy(FRAME_LIMITER_LOAD_SLEEP, code, sizeof(code));

    patch_call(FRAME_LIMITER_CALL_CBUF_EXECUTE, (unsigned int)Cbuf_Execute);
}

/** Called before the DLL is unloaded (hot reload). */
void frame_limiter_unload() {
    if (frame_limiter_timeGetTimeOriginal == NULL) {
        return;
    }
    frame_limiter_setPrecise(false);    // the clock of the game may go back by less than 1 ms
    patch_copy(FRAME_LIMITER_LOAD_SLEEP, frame_limiter_loadSleepOriginal, sizeof(frame_limiter_loadSleepOriginal));
    patch_call(FRAME_LIMITER_CALL_CBUF_EXECUTE, FRAME_LIMITER_CBUF_EXECUTE);
    frame_limiter_frameStart = 0;
    patch_int32(FRAME_LIMITER_IAT_TIMEGETTIME, (int32_t)(uintptr_t)frame_limiter_timeGetTimeOriginal);
    frame_limiter_timeGetTimeOriginal = NULL;
    if (frame_limiter_timer != NULL) {
        CloseHandle(frame_limiter_timer);
        frame_limiter_timer = NULL;
    }
    frame_limiter_mode = FRAME_LIMITER_GAME;
    frame_limiter_firstFrame = true;
}
