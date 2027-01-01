#ifndef FREEZE_WATCH_H
#define FREEZE_WATCH_H

#include <windows.h>

// The parts of the freeze detection (freeze.cpp) that need no game, so tests/unit/test_freeze.cpp can run them.

// ------------------------------------------------------------------------------------------------ heartbeat of the main thread

void freeze_watch_setMainThread(DWORD threadId);
void freeze_watch_heartbeat();
bool freeze_watch_isFrozen(DWORD limitMs, DWORD* frozenMs);
bool freeze_watch_isStillFrozen();
DWORD freeze_watch_getFrozenTime();
BOOL WINAPI freeze_watch_readFile(HANDLE file, LPVOID buffer, DWORD bytesToRead, LPDWORD bytesRead, LPOVERLAPPED overlapped);

// ------------------------------------------------------------------------------------------------ wait for the render thread

enum freeze_watch_renderResult_e {
    FREEZE_WATCH_RENDER_ANSWERED,   // in time
    FREEZE_WATCH_RENDER_SLOW,       // after the time, but before the game was restarted: the game continues
    FREEZE_WATCH_RENDER_RESTARTED,  // it did not answer, the game was restarted
};

// What the wait needs from the game
struct freeze_watch_renderHooks_t {
    bool (*isErrorDialogOpen)();                // the render thread shows a fatal error message box, it is not frozen
    void (*report)(bool (*isStillFrozen)());    // saves and sends the freeze report, not when isStillFrozen is false after its stacks are taken
    void (*showMessage)();                      // tells the player, returns when the message box is closed
    void (*restart)();                          // vid_restart
};

bool freeze_watch_isRenderStillFrozen();
freeze_watch_renderResult_e freeze_watch_waitForRenderThread(HANDLE answered, DWORD timeoutMs, const freeze_watch_renderHooks_t* hooks);

#endif
