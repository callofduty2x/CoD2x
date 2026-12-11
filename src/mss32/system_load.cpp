#include "system_load.h"

#include <windows.h>
#include <stddef.h>
#include <math.h>

#include "shared.h"

/*
 * Which other program takes the processor or the graphics card from the game. Used by the lagometer to name the cause of
 * a FPS drop.
 *
 * A thread takes a snapshot of all processes every SYSTEM_LOAD_PERIOD_MS (and at once when the game asks for it):
 *  - processor time of every process (NtQuerySystemInformation, no rights needed). The difference of two snapshots is
 *    the processor time used in that window. Processes of one program (same file name) are counted together.
 *  - 3D load of the graphics card of every process (performance counter "GPU Engine", Windows 10 1709 and newer)
 * Windows does not tell a program who took its processor time (that needs administrator rights, ETW), so the window
 * only says who was using the processor at that time - the caller has to judge if that explains the lost time.
 * The thread sleeps while nobody calls system_load_keepAlive.
 *
 * Recording (system_load_recordStart): one drop says little, many say a lot. The snapshots are taken every
 * SYSTEM_LOAD_RECORD_MS and for every interval the frame time the game lost in it (told by the main thread) is put next
 * to what every program used in it. Over many intervals this gives per program:
 *  - the correlation of its processor use with the lost time
 *  - the part of the lost time that was lost while it was active, next to the part of the time it was active at all
 * A program that is active in 5 % of the time and in 80 % of the lost time is the cause, even when the computer is far
 * from full. The same is done for the interrupt time of the drivers, the page faults and the file reads of the game.
 */

#define SYSTEM_LOAD_PERIOD_MS       500     // time between two snapshots
#define SYSTEM_LOAD_GPU_PERIOD_MS   1000    // time between two readings of the graphics card load
#define SYSTEM_LOAD_GPU_REOPEN_MS   60000   // the counter is opened again to see new processes
#define SYSTEM_LOAD_IDLE_MS         15000   // measuring stops this long after the last system_load_keepAlive
#define SYSTEM_LOAD_WINDOW_MS       1000    // window of the regular measurement
#define SYSTEM_LOAD_SNAPSHOTS       8       // snapshots kept, 4 s
#define SYSTEM_LOAD_PROGRAMS        2048    // program names with processor time in one window
#define SYSTEM_LOAD_GPU_PROCESSES   128
#define SYSTEM_LOAD_RECORD_MS       100     // shortest time between two snapshots while recording
#define SYSTEM_LOAD_RECORD_MAX_MS   500     // longest one, see SYSTEM_LOAD_RECORD_COST
#define SYSTEM_LOAD_RECORD_COST     20      // the time between two snapshots is at least this many times what one takes (5 % of a processor)
#define SYSTEM_LOAD_STATS           1024    // programs of a recording
#define SYSTEM_LOAD_ACTIVE          0.03    // processors a program uses to count as active (3 % of one)

// Rows of system_load_stats that are not programs
enum {
    SYSTEM_LOAD_STAT_INTERRUPTS,
    SYSTEM_LOAD_STAT_PAGE_FAULTS,
    SYSTEM_LOAD_STAT_FILE_READS,
    SYSTEM_LOAD_STAT_PROGRAMS
};

// SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION, times in 100 ns
typedef struct {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER DpcTime;
    LARGE_INTEGER InterruptTime;
    ULONG InterruptCount;
} system_load_processorInfo_t;
static_assert(sizeof(system_load_processorInfo_t) == 48, "SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION");

#define SystemProcessorPerformanceInformation 8

// What a program (or a row of the enum above) used in the intervals of the recording: y, next to the lost time: x
typedef struct {
    char name[SYSTEM_LOAD_NAME];
    double sumY;
    double sumYY;
    double sumXY;
    double activeLost;              // lost time of the intervals it was active in
    int active;                     // intervals it was active in
    int starts;                     // times a process of it was started
} system_load_stat_t;

// SYSTEM_PROCESS_INFORMATION (x86), only the start of it is used
typedef struct {
    ULONG NextEntryOffset;
    ULONG NumberOfThreads;
    LARGE_INTEGER WorkingSetPrivateSize;
    ULONG HardFaultCount;
    ULONG NumberOfThreadsHighWatermark;
    ULONGLONG CycleTime;
    LARGE_INTEGER CreateTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER KernelTime;
    USHORT ImageNameLength;         // UNICODE_STRING ImageName, in bytes
    USHORT ImageNameMaximumLength;
    WCHAR* ImageNameBuffer;
    LONG BasePriority;
    HANDLE UniqueProcessId;
} system_load_processInfo_t;
static_assert(offsetof(system_load_processInfo_t, UniqueProcessId) == 68, "SYSTEM_PROCESS_INFORMATION");

#define SystemProcessInformation    5
#define STATUS_INFO_LENGTH_MISMATCH ((LONG)0xC0000004)
typedef LONG (WINAPI *NtQuerySystemInformation_t)(ULONG infoClass, PVOID info, ULONG length, PULONG returnLength);

// pdh.dll, loaded at runtime (not on every system)
typedef struct {
    DWORD CStatus;
    union {
        LONG longValue;
        double doubleValue;
        LONGLONG largeValue;
    };
} system_load_pdhValue_t;
typedef struct {
    LPWSTR szName;
    system_load_pdhValue_t FmtValue;
} system_load_pdhItem_t;
static_assert(sizeof(system_load_pdhItem_t) == 24, "PDH_FMT_COUNTERVALUE_ITEM_W");

