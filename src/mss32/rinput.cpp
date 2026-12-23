#include "rinput.h"

#include "shared.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_client.h"

#define RINPUT_WINDOW_CLASS "CoD2_Rinput"
#define RINPUT_SAMPLE_COUNT 10  // 10 intervals of 100ms = 1 second

static dvar_t*          m_rinput;           // 0 = off, 1 = dedicated thread, 2 = main window of the game
static dvar_t*          m_rinput_hz;
static dvar_t*          m_rinput_hz_max;

// The method that is registered now (values of m_rinput, 0 = none). Not the value of the cvar: the console and the config
// change only its latched value, a menu changes both at once.
static int              rinput_method = 0;

// Mouse movement since the last frame and the count of all messages, written by the thread in method 1
static CRITICAL_SECTION rinput_lock;
static long             rinput_x = 0;
static long             rinput_y = 0;
static long             rinput_cnt = 0;

// Dedicated thread (method 1)
static long             rinput_activated = 0;
static LPVOID           rinput_error = NULL;
static HWND             rinput_window = NULL;
static HANDLE           rinput_threadHandle = NULL;

// Variables for measuring input rate
static long             rinput_inputSamples[RINPUT_SAMPLE_COUNT] = {0};  // Store last 10 measurements
static int              rinput_sampleIndex = 0;
static long             rinput_totalInputCount = 0;  // Rolling sum of last 10 updates
static long             rinput_lastTotalCount = 0;  // Tracks total input messages seen so far


/** Adds the mouse movement of a WM_INPUT message. Called from the thread (method 1) or from the main window (method 2). */
void rinput_onInput(LPARAM lParam) {
    RAWINPUT raw;
    UINT size = sizeof(raw);

    if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
        return;
    if (raw.header.dwType != RIM_TYPEMOUSE)
        return;

    EnterCriticalSection(&rinput_lock);
    rinput_x += raw.data.mouse.lLastX;
    rinput_y += raw.data.mouse.lLastY;
    rinput_cnt++;
    LeaveCriticalSection(&rinput_lock);
}


/** Registers the raw input of the mouse for the window, or removes it (RIDEV_REMOVE, Windows refuses it with a window). */
static bool rinput_registerMouse(DWORD flags, HWND window) {
    RAWINPUTDEVICE rid;
    rid.usUsagePage = 0x01;  // Generic desktop controls
    rid.usUsage = 0x02;      // Mouse
    rid.dwFlags = flags;     // 0 = default behavior (foreground capture)
    rid.hwndTarget = window;
    return RegisterRawInputDevices(&rid, 1, sizeof(rid));
}


/** Window procedure of the hidden window of the thread. */
static LRESULT CALLBACK rinput_windowProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INPUT) {
        rinput_onInput(lParam);
        return 0;
    }
    return DefWindowProc(hWnd, message, wParam, lParam);
}


/** Dedicated thread that handles the raw input messages (method 1). Ends with WM_QUIT, or at once with rinput_error set. */
static DWORD WINAPI rinput_thread(LPVOID lpParam) {
    thread_setName(GetCurrentThread(), L"CoD2x RawInput");

    // Register the window class
    WNDCLASSEX wcex;
    memset(&wcex, 0, sizeof(WNDCLASSEX));
    wcex.cbSize = sizeof(WNDCLASSEX);
    wcex.lpfnWndProc = rinput_windowProc;
    wcex.lpszClassName = RINPUT_WINDOW_CLASS;

    if (!RegisterClassEx(&wcex)) {
        InterlockedExchangePointer(&rinput_error, (PVOID)"Failed to register raw input device.\nFailed to register input class!");
        return 1;
    }

    // Create a hidden "fake" window
    rinput_window = CreateWindowEx(0, RINPUT_WINDOW_CLASS, RINPUT_WINDOW_CLASS, 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    if (!rinput_window) {
        UnregisterClassA(RINPUT_WINDOW_CLASS, NULL);
        InterlockedExchangePointer(&rinput_error, (PVOID)"Failed to register raw input device.\nFailed to create input window!");
        return 1;
    }

    // Register raw input for this window
    if (!rinput_registerMouse(0, rinput_window)) {
        DestroyWindow(rinput_window);
        rinput_window = NULL;
        UnregisterClassA(RINPUT_WINDOW_CLASS, NULL);
        InterlockedExchangePointer(&rinput_error, (PVOID)"Failed to register raw input device.");
        return 1;
    }

    InterlockedExchange(&rinput_activated, 1);

    // Message loop (dedicated to raw input)
    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_QUIT) {
            break;
        }
        DispatchMessage(&msg);
    }

    // Destroy window and unregister class
    DestroyWindow(rinput_window);
    rinput_window = NULL;
    UnregisterClassA(RINPUT_WINDOW_CLASS, NULL);

    return 0;
}


