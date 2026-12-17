#include "system_trace.h"

#include <windows.h>
#include <stddef.h>
#include <evntrace.h>
#include <evntcons.h>
#include <tlhelp32.h>

#include "shared.h"
#include "system.h"

/*
 * Kernel trace of Windows (ETW), used by the recording of the lagometer when the game runs as administrator. It is the
 * only way to know exactly who took the processor from the game:
 *  - thread switches (CSwitch): a thread of the game was taken off its processor while it was ready to run -> the
 *    program whose thread got the processor. A thread that started to wait on its own (lock, disk, sleep) is counted apart.
 *  - interrupt routines of drivers (DPC, ISR): nothing else runs on that processor while they run -> the driver, found
 *    by the address of the routine in the list of the loaded kernel modules (image events)
 * Only the time inside late frames is counted (system_trace_addFrame): the frame limit of the game gives the processor
 * away all the time (Sleep(0)), so outside of them a switch means nothing. The events come up to a second later
 * than the frames, on a thread of their own.
 * The session is a system one: it keeps running when the game dies, so it is stopped at the next start (system_trace_init).
 */

#define SYSTEM_TRACE_SESSION        L"CoD2x Lagometer"
#define SYSTEM_TRACE_MAX_BUFFERS    251     // an odd number on purpose, see system_trace_stopOwnKernelLogger
#define SYSTEM_TRACE_FRAMES         4096    // late frames kept for the events (power of 2)
#define SYSTEM_TRACE_LONG_USEC      500     // interrupt routine that is too long
#define SYSTEM_TRACE_THREAD_MAP     65536   // power of 2
#define SYSTEM_TRACE_PROGRAMS       64
#define SYSTEM_TRACE_PIDS           256
#define SYSTEM_TRACE_IMAGES         768
#define SYSTEM_TRACE_ROUTINES       256     // power of 2

#ifndef EVENT_TRACE_SYSTEM_LOGGER_MODE
#define EVENT_TRACE_SYSTEM_LOGGER_MODE  0x02000000  // Windows 8: a kernel session with its own name
#endif
#ifndef PROCESS_TRACE_MODE_RAW_TIMESTAMP
#define PROCESS_TRACE_MODE_RAW_TIMESTAMP 0x00001000
#endif
#ifndef EVENT_HEADER_FLAG_64_BIT_HEADER
#define EVENT_HEADER_FLAG_64_BIT_HEADER 0x0020
#endif

static const GUID system_trace_guidSession  = { 0x6c0d2a51, 0x7b3e, 0x4f0a, { 0x9c, 0x15, 0x2e, 0x44, 0x1b, 0x70, 0xc0, 0xd2 } };
static const GUID system_trace_guidKernel   = { 0x9e814aad, 0x3204, 0x11d2, { 0x9a, 0x82, 0x00, 0x60, 0x08, 0xa8, 0x69, 0x39 } };
static const GUID system_trace_guidThread   = { 0x3d6fa8d1, 0xfe05, 0x11d0, { 0x9d, 0xda, 0x00, 0xc0, 0x4f, 0xd7, 0xba, 0x7c } };
static const GUID system_trace_guidPerfInfo = { 0xce1dbfb4, 0x137e, 0x4da6, { 0x87, 0xb0, 0x3f, 0x59, 0xaa, 0x10, 0x2c, 0xbc } };
static const GUID system_trace_guidImage    = { 0x2cb15d1d, 0x5fc1, 0x11d2, { 0xab, 0xe1, 0x00, 0xa0, 0xc9, 0x11, 0xf5, 0x18 } };

typedef struct {
    EVENT_TRACE_PROPERTIES properties;
    WCHAR name[128];
} system_trace_properties_t;

typedef struct {
    LONGLONG start;
    LONGLONG end;
} system_trace_frame_t;

