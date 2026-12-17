#include "exception.h"
#include "exception_internal.h"

// ---------------------------------------------------------------------------
// Crash-handler self test (Linux)
//
// EXCEPTION_TEST=1 compiles the self test into the build (shipping builds use 0). It is NOT a mode.
// With a test build, choose a scenario at launch:  COD2X_EXCEPTION_TEST=<mode> LD_PRELOAD=... ./cod2_lnxded ...
// The scenario fires EXCEPTION_TEST_DELAY_MS after startup; the handler writes the .log + .pending.json and
// the process dies via the default action. In test mode the pending queue is NOT sent, so test crashes
// never reach production - a runner (tools/test/run_exception_tests_linux.sh) inspects the files directly.
// ---------------------------------------------------------------------------

#if EXCEPTION_TEST

#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <thread>

#include "shared.h"
#include "../shared/logger.h"

#define EXCEPTION_TEST_DELAY_MS 3000

// 1 - NULL write on the test thread. Expect SIGSEGV, fault at 0x0, crash in libCoD2x.so.
#define EXCEPTION_TEST_SIGSEGV          1
// 2 - abort(). Expect SIGABRT.
#define EXCEPTION_TEST_SIGABRT          2
// 3 - integer divide by zero. Expect SIGFPE.
#define EXCEPTION_TEST_SIGFPE           3
// 4 - illegal instruction (ud2). Expect SIGILL.
#define EXCEPTION_TEST_SIGILL           4
// 5 - unbounded recursion. Expect SIGSEGV via the stack guard page (verifies the sigaltstack path).
#define EXCEPTION_TEST_STACK_OVERFLOW   5
// 6 - NULL write on a second thread. Expect SIGSEGV with crashThreadId != main thread.
#define EXCEPTION_TEST_THREAD           6

static volatile int exception_testZero = 0; // read to defeat constant folding in the divide-by-zero test

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpragmas"            // older GCC (18.04 toolchain) doesn't know the next option
#pragma GCC diagnostic ignored "-Winfinite-recursion" // the recursion is intentional (GCC 12+)
static void exception_testRecurse(volatile unsigned int depth) {
    volatile char buffer[8192];
    buffer[0] = (char)depth;
    buffer[sizeof(buffer) - 1] = (char)depth;
    exception_testRecurse(depth + 1);
    (void)buffer[0];
}
#pragma GCC diagnostic pop

static void exception_testTrigger(int mode) {
    switch (mode) {
        case EXCEPTION_TEST_SIGSEGV: {
            volatile int* p = nullptr; *p = 0xDEAD; break;
        }
        case EXCEPTION_TEST_SIGABRT:
            abort();
            break;
        case EXCEPTION_TEST_SIGFPE: {
            volatile int x = 1 / exception_testZero; (void)x; break;
        }
        case EXCEPTION_TEST_SIGILL:
            __builtin_trap();
            break;
        case EXCEPTION_TEST_STACK_OVERFLOW:
            exception_testRecurse(0);
            break;
        case EXCEPTION_TEST_THREAD:
            std::thread([]() {
                volatile int* p = nullptr; *p = 0xDEAD;
            }).join();
            break;
        default:
            logger_add("[EXCEPTION_TEST] unknown mode %d", mode);
            break;
    }
}

// Marker so the runner can confirm exception_init ran and which mode it resolved, even if nothing crashed.
static void exception_testWriteMarker(int mode) {
    char line[128];
    int n = snprintf(line, sizeof(line), "exception_init ran; mode=%d\n", mode);
    int fd = open("cod2x_crash_test_init.log", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { if (write(fd, line, n) < 0) {} close(fd); }
}

/** Reads the scenario from COD2X_EXCEPTION_TEST and starts it on a thread. Returns true in a test run (mode > 0). */
bool exception_testStart() {
    const char* env = getenv("COD2X_EXCEPTION_TEST");
    int mode = env ? atoi(env) : 0;
    exception_testMode = mode;
    exception_testWriteMarker(mode);
    if (mode <= 0)
        return false;

    logger_add("[EXCEPTION_TEST] mode %d will trigger in %d ms", mode, EXCEPTION_TEST_DELAY_MS);
    std::thread([mode]() {
        // sigaltstack is per-thread; give this thread its own alternate stack so a stack-overflow
        // crash here can still be reported (the main thread gets one in exception_patch).
        static char testAltStack[64 * 1024];
        stack_t ss; ss.ss_sp = testAltStack; ss.ss_size = sizeof(testAltStack); ss.ss_flags = 0;
        sigaltstack(&ss, NULL);
        usleep(EXCEPTION_TEST_DELAY_MS * 1000);
        exception_testTrigger(mode);
    }).detach();
    return true;
}

#endif
