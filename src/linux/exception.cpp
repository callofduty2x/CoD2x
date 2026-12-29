#include "exception.h"
#include "exception_internal.h"

#include <signal.h>
#include <execinfo.h>
#include <ucontext.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <sys/uio.h>
#include <dirent.h>
#include <algorithm>
#include <string>
#include <thread>
#include <vector>
#ifndef __USE_GNU
    #define __USE_GNU
#endif
#include <dlfcn.h>

#include "shared.h"
#include "../shared/exception.h"
#include "symbols_libcod2x.h"   // resolve libCoD2x.so's own (static) functions, like symbols_mss32.h on Windows

// Crash handler of the Linux dedicated server.
// On SIGSEGV / SIGBUS / SIGFPE / SIGILL / SIGABRT it writes "cod2x_crash.<time>.<pid>.log" into the working directory
// (and the same text to stderr, so it is in the docker / screen log): signal, fault address, registers, the stack
// (glibc backtrace and the EBP chain, which is reliable for cod2_lnxded) and the memory map.
// Then the default action runs, so a core dump is still created when enabled.

#define EXCEPTION_KEEP_REPORTS 20   // newest crash logs and newest reports to send that are kept, see exception_cleanupOldFiles

static char exception_altStack[64 * 1024];
static volatile sig_atomic_t exception_inHandler = 0;
static int exception_fd = -1;
int exception_testMode = 0;  // >0 in a self-test run; tags the report so the backend acks without storing

static void exception_write(const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n <= 0)
        return;
    if ((size_t)n >= sizeof(buf))
        n = sizeof(buf) - 1;
    if (exception_fd >= 0 && write(exception_fd, buf, n) < 0) { /* nothing to do */ }
    if (write(STDERR_FILENO, buf, n) < 0) { /* nothing to do */ }
}

/** Read memory of this process without faulting (fails with EFAULT on unmapped memory). */
bool exception_safeRead(unsigned int addr, void* out, size_t len) {
    struct iovec local = { out, len };
    struct iovec remote = { (void*)(uintptr_t)addr, len };
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)len;
}

const char* exception_signalName(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV (segmentation fault)";
        case SIGBUS:  return "SIGBUS (bus error)";
        case SIGFPE:  return "SIGFPE (arithmetic exception)";
        case SIGILL:  return "SIGILL (illegal instruction)";
        case SIGABRT: return "SIGABRT (abort)";
        default:      return "unknown signal";
    }
}

/**
 * Resolve an address to module name, offset within the module, and "symbol+0xDISP" (empty if no symbol).
 * Returns false (module "<unknown>") when the address is in no loaded module.
 */
bool exception_resolveFrame(unsigned int addr, char* mod, size_t modSz, unsigned int* offset, char* sym, size_t symSz) {
    mod[0] = '\0'; sym[0] = '\0'; *offset = addr;
    Dl_info info;
    if (dladdr((void*)(uintptr_t)addr, &info) == 0 || !info.dli_fname) {
        snprintf(mod, modSz, "<unknown>");
        return false;
    }
    const char* name = strrchr(info.dli_fname, '/');
    name = name ? name + 1 : info.dli_fname;
    snprintf(mod, modSz, "%s", name);
    unsigned int base = (unsigned int)(uintptr_t)info.dli_fbase;
    // The executable is not position independent; its offsets are the absolute Binary Ninja addresses.
    *offset = (base == 0x08048000) ? addr : addr - base;

    // Prefer our generated table for libCoD2x.so: dladdr only sees exported (.dynsym) symbols, so our
    // own static functions would otherwise be <no symbol>. The table (from .symtab) resolves them.
    if (strcmp(name, "libCoD2x.so") == 0) {
        const LibCod2xSymbol* s = symbols_libcod2x_find(addr - base);
        if (s) {
            unsigned int disp = (addr - base) - s->rva;
            if (disp == 0) snprintf(sym, symSz, "%s", s->name);
            else           snprintf(sym, symSz, "%s+0x%x", s->name, disp);
            return true;
        }
    }

    if (info.dli_sname)
        snprintf(sym, symSz, "%s+0x%x", info.dli_sname, addr - (unsigned int)(uintptr_t)info.dli_saddr);
    return true;
}

// "module+0xOFFSET (symbol+0xDISP)", for the text log
static void exception_describeAddress(unsigned int addr, char* out, size_t outSize) {
    char mod[128], sym[256];
    unsigned int off;
    if (!exception_resolveFrame(addr, mod, sizeof(mod), &off, sym, sizeof(sym)))
        snprintf(out, outSize, "<unknown>");
    else if (sym[0])
        snprintf(out, outSize, "%s+0x%x (%s)", mod, off, sym);
    else
        snprintf(out, outSize, "%s+0x%x", mod, off);
}

