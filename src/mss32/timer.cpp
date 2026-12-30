#include "timer.h"

#include <windows.h>

#include "../shared/cod2_common.h"
#include "../shared/cod2_dvars.h"

// When enabled, a timer resolution is requested from Windows: com_timerResolutionValue ms. The FPS limiter in Com_Frame
// waits on timeGetTime(), so its accuracy depends on the timer resolution. Without this, stable 250 FPS on Windows 11
// needed tools like ISLC. Disabled = no request of ours: the 1ms of the game, or what such a tool sets.
dvar_t* com_timerResolution = NULL;

// The resolution in ms, 0.5 by default. On some computers the waits are more exact a bit above it (0.51, 0.54), the
// command fpstune finds the value. Above 1ms it is coarser than the game: its own request is dropped too.
dvar_t* com_timerResolutionValue = NULL;

// Values are in 100ns units
#define TIMER_RESOLUTION_LIMIT 5000 // 0.5ms
#define TIMER_RESOLUTION_GAME  10000 // 1ms, requested by the game itself

// Not defined in older MinGW headers
#define TIMER_PROCESS_POWER_THROTTLING                       4 // PROCESS_INFORMATION_CLASS::ProcessPowerThrottling
#define TIMER_POWER_THROTTLING_CURRENT_VERSION               1
#define TIMER_POWER_THROTTLING_EXECUTION_SPEED               0x1
#define TIMER_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION       0x4

typedef struct {
    ULONG Version;
    ULONG ControlMask;
    ULONG StateMask;
} timer_powerThrottlingState_t;

typedef LONG (NTAPI *NtQueryTimerResolution_t)(PULONG MinimumResolution, PULONG MaximumResolution, PULONG CurrentResolution);
typedef LONG (NTAPI *NtSetTimerResolution_t)(ULONG DesiredResolution, BOOLEAN SetResolution, PULONG CurrentResolution);
typedef BOOL (WINAPI *SetProcessInformation_t)(HANDLE hProcess, int ProcessInformationClass, LPVOID ProcessInformation, DWORD ProcessInformationSize);


static ULONG timer_requestedResolution = 0;  // 0 = no resolution is requested by us
static bool timer_firstFrame = true;
static bool timer_gamePeriodEnded = false;   // the timeBeginPeriod(1) of the game is ended by us


/**
 * Windows 11 may slow down a process and ignore its timer resolution requests when it decides to power-throttle it
 * (it thinks the process is in the background). The game always opts out of it (and of EcoQoS).
 */
static void timer_disablePowerThrottling() {
    // Available since Windows 8
    SetProcessInformation_t pSetProcessInformation = (SetProcessInformation_t)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "SetProcessInformation");
    if (pSetProcessInformation == NULL) {
        return;
    }

    timer_powerThrottlingState_t state;
    state.Version = TIMER_POWER_THROTTLING_CURRENT_VERSION;
    state.StateMask = 0;   // 0 = throttling is disabled for the flags in ControlMask
    state.ControlMask = TIMER_POWER_THROTTLING_EXECUTION_SPEED | TIMER_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    if (pSetProcessInformation(GetCurrentProcess(), TIMER_PROCESS_POWER_THROTTLING, &state, sizeof(state))) {
        Com_Printf("Timer: power throttling disabled.\n");
        return;
    }

    // IGNORE_TIMER_RESOLUTION is supported only since Windows 11, try again without it
    state.ControlMask = TIMER_POWER_THROTTLING_EXECUTION_SPEED;
    if (pSetProcessInformation(GetCurrentProcess(), TIMER_PROCESS_POWER_THROTTLING, &state, sizeof(state))) {
        Com_Printf("Timer: power throttling disabled (execution speed only).\n");
    } else {
        Com_Printf("Timer: error disabling power throttling: %lu\n", GetLastError());
    }
}

/**
 * The resolutions of the timer of Windows in 100ns units: 'minimum' is the coarsest one (15.6ms), 'maximum' the finest
 * (smallest) one, 'current' the one used now. False when Windows does not tell.
 */
static bool timer_queryResolution(ULONG* minimum, ULONG* maximum, ULONG* current) {
    static NtQueryTimerResolution_t pNtQueryTimerResolution = NULL;

    if (pNtQueryTimerResolution == NULL) {
        HMODULE ntdll = GetModuleHandleA("ntdll.dll");
        pNtQueryTimerResolution = ntdll ? (NtQueryTimerResolution_t)(void*)GetProcAddress(ntdll, "NtQueryTimerResolution") : NULL;
    }
    return pNtQueryTimerResolution != NULL && pNtQueryTimerResolution(minimum, maximum, current) == 0;
}

/**
 * Resolution asked by the cvars in 100ns units, 0 = none (com_timerResolution 0: the 1ms of the game stays, as in the
 * original game). Not finer than 0.5ms and than the system has. Above 1ms the request of the game is dropped too
 * (timer_setGamePeriod).
 */
