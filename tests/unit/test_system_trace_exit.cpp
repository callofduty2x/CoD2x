/*
 * Unit test of the end of the kernel trace (src/mss32/system_trace.cpp) when the game exits: python tests/test_system_trace_exit.py
 *
 * A game that was closed while the lagometer was recording crashed: DllMain stopped the trace in DLL_PROCESS_DETACH, when the
 * DLLs loaded later were shut down already, and stopping a kernel session calls into them (ControlTraceW -> list of the network
 * adapters -> dhcpcsvc6.dll, whose heap was gone).
 *
 * This file is built twice: as a DLL in the place of mss32.dll (TEST_DLL, with the real system_trace.cpp and fakes of the trace
 * functions of Windows, see test_system_trace_exit_seam.h) and as the program that loads it and ends in the way of one scenario.
 * The fake of ControlTraceW fails the test when it is called while the process ends. The real crash is not reproduced: it needs
 * a real kernel trace (administrator rights) and a Windows where dhcpcsvc6.dll frees its heap.
 */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SCENARIO_QUIT = 1,      // exit() of the game: the trace is stopped (hook_ExitProcess), then ExitProcess
    SCENARIO_EXIT_PROCESS,  // ExitProcess without the hook (a path that is not hooked)
    SCENARIO_FREE_LIBRARY,  // the DLL is unloaded, the process lives on
    SCENARIO_IDLE_QUIT,     // exit() of the game, no trace runs
};

#ifdef TEST_DLL

#include <evntrace.h>
#include <evntcons.h>

#include "../../src/mss32/system_trace.h"

extern "C" BOOLEAN NTAPI RtlDllShutdownInProgress(void);

// What system_trace.cpp needs from the rest of mss32.dll
bool SYS_IS_ELEVATED = true;
long long qpc_getFrequency() { return 10000000; }

static int scenario;
static HANDLE sessionStopped;       // signaled = no session runs
static bool sessionRunning;
static int stops;                   // sessions stopped by ControlTraceW
static int stopsInShutdown;         // ... while the process ended

// ------------------------------------------------------------------------------------------------ fakes of the trace functions

ULONG WINAPI test_StartTraceW(PTRACEHANDLE session, LPCWSTR, PEVENT_TRACE_PROPERTIES)
{
    if (sessionRunning) {
        return ERROR_ALREADY_EXISTS;
    }
    sessionRunning = true;
    ResetEvent(sessionStopped);
    *session = 1;
    return ERROR_SUCCESS;
}

ULONG WINAPI test_ControlTraceW(TRACEHANDLE, LPCWSTR, PEVENT_TRACE_PROPERTIES, ULONG code)
{
    if (RtlDllShutdownInProgress()) {
        // The real function crashed here
        stopsInShutdown++;
        return ERROR_WMI_INSTANCE_NOT_FOUND;
    }
    if (code != EVENT_TRACE_CONTROL_STOP || !sessionRunning) {
        return ERROR_WMI_INSTANCE_NOT_FOUND;
    }
    sessionRunning = false;
    stops++;
    SetEvent(sessionStopped);
    return ERROR_SUCCESS;
}

TRACEHANDLE WINAPI test_OpenTraceW(PEVENT_TRACE_LOGFILEW)
{
    return 1;
}

// Like the real one: returns when the session is stopped
ULONG WINAPI test_ProcessTrace(PTRACEHANDLE, ULONG, LPFILETIME, LPFILETIME)
{
    WaitForSingleObject(sessionStopped, INFINITE);
    return ERROR_SUCCESS;
}

ULONG WINAPI test_CloseTrace(TRACEHANDLE)
{
    return ERROR_SUCCESS;
}

// -------------------------------------------------------------------------------------------------------------------- the test

static int failed;

static void check(bool ok, const char* text)
{
    if (!ok) {
        failed++;
        printf("FAIL %s\n", text);
    }
}

/** Starts the trace like the lagometer command and, but for SCENARIO_FREE_LIBRARY, ends the process. */
extern "C" __declspec(dllexport) void test_run(int number)
{
    scenario = number;
    system_trace_init();
    if (scenario != SCENARIO_IDLE_QUIT) {
        check(system_trace_start(GetCurrentThreadId(), 0), "the trace was started");
        check(sessionRunning, "the session runs");
    }

    if (scenario == SCENARIO_QUIT || scenario == SCENARIO_IDLE_QUIT) {
        // The same as hook_ExitProcess in src/mss32/hook.cpp
        system_trace_stop();
        ExitProcess(0);
    } else if (scenario == SCENARIO_EXIT_PROCESS) {
        ExitProcess(0);
    }
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID lpReserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        sessionStopped = CreateEventA(NULL, TRUE, TRUE, NULL);
    }
    if (reason == DLL_PROCESS_DETACH) {
        // The same as in DllMain of src/mss32/main.cpp
        if (lpReserved == NULL) {
            system_trace_stop();
        }

        check(stopsInShutdown == 0, "no trace function is called while the process ends (the game crashed there)");
        if (scenario == SCENARIO_QUIT) {
            check(lpReserved != NULL, "the process ends");
            check(stops == 1 && !sessionRunning, "the session was stopped once, before the process ended");
        } else if (scenario == SCENARIO_EXIT_PROCESS) {
            check(lpReserved != NULL, "the process ends");
            check(stops == 0, "the session was not stopped (the next game stops it, system_trace_init)");
        } else if (scenario == SCENARIO_FREE_LIBRARY) {
            check(lpReserved == NULL, "the DLL is unloaded");
            check(stops == 1 && !sessionRunning, "the session was stopped when the DLL was unloaded");
        } else if (scenario == SCENARIO_IDLE_QUIT) {
            check(stops == 0 && !sessionRunning, "nothing to stop");
        }
        printf("scenario %d: %s\n", scenario, failed ? "FAILED" : "ok");
        fflush(stdout);
        TerminateProcess(GetCurrentProcess(), failed ? 1 : 0);
    }
    return TRUE;
}

#else

int main(int argc, char** argv)
{
    char path[MAX_PATH];
    int scenario = argc > 1 ? atoi(argv[1]) : 0;

    // The DLL next to the program
    GetModuleFileNameA(NULL, path, sizeof(path));
    char* name = strrchr(path, '\\');
    snprintf(name ? name + 1 : path, 64, "test_system_trace_exit_dll.dll");

    HMODULE dll = LoadLibraryA(path);
    void (*run)(int) = dll ? (void (*)(int))(void*)GetProcAddress(dll, "test_run") : NULL;
    if (!run) {
        printf("%s was not loaded\n", path);
        return 2;
    }
    run(scenario);
    FreeLibrary(dll);

    // Not reached: the DLL ends the process with the result when it is detached
    printf("scenario %d: the DLL was not detached\n", scenario);
    return 2;
}

#endif