// A thread of the game
typedef struct {
    DWORD id;                   // 0 = not traced
    bool running;
    int processor;              // processor it runs on
    LONGLONG outTime;           // time it was taken off the processor, 0 = not known
    DWORD outBy;                // thread that got the processor
    bool outWaiting;            // it started to wait on its own
    int outReason;              // KWAIT_REASON
} system_trace_thread_t;

typedef struct {
    char name[SYSTEM_TRACE_NAME];
    LONGLONG ticks;
    int count;
} system_trace_programStat_t;

typedef struct {
    ULONGLONG base;
    ULONGLONG size;
    char name[SYSTEM_TRACE_NAME];
    LONGLONG totalTicks;
    LONGLONG lateTicks;
    LONGLONG longestTicks;
    int longCount;
} system_trace_image_t;

static bool system_trace_lockReady;
static CRITICAL_SECTION system_trace_lock;
static HANDLE system_trace_threadHandle;
static volatile bool system_trace_running;
static const WCHAR* system_trace_sessionName;
static DWORD system_trace_error;
static LONGLONG system_trace_frequency;
static int system_trace_costMsec;       // processor time of the trace thread
static int system_trace_eventsLost;     // of the stopped session

// Late frames, written by the main thread and read by the trace thread
static system_trace_frame_t system_trace_frames[SYSTEM_TRACE_FRAMES];
static volatile LONG system_trace_frameCount;

// Guarded by system_trace_lock
static system_trace_thread_t system_trace_threads[SYSTEM_TRACE_THREADS];
static system_trace_programStat_t system_trace_programs[SYSTEM_TRACE_THREADS][SYSTEM_TRACE_PROGRAMS];
static LONGLONG system_trace_waitTicks[SYSTEM_TRACE_THREADS];
static LONGLONG system_trace_pageInTicks[SYSTEM_TRACE_THREADS];
static system_trace_image_t system_trace_images[SYSTEM_TRACE_IMAGES];   // [0] = routines of no known module
static int system_trace_imageCount;
static LONGLONG system_trace_events;

// Used only by the trace thread
static DWORD system_trace_mapThread[SYSTEM_TRACE_THREAD_MAP];
static DWORD system_trace_mapProcess[SYSTEM_TRACE_THREAD_MAP];
static struct { DWORD pid; char name[SYSTEM_TRACE_NAME]; } system_trace_pids[SYSTEM_TRACE_PIDS];
static int system_trace_pidCount;
static struct { ULONGLONG routine; int image; int imageCount; } system_trace_routines[SYSTEM_TRACE_ROUTINES];


static void system_trace_fillProperties(system_trace_properties_t* p, bool systemLogger)
{
    memset(p, 0, sizeof(*p));
    p->properties.Wnode.BufferSize = sizeof(*p);
    p->properties.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    p->properties.Wnode.ClientContext = 1;      // times of QueryPerformanceCounter
    p->properties.Wnode.Guid = systemLogger ? system_trace_guidSession : system_trace_guidKernel;
    p->properties.LogFileMode = EVENT_TRACE_REAL_TIME_MODE | (systemLogger ? EVENT_TRACE_SYSTEM_LOGGER_MODE : 0);
    p->properties.EnableFlags = EVENT_TRACE_FLAG_CSWITCH | EVENT_TRACE_FLAG_DPC | EVENT_TRACE_FLAG_INTERRUPT |
                                EVENT_TRACE_FLAG_THREAD | EVENT_TRACE_FLAG_PROCESS | EVENT_TRACE_FLAG_IMAGE_LOAD;
    p->properties.BufferSize = 64;              // KB
    p->properties.MinimumBuffers = 64;
    p->properties.MaximumBuffers = SYSTEM_TRACE_MAX_BUFFERS;
    p->properties.FlushTimer = 1;
    p->properties.LoggerNameOffset = offsetof(system_trace_properties_t, name);
}

// Returns the events the session lost, they can not be asked for any more when it is stopped
static int system_trace_stopSession(const WCHAR* name)
{
    system_trace_properties_t p;

    system_trace_fillProperties(&p, true);
    if (ControlTraceW(0, name, &p.properties, EVENT_TRACE_CONTROL_STOP) != ERROR_SUCCESS) {
        return 0;
    }
    return (int)(p.properties.EventsLost + p.properties.RealTimeBuffersLost);
}

