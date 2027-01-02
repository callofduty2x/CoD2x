/*
 * Unit tests of src/mss32/freeze_watch.cpp (freeze detection: the wait of the main thread for the render thread and the heartbeat
 * of the main thread). Real Win32 events, threads and files, the times of the game are scaled down. No game is needed:
 * python tests/test_freeze.py
 */

#include <windows.h>
#include <stdio.h>

#include <string>

#include "../../src/mss32/freeze_watch.h"

#define RENDER_TIMEOUT  200     // ms, 4000 in the game
#define FREEZE_LIMIT    300     // ms, 12000 in the game

static int checks = 0, failed = 0;

static void check(bool ok, const std::string& text)
{
    checks++;
    if (!ok) {
        failed++;
        printf("FAIL %s\n", text.c_str());
    }
}

static std::string number(long value)
{
    return std::to_string(value);
}

// ------------------------------------------------------------------------------------------------------------- render thread

// The events of the game (R_CreateRenderThread, 004623f0)
static HANDLE renderOwnsDevice;     // 00d528a4, manual reset: the render thread may draw
static HANDLE renderWake;           // 00d528a8, auto reset: there is work for the render thread
static HANDLE renderAnswered;       // 00d528ec, auto reset: the render thread gave the device to the main thread

static DWORD renderFrameTime;       // how long the frame takes that the render thread draws when it is asked for the device
static bool renderFrozen;           // it never answers

/** One pass of the loop of the render thread (RB_RenderThread, gfx 10034370). */
static DWORD WINAPI renderThread(LPVOID)
{
    WaitForSingleObject(renderWake, INFINITE);
    Sleep(renderFrameTime);
    if (renderFrozen) {
        WaitForSingleObject(renderOwnsDevice, INFINITE);
        return 0;
    }
    // 00462540
    SetEvent(renderAnswered);
    WaitForSingleObject(renderOwnsDevice, INFINITE);
    return 0;
}

static int reportsStarted, reportsSent, messages, restarts;
static bool errorDialogOpen;
static DWORD reportTime;            // time to load the symbols and take the stacks
static DWORD messageTime;           // time the player needs to close the message box

static bool hookIsErrorDialogOpen() { return errorDialogOpen; }
static void hookReport(bool (*isStillFrozen)())
{
    reportsStarted++;
    Sleep(reportTime);
    if (isStillFrozen())
        reportsSent++;
}
static void hookShowMessage() { messages++; Sleep(messageTime); }
static void hookRestart() { restarts++; }

static const freeze_watch_renderHooks_t hooks = { hookIsErrorDialogOpen, hookReport, hookShowMessage, hookRestart };

/** The main thread takes the device from a render thread that needs frameTime for its frame, like sub_004624a0. */
static freeze_watch_renderResult_e takeDevice(DWORD frameTime, bool frozen)
{
    renderOwnsDevice = CreateEventA(NULL, TRUE, TRUE, NULL);
    renderWake = CreateEventA(NULL, FALSE, FALSE, NULL);
    renderAnswered = CreateEventA(NULL, FALSE, FALSE, NULL);
    renderFrameTime = frameTime;
    renderFrozen = frozen;
    reportsStarted = reportsSent = messages = restarts = 0;
    reportTime = 150;
    HANDLE thread = CreateThread(NULL, 0, renderThread, NULL, 0, NULL);

    ResetEvent(renderOwnsDevice);
    SetEvent(renderWake);
    freeze_watch_renderResult_e result = freeze_watch_waitForRenderThread(renderAnswered, RENDER_TIMEOUT, &hooks);

    // A signal that is left would end the next wait at once, while the render thread still draws
    bool signalLeft = WaitForSingleObject(renderAnswered, 0) == WAIT_OBJECT_0;
    if (result != FREEZE_WATCH_RENDER_RESTARTED)
        check(!signalLeft, "the answer of the render thread is used up");

    // The main thread gives the device back, the render thread ends
    SetEvent(renderOwnsDevice);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    CloseHandle(renderOwnsDevice);
    CloseHandle(renderWake);
    CloseHandle(renderAnswered);
    return result;
}

static void checkRender(const std::string& name, freeze_watch_renderResult_e result, freeze_watch_renderResult_e wantedResult,
    int wantedSent, int wantedMessages, int wantedRestarts)
{
    check(result == wantedResult, name + ": result " + number(result) + ", wanted " + number(wantedResult));
    check(reportsSent == wantedSent, name + ": " + number(reportsSent) + " freeze reports sent, wanted " + number(wantedSent));
    check(messages == wantedMessages, name + ": " + number(messages) + " message boxes 'has frozen', wanted " + number(wantedMessages));
    check(restarts == wantedRestarts, name + ": " + number(restarts) + " restarts of the renderer, wanted " + number(wantedRestarts));
}

