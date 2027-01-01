#include "freeze.h"

#include <windows.h>
#include <stdio.h>
#include <dbghelp.h>

#include "shared.h"
#include "exception.h"
#include "freeze_watch.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_client.h"

#define FREEZE_IAT_READFILE     0x00593184  // import of ReadFile in CoD2MP_s.exe

dvar_t* com_freezeWatch = NULL;
HANDLE crash_watchdogThreadHandle = NULL;
static uint32_t freeze_readFileOriginal = 0;    // 0 = the import is not replaced
volatile bool freeze_exitThread = false;
volatile bool freeze_errorDialog = false;   // A fatal error message box is open (the game exits after it), the game is not frozen
volatile bool freeze_mainThreadBlocked = false;   // The main thread is blocked on purpose (message box, download), the game continues after it


/** Called before a fatal error message box is shown (the game exits after it). The threads wait for the user, it is not a freeze. */
void freeze_errorDialogShown() {
    freeze_errorDialog = true;
}

/** Called before (true) and after (false) work that blocks the main thread on purpose (message box, download). The time in between is not counted as a freeze. */
void freeze_setMainThreadBlocked(bool blocked) {
    freeze_mainThreadBlocked = blocked;
}

extern volatile long exception_processCrashed;
extern volatile bool hotreload_requested;