#define PDH_FMT_DOUBLE              0x00000200
#define PDH_MORE_DATA               ((LONG)0x800007D2)
typedef LONG (WINAPI *PdhOpenQueryW_t)(LPCWSTR dataSource, DWORD_PTR userData, HANDLE* query);
typedef LONG (WINAPI *PdhAddEnglishCounterW_t)(HANDLE query, LPCWSTR path, DWORD_PTR userData, HANDLE* counter);
typedef LONG (WINAPI *PdhCollectQueryData_t)(HANDLE query);
typedef LONG (WINAPI *PdhGetFormattedCounterArrayW_t)(HANDLE counter, DWORD format, LPDWORD bufferSize, LPDWORD itemCount, system_load_pdhItem_t* items);
typedef LONG (WINAPI *PdhCloseQuery_t)(HANDLE query);

typedef struct {
    DWORD pid;
    ULONG hardFaults;
    ULONGLONG cpu;                  // kernel + user time, 100 ns
    char name[SYSTEM_LOAD_NAME];    // file name with the suffix: "python.exe"
} system_load_process_t;

typedef struct {
    int time;                       // 0 = empty
    int count;
    int capacity;
    system_load_process_t* processes;
} system_load_snapshot_t;

typedef struct {
    DWORD pid;
    float percent;
} system_load_gpuProcess_t;

// Sum per program name
typedef struct {
    const char* name;
    double value;
} system_load_sum_t;

static HANDLE system_load_thread;
static HANDLE system_load_event;
static CRITICAL_SECTION system_load_lock;
static bool system_load_started;
static volatile bool system_load_exit;
static volatile int system_load_aliveTime;

// Guarded by system_load_lock
static int system_load_requestId;           // last id given
static int system_load_requestPending;      // id the thread has to measure, 0 = none
static int system_load_requestStart;        // time the window of the request starts
static system_load_t system_load_resultRegular;
static system_load_t system_load_resultRequest;
static bool system_load_resultRegularValid;

// Used only by the thread
static system_load_snapshot_t system_load_snapshots[SYSTEM_LOAD_SNAPSHOTS];
static int system_load_snapshotCount;
static void* system_load_buffer;
static ULONG system_load_bufferSize;
static system_load_sum_t system_load_sums[SYSTEM_LOAD_PROGRAMS];

// Recording
static volatile bool system_load_recording;
static volatile bool system_load_recordReset;       // the thread has to start a new recording
static volatile LONG system_load_recordLostUsec;    // lost time since the last snapshot, added by the main thread
static system_load_record_t system_load_recordResult;   // guarded by system_load_lock
static bool system_load_recordResultValid;
// Used only by the thread
static system_load_stat_t system_load_stats[SYSTEM_LOAD_STATS];
static int system_load_statCount;
static int system_load_recordIntervals;
static double system_load_recordMsec;
static double system_load_recordSumX;
static double system_load_recordSumXX;
static ULONGLONG system_load_recordInterruptTime;   // counters at the last snapshot
static ULONGLONG system_load_recordReadBytes;
static double system_load_recordHardFaults;
static int system_load_recordForeground;
static char system_load_recordForegroundName[SYSTEM_LOAD_NAME];
static double system_load_recordCostUsec;
static double system_load_recordCostListUsec;
static int system_load_recordPeriod = SYSTEM_LOAD_RECORD_MS;    // time between two snapshots
static int system_load_recordResultTime;

static NtQuerySystemInformation_t system_load_ntQuerySystemInformation;

static HMODULE system_load_pdh;
static bool system_load_gpuFailed;
static HANDLE system_load_gpuQuery;
static HANDLE system_load_gpuCounter;
static int system_load_gpuOpenTime;
static int system_load_gpuTime;             // time of the last reading
static bool system_load_gpuValid;
static system_load_gpuProcess_t system_load_gpuProcesses[SYSTEM_LOAD_GPU_PROCESSES];
static int system_load_gpuCount;
static void* system_load_gpuBuffer;
static DWORD system_load_gpuBufferSize;
static PdhOpenQueryW_t system_load_pdhOpenQuery;
static PdhAddEnglishCounterW_t system_load_pdhAddEnglishCounter;
static PdhCollectQueryData_t system_load_pdhCollectQueryData;
static PdhGetFormattedCounterArrayW_t system_load_pdhGetFormattedCounterArray;
static PdhCloseQuery_t system_load_pdhCloseQuery;


