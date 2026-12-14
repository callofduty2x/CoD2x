#include "../shared/json.h"

#include "exception.h"

#include <signal.h>
#include <execinfo.h>
#include <ucontext.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <errno.h>
#include <sys/uio.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/sysinfo.h>
#include <string>
#include <thread>
#ifndef __USE_GNU
    #define __USE_GNU
#endif
#include <dlfcn.h>
#include <sched.h>              // sched_getaffinity, CPU_COUNT
#include <sys/resource.h>       // getrlimit
#include <gnu/libc-version.h>   // gnu_get_libc_version

#include "shared.h"
#include "../shared/logger.h"
#include "../shared/cod2_dvars.h"
#include "../shared/exception.h"
#include "symbols_libcod2x.h"   // resolve libCoD2x.so's own (static) functions, like symbols_mss32.h on Windows

// Crash handler of the Linux dedicated server.
// On SIGSEGV / SIGBUS / SIGFPE / SIGILL / SIGABRT it writes "cod2x_crash.<time>.<pid>.log" into the working directory
// (and the same text to stderr, so it is in the docker / screen log): signal, fault address, registers, the stack
// (glibc backtrace and the EBP chain, which is reliable for cod2_lnxded) and the memory map.
// Then the default action runs, so a core dump is still created when enabled.

static char exception_altStack[64 * 1024];
static volatile sig_atomic_t exception_inHandler = 0;
static int exception_fd = -1;
static int exception_testMode = 0;  // >0 in a self-test run; tags the report so the backend acks without storing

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

// Read memory of this process without faulting (fails with EFAULT on unmapped memory).
static bool exception_safeRead(unsigned int addr, void* out, size_t len) {
    struct iovec local = { out, len };
    struct iovec remote = { (void*)(uintptr_t)addr, len };
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)len;
}

// "module+0xOFFSET (symbol+0xDISP)"
static void exception_describeAddress(unsigned int addr, char* out, size_t outSize) {
    Dl_info info;
    if (dladdr((void*)(uintptr_t)addr, &info) == 0 || !info.dli_fname) {
        snprintf(out, outSize, "<unknown>");
        return;
    }
    const char* name = strrchr(info.dli_fname, '/');
    name = name ? name + 1 : info.dli_fname;
    unsigned int base = (unsigned int)(uintptr_t)info.dli_fbase;
    // The executable is not position independent, its offsets are the absolute addresses of the Binary Ninja database
    unsigned int offset = (base == 0x08048000) ? addr : addr - base;
    if (info.dli_sname)
        snprintf(out, outSize, "%s+0x%x (%s+0x%x)", name, offset, info.dli_sname, addr - (unsigned int)(uintptr_t)info.dli_saddr);
    else
        snprintf(out, outSize, "%s+0x%x", name, offset);
}

static const char* exception_signalName(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV (segmentation fault)";
        case SIGBUS:  return "SIGBUS (bus error)";
        case SIGFPE:  return "SIGFPE (arithmetic exception)";
        case SIGILL:  return "SIGILL (illegal instruction)";
        case SIGABRT: return "SIGABRT (abort)";
        default:      return "unknown signal";
    }
}

// ---------------------------------------------------------------------------
// Rich JSON report (same shape the Windows client sends; fed to the telemetry backend)
//
// Built in the signal handler into a fixed static buffer (no heap) and written to a
// "<name>.pending.json" file. Delivery happens later from exception_resendPending() on the next
// server start - the crashing process never runs OpenSSL/HTTP, which keeps the handler safe.
// ---------------------------------------------------------------------------

static char exception_json[512 * 1024];
static size_t exception_jsonPos = 0;

static void exception_jsonReset() { exception_jsonPos = 0; exception_json[0] = '\0'; }

static void exception_jsonRaw(const char* fmt, ...) {
    if (exception_jsonPos + 1 >= sizeof(exception_json)) return;
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(exception_json + exception_jsonPos, sizeof(exception_json) - exception_jsonPos, fmt, args);
    va_end(args);
    if (n < 0) return;
    exception_jsonPos += (size_t)n;
    if (exception_jsonPos >= sizeof(exception_json)) exception_jsonPos = sizeof(exception_json) - 1;
}

// Append one raw char.
static void exception_jsonChar(char c) {
    if (exception_jsonPos + 1 < sizeof(exception_json)) {
        exception_json[exception_jsonPos++] = c;
        exception_json[exception_jsonPos] = '\0';
    }
}

// Append a JSON string value (quoted + escaped).
static void exception_jsonString(const char* s) {
    exception_jsonChar('"');
    for (const char* p = s ? s : ""; *p; p++) {
        unsigned char c = (unsigned char)*p;
        switch (c) {
            case '"':  exception_jsonRaw("\\\""); break;
            case '\\': exception_jsonRaw("\\\\"); break;
            case '\n': exception_jsonRaw("\\n"); break;
            case '\r': exception_jsonRaw("\\r"); break;
            case '\t': exception_jsonRaw("\\t"); break;
            default:
                if (c < 0x20) exception_jsonRaw("\\u%04x", c);
                else exception_jsonChar((char)c);
        }
    }
    exception_jsonChar('"');
}