/**
 * Windows 7: stops the kernel session of the system when a game that died left it running. Its name and GUID are the
 * same for every program (xperf ...), so ours is known only by the settings it was started with. True when stopped.
 */
static bool system_trace_stopOwnKernelLogger()
{
    system_trace_properties_t own, p;

    system_trace_fillProperties(&own, false);
    system_trace_fillProperties(&p, false);
    if (ControlTraceW(0, KERNEL_LOGGER_NAMEW, &p.properties, EVENT_TRACE_CONTROL_QUERY) != ERROR_SUCCESS) {
        return false;
    }
    // Not compared: MinimumBuffers (raised on many processors) and the whole LogFileMode (Windows adds its own bits)
    if (!(p.properties.LogFileMode & EVENT_TRACE_REAL_TIME_MODE) ||
        p.properties.EnableFlags != own.properties.EnableFlags ||
        p.properties.BufferSize != own.properties.BufferSize ||
        p.properties.MaximumBuffers != own.properties.MaximumBuffers ||
        p.properties.FlushTimer != own.properties.FlushTimer) {
        return false;
    }
    return ControlTraceW(0, KERNEL_LOGGER_NAMEW, &own.properties, EVENT_TRACE_CONTROL_STOP) == ERROR_SUCCESS;
}

// Time inside the late frames
static LONGLONG system_trace_getLateTicks(LONGLONG start, LONGLONG end)
{
    LONG count = system_trace_frameCount;
    LONGLONG ticks = 0;

    for (LONG i = count - 1; i >= 0 && i > count - SYSTEM_TRACE_FRAMES; i--) {
        const system_trace_frame_t* frame = &system_trace_frames[i & (SYSTEM_TRACE_FRAMES - 1)];
        if (frame->end <= start) {
            break;
        }
        if (frame->start < end) {
            ticks += (end < frame->end ? end : frame->end) - (start > frame->start ? start : frame->start);
        }
    }
    return ticks;
}

static void system_trace_setThreadProcess(DWORD threadId, DWORD processId)
{
    DWORD index = (threadId >> 2) & (SYSTEM_TRACE_THREAD_MAP - 1);

    for (int i = 0; i < 8; i++) {
        DWORD slot = (index + i) & (SYSTEM_TRACE_THREAD_MAP - 1);
        if (system_trace_mapThread[slot] == threadId || system_trace_mapThread[slot] == 0) {
            index = slot;
            break;
        }
    }
    system_trace_mapThread[index] = threadId;
    system_trace_mapProcess[index] = processId;
}

static DWORD system_trace_getThreadProcess(DWORD threadId)
{
    typedef DWORD (WINAPI *GetProcessIdOfThread_t)(HANDLE thread);
    static GetProcessIdOfThread_t getProcessIdOfThread;
    static bool loaded;
    DWORD index = (threadId >> 2) & (SYSTEM_TRACE_THREAD_MAP - 1);
    DWORD processId = 0xffffffff;

    if (threadId == 0) {
        return 0;       // idle
    }
    for (int i = 0; i < 8; i++) {
        DWORD slot = (index + i) & (SYSTEM_TRACE_THREAD_MAP - 1);
        if (system_trace_mapThread[slot] == threadId) {
            return system_trace_mapProcess[slot];
        }
    }

    // No event of the thread seen: ask Windows, it may still live
    if (!loaded) {
        loaded = true;
        getProcessIdOfThread = (GetProcessIdOfThread_t)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetProcessIdOfThread");
    }
    if (getProcessIdOfThread) {
        HANDLE thread = OpenThread(0x0800 /* THREAD_QUERY_LIMITED_INFORMATION */, FALSE, threadId);
        if (thread) {
            processId = getProcessIdOfThread(thread);
            CloseHandle(thread);
            if (processId == 0) processId = 0xffffffff;
        }
    }
    system_trace_setThreadProcess(threadId, processId);
    return processId;
}