static ULONG timer_getDesiredResolution(ULONG finest, ULONG coarsest) {
    if (!com_timerResolution->value.boolean) {
        return 0;
    }

    ULONG desired = (ULONG)(com_timerResolutionValue->value.decimal * 10000.0f + 0.5f);
    if (desired < TIMER_RESOLUTION_LIMIT) desired = TIMER_RESOLUTION_LIMIT;
    if (desired < finest) desired = finest;
    if (desired > coarsest) desired = coarsest;
    return desired;
}

/**
 * The game requests 1ms with timeBeginPeriod(1) once on its start (Win_VerifyWinAndCPUandGraphic) and ends it in
 * Sys_Quit. Windows uses the finest request of the process, so a coarser resolution needs this one ended; it is
 * begun again when the resolution is 1ms or finer, so the timeEndPeriod of the game still has its pair.
 */
static void timer_setGamePeriod(bool enable) {
    typedef UINT (WINAPI *timePeriod_t)(UINT uPeriod);

    if (enable == !timer_gamePeriodEnded) {
        return;
    }
    HMODULE winmm = GetModuleHandleA("winmm.dll");
    timePeriod_t pTimePeriod = winmm ? (timePeriod_t)(void*)GetProcAddress(winmm, enable ? "timeBeginPeriod" : "timeEndPeriod") : NULL;
    // Ending fails when the game did not begin it yet (timer_init), it is tried again on the first frame
    if (pTimePeriod != NULL && pTimePeriod(1) == 0) {
        timer_gamePeriodEnded = !enable;
    }
}

/**
 * Request the timer resolution of the cvars, or release our request.
 * The game itself requests only 1ms via timeBeginPeriod(1), so after release the resolution falls back to it.
 */
static void timer_setResolution() {
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    NtSetTimerResolution_t pNtSetTimerResolution = ntdll ? (NtSetTimerResolution_t)(void*)GetProcAddress(ntdll, "NtSetTimerResolution") : NULL;
    if (pNtSetTimerResolution == NULL) {
        return;
    }

    ULONG minimum, maximum, current;
    if (!timer_queryResolution(&minimum, &maximum, &current)) {
        Com_Printf("Timer: error querying timer resolution.\n");
        return;
    }

    ULONG desired = timer_getDesiredResolution(maximum, minimum);

    timer_setGamePeriod(desired <= TIMER_RESOLUTION_GAME);

    if (desired == 0) {
        if (timer_requestedResolution != 0) {
            pNtSetTimerResolution(timer_requestedResolution, FALSE, &current);
            timer_requestedResolution = 0;
            timer_queryResolution(&minimum, &maximum, &current);
        }
        Com_Printf("Timer: resolution released, current %.4fms.\n", current / 10000.0);
        return;
    }

    if (timer_requestedResolution == desired) {
        Com_Printf("Timer: resolution %.4fms requested, Windows uses %.4fms (supported %.4fms - %.4fms).\n",
            desired / 10000.0, current / 10000.0, maximum / 10000.0, minimum / 10000.0);
        return; // already requested
    }

    // A process has one request, a new one replaces the one before
    if (pNtSetTimerResolution(desired, TRUE, &current) != 0) {
        Com_Printf("Timer: error setting timer resolution to %.4fms\n", desired / 10000.0);
        return;
    }
    timer_requestedResolution = desired;

    // The resolution NtSetTimerResolution returns is the one from before the request, so it is asked again. It differs
    // from the request when Windows rounds it or something else holds a finer one (the game, another program)
    timer_queryResolution(&minimum, &maximum, &current);
    Com_Printf("Timer: resolution %.4fms requested, Windows uses %.4fms (supported %.4fms - %.4fms).\n",
        desired / 10000.0, current / 10000.0, maximum / 10000.0, minimum / 10000.0);
}

/**
 * The resolution we requested (0 = none) and the one Windows uses now, in ms. They differ when Windows rounds the request
 * or something else holds a finer one (the 1ms of the game, another program). False when Windows does not tell.
 */
bool timer_getResolution(float* requestedMs, float* currentMs) {
    ULONG minimum, maximum, current;
    if (!timer_queryResolution(&minimum, &maximum, &current)) {
        return false;
    }
    *requestedMs = timer_requestedResolution / 10000.0f;
    *currentMs = current / 10000.0f;
    return true;
}

static void timer_apply() {
    timer_disablePowerThrottling();
    timer_setResolution();
}


/** Called every frame on frame start. */
void timer_frame() {
    // Messages printed in timer_init() are not visible in the console, apply again so the status is printed
    // The cvars can be also changed by config, in game or by fpstune
    if (timer_firstFrame || com_timerResolution->modified || com_timerResolutionValue->modified) {
        timer_firstFrame = false;
        com_timerResolution->modified = false;
        com_timerResolutionValue->modified = false;
        timer_apply();
    }
}

/** Called only once on game start before common initialization. Used to initialize variables, cvars, etc. */
void timer_init() {
    com_timerResolution = Dvar_RegisterBool("com_timerResolution", true, (dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
    com_timerResolutionValue = Dvar_RegisterFloat("com_timerResolutionValue", TIMER_RESOLUTION_LIMIT / 10000.0f, TIMER_RESOLUTION_LIMIT / 10000.0f, 16.0f,
        (dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));

    timer_apply();
}