// "key":"value",
static void exception_jsonKeyValue(const char* key, const char* value) {
    exception_jsonRaw("\"%s\":", key);
    exception_jsonString(value);
    exception_jsonChar(',');
}

// Append fieldName:[ "line", ... ] from text split on newlines (empty lines skipped). No trailing comma.
static void exception_jsonLines(const char* fieldName, const char* text) {
    exception_jsonRaw("\"%s\":[", fieldName);
    bool first = true;
    const char* p = text ? text : "";
    while (*p) {
        const char* start = p;
        while (*p && *p != '\n' && *p != '\r') p++;
        if (p > start) {
            if (!first) exception_jsonChar(',');
            first = false;
            char line[1024];
            size_t len = (size_t)(p - start);
            if (len >= sizeof(line)) len = sizeof(line) - 1;
            memcpy(line, start, len);
            line[len] = '\0';
            exception_jsonString(line);
        }
        while (*p == '\n' || *p == '\r') p++;
    }
    exception_jsonChar(']');
}

// Resolve an address to module name, offset within the module, and "symbol+0xDISP".
static void exception_resolveFrame(unsigned int addr, char* mod, size_t modSz, unsigned int* offset, char* sym, size_t symSz) {
    mod[0] = '\0'; sym[0] = '\0'; *offset = addr;
    Dl_info info;
    if (dladdr((void*)(uintptr_t)addr, &info) == 0 || !info.dli_fname) {
        snprintf(mod, modSz, "<unknown>");
        return;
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
            return;
        }
    }

    if (info.dli_sname)
        snprintf(sym, symSz, "%s+0x%x", info.dli_sname, addr - (unsigned int)(uintptr_t)info.dli_saddr);
}

// Append one "stacks" entry: a frame list produced by walking from 'eip' using the given method.
static void exception_jsonStackByEbp(unsigned int eip, unsigned int ebp, unsigned long tid) {
    exception_jsonRaw("{");
    exception_jsonKeyValue("threadRole", "crashing thread");
    exception_jsonKeyValue("threadName", "");
    exception_jsonRaw("\"threadId\":\"%lu\",", tid);
    exception_jsonKeyValue("method", "EBP chain");
    exception_jsonRaw("\"frames\":[");
    char mod[128], sym[256];
    unsigned int off;
    int n = 0;
    exception_resolveFrame(eip, mod, sizeof(mod), &off, sym, sizeof(sym));
    exception_jsonRaw("{\"frameNumber\":%d,", n++);
    exception_jsonRaw("\"instructionAddress\":\"0x%08x\",", eip);
    exception_jsonRaw("\"moduleOffset\":\"0x%08x\",", off);
    exception_jsonKeyValue("moduleName", mod); exception_jsonKeyValue("sectionName", ""); exception_jsonRaw("\"resolvedSymbol\":"); exception_jsonString(sym[0] ? sym : "<no symbol>"); exception_jsonRaw(",\"instruction\":\"\"}");
    unsigned int frame = ebp;
    for (int i = 1; i < 64 && frame != 0 && (frame & 3) == 0; i++) {
        unsigned int words[2];
        if (!exception_safeRead(frame, words, sizeof(words)) || words[1] == 0) break;
        exception_resolveFrame(words[1], mod, sizeof(mod), &off, sym, sizeof(sym));
        exception_jsonRaw(",{\"frameNumber\":%d,", n++);
        exception_jsonRaw("\"instructionAddress\":\"0x%08x\",", words[1]);
        exception_jsonRaw("\"moduleOffset\":\"0x%08x\",", off);
        exception_jsonKeyValue("moduleName", mod); exception_jsonKeyValue("sectionName", ""); exception_jsonRaw("\"resolvedSymbol\":"); exception_jsonString(sym[0] ? sym : "<no symbol>"); exception_jsonRaw(",\"instruction\":\"\"}");
        if (words[0] <= frame) break;
        frame = words[0];
    }
    exception_jsonRaw("],\"diagnostics\":{\"method\":\"EBP chain (frame pointer unwind)\"}}");
}