// File name of the process ("chrome.exe")
static const char* system_trace_getProcessName(DWORD processId)
{
    typedef BOOL (WINAPI *QueryFullProcessImageNameA_t)(HANDLE process, DWORD flags, LPSTR name, PDWORD size);
    static QueryFullProcessImageNameA_t queryFullProcessImageName;
    static bool loaded;
    char path[MAX_PATH];
    DWORD size = sizeof(path);

    if (processId == 0) return "(nothing, idle)";
    if (processId == 4) return "System";
    if (processId == 0xffffffff) return "(a program that ended)";

    for (int i = 0; i < SYSTEM_TRACE_PIDS; i++) {
        if (system_trace_pids[i].pid == processId) {
            return system_trace_pids[i].name;
        }
    }

    if (!loaded) {
        loaded = true;
        queryFullProcessImageName = (QueryFullProcessImageNameA_t)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "QueryFullProcessImageNameA");
    }
    int index = system_trace_pidCount++ % SYSTEM_TRACE_PIDS;
    system_trace_pids[index].pid = processId;
    snprintf(system_trace_pids[index].name, SYSTEM_TRACE_NAME, "pid %lu", processId);

    HANDLE process = queryFullProcessImageName ? OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, processId) : NULL;
    bool named = false;
    if (process) {
        if (queryFullProcessImageName(process, 0, path, &size)) {
            const char* file = strrchr(path, '\\');
            snprintf(system_trace_pids[index].name, SYSTEM_TRACE_NAME, "%s", file ? file + 1 : path);
            named = true;
        }
        CloseHandle(process);
    }

    // Processes that can not be opened: services without administrator rights, and the minimal processes of Windows even
    // with them ("Memory Compression", "Registry", "vmmem" of a virtual machine / WSL). The list of all processes names them.
    HANDLE snapshot = named ? INVALID_HANDLE_VALUE : CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32 entry;
        entry.dwSize = sizeof(entry);
        for (BOOL ok = Process32First(snapshot, &entry); ok; ok = Process32Next(snapshot, &entry)) {
            if (entry.th32ProcessID == processId) {
                snprintf(system_trace_pids[index].name, SYSTEM_TRACE_NAME, "%s", entry.szExeFile);
                break;
            }
        }
        CloseHandle(snapshot);
    }
    return system_trace_pids[index].name;
}

static void system_trace_addProgram(int thread, const char* name, LONGLONG ticks)
{
    system_trace_programStat_t* stats = system_trace_programs[thread];
    int i;

    for (i = 0; i < SYSTEM_TRACE_PROGRAMS && stats[i].name[0]; i++) {
        if (strcmp(stats[i].name, name) == 0) {
            break;
        }
    }
    if (i == SYSTEM_TRACE_PROGRAMS) {
        return;
    }
    if (!stats[i].name[0]) {
        snprintf(stats[i].name, SYSTEM_TRACE_NAME, "%s", name);
    }
    stats[i].ticks += ticks;
    stats[i].count++;
}

// CSwitch: the processor went from the old thread to the new one
static void system_trace_onSwitch(DWORD newThread, DWORD oldThread, int oldState, int oldReason, int processor, LONGLONG time)
{
    for (int i = 0; i < SYSTEM_TRACE_THREADS; i++) {
        system_trace_thread_t* thread = &system_trace_threads[i];
        if (!thread->id) {
            continue;
        }
        if (oldThread == thread->id) {
            thread->running = false;
            thread->outTime = time;
            thread->outBy = newThread;
            thread->outWaiting = oldState == 5;     // Waiting, anything else: it was ready to run on
            thread->outReason = oldReason;
        }
        if (newThread == thread->id) {
            if (!thread->running && thread->outTime) {
                LONGLONG ticks = system_trace_getLateTicks(thread->outTime, time);
                if (ticks > 0) {
                    if (thread->outWaiting) {
                        system_trace_waitTicks[i] += ticks;
                        if (thread->outReason == 2 || thread->outReason == 9) {     // PageIn, WrPageIn
                            system_trace_pageInTicks[i] += ticks;
                        }
                    } else {
                        system_trace_addProgram(i, system_trace_getProcessName(system_trace_getThreadProcess(thread->outBy)), ticks);
                    }
                }
            }
            thread->running = true;
            thread->processor = processor;
            thread->outTime = 0;
        }
    }
}

