#ifndef EXCEPTION_INTERNAL_H
#define EXCEPTION_INTERNAL_H

// Parts of the Linux crash handler that use each other, only for exception*.cpp:
//   exception.cpp          signal handler, text log, patch / init, address resolving, EBP chain walker,
//                          exception_captureCallerStack
//   exception_json.cpp     static-buffer JSON writer and the JSON crash report (.pending.json)
//   exception_system.cpp   static system environment gathered at startup, exception_getSystemInfoJson
//   exception_test.cpp     crash-handler self test (only in EXCEPTION_TEST builds)
//
// Everything called from the signal handler must stay async-signal-safe: static buffers, no heap.

#include <stddef.h>
#include <signal.h>
#include <ucontext.h>
#include <time.h>

// EXCEPTION_TEST=1 compiles the self test into the build (CMake option EXCEPTION_TEST, `make build_linux_test`).
// Shipping builds use 0.
#ifndef EXCEPTION_TEST
#define EXCEPTION_TEST 0
#endif

// Maximum number of frames of one stack (frame 0 included)
#define EXCEPTION_MAX_FRAMES 64


// ---------------------------------------------------------------------------
// exception.cpp
// ---------------------------------------------------------------------------

extern int exception_testMode;  // >0 in a self-test run; tags the report so the backend acks without storing

bool exception_safeRead(unsigned int addr, void* out, size_t len);
const char* exception_signalName(int sig);
bool exception_resolveFrame(unsigned int addr, char* mod, size_t modSz, unsigned int* offset, char* sym, size_t symSz);
int exception_walkEbpChain(unsigned int ebp, unsigned int* retAddrs, int maxFrames);


// ---------------------------------------------------------------------------
// exception_json.cpp
// ---------------------------------------------------------------------------

void exception_buildJson(int sig, siginfo_t* info, ucontext_t* uc, const char* reportPath);
void exception_writePending(const char* reportPath);


// ---------------------------------------------------------------------------
// exception_system.cpp
// ---------------------------------------------------------------------------

// Static system environment, gathered once at startup (exception_patch).
// These are cheap /proc + libc reads that never change, so the signal handler only has to read the
// dynamic state (free memory, load, thread count). Mirrors how the Windows client caches SYS_*.
struct ExceptionSystemInfo {
    char   distro[160]   = "";  // /etc/os-release PRETTY_NAME, e.g. "Ubuntu 22.04.3 LTS"
    char   kernel[96]    = "";  // uname release
    char   arch[65]      = "";  // uname machine (x86_64 / i686); utsname fields are 65 bytes
    char   libc[32]      = "";  // glibc version
    char   cpuModel[128] = "";  // /proc/cpuinfo "model name"
    int    cpuPhysical   = 0;   // distinct physical cores (best effort)
    char   virt[64]      = "";  // container / hypervisor, or "none"
    char   affinity[64]  = "";  // "N of M" from sched_getaffinity
    int    isRoot        = 0;   // geteuid() == 0
    long   ulimitStackKB = -1;  // -1 = unlimited / unknown
    long   ulimitCoreKB  = -1;
    long   ulimitNoFile  = -1;
    time_t procStart     = 0;   // for process uptime
};

extern ExceptionSystemInfo exception_sysInfo;

void exception_gatherStaticSystemInfo();


// ---------------------------------------------------------------------------
// exception_test.cpp
// ---------------------------------------------------------------------------

#if EXCEPTION_TEST
bool exception_testStart();
#endif

#endif