static void exception_jsonStackByBacktrace(unsigned long tid) {
    exception_jsonRaw("{");
    exception_jsonKeyValue("threadRole", "crashing thread");
    exception_jsonKeyValue("threadName", "");
    exception_jsonRaw("\"threadId\":\"%lu\",", tid);
    exception_jsonKeyValue("method", "backtrace");
    exception_jsonRaw("\"frames\":[");
    void* frames[64];
    int count = backtrace(frames, 64);
    char mod[128], sym[256];
    unsigned int off;
    for (int i = 0; i < count; i++) {
        unsigned int a = (unsigned int)(uintptr_t)frames[i];
        exception_resolveFrame(a, mod, sizeof(mod), &off, sym, sizeof(sym));
        exception_jsonRaw("%s{\"frameNumber\":%d,", i ? "," : "", i);
        exception_jsonRaw("\"instructionAddress\":\"0x%08x\",", a);
        exception_jsonRaw("\"moduleOffset\":\"0x%08x\",", off);
        exception_jsonKeyValue("moduleName", mod); exception_jsonKeyValue("sectionName", ""); exception_jsonRaw("\"resolvedSymbol\":"); exception_jsonString(sym[0] ? sym : "<no symbol>"); exception_jsonRaw(",\"instruction\":\"\"}");
    }
    exception_jsonRaw("],\"diagnostics\":{\"method\":\"glibc backtrace\"}}");
}

// Writes the stack of the calling thread as text, one "  N  0xADDRESS  module+0xOFFSET (Symbol)" per line.
// Used for fatal errors that are not exceptions (Sys_Error).
size_t exception_captureCallerStack(char* out, size_t outSize, int framesToSkip) {
    size_t pos = 0;
    char mod[128], sym[256];
    unsigned int off;
    unsigned int frame = (unsigned int)(uintptr_t)__builtin_frame_address(0);
    out[0] = '\0';

    for (int i = 0, n = 0; i < 64 && frame != 0 && (frame & 3) == 0; i++) {
        unsigned int words[2];
        if (!exception_safeRead(frame, words, sizeof(words)) || words[1] == 0) break;
        if (i >= framesToSkip) {
            exception_resolveFrame(words[1], mod, sizeof(mod), &off, sym, sizeof(sym));
            int written = snprintf(out + pos, outSize - pos, "  %d  0x%08x  %s+0x%x (%s)\n", n++, words[1], mod, off, sym[0] ? sym : "<no symbol>");
            if (written < 0 || (size_t)written >= outSize - pos) break;
            pos += (size_t)written;
        }
        if (words[0] <= frame) break;
        frame = words[0];
    }
    return pos;
}

// Append a memory block {name,address,hex,note}.
static void exception_jsonMemory(const char* name, unsigned int addr, size_t len) {
    exception_jsonRaw("{"); exception_jsonKeyValue("name", name); exception_jsonRaw("\"address\":\"0x%08x\",", addr);
    unsigned char buf[512];
    if (len > sizeof(buf)) len = sizeof(buf);
    if (addr && exception_safeRead(addr, buf, len)) {
        exception_jsonRaw("\"hex\":\"");
        for (size_t i = 0; i < len; i++) exception_jsonRaw("%02x", buf[i]);
        exception_jsonRaw("\"");
    } else {
        exception_jsonRaw("\"hex\":\"\",\"note\":\"unreadable\"");
    }
    exception_jsonRaw("}");
}

// Loaded modules from /proc/self/maps: one entry per distinct file with an executable mapping.
static void exception_jsonModules() {
    exception_jsonRaw("\"modules\":[");
    int fd = open("/proc/self/maps", O_RDONLY);
    if (fd < 0) { exception_jsonRaw("]"); return; }
    // The whole file (one read returns only a part of it), static - not on the small alternate signal stack
    static char buf[128 * 1024];
    ssize_t total = 0, n;
    while (total < (ssize_t)sizeof(buf) - 1 && (n = read(fd, buf + total, sizeof(buf) - 1 - total)) > 0)
        total += n;
    close(fd);
    if (total <= 0) { exception_jsonRaw("]"); return; }
    buf[total] = '\0';

    char seen[64][256];
    int seenCount = 0;
    bool first = true;
    char* line = buf;
    while (line && *line) {
        char* nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        // "start-end perms offset dev inode   path"
        unsigned int start = 0; char perms[8] = {0}; char path[256] = {0};
        if (sscanf(line, "%x-%*x %7s %*x %*x:%*x %*u %255[^\n]", &start, perms, path) >= 2 &&
            path[0] == '/' && perms[2] == 'x') {
            const char* name = strrchr(path, '/'); name = name ? name + 1 : path;
            bool dup = false;
            for (int i = 0; i < seenCount; i++) if (strcmp(seen[i], name) == 0) { dup = true; break; }
            if (!dup && seenCount < 64) {
                snprintf(seen[seenCount++], 256, "%s", name);
                exception_jsonRaw("%s{", first ? "" : ","); first = false;
                exception_jsonRaw("\"baseAddress\":\"0x%08x\",", start);
                exception_jsonKeyValue("moduleName", name);
                exception_jsonRaw("\"path\":"); exception_jsonString(path);
                exception_jsonRaw("}");
            }
        }
        line = nl ? nl + 1 : NULL;
    }
    exception_jsonRaw("]");
}