/** Waits for the end of the thread and closes its handle. */
static void rinput_closeThread() {
    WaitForSingleObject(rinput_threadHandle, INFINITE);
    CloseHandle(rinput_threadHandle);
    rinput_threadHandle = NULL;
}

/** Starts the thread and waits until it receives the raw input. Returns NULL, or the error. */
static const char* rinput_startThread() {
    InterlockedExchange(&rinput_activated, 0);
    InterlockedExchangePointer(&rinput_error, NULL);

    rinput_threadHandle = CreateThread(NULL, 0, rinput_thread, NULL, 0, NULL);
    if (!rinput_threadHandle)
        return "Failed to register raw input device.\nFailed to create input thread!";

    while (InterlockedCompareExchange(&rinput_activated, 0, 0) == 0) {
        const char* error = (const char*)InterlockedCompareExchangePointer(&rinput_error, NULL, NULL);
        if (error) {
            rinput_closeThread();
            return error;
        }
        Sleep(1);
    }
    return NULL;
}


/** Sets the mouse movement to 0. */
static void rinput_resetOffset() {
    EnterCriticalSection(&rinput_lock);
    rinput_x = 0;
    rinput_y = 0;
    LeaveCriticalSection(&rinput_lock);
}

/** Registers the raw input with the method (1 or 2). If it fails, m_rinput is set to 0 and the game shows the error. */
static void rinput_register(int method) {
    const char* error = NULL;

    rinput_resetOffset();

    // Detection of Rinput software
    // If the game is already running with Rinput, don't allow to register another instance
    if (FindWindow("Rinput", NULL) != NULL) {
        error = "Couldn't register raw input device.\nAnother instance of raw input is already running\n\nm_rinput was set to 0.";

    // Method 1: Dedicated thread for raw input messages
    } else if (method == 1) {
        error = rinput_startThread();

    // Method 2: Directly in the main game window
    } else if (!rinput_registerMouse(0, win_hwnd)) {
        error = "Failed to register raw input device.";
    }

    if (error) {
        Dvar_SetInt(m_rinput, 0);
        Com_Error(ERR_DROP, "%s", error);
        return;
    }

    rinput_method = method;
    Com_Printf("Registered raw input device (%s method)\n", method == 1 ? "dedicated thread" : "main window");
}

/** Removes the registered raw input, if there is any. */
static void rinput_unregister() {
    if (rinput_method == 0)
        return;

    if (rinput_method == 1) {
        // Post a quit message to break the message loop
        PostMessage(rinput_window, WM_QUIT, 0, 0);
        rinput_closeThread();
    } else {
        rinput_registerMouse(RIDEV_REMOVE, NULL);
    }

    Com_Printf("Unregistered raw input device (%s method)\n", rinput_method == 1 ? "dedicated thread" : "main window");
    rinput_method = 0;
}


/**
 * Called when the main window is destroyed. In method 2 the raw input is tied to the main window, which is created again
 * (vid_restart). The frame loop registers the raw input again for the new window.
 */
void rinput_onMainWindowDestroy() {
    rinput_unregister();
}