DWORD WINAPI freeze_watchdogThreadProc(LPVOID lpParameter) {
    (void)lpParameter; // Unused parameter.
    thread_setName(GetCurrentThread(), L"CoD2x FreezeWatchdog");
    while (!freeze_exitThread && !exception_processCrashed && !hotreload_requested) {

        DWORD sleepStart = GetTickCount();
        Sleep(1000);
        DWORD sleepTime = GetTickCount() - sleepStart;

        // The user reads a fatal error message box (DirectX error), the game exits after it
        if (freeze_errorDialog)
            continue;

        // An error is being handled (Com_Error): ERR_DROP clears it again and the game continues, so the watchdog keeps running,
        // only the time of the error is not counted as a freeze. The same when the main thread is blocked on purpose.
        if (com_errorEntered || freeze_mainThreadBlocked) {
            freeze_watch_heartbeat();
            continue;
        }

        // This thread did not run either (the PC was sleeping, the process was suspended), so the main thread gets the full time again.
        // Not on a server: it shows no freeze error, and freeze_frame prints the whole time it did not run
        if (sleepTime > 5000 && dedicated->value.integer == 0) {
            freeze_watch_heartbeat();
            continue;
        }

        DWORD frozenTime = 0;
        if (freeze_watch_isFrozen(DEBUG_RELEASE(20000, 12000), &frozenTime)) {

            // Dont show messagebox for servers
            if (dedicated->value.integer > 0) {
                continue;
            }

            // The game crashed, it is not a freeze
            exception_waitIfCrashed();

            // Save and send the stacks of the main and render thread while the game is still frozen
            exception_reportFreeze("Main thread did not finish a frame (freeze watchdog)", frozenTime, freeze_watch_isStillFrozen);

            // It crashed while the report was being sent
            exception_waitIfCrashed();

            // The main thread continued while the report was made: it was slow, the player is not asked to end a game that runs
            if (!freeze_watch_isStillFrozen())
                continue;

            // Message box asking if to ignore the freeze or create dump file and exit
            int result = MessageBox(NULL,
                "Call of Duty 2 has frozen.\n\nDo you want to create a diagnostic file and exit the process?",
                "Application frozen", MB_YESNO | MB_ICONERROR | MB_TOPMOST);

            if (result == IDYES) {
                char dumpPath[MAX_PATH * 2] = {0};
                bool ok = exception_createMiniDump(NULL, 0, true, "freeze", dumpPath, sizeof(dumpPath));
                if (ok) {
                    char msg[MAX_PATH * 2 + 128];
                    snprintf(msg, sizeof(msg), "Diagnostic file was saved to:\n%s\n\nPlease send this file to the developers.", dumpPath);
                    MessageBox(NULL, msg, "Application frozen", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
                } else {
                    MessageBox(NULL, "Failed to create the diagnostic file.", "Application frozen", MB_OK | MB_ICONERROR | MB_TOPMOST);
                }
                ExitProcess(1);

            } else {
                // Ignore the freeze and wait for unfreeze
                while (freeze_watch_getFrozenTime() > 5000 && !freeze_exitThread && !exception_processCrashed && !hotreload_requested) {
                    Sleep(1000);
                }
            }
        }
    }
    return 0;
}


// Called when map is being loaded. In that time, COM_Frame is not called, so freeze heartbet is not being updated.
// Heartbeat is updated here to prevent the watchdog thread from thinking the game is frozen.
void Sys_LoadingKeepAlive() {
    logger_add("Sys_LoadingKeepAlive called");

    // Update the last heartbeat
    freeze_watch_heartbeat();

    ASM_CALL(RETURN_VOID, 0x00465c80);
}


static bool freeze_isErrorDialogOpen() {
    return freeze_errorDialog;
}

static void freeze_reportRenderThread(bool (*isStillFrozen)()) {
    // The render thread does not respond because the game crashed (its crash dialog is open), it is not a freeze
    exception_waitIfCrashed();

    // Sending the report and waiting for the user is not another freeze for the watchdog
    freeze_setMainThreadBlocked(true);

    // Save and send the stacks of the main and render thread while the main thread is still stuck
    exception_reportFreeze("Main thread timed out waiting for the render thread", 4000, isStillFrozen);
}

static void freeze_showRenderThreadMessage() {
    showErrorMessage("Error", "Call of Duty 2 has frozen.\n\nThe render thread did not respond within 4 seconds\n\nCoD2x will try to restart the game.");
}

static void freeze_restartRenderer() {
    // The watchdog guards the restart again
    freeze_setMainThreadBlocked(false);

    // call 0040d780    char* vid_restart_cmd()
    ASM_CALL(RETURN_VOID, 0x0040d780, 0);
}


// This function is called from GFX renderer on the main thread (R_EndFrame_Internal, when the frame is not passed to the render
// thread - r_smp_backend off or the device is lost) to take the device over from the render thread: it signals the render thread
// and waits until it finishes its frame.
// Sometimes for some reason the render thread does not respond and the game freezes
void sub_004624a0()
{
    #define data_d528a4_event (*(HANDLE*)0x00d528a4)
    #define data_d528a8 (*(HANDLE*)0x00d528a8)
    #define data_d528ec (*(HANDLE*)0x00d528ec)

    DWORD result = WaitForSingleObject(data_d528a4_event, 0);
    
    if (result == WAIT_TIMEOUT)
        return;

    ResetEvent(data_d528a4_event);
    SetEvent(data_d528a8);
    //WaitForSingleObject(data_d528ec, 0xffffffff); - original

    // CoD2x:
    // Wait for the third event, but with finite timeout: report, message and vid_restart when the render thread does not answer.
    // A render thread that answers late (a frame slower than the timeout) is not frozen, the game continues without the restart
    static const freeze_watch_renderHooks_t hooks = {
        freeze_isErrorDialogOpen, freeze_reportRenderThread, freeze_showRenderThreadMessage, freeze_restartRenderer };

    freeze_watch_renderResult_e renderResult = freeze_watch_waitForRenderThread(data_d528ec, 4000, &hooks);

    if (renderResult == FREEZE_WATCH_RENDER_SLOW) {
        logger_add("The render thread answered after more than 4 seconds, the game continues");
        freeze_setMainThreadBlocked(false);
    }
    // CoD2x end
}


// Stack reserved for the render thread (r_smp_backend).
// The engine creates the thread with the default stack size of CoD2MP_s.exe, which its PE header sets to only 64 KB.
// That is enough for the game, but not for code injected into its Present: the OBS game capture hook creates a D3D11
// device there (shared texture capture of D3D9), and the NVIDIA driver needs more than 56 KB of stack for it
// (nvwgf2um OpenAdapter10_2). The render thread overflowed its stack as soon as OBS hooked the game.
// 1 MB is the default of most Windows programs; the stack is only reserved, the memory is committed as it is used.
#define FREEZE_RENDER_THREAD_STACK  (1024 * 1024)

// 004623f0    void R_CreateRenderThread()
// 00462448    ff1514325900    call dword [CreateThread]    (the only CreateThread call of the exe)
static HANDLE WINAPI freeze_createRenderThread(LPSECURITY_ATTRIBUTES threadAttributes, SIZE_T stackSize,
    LPTHREAD_START_ROUTINE startAddress, LPVOID parameter, DWORD creationFlags, LPDWORD threadId)
{
    // CoD2x: reserve a bigger stack than the 64 KB default of the exe (the engine passes 0 = default)
    if (stackSize < FREEZE_RENDER_THREAD_STACK) {
        stackSize = FREEZE_RENDER_THREAD_STACK;
        creationFlags |= STACK_SIZE_PARAM_IS_A_RESERVATION;
    }
    HANDLE thread = CreateThread(threadAttributes, stackSize, startAddress, parameter, creationFlags, threadId);
    if (thread)
        thread_setName(thread, L"CoD2 RenderBackend");
    return thread;
    // CoD2x: End
}


// The engine creates the render thread only once (Com_Init), with the address of its function in the renderer DLL. On vid_restart
// the thread waits in CoD2MP_s.exe (00462540) while the DLL is unloaded and loaded again, and then it returns into the DLL. That
// works only if the DLL is loaded at the same address. It is not when another DLL has its preferred address 0x10000000 (the hook of
// RivaTuner) and the memory of the old one was used meanwhile - by FS_Restart, when the mod is changed (Mods > Launch).
// So the thread is ended with the DLL it runs in, and created again for the new one.

// Functions of the renderer in the table gfx_funcs, NULL when it is not loaded
#define gfx_funcs_R_InitThreads         (*((void (__cdecl**)())0x0068a248))
#define gfx_funcs_R_SyncRenderThread    (*((void (__cdecl**)())0x0068a384))

static bool freeze_renderThreadEnded = false;   // ended by freeze_endRenderThread, must be created again

/** Ends the render thread and waits for it. Called on the main thread after R_SyncRenderThread. */
static void freeze_endRenderThread() {
    #define data_d528f4 (*(HANDLE*)0x00d528f4)
    #define data_d528ac ((volatile LONG*)0x00d528ac)

    // A frame that was not drawn yet is dropped
    InterlockedExchange(data_d528ac, 0);

    // The thread calls 00462540 (wait until the main thread gives the device back) in every pass of its loop, only this thread
    // calls it. Its return is replaced by a jump to ExitThread while the thread ends:
    // 0046255b  c3cccccccc    retn, int3 (4x)
    unsigned char originalCode[5];
    memcpy(originalCode, (void*)0x0046255b, sizeof(originalCode));
    patch_jump(0x0046255b, (unsigned int)ExitThread);

    SetEvent(data_d528a4_event);
    SetEvent(data_d528a8);
    ResumeThread(renderThreadHandle);   // created suspended, not started yet if the renderer has not created its device

    DWORD wait = WaitForSingleObject(renderThreadHandle, 4000);

    // It shows a fatal error message box (DirectX error, the game exits after it) - keep waiting
    while (wait == WAIT_TIMEOUT && freeze_errorDialog)
        wait = WaitForSingleObject(renderThreadHandle, 1000);

    if (wait == WAIT_TIMEOUT) {
        exception_waitIfCrashed();

        // The thread is frozen, it must not continue in the unloaded DLL
        logger_add("The render thread did not end, terminating it");
        TerminateThread(renderThreadHandle, 0);
        WaitForSingleObject(renderThreadHandle, 1000);
    }

    patch_copy(0x0046255b, originalCode, sizeof(originalCode));

    // R_CreateRenderThread creates all of them again
    CloseHandle(renderThreadHandle);
    CloseHandle(data_d528ec);
    CloseHandle(data_d528f4);
    CloseHandle(data_d528a4_event);
    CloseHandle(data_d528a8);
    renderThreadHandle = NULL;
    freeze_renderThreadEnded = true;
}

// 0040f9b0    BOOL UnloadGfxDll()
static void UnloadGfxDll() {
    // CoD2x: end the render thread before its code is unloaded (there is none with r_smp_backend_allowed 0)
    if (gfx_funcs_R_SyncRenderThread && renderThreadHandle) {
        gfx_funcs_R_SyncRenderThread();
        freeze_endRenderThread();
    }
    // CoD2x: End

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040f9b0);
}

