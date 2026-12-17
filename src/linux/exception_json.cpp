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
#include <stdlib.h>
#include <stdarg.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/sysinfo.h>

#include "shared.h"
#include "../shared/logger.h"
#include "../shared/cod2_dvars.h"
#include "../shared/exception.h"
#include "../shared/password_mask.h"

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

// Append a JSON string value (quoted + escaped). Valid UTF-8 is kept, any other byte above ASCII (a CP1252 hostname,
// a letter cut at the end of the text) is escaped as \u00XX, the same as json_escape_string() does on Windows.
static void exception_jsonString(const char* s) {
    exception_jsonChar('"');
    for (const char* p = s ? s : ""; *p; p++) {
        unsigned char c = (unsigned char)*p;
        uint32_t codePoint;
        int seqLen = c >= 0x80 ? shared_readUtf8((const uint8_t*)p, &codePoint) : 0;
        if (seqLen) {
            for (int i = 0; i < seqLen; i++) exception_jsonChar(p[i]);
            p += seqLen - 1;
            continue;
        }
        switch (c) {
            case '"':  exception_jsonRaw("\\\""); break;
            case '\\': exception_jsonRaw("\\\\"); break;
            case '\n': exception_jsonRaw("\\n"); break;
            case '\r': exception_jsonRaw("\\r"); break;
            case '\t': exception_jsonRaw("\\t"); break;
            default:
                if (c < 0x20 || c >= 0x80) exception_jsonRaw("\\u%04x", c);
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

// Append one entry of a "frames" array; frames after frame 0 are preceded by a comma.
static void exception_jsonFrame(int frameNumber, unsigned int addr) {
    char mod[128], sym[256];
    unsigned int off;
    exception_resolveFrame(addr, mod, sizeof(mod), &off, sym, sizeof(sym));
    exception_jsonRaw("%s{\"frameNumber\":%d,", frameNumber ? "," : "", frameNumber);
    exception_jsonRaw("\"instructionAddress\":\"0x%08x\",", addr);
    exception_jsonRaw("\"moduleOffset\":\"0x%08x\",", off);
    exception_jsonKeyValue("moduleName", mod);
    exception_jsonKeyValue("sectionName", "");
    exception_jsonRaw("\"resolvedSymbol\":");
    exception_jsonString(sym[0] ? sym : "<no symbol>");
    exception_jsonRaw(",\"instruction\":\"\"}");
}

// Opens one "stacks" entry of the crashing thread, up to the start of its "frames" array.
static void exception_jsonStackBegin(unsigned long tid, const char* method) {
    exception_jsonRaw("{");
    exception_jsonKeyValue("threadRole", "crashing thread");
    exception_jsonKeyValue("threadName", "");
    exception_jsonRaw("\"threadId\":\"%lu\",", tid);
    exception_jsonKeyValue("method", method);
    exception_jsonRaw("\"frames\":[");
}

// Closes the "frames" array and the "stacks" entry.
static void exception_jsonStackEnd(const char* diagnosticsMethod) {
    exception_jsonRaw("],\"diagnostics\":{\"method\":\"%s\"}}", diagnosticsMethod);
}

// Append one "stacks" entry: frame 0 at 'eip', then the EBP chain from 'ebp'.
static void exception_jsonStackByEbp(unsigned int eip, unsigned int ebp, unsigned long tid) {
    exception_jsonStackBegin(tid, "EBP chain");
    unsigned int retAddrs[EXCEPTION_MAX_FRAMES - 1];
    int count = exception_walkEbpChain(ebp, retAddrs, EXCEPTION_MAX_FRAMES - 1);
    exception_jsonFrame(0, eip);
    for (int i = 0; i < count; i++)
        exception_jsonFrame(i + 1, retAddrs[i]);
    exception_jsonStackEnd("EBP chain (frame pointer unwind)");
}

// Append one "stacks" entry from glibc backtrace().
static void exception_jsonStackByBacktrace(unsigned long tid) {
    exception_jsonStackBegin(tid, "backtrace");
    void* frames[EXCEPTION_MAX_FRAMES];
    int count = backtrace(frames, EXCEPTION_MAX_FRAMES);
    for (int i = 0; i < count; i++)
        exception_jsonFrame(i, (unsigned int)(uintptr_t)frames[i]);
    exception_jsonStackEnd("glibc backtrace");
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

// Parse a "Key:\t<N> kB" line from a /proc/self/status buffer. Returns -1 if not found.
static long exception_readProcStatusKB(const char* buf, const char* key) {
    const char* p = strstr(buf, key);
    if (!p) return -1;
    p += strlen(key);
    while (*p == ' ' || *p == '\t') p++;
    return atol(p);
}

/** Builds the full crash JSON into exception_json[]. Called from the signal handler. */
void exception_buildJson(int sig, siginfo_t* info, ucontext_t* uc, const char* reportPath) {
    const ExceptionSystemInfo& sys = exception_sysInfo;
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
    password_mask_text(cmdline);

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
    exception_jsonKeyValue("distro", sys.distro);
    exception_jsonKeyValue("kernel", sys.kernel[0] ? sys.kernel : un.release);
    exception_jsonKeyValue("arch", sys.arch[0] ? sys.arch : un.machine);
    exception_jsonKeyValue("libc", sys.libc);
    exception_jsonKeyValue("cpuModel", sys.cpuModel);
    exception_jsonKeyValue("hostname", host);
    exception_jsonRaw("\"cpuCores\":\"%ld\",", cores > 0 ? cores : 0);
    exception_jsonRaw("\"cpuCoresPhysical\":\"%d\",", sys.cpuPhysical);
    exception_jsonKeyValue("cpuAffinity", sys.affinity);
    exception_jsonKeyValue("virtualization", sys.virt);
    exception_jsonRaw("\"isRoot\":%s,", sys.isRoot ? "true" : "false");
    exception_jsonRaw("\"ulimitStackKB\":\"%ld\",", sys.ulimitStackKB);
    exception_jsonRaw("\"ulimitCoreKB\":\"%ld\",", sys.ulimitCoreKB);
    exception_jsonRaw("\"ulimitNoFile\":\"%ld\",", sys.ulimitNoFile);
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
    exception_jsonRaw("\"processUptimeSeconds\":\"%ld\"}", (long)(time(NULL) - sys.procStart)); exception_jsonChar(',');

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
    password_mask_text(loggerBuf);
    exception_jsonLines("loggerLines", loggerBuf);
    exception_jsonChar(',');
    exception_jsonLines("logLines", "");
    exception_jsonRaw("}");
}

/** Writes exception_json[] to "<base>.pending.json" (open/write only - safe in the signal handler). */
void exception_writePending(const char* reportPath) {
    char jpath[256];
    snprintf(jpath, sizeof(jpath), "%s" EXCEPTION_PENDING_SUFFIX, reportPath);
    int fd = open(jpath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    if (write(fd, exception_json, exception_jsonPos) < 0) { /* best effort */ }
    close(fd);
}