// Kernel module of the address, 0 = not known
static int system_trace_findImage(ULONGLONG address)
{
    int slot = (int)((address >> 4) & (SYSTEM_TRACE_ROUTINES - 1));

    // A routine not found is searched again when modules were added since: the events of a processor can come before
    // the image events of the rundown, the module was not known yet
    if (system_trace_routines[slot].routine == address && system_trace_routines[slot].image < system_trace_imageCount &&
        (system_trace_routines[slot].image || system_trace_routines[slot].imageCount == system_trace_imageCount)) {
        return system_trace_routines[slot].image;
    }
    int image = 0;
    for (int i = 1; i < system_trace_imageCount; i++) {
        if (address >= system_trace_images[i].base && address - system_trace_images[i].base < system_trace_images[i].size) {
            image = i;
            break;
        }
    }
    system_trace_routines[slot].routine = address;
    system_trace_routines[slot].image = image;
    system_trace_routines[slot].imageCount = system_trace_imageCount;
    return image;
}

// DPC / ISR: a routine of a driver ran on the processor from start to end
static void system_trace_onRoutine(ULONGLONG routine, LONGLONG start, LONGLONG end, int processor)
{
    LONGLONG ticks = end - start;
    if (ticks < 0 || ticks > system_trace_frequency * 10) {
        return;
    }
    system_trace_image_t* image = &system_trace_images[system_trace_findImage(routine)];
    const system_trace_thread_t* thread = &system_trace_threads[SYSTEM_TRACE_THREAD_MAIN];

    image->totalTicks += ticks;
    if (ticks > image->longestTicks) image->longestTicks = ticks;
    if (ticks * 1000000 / system_trace_frequency >= SYSTEM_TRACE_LONG_USEC) image->longCount++;
    if (thread->running && thread->processor == processor) {
        image->lateTicks += system_trace_getLateTicks(start, end);
    }
}

// Image load / rundown: a module and where it is in the memory. Only the kernel ones (drivers) are kept.
static void system_trace_onImage(const BYTE* data, int length, int pointerSize)
{
    ULONGLONG base = 0, size = 0;
    int nameOffset = pointerSize * 3 + 32;

    if (length < nameOffset + 4 || system_trace_imageCount >= SYSTEM_TRACE_IMAGES) {
        return;
    }
    memcpy(&base, data, pointerSize);
    memcpy(&size, data + pointerSize, pointerSize);
    if (pointerSize == 8 ? base < 0xffff800000000000ULL : base < 0x80000000ULL) {
        return;
    }
    for (int i = 1; i < system_trace_imageCount; i++) {
        if (system_trace_images[i].base == base) {
            return;
        }
    }

    // File name without the path
    const WCHAR* path = (const WCHAR*)(data + nameOffset);
    int chars = (length - nameOffset) / 2;
    int start = 0, count = 0;
    for (int i = 0; i < chars && path[i]; i++) {
        if (path[i] == L'\\') start = i + 1;
        count = i + 1;
    }

    system_trace_image_t* image = &system_trace_images[system_trace_imageCount++];
    memset(image, 0, sizeof(*image));
    image->base = base;
    image->size = size;
    int n = 0;
    for (int i = start; i < count && n < SYSTEM_TRACE_NAME - 1; i++) {
        image->name[n++] = path[i] < 128 ? (char)path[i] : '?';
    }
    image->name[n] = '\0';
}