// Real time in ms, never 0
static int system_load_milliseconds()
{
    static LARGE_INTEGER frequency, start;
    LARGE_INTEGER now;

    if (frequency.QuadPart == 0) {
        QueryPerformanceCounter(&start);
        QueryPerformanceFrequency(&frequency);
        start.QuadPart -= frequency.QuadPart;
    }
    QueryPerformanceCounter(&now);

    return (int)((now.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart);
}

// Adds the value to the sum of the program name, returns the number of sums
static int system_load_addSum(int count, const char* name, double value)
{
    for (int i = 0; i < count; i++) {
        if (strcmp(system_load_sums[i].name, name) == 0) {
            system_load_sums[i].value += value;
            return count;
        }
    }
    if (count < SYSTEM_LOAD_PROGRAMS) {
        system_load_sums[count].name = name;
        system_load_sums[count].value = value;
        count++;
    }
    return count;
}

// Program with the highest sum
static void system_load_getTopSum(int count, char* name, double* value)
{
    name[0] = '\0';
    *value = 0;
    for (int i = 0; i < count; i++) {
        if (system_load_sums[i].value > *value) {
            *value = system_load_sums[i].value;
            snprintf(name, SYSTEM_LOAD_NAME, "%s", system_load_sums[i].name);
        }
    }
}

// Processor time and name of every process
static bool system_load_takeSnapshot(system_load_snapshot_t* snapshot)
{
    ULONG length = 0;
    LONG status;

    if (!system_load_ntQuerySystemInformation) {
        system_load_ntQuerySystemInformation = (NtQuerySystemInformation_t)(void*)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQuerySystemInformation");
        if (!system_load_ntQuerySystemInformation) {
            return false;
        }
    }

    for (int attempt = 0; attempt < 4; attempt++) {
        if (!system_load_buffer) {
            if (system_load_bufferSize < 0x80000) system_load_bufferSize = 0x80000;
            system_load_buffer = malloc(system_load_bufferSize);
            if (!system_load_buffer) {
                return false;
            }
        }
        status = system_load_ntQuerySystemInformation(SystemProcessInformation, system_load_buffer, system_load_bufferSize, &length);
        if (status != STATUS_INFO_LENGTH_MISMATCH) {
            break;
        }
        free(system_load_buffer);
        system_load_buffer = NULL;
        system_load_bufferSize = length + 0x20000;
    }
    if (status < 0) {
        return false;
    }

    snapshot->time = system_load_milliseconds();
    snapshot->count = 0;

    system_load_processInfo_t* info = (system_load_processInfo_t*)system_load_buffer;
    while (true) {
        ULONGLONG cpu = (ULONGLONG)info->KernelTime.QuadPart + (ULONGLONG)info->UserTime.QuadPart;
        DWORD pid = (DWORD)(ULONG_PTR)info->UniqueProcessId;

        if (pid != 0 && snapshot->count >= snapshot->capacity) {
            int capacity = snapshot->capacity ? snapshot->capacity * 2 : 512;
            void* processes = realloc(snapshot->processes, capacity * sizeof(system_load_process_t));
            if (processes) {
                snapshot->processes = (system_load_process_t*)processes;
                snapshot->capacity = capacity;
            }
        }

        // pid 0 = the idle process
        if (pid != 0 && snapshot->count < snapshot->capacity) {
            system_load_process_t* process = &snapshot->processes[snapshot->count++];
            process->pid = pid;
            process->cpu = cpu;
            process->hardFaults = info->HardFaultCount;

            // File name with the suffix ("python.exe"), so it is clear it is a process (kernel ones like "System" have none)
            char fileName[MAX_PATH];
            int chars = 0;
            if (info->ImageNameBuffer && info->ImageNameLength) {
                chars = WideCharToMultiByte(CP_ACP, 0, info->ImageNameBuffer, info->ImageNameLength / sizeof(WCHAR),
                    fileName, sizeof(fileName) - 1, NULL, NULL);
                if (chars < 0) chars = 0;
            }
            fileName[chars] = '\0';
            if (chars < SYSTEM_LOAD_NAME) {
                snprintf(process->name, SYSTEM_LOAD_NAME, "%s", fileName);
            } else {
                // Too long: the start of the name, ".." and the suffix
                const char* suffix = strrchr(fileName, '.');
                if (!suffix || strlen(suffix) > 8) suffix = "";
                snprintf(process->name, SYSTEM_LOAD_NAME, "%.*s..%s", (int)(SYSTEM_LOAD_NAME - 3 - strlen(suffix)), fileName, suffix);
            }
            if (!process->name[0]) {
                snprintf(process->name, SYSTEM_LOAD_NAME, "pid %lu", pid);
            }
        }

        if (!info->NextEntryOffset) {
            break;
        }
        info = (system_load_processInfo_t*)((char*)info + info->NextEntryOffset);
    }
    return true;
}

// The same process in an older snapshot, NULL = it was started later
static const system_load_process_t* system_load_findProcess(const system_load_snapshot_t* snapshot, const system_load_process_t* process, int index)
{
    if (index < snapshot->count && snapshot->processes[index].pid == process->pid) {
        return strcmp(snapshot->processes[index].name, process->name) == 0 ? &snapshot->processes[index] : NULL;
    }
    for (int i = 0; i < snapshot->count; i++) {
        if (snapshot->processes[i].pid == process->pid) {
            return strcmp(snapshot->processes[i].name, process->name) == 0 ? &snapshot->processes[i] : NULL;
        }
    }
    return NULL;
}

static void system_load_closeGpu()
{
    if (system_load_gpuQuery) {
        system_load_pdhCloseQuery(system_load_gpuQuery);
        system_load_gpuQuery = NULL;
    }
    system_load_gpuValid = false;
}

// 3D load of the graphics card of every process. The value of a counter is the load since the previous reading.
static void system_load_readGpu(int now)
{
    if (system_load_gpuFailed) {
        return;
    }
    if (!system_load_pdh) {
        system_load_pdh = LoadLibraryA("pdh.dll");
        if (system_load_pdh) {
            system_load_pdhOpenQuery = (PdhOpenQueryW_t)(void*)GetProcAddress(system_load_pdh, "PdhOpenQueryW");
            system_load_pdhAddEnglishCounter = (PdhAddEnglishCounterW_t)(void*)GetProcAddress(system_load_pdh, "PdhAddEnglishCounterW");
            system_load_pdhCollectQueryData = (PdhCollectQueryData_t)(void*)GetProcAddress(system_load_pdh, "PdhCollectQueryData");
            system_load_pdhGetFormattedCounterArray = (PdhGetFormattedCounterArrayW_t)(void*)GetProcAddress(system_load_pdh, "PdhGetFormattedCounterArrayW");
            system_load_pdhCloseQuery = (PdhCloseQuery_t)(void*)GetProcAddress(system_load_pdh, "PdhCloseQuery");
        }
        if (!system_load_pdh || !system_load_pdhOpenQuery || !system_load_pdhAddEnglishCounter || !system_load_pdhCollectQueryData ||
            !system_load_pdhGetFormattedCounterArray || !system_load_pdhCloseQuery) {
            system_load_gpuFailed = true;
            return;
        }
    }

    // The list of the processes of the counter is made when it is added
    if (system_load_gpuQuery && now - system_load_gpuOpenTime > SYSTEM_LOAD_GPU_REOPEN_MS) {
        system_load_closeGpu();
    }
    if (!system_load_gpuQuery) {
        if (system_load_pdhOpenQuery(NULL, 0, &system_load_gpuQuery) != 0) {
            system_load_gpuQuery = NULL;
            system_load_gpuFailed = true;
            return;
        }
        if (system_load_pdhAddEnglishCounter(system_load_gpuQuery, L"\\GPU Engine(*)\\Utilization Percentage", 0, &system_load_gpuCounter) != 0) {
            system_load_closeGpu();
            system_load_gpuFailed = true;   // no such counter on this Windows
            return;
        }
        system_load_gpuOpenTime = now;
        system_load_gpuTime = now;
        system_load_pdhCollectQueryData(system_load_gpuQuery);    // first reading, the load is known from the second one
        return;
    }

    if (now - system_load_gpuTime < SYSTEM_LOAD_GPU_PERIOD_MS) {
        return;
    }
    system_load_gpuTime = now;
    if (system_load_pdhCollectQueryData(system_load_gpuQuery) != 0) {
        system_load_gpuValid = false;
        return;
    }

    DWORD size = system_load_gpuBufferSize, count = 0;
    LONG status = system_load_pdhGetFormattedCounterArray(system_load_gpuCounter, PDH_FMT_DOUBLE, &size, &count, (system_load_pdhItem_t*)system_load_gpuBuffer);
    if (status == PDH_MORE_DATA) {
        free(system_load_gpuBuffer);
        system_load_gpuBufferSize = size + 0x4000;
        system_load_gpuBuffer = malloc(system_load_gpuBufferSize);
        if (!system_load_gpuBuffer) {
            system_load_gpuBufferSize = 0;
            return;
        }
        size = system_load_gpuBufferSize;
        status = system_load_pdhGetFormattedCounterArray(system_load_gpuCounter, PDH_FMT_DOUBLE, &size, &count, (system_load_pdhItem_t*)system_load_gpuBuffer);
    }
    if (status != 0) {
        system_load_gpuValid = false;
        return;
    }

    // Instance name: pid_1234_luid_0x00000000_0x0000C1A5_phys_0_eng_0_engtype_3D
    system_load_pdhItem_t* items = (system_load_pdhItem_t*)system_load_gpuBuffer;
    system_load_gpuCount = 0;
    for (DWORD i = 0; i < count; i++) {
        const WCHAR* name = items[i].szName;
        double percent = items[i].FmtValue.doubleValue;
        int j;

        if (!name || wcsncmp(name, L"pid_", 4) != 0 || !wcsstr(name, L"engtype_3D") || !(percent > 0.05)) {
            continue;
        }
        DWORD pid = wcstoul(name + 4, NULL, 10);
        for (j = 0; j < system_load_gpuCount && system_load_gpuProcesses[j].pid != pid; j++) {}
        if (j == system_load_gpuCount) {
            if (system_load_gpuCount >= SYSTEM_LOAD_GPU_PROCESSES) {
                continue;
            }
            system_load_gpuProcesses[system_load_gpuCount].pid = pid;
            system_load_gpuProcesses[system_load_gpuCount].percent = 0;
            system_load_gpuCount++;
        }
        system_load_gpuProcesses[j].percent += (float)percent;
    }
    system_load_gpuValid = true;
}

// Load between the two snapshots
static void system_load_measure(const system_load_snapshot_t* older, const system_load_snapshot_t* newer, system_load_t* load)
{
    DWORD self = GetCurrentProcessId();
    DWORD_PTR processMask = 0, systemMask = 0;
    SYSTEM_INFO systemInfo;
    int sums = 0;
    double value, others = 0;

    memset(load, 0, sizeof(*load));
    load->windowMsec = newer->time - older->time;

    GetSystemInfo(&systemInfo);
    if (GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask)) {
        for (; processMask; processMask &= processMask - 1) load->cores++;
    }
    if (load->cores < 1) load->cores = (int)systemInfo.dwNumberOfProcessors;

    // Processor time
    for (int i = 0; i < newer->count; i++) {
        const system_load_process_t* process = &newer->processes[i];
        const system_load_process_t* before = system_load_findProcess(older, process, i);
        double msec = (double)(process->cpu - ((before && before->cpu <= process->cpu) ? before->cpu : 0)) / 10000.0;

        if (process->pid == self) {
            load->selfHardFaults = (int)(process->hardFaults - (before ? before->hardFaults : 0));
        } else if (msec > 0) {
            others += msec;     // not as int: hundreds of processes with less than 1 ms each
            sums = system_load_addSum(sums, process->name, msec);
        }
    }
    system_load_getTopSum(sums, load->cpuName, &value);
    load->cpuMsec = (int)value;
    load->othersMsec = (int)others;

    // Graphics card
    if (system_load_gpuValid) {
        sums = 0;
        for (int i = 0; i < system_load_gpuCount; i++) {
            if (system_load_gpuProcesses[i].pid == self) {
                continue;
            }
            for (int j = 0; j < newer->count; j++) {
                if (newer->processes[j].pid == system_load_gpuProcesses[i].pid) {
                    // The desktop of Windows draws the picture of the game too (windowed mode), it can not be closed
                    if (_stricmp(newer->processes[j].name, "dwm.exe") == 0) {
                        break;
                    }
                    sums = system_load_addSum(sums, newer->processes[j].name, system_load_gpuProcesses[i].percent);
                    break;
                }
            }
        }
        system_load_getTopSum(sums, load->gpuName, &value);
        load->gpuPercent = (int)value;
    }
}