// 0040fc10    void CL_InitRef()
static void CL_InitRef() {
    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040fc10);

    // CoD2x: create the render thread in the new renderer DLL, suspended like in Com_Init (the renderer starts it with its device)
    if (freeze_renderThreadEnded) {
        freeze_renderThreadEnded = false;
        gfx_funcs_R_InitThreads();
    }
    // CoD2x: End
}



/** Called every frame on frame start. */
void freeze_frame() {

    // For server just print the freeze time
    if (dedicated->value.integer > 0) {
        static bool firstFrame = true;
        DWORD deltaTime = freeze_watch_getFrozenTime();
        if (!firstFrame && (deltaTime) > 1000) {
            Com_DPrintf("Server frozen for %d ms\n", deltaTime);
        }
        firstFrame = false;
    }

    // Update the last heartbeat
    freeze_watch_heartbeat();

    // Check if the cvar was modified
    if (com_freezeWatch->modified) {
        com_freezeWatch->modified = false;
        
        if (com_freezeWatch->value.boolean) {
            // Create the watchdog thread.
            freeze_exitThread = false;
            crash_watchdogThreadHandle = CreateThread(NULL, 0, freeze_watchdogThreadProc, NULL, 0, NULL);
            if (crash_watchdogThreadHandle == NULL) {
                Com_Error(ERR_FATAL, "Failed to create watchdog thread.");
            }
        } else {
            // Terminate the watchdog thread.
            if (crash_watchdogThreadHandle != NULL) {
                freeze_exitThread = true;
                WaitForSingleObject(crash_watchdogThreadHandle, INFINITE);
                CloseHandle(crash_watchdogThreadHandle);
                crash_watchdogThreadHandle = NULL;
            }
        }
    }
}