// A few server dvars, for context (empty if the dvar system is not ready).
static void exception_jsonCvars() {
    static const char* names[] = { "sv_hostname", "mapname", "g_gametype", "fs_game", "dedicated", "net_port", "sv_maxclients", "protocol", "sv_punkbuster" };
    exception_jsonRaw("\"cvars\":{");
    bool first = true;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        dvar_t* dv = Dvar_GetDvarByName(names[i]);
        char val[256];
        if (!dv) continue;
        switch (dv->type) {
            case DVAR_TYPE_BOOL:  snprintf(val, sizeof(val), "%s", dv->value.boolean ? "true" : "false"); break;
            case DVAR_TYPE_INT:   snprintf(val, sizeof(val), "%d", dv->value.integer); break;
            case DVAR_TYPE_FLOAT: snprintf(val, sizeof(val), "%.4f", dv->value.decimal); break;
            case DVAR_TYPE_STRING: snprintf(val, sizeof(val), "%s", dv->value.string ? dv->value.string : ""); break;
            default: snprintf(val, sizeof(val), "%d", dv->value.integer); break;
        }
        if (!first) exception_jsonChar(',');
        first = false;
        exception_jsonRaw("\"%s\":", names[i]); exception_jsonString(val);
    }
    exception_jsonRaw("}");
}

// ---------------------------------------------------------------------------
// Static system environment, gathered once at startup (exception_patch), cached here.
// These are cheap /proc + libc reads that never change, so the signal handler only has to read the
// dynamic state (free memory, load, thread count). Mirrors how the Windows client caches SYS_*.
// ---------------------------------------------------------------------------
static char   exception_sysDistro[160]   = "";  // /etc/os-release PRETTY_NAME, e.g. "Ubuntu 22.04.3 LTS"
static char   exception_sysKernel[96]    = "";  // uname release
static char   exception_sysArch[65]      = "";  // uname machine (x86_64 / i686); utsname fields are 65 bytes
static char   exception_sysLibc[32]      = "";  // glibc version
static char   exception_sysCpuModel[128] = "";  // /proc/cpuinfo "model name"
static int    exception_sysCpuPhysical   = 0;   // distinct physical cores (best effort)
static char   exception_sysVirt[64]      = "";  // container / hypervisor, or "none"
static char   exception_sysAffinity[64]  = "";  // "N of M" from sched_getaffinity
static int    exception_sysIsRoot        = 0;   // geteuid() == 0
static long   exception_sysUlimitStackKB = -1;  // -1 = unlimited / unknown
static long   exception_sysUlimitCoreKB  = -1;
static long   exception_sysUlimitNoFile  = -1;
static time_t exception_sysProcStart     = 0;   // for process uptime

// Read KEY="value" from /etc/os-release (strips the quotes). Returns false if not present.
static bool exception_readOsRelease(const char* key, char* out, size_t outSz) {
    out[0] = '\0';
    int fd = open("/etc/os-release", O_RDONLY);
    if (fd < 0) return false;
    char buf[2048]; ssize_t n = read(fd, buf, sizeof(buf) - 1); close(fd);
    if (n <= 0) return false;
    buf[n] = '\0';
    size_t klen = strlen(key);
    for (char* line = buf; line && *line; ) {
        char* nl = strchr(line, '\n'); if (nl) *nl = '\0';
        if (strncmp(line, key, klen) == 0 && line[klen] == '=') {
            const char* v = line + klen + 1;
            if (*v == '"') { v++; char* q = strchr((char*)v, '"'); if (q) *q = '\0'; }
            snprintf(out, outSz, "%s", v);
            return out[0] != '\0';
        }
        line = nl ? nl + 1 : NULL;
    }
    return false;
}

// Best-effort container / hypervisor detection using only file reads (no fork, unlike systemd-detect-virt).
static void exception_detectVirt() {
    if (access("/.dockerenv", F_OK) == 0) { snprintf(exception_sysVirt, sizeof(exception_sysVirt), "docker"); return; }
    int fd = open("/proc/1/cgroup", O_RDONLY);
    if (fd >= 0) {
        char buf[1024]; ssize_t n = read(fd, buf, sizeof(buf) - 1); close(fd);
        if (n > 0) { buf[n] = '\0';
            if (strstr(buf, "kubepods"))  { snprintf(exception_sysVirt, sizeof(exception_sysVirt), "kubernetes"); return; }
            if (strstr(buf, "docker"))    { snprintf(exception_sysVirt, sizeof(exception_sysVirt), "docker"); return; }
            if (strstr(buf, "lxc"))       { snprintf(exception_sysVirt, sizeof(exception_sysVirt), "lxc"); return; }
        }
    }
    char prod[128] = "";
    fd = open("/sys/class/dmi/id/product_name", O_RDONLY);
    if (fd >= 0) { ssize_t n = read(fd, prod, sizeof(prod) - 1); close(fd);
        if (n > 0) { prod[n] = '\0'; char* nl = strchr(prod, '\n'); if (nl) *nl = '\0';
            if (strstr(prod, "VMware") || strstr(prod, "VirtualBox") || strstr(prod, "KVM") ||
                strstr(prod, "QEMU") || strstr(prod, "Virtual Machine") || strstr(prod, "Xen")) {
                snprintf(exception_sysVirt, sizeof(exception_sysVirt), "%s", prod); return; } } }
    if (strstr(exception_sysKernel, "microsoft") || strstr(exception_sysKernel, "WSL")) { snprintf(exception_sysVirt, sizeof(exception_sysVirt), "wsl"); return; }
    snprintf(exception_sysVirt, sizeof(exception_sysVirt), "none");
}