static void WINAPI system_trace_onEvent(PEVENT_RECORD record)
{
    const GUID* provider = &record->EventHeader.ProviderId;
    int opcode = record->EventHeader.EventDescriptor.Opcode;
    const BYTE* data = (const BYTE*)record->UserData;
    int length = record->UserDataLength;
    int pointerSize = (record->EventHeader.Flags & EVENT_HEADER_FLAG_64_BIT_HEADER) ? 8 : 4;
    int processor = record->BufferContext.ProcessorNumber;
    LONGLONG time = record->EventHeader.TimeStamp.QuadPart;

    EnterCriticalSection(&system_trace_lock);
    system_trace_events++;

    if (memcmp(provider, &system_trace_guidThread, sizeof(GUID)) == 0) {
        if (opcode == 36 && length >= 24) {
            // CSwitch: NewThreadId, OldThreadId, 4 bytes, OldThreadWaitReason, OldThreadWaitMode, OldThreadState
            DWORD newThread, oldThread;
            memcpy(&newThread, data, 4);
            memcpy(&oldThread, data + 4, 4);
            system_trace_onSwitch(newThread, oldThread, (signed char)data[14], (signed char)data[12], processor, time);
        } else if ((opcode == 1 || opcode == 3) && length >= 8) {
            // Start / rundown of a thread: ProcessId, ThreadId
            DWORD processId, threadId;
            memcpy(&processId, data, 4);
            memcpy(&threadId, data + 4, 4);
            system_trace_setThreadProcess(threadId, processId);
        }
    } else if (memcmp(provider, &system_trace_guidPerfInfo, sizeof(GUID)) == 0) {
        if (opcode >= 66 && opcode <= 69 && length >= 8 + pointerSize) {
            // ThreadedDPC, ISR, DPC, TimerDPC: InitialTime, Routine
            LONGLONG start;
            ULONGLONG routine = 0;
            memcpy(&start, data, 8);
            memcpy(&routine, data + 8, pointerSize);
            system_trace_onRoutine(routine, start, time, processor);
        }
    } else if (memcmp(provider, &system_trace_guidImage, sizeof(GUID)) == 0) {
        if (opcode == 3 || opcode == 10) {
            system_trace_onImage(data, length, pointerSize);
        }
    }
    LeaveCriticalSection(&system_trace_lock);
}

static DWORD WINAPI system_trace_threadProc(LPVOID parameter)
{
    EVENT_TRACE_LOGFILEW log;
    TRACEHANDLE handle;

    (void)parameter;
    memset(&log, 0, sizeof(log));
    log.LoggerName = (LPWSTR)system_trace_sessionName;
    log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD | PROCESS_TRACE_MODE_RAW_TIMESTAMP;
    log.EventRecordCallback = system_trace_onEvent;

    handle = OpenTraceW(&log);
    // INVALID_PROCESSTRACE_HANDLE: INVALID_HANDLE_VALUE, in a 32-bit process 0x00000000ffffffff or all 64 bits set
    if (handle == (TRACEHANDLE)0xffffffffULL || handle == (TRACEHANDLE)-1) {
        system_trace_error = GetLastError();
        system_trace_running = false;
        return 0;
    }
    ProcessTrace(&handle, 1, NULL, NULL);   // returns when the session is stopped
    CloseTrace(handle);
    system_trace_running = false;
    return 0;
}