// Row of the program in the recording, NULL = the table is full
static system_load_stat_t* system_load_getStat(const char* name)
{
    for (int i = SYSTEM_LOAD_STAT_PROGRAMS; i < system_load_statCount; i++) {
        if (strcmp(system_load_stats[i].name, name) == 0) {
            return &system_load_stats[i];
        }
    }
    if (system_load_statCount >= SYSTEM_LOAD_STATS) {
        return NULL;
    }
    system_load_stat_t* stat = &system_load_stats[system_load_statCount++];
    memset(stat, 0, sizeof(*stat));
    snprintf(stat->name, SYSTEM_LOAD_NAME, "%s", name);
    return stat;
}

// One interval: the lost time x next to the use y
static void system_load_addStat(system_load_stat_t* stat, double x, double y, bool active)
{
    stat->sumY += y;
    stat->sumYY += y * y;
    stat->sumXY += x * y;
    if (active) {
        stat->activeLost += x;
        stat->active++;
    }
}

static void system_load_getSuspect(const system_load_stat_t* stat, double averageScale, system_load_suspect_t* suspect)
{
    int n = system_load_recordIntervals;
    double varianceX = n * system_load_recordSumXX - system_load_recordSumX * system_load_recordSumX;
    double varianceY = n * stat->sumYY - stat->sumY * stat->sumY;

    memset(suspect, 0, sizeof(*suspect));
    snprintf(suspect->name, SYSTEM_LOAD_NAME, "%s", stat->name);
    if (n >= 30 && varianceX > 0 && varianceY > 0) {
        suspect->correlation = (float)((n * stat->sumXY - system_load_recordSumX * stat->sumY) / sqrt(varianceX * varianceY));
    }
    if (system_load_recordSumX > 0) suspect->lostPercent = (int)(stat->activeLost * 100.0 / system_load_recordSumX + 0.5);
    if (n > 0) suspect->timePercent = (int)(stat->active * 100.0 / n + 0.5);
    if (system_load_recordMsec > 0) suspect->average = (float)(stat->sumY * averageScale / system_load_recordMsec);
}