static void exception_gatherStaticSystemInfo() {
    exception_sysProcStart = time(NULL);

    struct utsname un; memset(&un, 0, sizeof(un));
    if (uname(&un) == 0) {
        snprintf(exception_sysKernel, sizeof(exception_sysKernel), "%s", un.release);
        snprintf(exception_sysArch,   sizeof(exception_sysArch),   "%s", un.machine);
    }

    if (!exception_readOsRelease("PRETTY_NAME", exception_sysDistro, sizeof(exception_sysDistro)))
        exception_readOsRelease("NAME", exception_sysDistro, sizeof(exception_sysDistro));

    snprintf(exception_sysLibc, sizeof(exception_sysLibc), "%s", gnu_get_libc_version());

    // CPU model name + (approximate) physical core count from /proc/cpuinfo.
    int fd = open("/proc/cpuinfo", O_RDONLY);
    if (fd >= 0) {
        static char cbuf[131072]; ssize_t n = read(fd, cbuf, sizeof(cbuf) - 1); close(fd);
        if (n > 0) { cbuf[n] = '\0';
            char* mm = strstr(cbuf, "model name");
            if (mm) { char* c = strchr(mm, ':'); char* e = strchr(mm, '\n');
                if (c && e && e > c + 2) { size_t len = (size_t)(e - (c + 2)); if (len >= sizeof(exception_sysCpuModel)) len = sizeof(exception_sysCpuModel) - 1;
                    memcpy(exception_sysCpuModel, c + 2, len); exception_sysCpuModel[len] = '\0'; } }
            int maxCoreId = -1; char* p = cbuf;
            while ((p = strstr(p, "core id")) != NULL) { char* c = strchr(p, ':'); if (c) { int id = atoi(c + 1); if (id > maxCoreId) maxCoreId = id; } p += 7; }
            exception_sysCpuPhysical = (maxCoreId >= 0) ? maxCoreId + 1 : 0;
        }
    }

    cpu_set_t set; CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        long online = sysconf(_SC_NPROCESSORS_ONLN);
        snprintf(exception_sysAffinity, sizeof(exception_sysAffinity), "%d of %ld", CPU_COUNT(&set), online > 0 ? online : 0L);
    }

    exception_sysIsRoot = (geteuid() == 0) ? 1 : 0;

    struct rlimit rl;
    if (getrlimit(RLIMIT_STACK,  &rl) == 0) exception_sysUlimitStackKB = (rl.rlim_cur == RLIM_INFINITY) ? -1 : (long)(rl.rlim_cur / 1024);
    if (getrlimit(RLIMIT_CORE,   &rl) == 0) exception_sysUlimitCoreKB  = (rl.rlim_cur == RLIM_INFINITY) ? -1 : (long)(rl.rlim_cur / 1024);
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) exception_sysUlimitNoFile  = (rl.rlim_cur == RLIM_INFINITY) ? -1 : (long)rl.rlim_cur;

    exception_detectVirt();
}

// System info of error reports (crash reports add the dynamic state and are built in the signal handler)
std::string exception_getSystemInfoJson() {
    std::string json = "{";
    json += "\"os\":\"Linux " + json_escape_string(exception_sysKernel) + " " + json_escape_string(exception_sysArch) + "\",";
    json += "\"distro\":\"" + json_escape_string(exception_sysDistro) + "\",";
    json += "\"arch\":\"" + json_escape_string(exception_sysArch) + "\",";
    json += "\"libc\":\"" + json_escape_string(exception_sysLibc) + "\",";
    json += "\"cpuModel\":\"" + json_escape_string(exception_sysCpuModel) + "\",";
    json += "\"virtualization\":\"" + json_escape_string(exception_sysVirt) + "\",";
    json += "\"isElevated\":" + std::string(exception_sysIsRoot ? "true" : "false");
    json += "}";
    return json;
}