/** Starts the kernel trace of thread switches and interrupt routines. False when it could not be started (see error of the result). */
bool system_trace_start(DWORD mainThreadId, DWORD renderThreadId)
{
    system_trace_properties_t p;
    TRACEHANDLE session = 0;
    ULONG status;

    if (system_trace_running || system_trace_threadHandle) {
        system_trace_stop();
    }
    if (!system_trace_lockReady) {
        InitializeCriticalSection(&system_trace_lock);
        system_trace_lockReady = true;
    }
    system_trace_frequency = qpc_getFrequency();

    memset(system_trace_threads, 0, sizeof(system_trace_threads));
    memset(system_trace_programs, 0, sizeof(system_trace_programs));
    memset(system_trace_waitTicks, 0, sizeof(system_trace_waitTicks));
    memset(system_trace_pageInTicks, 0, sizeof(system_trace_pageInTicks));
    memset(system_trace_images, 0, sizeof(system_trace_images));
    memset(system_trace_mapThread, 0, sizeof(system_trace_mapThread));
    memset(system_trace_pids, 0, sizeof(system_trace_pids));
    memset(system_trace_routines, 0, sizeof(system_trace_routines));
    snprintf(system_trace_images[0].name, SYSTEM_TRACE_NAME, "(unknown driver)");
    system_trace_imageCount = 1;
    system_trace_events = 0;
    system_trace_frameCount = 0;
    system_trace_threads[SYSTEM_TRACE_THREAD_MAIN].id = mainThreadId;
    system_trace_threads[SYSTEM_TRACE_THREAD_RENDER].id = renderThreadId;
    system_trace_error = 0;
    system_trace_costMsec = 0;
    system_trace_eventsLost = 0;

    if (!SYS_IS_ELEVATED) {
        system_trace_error = ERROR_ACCESS_DENIED;
        return false;
    }

    // A session with our own name (Windows 8 and newer), one left from a game that died is stopped first
    system_trace_sessionName = SYSTEM_TRACE_SESSION;
    system_trace_fillProperties(&p, true);
    status = StartTraceW(&session, system_trace_sessionName, &p.properties);
    if (status == ERROR_ALREADY_EXISTS) {
        system_trace_stopSession(system_trace_sessionName);
        system_trace_fillProperties(&p, true);
        status = StartTraceW(&session, system_trace_sessionName, &p.properties);
    }
    // Windows 7: only the one kernel session of the system, it may be used by another program
    if (status != ERROR_SUCCESS && status != ERROR_ACCESS_DENIED) {
        system_trace_sessionName = KERNEL_LOGGER_NAMEW;
        system_trace_fillProperties(&p, false);
        status = StartTraceW(&session, system_trace_sessionName, &p.properties);
        if (status == ERROR_ALREADY_EXISTS && system_trace_stopOwnKernelLogger()) {
            system_trace_fillProperties(&p, false);
            status = StartTraceW(&session, system_trace_sessionName, &p.properties);
        }
    }
    if (status != ERROR_SUCCESS) {
        system_trace_error = status;
        return false;
    }

    system_trace_running = true;
    system_trace_threadHandle = CreateThread(NULL, 0, system_trace_threadProc, NULL, 0, NULL);
    if (!system_trace_threadHandle) {
        system_trace_error = GetLastError();
        system_trace_running = false;
        system_trace_stopSession(system_trace_sessionName);
        return false;
    }
    thread_setName(system_trace_threadHandle, L"CoD2x SystemTrace");
    return true;
}