/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void freeze_init() {
    com_freezeWatch = Dvar_RegisterBool("com_freezeWatch", true, (enum dvarFlags_e)(DVAR_CHANGEABLE_RESET));

    if (com_freezeWatch->value.boolean)
        com_freezeWatch->modified = true;

    // The main thread is not frozen while it reads files: ReadFile of the game gives a heartbeat.
    // Replaced here and not before the entry point, the import table is surely filled.
    // Not on a server: it shows no freeze error, and freeze_frame prints the whole time of a frame
    if (dedicated->value.integer == 0 && freeze_readFileOriginal == 0) {
        freeze_watch_setMainThread(GetCurrentThreadId());
        freeze_readFileOriginal = *(uint32_t*)FREEZE_IAT_READFILE;
        patch_int32(FREEZE_IAT_READFILE, (int32_t)(uintptr_t)freeze_watch_readFile);
    }
}

/** Called before the DLL is unloaded (hot reload). */
void freeze_unload() {
    if (freeze_readFileOriginal == 0)
        return;
    patch_int32(FREEZE_IAT_READFILE, (int32_t)freeze_readFileOriginal);
    freeze_readFileOriginal = 0;
}


/** Called before the entry point is called. Used to patch the memory. */
void freeze_patch() {
    // Name the main thread so it shows up clearly in debuggers.
    thread_setName(GetCurrentThread(), L"CoD2 MainThread");

    patch_call(0x004c0edd, (unsigned int)Sys_LoadingKeepAlive); // in CG_Init
    patch_call(0x004c107a, (unsigned int)Sys_LoadingKeepAlive); // in CG_Init
    patch_call(0x004bfbac, (unsigned int)Sys_LoadingKeepAlive); // in CG_RegisterGraphics
    patch_call(0x004c0032, (unsigned int)Sys_LoadingKeepAlive); // in CG_RegisterGraphics

    //00410247  c78424e0010000a0244600  mov     dword [esp+0x1e0 {cod2_funcs[0x1d4].d}], waitForMainThread?
    patch_int32(0x00410247 + 7, (unsigned int)sub_004624a0);

    // Render thread with a bigger stack: "call dword [CreateThread]" (6 bytes) -> "call freeze_createRenderThread; nop"
    patch_call(0x00462448, (unsigned int)freeze_createRenderThread); // in R_CreateRenderThread
    patch_nop(0x0046244d, 1);

    // Render thread of the renderer DLL that is loaded
    patch_call(0x0040d8aa, (unsigned int)UnloadGfxDll); // in vid_restart_cmd
    patch_call(0x0040d979, (unsigned int)CL_InitRef);   // in vid_restart_cmd
}