// Parse a "Key:\t<N> kB" line from a /proc/self/status buffer. Returns -1 if not found.
static long exception_readProcStatusKB(const char* buf, const char* key) {
    const char* p = strstr(buf, key);
    if (!p) return -1;
    p += strlen(key);
    while (*p == ' ' || *p == '\t') p++;
    return atol(p);
}

// Builds the full crash JSON into exception_json[].
static void exception_buildJson(int sig, siginfo_t* info, ucontext_t* uc, const char* reportPath) {
    unsigned int eip = 0, esp = 0, ebp = 0;
    greg_t* r = uc ? uc->uc_mcontext.gregs : NULL;
    if (r) { eip = (unsigned int)r[REG_EIP]; esp = (unsigned int)r[REG_ESP]; ebp = (unsigned int)r[REG_EBP]; }

    unsigned long tid = (unsigned long)syscall(SYS_gettid);
    unsigned int faultAddr = (info && sig != SIGABRT) ? (unsigned int)(uintptr_t)info->si_addr : 0;

    char mod[128], sym[256]; unsigned int off;
    exception_resolveFrame(eip, mod, sizeof(mod), &off, sym, sizeof(sym));

    char timeStr[32];
    time_t now = time(NULL); struct tm tmNow; localtime_r(&now, &tmNow);
    strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", &tmNow);

    char fault[256];
    snprintf(fault, sizeof(fault), "%s (code %d) at address 0x%08x%s",
        exception_signalName(sig), info ? info->si_code : 0, faultAddr, faultAddr && faultAddr < 0x10000 ? " (near NULL)" : "");

    char exePath[256] = {0};
    ssize_t el = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
    if (el > 0) exePath[el] = '\0'; else exePath[0] = '\0';

    exception_jsonReset();
    exception_jsonRaw("{");
    exception_jsonKeyValue("version", APP_VERSION);
    exception_jsonKeyValue("type", "linux-server");
    exception_jsonKeyValue("installId", "");

    exception_jsonRaw("\"crashInfo\":{");
    exception_jsonKeyValue("kind", "crash");
    exception_jsonRaw("\"exceptionCode\":\"0x%08x\",", (unsigned int)sig);
    exception_jsonKeyValue("exceptionName", exception_signalName(sig));
    exception_jsonRaw("\"exceptionAddress\":\"0x%08x\",", eip);
    exception_jsonKeyValue("moduleName", mod[0] ? mod : "<unknown>");
    exception_jsonRaw("\"fileOffset\":\"0x%08x\",", off);
    exception_jsonKeyValue("faultDescription", fault);
    exception_jsonRaw("\"crashThreadId\":\"%lu\",", tid);
    exception_jsonRaw("\"currentThreadId\":\"%lu\",", tid);
    exception_jsonKeyValue("time", timeStr);
    exception_jsonRaw("\"test\":%d,", exception_testMode);
    exception_jsonRaw("\"signalCode\":%d", info ? info->si_code : 0);
    exception_jsonRaw("},");

    exception_jsonRaw("\"crashContext\":{");
    exception_jsonRaw("\"registers\":{");
    if (r) {
        exception_jsonRaw("\"EIP\":\"0x%08x\",", eip);
        exception_jsonRaw("\"EAX\":\"0x%08x\",", (unsigned int)r[REG_EAX]);
        exception_jsonRaw("\"EBX\":\"0x%08x\",", (unsigned int)r[REG_EBX]);
        exception_jsonRaw("\"ECX\":\"0x%08x\",", (unsigned int)r[REG_ECX]);
        exception_jsonRaw("\"EDX\":\"0x%08x\",", (unsigned int)r[REG_EDX]);
        exception_jsonRaw("\"ESI\":\"0x%08x\",", (unsigned int)r[REG_ESI]);
        exception_jsonRaw("\"EDI\":\"0x%08x\",", (unsigned int)r[REG_EDI]);
        exception_jsonRaw("\"EBP\":\"0x%08x\",", ebp);
        exception_jsonRaw("\"ESP\":\"0x%08x\",", esp);
        exception_jsonRaw("\"EFLAGS\":\"0x%08x\"", (unsigned int)r[REG_EFL]);
    }
    exception_jsonRaw("},");
    exception_jsonRaw("\"memory\":[");
    exception_jsonMemory("stack", esp, 256); exception_jsonChar(',');
    exception_jsonMemory("code", eip >= 32 ? eip - 32 : 0, 64);
    exception_jsonRaw("],\"threads\":[],\"stackCodePointers\":[]");
    exception_jsonRaw("},");

    exception_jsonRaw("\"stacks\":[");
    exception_jsonStackByEbp(eip, ebp, tid);
    exception_jsonChar(',');
    exception_jsonStackByBacktrace(tid);
    exception_jsonRaw("],");

    // --- system / memory (uname + sysinfo) ---
    struct utsname un; memset(&un, 0, sizeof(un));
    uname(&un);
    char host[128] = {0}; gethostname(host, sizeof(host) - 1);
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    struct sysinfo si; memset(&si, 0, sizeof(si));
    sysinfo(&si);
    unsigned long unit = si.mem_unit ? si.mem_unit : 1;
    unsigned long totalMB = (unsigned long)(((unsigned long long)si.totalram * unit) / (1024 * 1024));
    unsigned long freeMB  = (unsigned long)(((unsigned long long)si.freeram  * unit) / (1024 * 1024));

    // --- command line (/proc/self/cmdline: NUL-separated args) ---
    char cmdline[1024] = {0};
    { int cfd = open("/proc/self/cmdline", O_RDONLY);
      if (cfd >= 0) { ssize_t cn = read(cfd, cmdline, sizeof(cmdline) - 1); close(cfd);
        if (cn > 0) { for (ssize_t k = 0; k < cn - 1; k++) if (cmdline[k] == '\0') cmdline[k] = ' '; cmdline[cn] = '\0'; } } }

    // --- process RSS (/proc/self/statm: pages) ---
    unsigned long rssMB = 0;
    { char sm[128] = {0}; int sfd = open("/proc/self/statm", O_RDONLY);
      if (sfd >= 0) { ssize_t sn = read(sfd, sm, sizeof(sm) - 1); close(sfd);
        if (sn > 0) { unsigned long total = 0, rss = 0; if (sscanf(sm, "%lu %lu", &total, &rss) == 2)
            rssMB = (rss * (unsigned long)sysconf(_SC_PAGESIZE)) / (1024 * 1024); } } }

    // --- swap + dynamic memory / thread state ---
    unsigned long swapTotalMB = (unsigned long)(((unsigned long long)si.totalswap * unit) / (1024 * 1024));
    unsigned long swapFreeMB  = (unsigned long)(((unsigned long long)si.freeswap  * unit) / (1024 * 1024));
    long vmPeakMB = -1, vmHWMMB = -1, threadCount = -1;
    { int stfd = open("/proc/self/status", O_RDONLY);
      if (stfd >= 0) { static char stbuf[8192]; ssize_t sn = read(stfd, stbuf, sizeof(stbuf) - 1); close(stfd);
        if (sn > 0) { stbuf[sn] = '\0';
          long vp = exception_readProcStatusKB(stbuf, "VmPeak:"); if (vp > 0) vmPeakMB = vp / 1024;
          long vh = exception_readProcStatusKB(stbuf, "VmHWM:");  if (vh > 0) vmHWMMB  = vh / 1024;
          long th = exception_readProcStatusKB(stbuf, "Threads:"); if (th > 0) threadCount = th; } } }

    exception_jsonRaw("\"systemInfo\":{");
    exception_jsonRaw("\"system\":{");
    char osStr[256]; snprintf(osStr, sizeof(osStr), "%s %s %s", un.sysname, un.release, un.machine);
    exception_jsonKeyValue("os", osStr);
    exception_jsonKeyValue("distro", exception_sysDistro);
    exception_jsonKeyValue("kernel", exception_sysKernel[0] ? exception_sysKernel : un.release);
    exception_jsonKeyValue("arch", exception_sysArch[0] ? exception_sysArch : un.machine);
    exception_jsonKeyValue("libc", exception_sysLibc);
    exception_jsonKeyValue("cpuModel", exception_sysCpuModel);
    exception_jsonKeyValue("hostname", host);
    exception_jsonRaw("\"cpuCores\":\"%ld\",", cores > 0 ? cores : 0);
    exception_jsonRaw("\"cpuCoresPhysical\":\"%d\",", exception_sysCpuPhysical);
    exception_jsonKeyValue("cpuAffinity", exception_sysAffinity);
    exception_jsonKeyValue("virtualization", exception_sysVirt);
    exception_jsonRaw("\"isRoot\":%s,", exception_sysIsRoot ? "true" : "false");
    exception_jsonRaw("\"ulimitStackKB\":\"%ld\",", exception_sysUlimitStackKB);
    exception_jsonRaw("\"ulimitCoreKB\":\"%ld\",", exception_sysUlimitCoreKB);
    exception_jsonRaw("\"ulimitNoFile\":\"%ld\",", exception_sysUlimitNoFile);
    exception_jsonRaw("\"loadAverage\":\"%.2f\",", si.loads[0] / 65536.0);
    exception_jsonRaw("\"uptimeSeconds\":\"%ld\",", (long)si.uptime);
    exception_jsonRaw("\"platform\":\"cod2_lnxded\"}"); exception_jsonChar(',');

    exception_jsonRaw("\"memory\":{");
    exception_jsonRaw("\"physicalTotalMB\":\"%lu\",", totalMB);
    exception_jsonRaw("\"physicalAvailableMB\":\"%lu\",", freeMB);
    exception_jsonRaw("\"swapTotalMB\":\"%lu\",", swapTotalMB);
    exception_jsonRaw("\"swapFreeMB\":\"%lu\"}", swapFreeMB); exception_jsonChar(',');

    exception_jsonRaw("\"processMemory\":{");
    exception_jsonRaw("\"workingSetMB\":\"%lu\",", rssMB);
    exception_jsonRaw("\"peakWorkingSetMB\":\"%ld\",", vmHWMMB);
    exception_jsonRaw("\"virtualPeakMB\":\"%ld\",", vmPeakMB);
    exception_jsonRaw("\"threadCount\":\"%ld\",", threadCount);
    exception_jsonRaw("\"processUptimeSeconds\":\"%ld\"}", (long)(time(NULL) - exception_sysProcStart)); exception_jsonChar(',');

    exception_jsonRaw("\"process\":{");
    exception_jsonRaw("\"processId\":\"%d\",", (int)getpid());
    exception_jsonRaw("\"executablePath\":"); exception_jsonString(exePath); exception_jsonChar(',');
    exception_jsonKeyValue("reportFile", reportPath);
    exception_jsonRaw("\"commandLine\":"); exception_jsonString(cmdline);
    exception_jsonRaw("}"); exception_jsonChar(',');
    exception_jsonModules(); exception_jsonChar(',');
    exception_jsonCvars();
    exception_jsonRaw("},");

    static char loggerBuf[LOG_CAPACITY * (LOG_MSG_LEN + 32)];
    logger_get_recent(loggerBuf, sizeof(loggerBuf));
    exception_jsonLines("loggerLines", loggerBuf);
    exception_jsonChar(',');
    exception_jsonLines("logLines", "");
    exception_jsonRaw("}");
}