// Dpc + interrupt time of all processors, 100 ns
static ULONGLONG system_load_getInterruptTime()
{
    static system_load_processorInfo_t info[64];
    ULONG length = 0;
    ULONGLONG time = 0;

    if (!system_load_ntQuerySystemInformation || system_load_ntQuerySystemInformation(SystemProcessorPerformanceInformation, info, sizeof(info), &length) < 0) {
        return 0;
    }
    for (ULONG i = 0; i < length / sizeof(info[0]); i++) {
        time += (ULONGLONG)info[i].DpcTime.QuadPart + (ULONGLONG)info[i].InterruptTime.QuadPart;
    }
    return time;
}

// Recording: the interval between the two snapshots
static void system_load_recordInterval(const system_load_snapshot_t* older, const system_load_snapshot_t* newer)
{
    DWORD self = GetCurrentProcessId();
    double x = (double)InterlockedExchange(&system_load_recordLostUsec, 0) / 1000.0;
    double msec = (double)(newer->time - older->time);
    ULONGLONG interruptTime = system_load_getInterruptTime();
    IO_COUNTERS io;
    ULONGLONG readBytes = GetProcessIoCounters(GetCurrentProcess(), &io) ? io.ReadTransferCount : 0;
    int sums = 0;

    if (system_load_recordReset) {
        // New recording, this interval only gives the start values
        system_load_recordReset = false;
        memset(system_load_stats, 0, sizeof(system_load_stats));
        snprintf(system_load_stats[SYSTEM_LOAD_STAT_INTERRUPTS].name, SYSTEM_LOAD_NAME, "interrupts");
        snprintf(system_load_stats[SYSTEM_LOAD_STAT_PAGE_FAULTS].name, SYSTEM_LOAD_NAME, "page faults");
        snprintf(system_load_stats[SYSTEM_LOAD_STAT_FILE_READS].name, SYSTEM_LOAD_NAME, "file reads");
        system_load_statCount = SYSTEM_LOAD_STAT_PROGRAMS;
        system_load_recordIntervals = 0;
        system_load_recordMsec = 0;
        system_load_recordSumX = 0;
        system_load_recordSumXX = 0;
        system_load_recordHardFaults = 0;
        system_load_recordForeground = 0;
        system_load_recordResultTime = newer->time;
        system_load_recordForegroundName[0] = '\0';
        system_load_recordInterruptTime = interruptTime;
        system_load_recordReadBytes = readBytes;
        return;
    }
    if (msec <= 0) {
        return;
    }

    system_load_recordIntervals++;
    system_load_recordMsec += msec;
    system_load_recordSumX += x;
    system_load_recordSumXX += x * x;

    // Programs: processor time, and the ones started in the interval
    double faults = 0;
    for (int i = 0; i < newer->count; i++) {
        const system_load_process_t* process = &newer->processes[i];
        const system_load_process_t* before = system_load_findProcess(older, process, i);
        double used = (double)(process->cpu - ((before && before->cpu <= process->cpu) ? before->cpu : 0)) / 10000.0;

        if (process->pid == self) {
            faults = (double)(process->hardFaults - (before ? before->hardFaults : process->hardFaults));
            continue;
        }
        if (!before) {
            system_load_stat_t* stat = system_load_getStat(process->name);
            if (stat) stat->starts++;
        }
        if (used > 0) {
            sums = system_load_addSum(sums, process->name, used);
        }
    }
    for (int i = 0; i < sums; i++) {
        system_load_stat_t* stat = system_load_getStat(system_load_sums[i].name);
        if (stat) {
            system_load_addStat(stat, x, system_load_sums[i].value, system_load_sums[i].value >= msec * SYSTEM_LOAD_ACTIVE);
        }
    }

    // Interrupt routines of the drivers, page faults and file reads of the game
    double interruptMsec = (double)(interruptTime - system_load_recordInterruptTime) / 10000.0;
    double readKb = (double)(readBytes - system_load_recordReadBytes) / 1024.0;
    system_load_recordInterruptTime = interruptTime;
    system_load_recordReadBytes = readBytes;
    system_load_recordHardFaults += faults;
    // Interrupts are on all processors all the time: active from 1 % of all of them
    SYSTEM_INFO systemInfo;
    GetSystemInfo(&systemInfo);
    system_load_addStat(&system_load_stats[SYSTEM_LOAD_STAT_INTERRUPTS], x, interruptMsec, interruptMsec >= msec * 0.01 * systemInfo.dwNumberOfProcessors);
    system_load_addStat(&system_load_stats[SYSTEM_LOAD_STAT_PAGE_FAULTS], x, faults, faults >= 1);
    system_load_addStat(&system_load_stats[SYSTEM_LOAD_STAT_FILE_READS], x, readKb, readKb >= 64);

    // Window of another program in front of the game
    HWND window = GetForegroundWindow();
    DWORD windowPid = 0;
    if (window && GetWindowThreadProcessId(window, &windowPid) && windowPid && windowPid != self) {
        system_load_recordForeground++;
        for (int i = 0; i < newer->count; i++) {
            if (newer->processes[i].pid == windowPid) {
                snprintf(system_load_recordForegroundName, SYSTEM_LOAD_NAME, "%s", newer->processes[i].name);
                break;
            }
        }
    }

    // The result, about once a second
    if (newer->time - system_load_recordResultTime < 1000) {
        return;
    }
    system_load_recordResultTime = newer->time;
    system_load_record_t record;
    memset(&record, 0, sizeof(record));
    record.intervals = system_load_recordIntervals;
    record.periodMsec = (int)(system_load_recordMsec / system_load_recordIntervals + 0.5);
    record.costUsec = (int)system_load_recordCostUsec;
    record.costListUsec = (int)system_load_recordCostListUsec;
    record.cores = (int)systemInfo.dwNumberOfProcessors;
    record.hardFaults = (int)system_load_recordHardFaults;
    record.foregroundPercent = (int)(system_load_recordForeground * 100.0 / system_load_recordIntervals + 0.5);
    snprintf(record.foregroundName, SYSTEM_LOAD_NAME, "%s", system_load_recordForegroundName);
    system_load_getSuspect(&system_load_stats[SYSTEM_LOAD_STAT_INTERRUPTS], 1.0, &record.interrupts);
    system_load_getSuspect(&system_load_stats[SYSTEM_LOAD_STAT_PAGE_FAULTS], 1000.0, &record.pageFaults);
    system_load_getSuspect(&system_load_stats[SYSTEM_LOAD_STAT_FILE_READS], 1000.0, &record.fileReads);

    for (int i = SYSTEM_LOAD_STAT_PROGRAMS; i < system_load_statCount; i++) {
        const system_load_stat_t* stat = &system_load_stats[i];
        system_load_suspect_t suspect;
        int j;

        // Programs started while recording, most often first
        for (j = 0; j < SYSTEM_LOAD_STARTED && stat->starts <= record.startedCount[j]; j++) {}
        if (j < SYSTEM_LOAD_STARTED) {
            for (int k = SYSTEM_LOAD_STARTED - 1; k > j; k--) {
                record.startedCount[k] = record.startedCount[k - 1];
                memcpy(record.startedName[k], record.startedName[k - 1], SYSTEM_LOAD_NAME);
            }
            record.startedCount[j] = stat->starts;
            snprintf(record.startedName[j], SYSTEM_LOAD_NAME, "%s", stat->name);
        }

        // Programs with the highest correlation. One that uses next to nothing is left out.
        system_load_getSuspect(stat, 1.0, &suspect);
        if (suspect.correlation < 0.1f || suspect.average < 0.002f) {
            continue;
        }
        for (j = 0; j < record.suspectCount && suspect.correlation <= record.suspects[j].correlation; j++) {}
        if (j < SYSTEM_LOAD_SUSPECTS) {
            if (record.suspectCount < SYSTEM_LOAD_SUSPECTS) record.suspectCount++;
            for (int k = record.suspectCount - 1; k > j; k--) {
                record.suspects[k] = record.suspects[k - 1];
            }
            record.suspects[j] = suspect;
        }
    }

    EnterCriticalSection(&system_load_lock);
    system_load_recordResult = record;
    system_load_recordResultValid = true;
    LeaveCriticalSection(&system_load_lock);
}

