#include "freeze_watch.h"

// ------------------------------------------------------------------------------------------------ heartbeat of the main thread

static DWORD freeze_watch_mainThreadId = 0;
static volatile DWORD freeze_watch_lastHeartbeat = 0;   // updated by the main thread
static DWORD freeze_watch_frozenHeartbeat = 0;          // the heartbeat freeze_watch_isFrozen found too old

/** The thread whose reads of files count as a heartbeat. */
void freeze_watch_setMainThread(DWORD threadId) {
    freeze_watch_mainThreadId = threadId;
}

/** The main thread is alive. */
void freeze_watch_heartbeat() {
    freeze_watch_lastHeartbeat = GetTickCount();
}

/** Time since the last heartbeat. */
DWORD freeze_watch_getFrozenTime() {
    // The heartbeat must be read before the current time: the main thread can update it at any moment, and a heartbeat newer
    // than the current time would underflow to a huge frozen time
    DWORD lastHeartbeat = freeze_watch_lastHeartbeat;
    return GetTickCount() - lastHeartbeat;
}

/** True when the last heartbeat is older than the limit. Called by the watchdog thread. */
bool freeze_watch_isFrozen(DWORD limitMs, DWORD* frozenMs) {
    DWORD lastHeartbeat = freeze_watch_lastHeartbeat;
    DWORD frozenTime = GetTickCount() - lastHeartbeat;
    if (frozenMs)
        *frozenMs = frozenTime;
    if (frozenTime <= limitMs)
        return false;
    freeze_watch_frozenHeartbeat = lastHeartbeat;
    return true;
}

/** False when the main thread gave a heartbeat since freeze_watch_isFrozen returned true. */
bool freeze_watch_isStillFrozen() {
    return freeze_watch_lastHeartbeat == freeze_watch_frozenHeartbeat;
}

/**
 * ReadFile of the game (import of CoD2MP_s.exe). A main thread that reads files is not frozen: the game has long parts without
 * a frame (FS_Restart, the menus and the map of a load) that take more than the limit on a slow disk.
 * A read that does not return is still found, and so is a main thread that is frozen while another thread reads (streamed sound).
 */
BOOL WINAPI freeze_watch_readFile(HANDLE file, LPVOID buffer, DWORD bytesToRead, LPDWORD bytesRead, LPOVERLAPPED overlapped) {
    bool isMainThread = GetCurrentThreadId() == freeze_watch_mainThreadId;
    if (isMainThread)
        freeze_watch_heartbeat();
    BOOL result = ReadFile(file, buffer, bytesToRead, bytesRead, overlapped);
    if (isMainThread)
        freeze_watch_heartbeat();
    return result;
}


// ------------------------------------------------------------------------------------------------ wait for the render thread

static HANDLE freeze_watch_renderEvent = NULL;      // the event the main thread waits for
static bool freeze_watch_renderAnswered = false;    // it was signaled after the timeout

/**
 * False when the render thread answered after the timeout. The event is auto reset and the check uses the signal up, so the
 * answer is remembered. Called on the main thread, while freeze_watch_waitForRenderThread runs.
 */
bool freeze_watch_isRenderStillFrozen() {
    if (!freeze_watch_renderAnswered && WaitForSingleObject(freeze_watch_renderEvent, 0) == WAIT_OBJECT_0)
        freeze_watch_renderAnswered = true;
    return !freeze_watch_renderAnswered;
}

/**
 * The main thread asked the render thread for the device and waits for its answer (the event, auto reset).
 * The game waits forever. Here the render thread is taken as frozen after the timeout: report, message, restart of the renderer.
 * A frame that is only slow ends meanwhile (the report loads the symbols, the player reads the message): then the game
 * continues as if the answer came in time, and it is not reported when it came before the stacks of the report were taken.
 */
freeze_watch_renderResult_e freeze_watch_waitForRenderThread(HANDLE answered, DWORD timeoutMs, const freeze_watch_renderHooks_t* hooks) {
    DWORD wait = WaitForSingleObject(answered, timeoutMs);

    // The render thread is not frozen while it shows a fatal error message box (DirectX error, the game exits after it) - keep waiting
    while (wait == WAIT_TIMEOUT && hooks->isErrorDialogOpen())
        wait = WaitForSingleObject(answered, 1000);

    if (wait != WAIT_TIMEOUT)
        return FREEZE_WATCH_RENDER_ANSWERED;

    freeze_watch_renderEvent = answered;
    freeze_watch_renderAnswered = false;

    hooks->report(freeze_watch_isRenderStillFrozen);
    if (!freeze_watch_isRenderStillFrozen())
        return FREEZE_WATCH_RENDER_SLOW;

    hooks->showMessage();
    if (!freeze_watch_isRenderStillFrozen())
        return FREEZE_WATCH_RENDER_SLOW;

    hooks->restart();
    return FREEZE_WATCH_RENDER_RESTARTED;
}