/** True if the mouse movement is read from the raw input. */
bool rinput_isEnabled() {
    return rinput_method > 0;
}

/** Gives the mouse movement since the last call. */
void rinput_getLastOffset(long* x, long* y) {
    EnterCriticalSection(&rinput_lock);
    *x = rinput_x;
    *y = rinput_y;
    rinput_x = 0;
    rinput_y = 0;
    LeaveCriticalSection(&rinput_lock);
}


/** Measures the input rate of the last second, shown by m_rinput_hz and m_rinput_hz_max. */
static void rinput_updateRate() {
    static LONGLONG lastUpdateTime = 0;

    // Get current time
    LONGLONG now = qpc_getTicks();
    // 64 bit: the first difference is the whole uptime of Windows, it does not fit in a long after 24.8 days
    LONGLONG elapsedTime = qpc_ticksToMsec(now - lastUpdateTime);

    // Check if 100ms have passed
    if (elapsedTime < 100)
        return;
    lastUpdateTime = now;

    // Get the new raw input messages received since last update
    EnterCriticalSection(&rinput_lock);
    long newMessages = rinput_cnt - rinput_lastTotalCount;
    rinput_lastTotalCount = rinput_cnt;  // Update tracker
    LeaveCriticalSection(&rinput_lock);

    // Subtract the oldest sample from the total and add the latest one
    rinput_totalInputCount -= rinput_inputSamples[rinput_sampleIndex];
    rinput_inputSamples[rinput_sampleIndex] = newMessages;  // Store new sample
    rinput_totalInputCount += newMessages;  // Update total

    // Move to next sample slot
    rinput_sampleIndex = (rinput_sampleIndex + 1) % RINPUT_SAMPLE_COUNT;

    // If no movement is detected, clear the buffer
    if (newMessages == 0) {
        rinput_totalInputCount = 0;  // Force zero to stop displaying old values
        memset(rinput_inputSamples, 0, sizeof(rinput_inputSamples));  // Clear stored samples
    }

    // Display the updated input rate
    Dvar_SetInt(m_rinput_hz, rinput_totalInputCount);

    // Update max input rate
    if (rinput_totalInputCount > m_rinput_hz_max->value.integer) {
        Dvar_SetInt(m_rinput_hz_max, rinput_totalInputCount);
    }
}

/** Called every frame before the mouse movement is processed. */
void rinput_mouseLoop() {
    // If the raw input cvar has been modified, or the main window was created again
    int method = m_rinput->latchedValue.integer;
    if (method != rinput_method) {

        Dvar_SetInt(m_rinput_hz, 0);
        Dvar_SetInt(m_rinput_hz_max, 0);

        // Unregister first
        rinput_unregister();

        if (method > 0) {
            rinput_register(method);
        }
    }

    // The latched value is used at once
    if (m_rinput->value.integer != method) {
        Dvar_SetInt(m_rinput, method);
    }

    if (rinput_method > 0) {
        rinput_updateRate();
    }
}


/**
 * Called before the DLL is unloaded (hot reload). The window class of the thread would stay registered and the new DLL could
 * not register it again.
 */
void rinput_unload() {
    rinput_unregister();
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void rinput_init() {
    m_rinput = Dvar_RegisterInt("m_rinput", 0, 0, 2, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_LATCH | DVAR_CHANGEABLE_RESET));

    m_rinput_hz = Dvar_RegisterInt("m_rinput_hz", 0, 0, INT32_MAX, (enum dvarFlags_e)(DVAR_ROM | DVAR_CHANGEABLE_RESET));
    m_rinput_hz_max = Dvar_RegisterInt("m_rinput_hz_max", 0, 0, INT32_MAX, (enum dvarFlags_e)(DVAR_ROM | DVAR_CHANGEABLE_RESET));
}

/** Called before the entry point is called. Used to patch the memory. */
void rinput_patch() {
    InitializeCriticalSection(&rinput_lock);
}