// Newest snapshot taken at the time or before it (not the newest one), otherwise the oldest one
static const system_load_snapshot_t* system_load_findSnapshot(int time)
{
    const system_load_snapshot_t* newest = &system_load_snapshots[(system_load_snapshotCount - 1) % SYSTEM_LOAD_SNAPSHOTS];
    const system_load_snapshot_t* best = NULL;
    const system_load_snapshot_t* oldest = NULL;

    for (int i = 0; i < SYSTEM_LOAD_SNAPSHOTS; i++) {
        const system_load_snapshot_t* snapshot = &system_load_snapshots[i];
        if (!snapshot->time || snapshot == newest) {
            continue;
        }
        if (!oldest || snapshot->time < oldest->time) oldest = snapshot;
        if (snapshot->time <= time && (!best || snapshot->time > best->time)) best = snapshot;
    }
    return best ? best : oldest;
}

static DWORD WINAPI system_load_threadProc(LPVOID parameter)
{
    (void)parameter;

    while (!system_load_exit) {
        WaitForSingleObject(system_load_event, system_load_recording ? system_load_recordPeriod : SYSTEM_LOAD_PERIOD_MS);
        if (system_load_exit) {
            break;
        }

        int now = system_load_milliseconds();
        EnterCriticalSection(&system_load_lock);
        int requestId = system_load_requestPending;
        int requestStart = system_load_requestStart;
        system_load_requestPending = 0;
        LeaveCriticalSection(&system_load_lock);

        // Nobody needs it: old snapshots are of no use when the measuring starts again
        if (!requestId && !system_load_recording && now - system_load_aliveTime > SYSTEM_LOAD_IDLE_MS) {
            if (system_load_snapshotCount) {
                system_load_snapshotCount = 0;
                for (int i = 0; i < SYSTEM_LOAD_SNAPSHOTS; i++) {
                    system_load_snapshots[i].time = 0;
                }
                system_load_closeGpu();
                EnterCriticalSection(&system_load_lock);
                system_load_resultRegularValid = false;
                LeaveCriticalSection(&system_load_lock);
            }
            continue;
        }

        // While recording a request does not make an extra snapshot: the intervals have to stay about the same
        system_load_snapshot_t* previous = system_load_snapshotCount ? &system_load_snapshots[(system_load_snapshotCount - 1) % SYSTEM_LOAD_SNAPSHOTS] : NULL;
        if (system_load_recording && previous && previous->time && now - previous->time < system_load_recordPeriod / 2) {
            if (requestId) {
                EnterCriticalSection(&system_load_lock);
                if (!system_load_requestPending) {
                    system_load_requestPending = requestId;
                    system_load_requestStart = requestStart;
                }
                LeaveCriticalSection(&system_load_lock);
            }
            Sleep(system_load_recordPeriod / 2);
            continue;
        }

        LARGE_INTEGER costStart, costList, costEnd, frequency;
        QueryPerformanceCounter(&costStart);

        system_load_snapshot_t* snapshot = &system_load_snapshots[system_load_snapshotCount % SYSTEM_LOAD_SNAPSHOTS];
        if (!system_load_takeSnapshot(snapshot)) {
            snapshot->time = 0;
            continue;
        }
        system_load_snapshotCount++;
        QueryPerformanceCounter(&costList);
        system_load_readGpu(now);

        if (system_load_recording && previous && previous->time) {
            system_load_recordInterval(previous, snapshot);
            QueryPerformanceCounter(&costEnd);
            QueryPerformanceFrequency(&frequency);
            double cost = (double)(costEnd.QuadPart - costStart.QuadPart) * 1000000.0 / (double)frequency.QuadPart;
            double costOfList = (double)(costList.QuadPart - costStart.QuadPart) * 1000000.0 / (double)frequency.QuadPart;
            system_load_recordCostUsec += (cost - system_load_recordCostUsec) * (system_load_recordCostUsec > 0 ? 0.05 : 1.0);
            system_load_recordCostListUsec += (costOfList - system_load_recordCostListUsec) * (system_load_recordCostListUsec > 0 ? 0.05 : 1.0);

            // On a computer with many processes a snapshot takes long: fewer of them, so the measuring stays cheap
            int period = (int)(system_load_recordCostUsec * SYSTEM_LOAD_RECORD_COST / 1000.0);
            period = (period + 49) / 50 * 50;
            system_load_recordPeriod = period < SYSTEM_LOAD_RECORD_MS ? SYSTEM_LOAD_RECORD_MS : (period > SYSTEM_LOAD_RECORD_MAX_MS ? SYSTEM_LOAD_RECORD_MAX_MS : period);
        }

        system_load_t load;
        const system_load_snapshot_t* older;

        if (requestId && (older = system_load_findSnapshot(requestStart)) != NULL) {
            system_load_measure(older, snapshot, &load);
            load.id = requestId;
            EnterCriticalSection(&system_load_lock);
            system_load_resultRequest = load;
            LeaveCriticalSection(&system_load_lock);
        }
        if ((older = system_load_findSnapshot(snapshot->time - SYSTEM_LOAD_WINDOW_MS)) != NULL) {
            system_load_measure(older, snapshot, &load);
            EnterCriticalSection(&system_load_lock);
            system_load_resultRegular = load;
            system_load_resultRegularValid = true;
            LeaveCriticalSection(&system_load_lock);
        }
    }
    return 0;
}

