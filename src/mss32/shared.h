// shared.h
#ifndef SHARED_H
#define SHARED_H

#include <windows.h>
#include <stdio.h>  // For snprintf

#include "../shared/shared.h"
#include "../shared/cod2_common.h"
#include "main.h"
#include "hook.h"

#define APP_MODULE_NAME "mss32.dll"

// Set a human-readable name on a thread, visible in debuggers (WinDbg, x64dbg, VS).
// Uses SetThreadDescription (Win10 1607+). Safe no-op on older Windows.
static inline void thread_setName(HANDLE h, const wchar_t* name) {
    typedef HRESULT (WINAPI *PFN)(HANDLE, PCWSTR);
    static PFN pfn = (PFN)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "SetThreadDescription");
    if (pfn) pfn(h, name);
}

// True on a thread other than the main thread of the game (it owns the game window), like !Sys_IsMainThread (00462580), but false
// before the engine has stored the main thread id (00d528d8 threadId, 0 until then), when only the main thread runs.
static inline bool thread_isNotMain() {
    DWORD mainThreadId = *(volatile DWORD*)0x00d528d8;
    return mainThreadId != 0 && GetCurrentThreadId() != mainThreadId;
}

// Clock of QueryPerformanceCounter: ticks, qpc_getFrequency of them per second (read once when the DLL is loaded, it does
// not change while the system runs), and conversions of a number of ticks (whole ms / us: the rest is dropped).
long long qpc_getTicks();
long long qpc_getFrequency();
long long qpc_ticksToMsec(long long ticks);
long long qpc_ticksToUsec(long long ticks);
double qpc_ticksToMsecPrecise(long long ticks);

void getErrorMessage(DWORD errorCode, char* buffer, size_t bufferSize);
void showErrorBox(const char *file, const char *function, int line, const char *format, ...);
void showErrorBoxWithLastError(const char *file, const char *function, int line, const char *format, ...);
void showCoD2ErrorWithLastError(enum errorParm_e code, const char *format, ...);
void showErrorMessage(const char *title, const char *message, ...);

// Macros to preserve __FILE__, __FUNCTION__, and __LINE__
#define SHOW_ERROR(format, ...) \
    showErrorBox(__FILE__, __FUNCTION__, __LINE__, format, ##__VA_ARGS__)

#define SHOW_ERROR_WITH_LAST_ERROR(format, ...) \
    showErrorBoxWithLastError(__FILE__, __FUNCTION__, __LINE__, format, ##__VA_ARGS__)



#endif // SHARED_H