/**
 * Walks the EBP chain from 'ebp': [EBP+0] = previous EBP, [EBP+4] = return address.
 * Stores up to maxFrames return addresses and returns their count. Stops at a misaligned or unreadable
 * frame, a zero return address, or a previous frame that is not higher on the stack.
 */
int exception_walkEbpChain(unsigned int ebp, unsigned int* retAddrs, int maxFrames) {
    int count = 0;
    unsigned int frame = ebp;
    while (count < maxFrames && frame != 0 && (frame & 3) == 0) {
        unsigned int words[2];
        if (!exception_safeRead(frame, words, sizeof(words)) || words[1] == 0)
            break;
        retAddrs[count++] = words[1];
        if (words[0] <= frame)
            break;
        frame = words[0];
    }
    return count;
}

// Writes the stack of the calling thread as text, one "  N  0xADDRESS  module+0xOFFSET (Symbol)" per line.
// Used for fatal errors that are not exceptions (Sys_Error).
size_t exception_captureCallerStack(char* out, size_t outSize, int framesToSkip) {
    size_t pos = 0;
    char mod[128], sym[256];
    unsigned int off;
    out[0] = '\0';

    unsigned int retAddrs[EXCEPTION_MAX_FRAMES];
    int count = exception_walkEbpChain((unsigned int)(uintptr_t)__builtin_frame_address(0), retAddrs, EXCEPTION_MAX_FRAMES);

    for (int i = framesToSkip > 0 ? framesToSkip : 0, n = 0; i < count; i++) {
        exception_resolveFrame(retAddrs[i], mod, sizeof(mod), &off, sym, sizeof(sym));
        int written = snprintf(out + pos, outSize - pos, "  %d  0x%08x  %s+0x%x (%s)\n", n++, retAddrs[i], mod, off, sym[0] ? sym : "<no symbol>");
        if (written < 0 || (size_t)written >= outSize - pos) break;
        pos += (size_t)written;
    }
    return pos;
}

static void exception_handler(int sig, siginfo_t* info, void* ucontextRaw) {
    // A second fault inside the handler: let the default action end the process
    if (exception_inHandler) {
        signal(sig, SIG_DFL);
        raise(sig);
        return;
    }
    exception_inHandler = 1;

    char path[256];
    time_t now = time(NULL);
    struct tm tmNow;
    localtime_r(&now, &tmNow);
    snprintf(path, sizeof(path), "cod2x_crash.%04d%02d%02d_%02d%02d%02d.%d.log",
        tmNow.tm_year + 1900, tmNow.tm_mon + 1, tmNow.tm_mday, tmNow.tm_hour, tmNow.tm_min, tmNow.tm_sec, (int)getpid());
    exception_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    char desc[512];

    exception_write("\n=== COD2X CRASH ===\n");
    exception_write("Version:      %s\n", APP_VERSION);
    exception_write("Signal:       %d %s, code %d\n", sig, exception_signalName(sig), info ? info->si_code : 0);
    if (info && sig != SIGABRT) {
        unsigned int faultAddr = (unsigned int)(uintptr_t)info->si_addr;
        exception_write("Fault addr:   0x%08x%s\n", faultAddr, faultAddr < 0x10000 ? " (near NULL)" : "");
    }

    ucontext_t* uc = (ucontext_t*)ucontextRaw;
    unsigned int eip = 0, esp = 0, ebp = 0;
    if (uc) {
        greg_t* r = uc->uc_mcontext.gregs;
        eip = (unsigned int)r[REG_EIP];
        esp = (unsigned int)r[REG_ESP];
        ebp = (unsigned int)r[REG_EBP];
        exception_describeAddress(eip, desc, sizeof(desc));
        exception_write("Address:      0x%08x  %s\n", eip, desc);
        exception_write("\n=== REGISTERS ===\n");
        exception_write("EIP=0x%08x  EAX=0x%08x  EBX=0x%08x  ECX=0x%08x\n",
            eip, (unsigned int)r[REG_EAX], (unsigned int)r[REG_EBX], (unsigned int)r[REG_ECX]);
        exception_write("EDX=0x%08x  ESI=0x%08x  EDI=0x%08x  EBP=0x%08x\n",
            (unsigned int)r[REG_EDX], (unsigned int)r[REG_ESI], (unsigned int)r[REG_EDI], ebp);
        exception_write("ESP=0x%08x  EFL=0x%08x\n", esp, (unsigned int)r[REG_EFL]);
    }

    // EBP chain: frame 0 is EIP, then the return addresses
    exception_write("\n=== STACK (EBP chain) ===\n");
    exception_describeAddress(eip, desc, sizeof(desc));
    exception_write("  0  0x%08x  %s\n", eip, desc);
    unsigned int retAddrs[EXCEPTION_MAX_FRAMES - 1];
    int retCount = exception_walkEbpChain(ebp, retAddrs, EXCEPTION_MAX_FRAMES - 1);
    for (int i = 0; i < retCount; i++) {
        exception_describeAddress(retAddrs[i], desc, sizeof(desc));
        exception_write("%3d  0x%08x  %s\n", i + 1, retAddrs[i], desc);
    }

    // glibc backtrace (follows the signal frame, uses unwind info where available)
    exception_write("\n=== STACK (backtrace) ===\n");
    void* frames[EXCEPTION_MAX_FRAMES];
    int count = backtrace(frames, EXCEPTION_MAX_FRAMES);
    for (int i = 0; i < count; i++) {
        exception_describeAddress((unsigned int)(uintptr_t)frames[i], desc, sizeof(desc));
        exception_write("%3d  0x%08x  %s\n", i, (unsigned int)(uintptr_t)frames[i], desc);
    }

    // Raw stack
    exception_write("\n=== RAW STACK ===\n");
    unsigned int words[128];
    if (esp && exception_safeRead(esp, words, sizeof(words))) {
        for (int i = 0; i < 128; i++)
            exception_write("%s%08x", (i % 8 == 0) ? (i ? "\n0x" : "0x") : " ", words[i]);
        exception_write("\n");
    }

    // Memory map, so the addresses of all libraries can be resolved later
    exception_write("\n=== MAPS ===\n");
    int maps = open("/proc/self/maps", O_RDONLY);
    if (maps >= 0) {
        char buf[1024];
        ssize_t n;
        while ((n = read(maps, buf, sizeof(buf))) > 0) {
            if (exception_fd >= 0 && write(exception_fd, buf, n) < 0) break;
        }
        close(maps);
        exception_write("(written to %s only)\n", path);
    }

    exception_write("\nCrash report saved to %s\n", path);

    if (exception_fd >= 0) {
        close(exception_fd);
        exception_fd = -1;
    }

    // Build the rich JSON report and queue it for delivery. It is sent later by exception_resendPending()
    // on the next server start - we never run HTTP/OpenSSL inside the crashing process.
    exception_buildJson(sig, info, uc, path);
    exception_writePending(path);

    // Default action (core dump / exit with the signal)
    signal(sig, SIG_DFL);
    raise(sig);
}