static void system_load_start()
{
    if (system_load_started) {
        return;
    }
    system_load_started = true;
    system_load_exit = false;
    InitializeCriticalSection(&system_load_lock);
    system_load_event = CreateEventA(NULL, FALSE, FALSE, NULL);
    system_load_thread = CreateThread(NULL, 0, system_load_threadProc, NULL, 0, NULL);
    if (system_load_thread) {
        thread_setName(system_load_thread, L"CoD2x SystemLoad");
    }
}

/** Keeps the measuring running, it stops alone some seconds after the last call. Called every frame it is needed. */
void system_load_keepAlive()
{
    system_load_start();
    system_load_aliveTime = system_load_milliseconds();
}

/** Asks for the load of the last msec milliseconds (measured at once by the thread). Returns the id of the request. */
int system_load_request(int msec)
{
    system_load_keepAlive();
    if (!system_load_thread) {
        return 0;
    }

    EnterCriticalSection(&system_load_lock);
    if (++system_load_requestId <= 0) system_load_requestId = 1;
    int id = system_load_requestId;
    system_load_requestPending = id;
    system_load_requestStart = system_load_milliseconds() - msec;
    LeaveCriticalSection(&system_load_lock);

    SetEvent(system_load_event);
    return id;
}

/** Starts a recording: the load is measured in short intervals and compared with the lost time (system_load_recordAddLost). */
void system_load_recordStart()
{
    system_load_keepAlive();
    EnterCriticalSection(&system_load_lock);
    system_load_recordResultValid = false;
    LeaveCriticalSection(&system_load_lock);
    InterlockedExchange(&system_load_recordLostUsec, 0);
    system_load_recordReset = true;
    system_load_recording = true;
    SetEvent(system_load_event);
}