void system_trace_stop()
{
    if (!system_trace_threadHandle) {
        return;
    }
    system_trace_eventsLost = system_trace_stopSession(system_trace_sessionName);
    WaitForSingleObject(system_trace_threadHandle, 5000);

    FILETIME created, exited, kernel, user;
    if (GetThreadTimes(system_trace_threadHandle, &created, &exited, &kernel, &user)) {
        ULONGLONG time = (((ULONGLONG)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime) + (((ULONGLONG)user.dwHighDateTime << 32) | user.dwLowDateTime);
        system_trace_costMsec = (int)(time / 10000);
    }
    CloseHandle(system_trace_threadHandle);
    system_trace_threadHandle = NULL;
    system_trace_running = false;
}

/** A late frame of the main thread, times of QueryPerformanceCounter. The events of that time are counted for it. */
void system_trace_addFrame(LONGLONG start, LONGLONG end)
{
    if (!system_trace_running) {
        return;
    }
    system_trace_frame_t* frame = &system_trace_frames[system_trace_frameCount & (SYSTEM_TRACE_FRAMES - 1)];
    frame->start = start;
    frame->end = end;
    InterlockedIncrement(&system_trace_frameCount);
}

static int system_trace_toUsec(LONGLONG ticks)
{
    return system_trace_frequency > 0 ? (int)(ticks * 1000000 / system_trace_frequency) : 0;
}

void system_trace_get(system_trace_result_t* result)
{
    memset(result, 0, sizeof(*result));
    result->error = system_trace_error;
    result->costMsec = system_trace_costMsec;
    result->eventsLost = system_trace_eventsLost;
    if (!system_trace_lockReady) {
        return;
    }

    if (system_trace_running) {
        system_trace_properties_t p;
        system_trace_fillProperties(&p, true);
        if (ControlTraceW(0, system_trace_sessionName, &p.properties, EVENT_TRACE_CONTROL_QUERY) == ERROR_SUCCESS) {
            result->eventsLost = (int)(p.properties.EventsLost + p.properties.RealTimeBuffersLost);
        }
    }

    EnterCriticalSection(&system_trace_lock);
    result->events = (int)(system_trace_events / 1000);

    for (int t = 0; t < SYSTEM_TRACE_THREADS; t++) {
        bool used[SYSTEM_TRACE_PROGRAMS] = {};
        result->waitUsec[t] = system_trace_toUsec(system_trace_waitTicks[t]);
        result->pageInUsec[t] = system_trace_toUsec(system_trace_pageInTicks[t]);
        for (int n = 0; n < SYSTEM_TRACE_TOP; n++) {
            int best = -1;
            for (int i = 0; i < SYSTEM_TRACE_PROGRAMS && system_trace_programs[t][i].name[0]; i++) {
                if (!used[i] && (best < 0 || system_trace_programs[t][i].ticks > system_trace_programs[t][best].ticks)) best = i;
            }
            if (best < 0) {
                break;
            }
            used[best] = true;
            snprintf(result->programs[t][n].name, SYSTEM_TRACE_NAME, "%s", system_trace_programs[t][best].name);
            result->programs[t][n].usec = system_trace_toUsec(system_trace_programs[t][best].ticks);
            result->programs[t][n].count = system_trace_programs[t][best].count;
        }
    }

    bool usedImages[SYSTEM_TRACE_IMAGES] = {};
    for (int n = 0; n < SYSTEM_TRACE_TOP; n++) {
        int best = -1;
        for (int i = 0; i < system_trace_imageCount; i++) {
            const system_trace_image_t* image = &system_trace_images[i];
            if (usedImages[i] || image->totalTicks == 0) {
                continue;
            }
            if (best < 0 || image->lateTicks > system_trace_images[best].lateTicks ||
                (image->lateTicks == system_trace_images[best].lateTicks && image->totalTicks > system_trace_images[best].totalTicks)) {
                best = i;
            }
        }
        if (best < 0) {
            break;
        }
        usedImages[best] = true;
        snprintf(result->drivers[n].name, SYSTEM_TRACE_NAME, "%s", system_trace_images[best].name);
        result->drivers[n].totalMsec = system_trace_toUsec(system_trace_images[best].totalTicks / 1000);
        result->drivers[n].lateUsec = system_trace_toUsec(system_trace_images[best].lateTicks);
        result->drivers[n].longestUsec = system_trace_toUsec(system_trace_images[best].longestTicks);
        result->drivers[n].longCount = system_trace_images[best].longCount;
    }
    LeaveCriticalSection(&system_trace_lock);
}

/** Stops a trace session left by a game that crashed or was closed while recording. */
void system_trace_init()
{
    if (SYS_IS_ELEVATED) {
        system_trace_stopSession(SYSTEM_TRACE_SESSION);
        system_trace_stopOwnKernelLogger();
    }
}

void system_trace_unload()
{
    system_trace_stop();
    if (system_trace_lockReady) {
        DeleteCriticalSection(&system_trace_lock);
        system_trace_lockReady = false;
    }
}