static void testRenderThread()
{
    errorDialogOpen = false;
    messageTime = 0;

    freeze_watch_renderResult_e result = takeDevice(20, false);
    checkRender("fast frame", result, FREEZE_WATCH_RENDER_ANSWERED, 0, 0, 0);
    check(reportsStarted == 0, "fast frame: no report is started");

    // The report of hwid2 125a26: the render thread had answered when the stacks of the report were taken
    result = takeDevice(RENDER_TIMEOUT + 60, false);
    checkRender("frame a bit slower than the timeout", result, FREEZE_WATCH_RENDER_SLOW, 0, 0, 0);

    messageTime = 300;
    result = takeDevice(RENDER_TIMEOUT + 300, false);
    checkRender("frame that ends while the message box is open", result, FREEZE_WATCH_RENDER_SLOW, 1, 1, 0);

    messageTime = 0;
    result = takeDevice(0, true);
    checkRender("frozen render thread", result, FREEZE_WATCH_RENDER_RESTARTED, 1, 1, 1);

    errorDialogOpen = true;
    result = takeDevice(RENDER_TIMEOUT + 300, false);
    checkRender("render thread shows a fatal error", result, FREEZE_WATCH_RENDER_ANSWERED, 0, 0, 0);
    errorDialogOpen = false;
}

// ------------------------------------------------------------------------------------------------------------- main thread

#define FILE_SIZE   (64 * 1024)
#define CHUNK_SIZE  (4 * 1024)      // buffer of a FILE of the game, one ReadFile each

static HANDLE createFile()
{
    char folder[MAX_PATH], path[MAX_PATH];
    GetTempPathA(sizeof(folder), folder);
    GetTempFileNameA(folder, "frz", 0, path);
    HANDLE file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    static char data[FILE_SIZE];
    DWORD written = 0;
    WriteFile(file, data, sizeof(data), &written, NULL);
    SetFilePointer(file, 0, NULL, FILE_BEGIN);
    return file;
}

/** Reads the file like the game on a slow disk: every read of a chunk takes 50 ms. Returns the number of bytes read. */
static DWORD readSlowly(HANDLE file, bool* frozenWhileRead)
{
    static char buffer[CHUNK_SIZE];
    DWORD total = 0, read = 0;
    do {
        Sleep(50);
        if (!freeze_watch_readFile(file, buffer, sizeof(buffer), &read, NULL))
            break;
        total += read;
        if (frozenWhileRead && freeze_watch_isFrozen(FREEZE_LIMIT, NULL))
            *frozenWhileRead = true;
    } while (read > 0);
    return total;
}

static DWORD WINAPI soundThread(LPVOID file)
{
    readSlowly((HANDLE)file, NULL);
    return 0;
}

static void testMainThread()
{
    freeze_watch_setMainThread(GetCurrentThreadId());
    DWORD frozenMs = 0;

    // A load that takes 16 * 50 ms without a frame (FS_Restart, the menus, the map), reports of hwid2 79120e and f7783e
    HANDLE file = createFile();
    bool frozen = false;
    freeze_watch_heartbeat();
    DWORD total = readSlowly(file, &frozen);
    CloseHandle(file);
    check(total == FILE_SIZE, "slow load: " + number(total) + " bytes read, wanted " + number(FILE_SIZE));
    check(!frozen, "slow load: the main thread reads files, it is not frozen");

    // Nothing is read and no frame ends
    freeze_watch_heartbeat();
    Sleep(FREEZE_LIMIT + 100);
    check(freeze_watch_isFrozen(FREEZE_LIMIT, &frozenMs), "frozen main thread: found after the limit");
    check(frozenMs > FREEZE_LIMIT && frozenMs < FREEZE_LIMIT + 1000, "frozen main thread: frozen for " + number(frozenMs) + " ms");
    check(freeze_watch_isStillFrozen(), "frozen main thread: still frozen when the report is made");

    // The main thread continued while the report was made
    Sleep(20);
    freeze_watch_heartbeat();
    check(!freeze_watch_isStillFrozen(), "main thread that continued: not frozen any more");
    check(!freeze_watch_isFrozen(FREEZE_LIMIT, NULL), "main thread that continued: the time starts again");

    // Another thread of the game reads a file (streamed sound), the main thread is frozen
    file = createFile();
    freeze_watch_heartbeat();
    HANDLE thread = CreateThread(NULL, 0, soundThread, file, 0, NULL);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    CloseHandle(file);
    check(freeze_watch_isFrozen(FREEZE_LIMIT, NULL), "frozen main thread: found while another thread reads a file");
}

int main()
{
    setvbuf(stdout, NULL, _IONBF, 0);
    testRenderThread();
    testMainThread();
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
