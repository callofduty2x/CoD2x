#include "error.h"

#include <windows.h>
#include <string>
#include <vector>

#include "shared.h"
#include "console.h"
#include "exception.h"
#include "freeze.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_file.h"
#include "../shared/error.h"

#define ERROR_TEST_DELAY_MS 5000

#define cl_hunkUsersStarted     (*((int*)0x0068a40c)) // CL_StartHunkUsers finished: sound, renderer and UI are started
#define cl_uiInitialized        (*((int*)0x0068a518)) // set before UI_Init loads the menus

extern char hwid_regid[33];
extern dvar_t* cl_hwid2;


ErrorPlatformInfo error_getPlatformInfo() {
    ErrorPlatformInfo info;

    bool isServer = dedicated && dedicated->value.integer != 0;
    info.type = isServer ? "win-server" : "win-client";
    info.installId = hwid_regid;
    if (cl_hwid2 && cl_hwid2->value.string)
        info.hwid2 = cl_hwid2->value.string;

    // The console mirror at the time of the error
    std::vector<char> logsBuf(CONSOLE_MIRROR_CAPACITY + 1, 0);
    console_getLogs(logsBuf.data(), logsBuf.size());
    info.logLines = logsBuf.data();

    return info;
}

/**
 * Message box of a fatal error, the game exits after it: reports the error and stops the freeze detection,
 * the threads wait for the user, they are not frozen.
 */
int error_fatalMessageBox(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {

    exception_waitIfCrashed(); // only the crash dialog is shown
    freeze_errorDialogShown();
    error_reportFatal(lpText);

    return MessageBoxA(hWnd, lpText, lpCaption, uType);
}

/** Called when a fatal error occurs. Replaces a call of MessageBoxA (stdcall, the callee pops the arguments). */
int WINAPI Sys_Error_MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    return error_fatalMessageBox(hWnd, lpText, lpCaption, uType);
}

/** Called when a DirectX fatal error occurs. Replaces a call of MessageBoxA (stdcall, the callee pops the arguments). */
int WINAPI Sys_DirectXFatalError_MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    return error_fatalMessageBox(hWnd, lpText, lpCaption, uType);
}

/**
 * Disconnects the client after an error (Com_ShutdownInternal), before the menus and the renderer are shut down and
 * started again with the main menu and the error message.
 * 0040cd10    uint32_t CL_Disconnect()
 */
void CL_Disconnect_Com_ShutdownInternal() {
    // Call the original function
    call(0x0040cd10);

    // CoD2x: the error was thrown while the menus were loading (UI_Init in CL_StartHunkUsers). The UI is already marked
    // as initialized, but cl_hunkUsersStarted is set only after it. The game then does not shut down the UI and does not
    // load the menus again: no menu can be opened and the screen stays black.
    if (cl_uiInitialized && !cl_hunkUsersStarted) {
        cl_hunkUsersStarted = 1; // Com_ShutdownInternal shuts down the UI

        // The menus of the mod could fail again, that would be a fatal error: the menus without the mod are loaded,
        // like after /disconnect
        if (Dvar_GetString("fs_game")[0]) {
            Dvar_SetString(Dvar_GetDvarByName("fs_game"), "");
            FS_Restart(0);
        }
    }
    // CoD2x: End
}



#if ERROR_TEST
static DWORD WINAPI error_testThread(LPVOID) {
    Sleep(ERROR_TEST_DELAY_MS);

    // Simulate an error to verify sending of the report.
    error_reportFatal("Simulated test error for error report verification");

    return 0;
}
#endif

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void error_init() {
#if ERROR_TEST
    // Spawn a thread that triggers a simulated error after ERROR_TEST_DELAY_MS ms.
    HANDLE hThread = CreateThread(NULL, 0, error_testThread, NULL, 0, NULL);
    if (hThread)
        CloseHandle(hThread);
#endif
}

/** Called before the entry point is called. Used to patch the memory. */
void error_patch() {

    // Hook call to MessageBoxA in Sys_Error that is called when fatal game error occurs
    patch_nop(0x004657f9, 6); // first replace 6th byte, becuase next function writes only to 5 bytes
    patch_call(0x004657f9, (unsigned int)Sys_Error_MessageBoxA);

    // Hook call to MessageBoxA in Sys_DirectXFatalError that is called when DirectX error occurs
    patch_nop(0x00465590, 6); // the call is 6 bytes (call dword [MessageBoxA]), the 6th byte would stay and break the next instruction
    patch_call(0x00465590, (unsigned int)Sys_DirectXFatalError_MessageBoxA);

    patch_call(0x00431f98, (unsigned int)CL_Disconnect_Com_ShutdownInternal); // CL_Disconnect in Com_ShutdownInternal
}