// Writes exception_json[] to "<base>.pending.json" (open/write only - safe in the signal handler).
static void exception_writePending(const char* reportPath) {
    char jpath[256];
    snprintf(jpath, sizeof(jpath), "%s" EXCEPTION_PENDING_SUFFIX, reportPath);
    int fd = open(jpath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    if (write(fd, exception_json, exception_jsonPos) < 0) { /* best effort */ }
    close(fd);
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

    // EBP chain: [EBP+0] = previous EBP, [EBP+4] = return address
    exception_write("\n=== STACK (EBP chain) ===\n");
    exception_describeAddress(eip, desc, sizeof(desc));
    exception_write("  0  0x%08x  %s\n", eip, desc);
    unsigned int frame = ebp;
    for (int i = 1; i < 64 && frame != 0 && (frame & 3) == 0; i++) {
        unsigned int words[2];
        if (!exception_safeRead(frame, words, sizeof(words)))
            break;
        if (words[1] == 0)
            break;
        exception_describeAddress(words[1], desc, sizeof(desc));
        exception_write("%3d  0x%08x  %s\n", i, words[1], desc);
        if (words[0] <= frame)
            break;
        frame = words[0];
    }

    // glibc backtrace (follows the signal frame, uses unwind info where available)
    exception_write("\n=== STACK (backtrace) ===\n");
    void* frames[64];
    int count = backtrace(frames, 64);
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
    exception_buildJson(sig, info, (ucontext_t*)ucontextRaw, path);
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

// ---------------------------------------------------------------------------
// Crash-handler self test (Linux)
//
// EXCEPTION_TEST=1 compiles the self test into the build (shipping builds use 0). It is NOT a mode.
// With a test build, choose a scenario at launch:  COD2X_EXCEPTION_TEST=<mode> LD_PRELOAD=... ./cod2_lnxded ...
// The scenario fires EXCEPTION_TEST_DELAY_MS after startup; the handler writes the .log + .pending.json and
// the process dies via the default action. In test mode the pending queue is NOT sent, so test crashes
// never reach production - a runner (tools/test/run_exception_tests_linux.sh) inspects the files directly.
// ---------------------------------------------------------------------------
#ifndef EXCEPTION_TEST
#define EXCEPTION_TEST 0
#endif

#if EXCEPTION_TEST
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
#endif

/** Called once on server start, after the network is up. Sends any crash reports queued from earlier runs. */
void exception_init() {
#if EXCEPTION_TEST
    const char* env = getenv("COD2X_EXCEPTION_TEST");
    int mode = env ? atoi(env) : 0;
    exception_testMode = mode;
    exception_testWriteMarker(mode);
    if (mode > 0) {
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
        return; // do NOT send the pending queue in test mode - test crashes must not reach production
    }
#endif
    std::thread([]() {
        // A dedicated server auto-restarts under Docker/systemd, so a crash is reported shortly after it
        // comes back up. Runs on a normal thread (heap/OpenSSL are fine here), never in the handler.
        // Give the server a moment to finish starting before using the network.
        sleep(10);
        exception_resendPending(".", "cod2x_crash.", false);
    }).detach();
}