/** Called before the entry point is called. Used to patch the memory. */
void exception_patch() {
    // Gather the static system environment once now (cheap /proc + libc reads that never change),
    // so the signal handler only has to read the dynamic state.
    exception_gatherStaticSystemInfo();

    // The faulting stack may be exhausted (stack overflow), handle signals on an own stack
    stack_t ss;
    ss.ss_sp = exception_altStack;
    ss.ss_size = sizeof(exception_altStack);
    ss.ss_flags = 0;
    sigaltstack(&ss, NULL);

    // backtrace() loads libgcc on its first use, which must not happen inside the signal handler
    void* dummy[1];
    backtrace(dummy, 1);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = exception_handler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);

    const int signals[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
        sigaction(signals[i], &sa, NULL);
}

// Deletes the oldest files "cod2x_crash.*<suffix>" of the working directory, the newest ones are kept (the time in
// the name sorts them). A server that crashes at every start (it is started again by Docker / systemd) would fill
// the disk: every crash writes a log and a report, and the reports are deleted only when they were sent.
static void exception_cleanupOldFiles(const char* suffix, size_t keep) {
    static const char prefix[] = "cod2x_crash.";
    size_t prefixLen = sizeof(prefix) - 1;
    size_t suffixLen = strlen(suffix);

    std::vector<std::string> names;
    DIR* dir = opendir(".");
    if (!dir)
        return;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        size_t len = strlen(ent->d_name);
        if (len >= prefixLen + suffixLen && strncmp(ent->d_name, prefix, prefixLen) == 0 && strcmp(ent->d_name + len - suffixLen, suffix) == 0)
            names.push_back(ent->d_name);
    }
    closedir(dir);

    std::sort(names.begin(), names.end());
    for (size_t i = 0; i + keep < names.size(); i++)
        remove(names[i].c_str());
}

/** Called once on server start, after the network is up. Sends any crash reports queued from earlier runs. */
void exception_init() {
#if EXCEPTION_TEST
    // Self test: COD2X_EXCEPTION_TEST=<mode> starts a crash scenario, see exception_test.cpp
    if (exception_testStart())
        return; // do NOT send the pending queue in test mode - test crashes must not reach production
#endif
    exception_cleanupOldFiles(".log", EXCEPTION_KEEP_REPORTS);
    exception_cleanupOldFiles(EXCEPTION_PENDING_SUFFIX, EXCEPTION_KEEP_REPORTS);

    std::thread([]() {
        // A dedicated server auto-restarts under Docker/systemd, so a crash is reported shortly after it
        // comes back up. Runs on a normal thread (heap/OpenSSL are fine here), never in the handler.
        // Give the server a moment to finish starting before using the network.
        sleep(10);
        exception_resendPending(".", "cod2x_crash.", false);
    }).detach();
}