void system_load_recordStop()
{
    system_load_recording = false;
}

/** Frame time the game lost right now, in microseconds. Called by the main thread for every late frame. */
void system_load_recordAddLost(int usec)
{
    if (system_load_recording) {
        InterlockedExchangeAdd(&system_load_recordLostUsec, usec);
    }
}

/** Result of the running or the last recording, renewed about once a second. False when there is none yet. */
bool system_load_recordGet(system_load_record_t* record)
{
    bool ok;

    if (!system_load_thread) {
        return false;
    }
    EnterCriticalSection(&system_load_lock);
    ok = system_load_recordResultValid;
    if (ok) *record = system_load_recordResult;
    LeaveCriticalSection(&system_load_lock);
    return ok;
}

/** Gets the result of the request, id 0 = the regular measurement of the last second. False when it is not ready. */
bool system_load_get(int id, system_load_t* load)
{
    bool ok;

    if (!system_load_thread) {
        return false;
    }
    EnterCriticalSection(&system_load_lock);
    if (id) {
        ok = system_load_resultRequest.id == id;
        if (ok) *load = system_load_resultRequest;
    } else {
        ok = system_load_resultRegularValid;
        if (ok) *load = system_load_resultRegular;
    }
    LeaveCriticalSection(&system_load_lock);
    return ok;
}

/** Called before the DLL is unloaded (hot reload): stops the thread. */
void system_load_unload()
{
    if (!system_load_started) {
        return;
    }
    system_load_exit = true;
    system_load_recording = false;
    if (system_load_thread) {
        SetEvent(system_load_event);
        WaitForSingleObject(system_load_thread, 5000);
        CloseHandle(system_load_thread);
        system_load_thread = NULL;
    }
    system_load_closeGpu();
    for (int i = 0; i < SYSTEM_LOAD_SNAPSHOTS; i++) {
        free(system_load_snapshots[i].processes);
    }
    memset(system_load_snapshots, 0, sizeof(system_load_snapshots));
    system_load_snapshotCount = 0;
    free(system_load_buffer);
    system_load_buffer = NULL;
    free(system_load_gpuBuffer);
    system_load_gpuBuffer = NULL;
    system_load_gpuBufferSize = 0;
    CloseHandle(system_load_event);
    DeleteCriticalSection(&system_load_lock);
    system_load_started = false;
}
