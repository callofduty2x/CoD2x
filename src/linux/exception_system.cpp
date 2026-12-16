#include "exception.h"
#include "exception_internal.h"

#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/utsname.h>
#include <sched.h>              // sched_getaffinity, CPU_COUNT
#include <sys/resource.h>       // getrlimit
#include <gnu/libc-version.h>   // gnu_get_libc_version
#include <string>

#include "shared.h"
#include "../shared/json.h"
#include "../shared/exception.h"

ExceptionSystemInfo exception_sysInfo;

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
    char* virt = exception_sysInfo.virt;
    size_t virtSize = sizeof(exception_sysInfo.virt);
    if (access("/.dockerenv", F_OK) == 0) { snprintf(virt, virtSize, "docker"); return; }
    int fd = open("/proc/1/cgroup", O_RDONLY);
    if (fd >= 0) {
        char buf[1024]; ssize_t n = read(fd, buf, sizeof(buf) - 1); close(fd);
        if (n > 0) { buf[n] = '\0';
            if (strstr(buf, "kubepods"))  { snprintf(virt, virtSize, "kubernetes"); return; }
            if (strstr(buf, "docker"))    { snprintf(virt, virtSize, "docker"); return; }
            if (strstr(buf, "lxc"))       { snprintf(virt, virtSize, "lxc"); return; }
        }
    }
    char prod[128] = "";
    fd = open("/sys/class/dmi/id/product_name", O_RDONLY);
    if (fd >= 0) { ssize_t n = read(fd, prod, sizeof(prod) - 1); close(fd);
        if (n > 0) { prod[n] = '\0'; char* nl = strchr(prod, '\n'); if (nl) *nl = '\0';
            if (strstr(prod, "VMware") || strstr(prod, "VirtualBox") || strstr(prod, "KVM") ||
                strstr(prod, "QEMU") || strstr(prod, "Virtual Machine") || strstr(prod, "Xen")) {
                snprintf(virt, virtSize, "%s", prod); return; } } }
    if (strstr(exception_sysInfo.kernel, "microsoft") || strstr(exception_sysInfo.kernel, "WSL")) { snprintf(virt, virtSize, "wsl"); return; }
    snprintf(virt, virtSize, "none");
}

/** Gathers the static system environment into exception_sysInfo. Called once at startup, not in the signal handler. */
void exception_gatherStaticSystemInfo() {
    ExceptionSystemInfo& s = exception_sysInfo;
    s.procStart = time(NULL);

    struct utsname un; memset(&un, 0, sizeof(un));
    if (uname(&un) == 0) {
        snprintf(s.kernel, sizeof(s.kernel), "%s", un.release);
        snprintf(s.arch,   sizeof(s.arch),   "%s", un.machine);
    }

    if (!exception_readOsRelease("PRETTY_NAME", s.distro, sizeof(s.distro)))
        exception_readOsRelease("NAME", s.distro, sizeof(s.distro));

    snprintf(s.libc, sizeof(s.libc), "%s", gnu_get_libc_version());

    // CPU model name + (approximate) physical core count from /proc/cpuinfo.
    int fd = open("/proc/cpuinfo", O_RDONLY);
    if (fd >= 0) {
        static char cbuf[131072]; ssize_t n = read(fd, cbuf, sizeof(cbuf) - 1); close(fd);
        if (n > 0) { cbuf[n] = '\0';
            char* mm = strstr(cbuf, "model name");
            if (mm) { char* c = strchr(mm, ':'); char* e = strchr(mm, '\n');
                if (c && e && e > c + 2) { size_t len = (size_t)(e - (c + 2)); if (len >= sizeof(s.cpuModel)) len = sizeof(s.cpuModel) - 1;
                    memcpy(s.cpuModel, c + 2, len); s.cpuModel[len] = '\0'; } }
            int maxCoreId = -1; char* p = cbuf;
            while ((p = strstr(p, "core id")) != NULL) { char* c = strchr(p, ':'); if (c) { int id = atoi(c + 1); if (id > maxCoreId) maxCoreId = id; } p += 7; }
            s.cpuPhysical = (maxCoreId >= 0) ? maxCoreId + 1 : 0;
        }
    }

    cpu_set_t set; CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        long online = sysconf(_SC_NPROCESSORS_ONLN);
        snprintf(s.affinity, sizeof(s.affinity), "%d of %ld", CPU_COUNT(&set), online > 0 ? online : 0L);
    }

    s.isRoot = (geteuid() == 0) ? 1 : 0;

    struct rlimit rl;
    if (getrlimit(RLIMIT_STACK,  &rl) == 0) s.ulimitStackKB = (rl.rlim_cur == RLIM_INFINITY) ? -1 : (long)(rl.rlim_cur / 1024);
    if (getrlimit(RLIMIT_CORE,   &rl) == 0) s.ulimitCoreKB  = (rl.rlim_cur == RLIM_INFINITY) ? -1 : (long)(rl.rlim_cur / 1024);
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) s.ulimitNoFile  = (rl.rlim_cur == RLIM_INFINITY) ? -1 : (long)rl.rlim_cur;

    exception_detectVirt();
}

/** System info of error reports (crash reports add the dynamic state and are built in the signal handler). */
std::string exception_getSystemInfoJson() {
    const ExceptionSystemInfo& s = exception_sysInfo;
    std::string json = "{";
    json += "\"os\":\"Linux " + json_escape_string(s.kernel) + " " + json_escape_string(s.arch) + "\",";
    json += "\"distro\":\"" + json_escape_string(s.distro) + "\",";
    json += "\"arch\":\"" + json_escape_string(s.arch) + "\",";
    json += "\"libc\":\"" + json_escape_string(s.libc) + "\",";
    json += "\"cpuModel\":\"" + json_escape_string(s.cpuModel) + "\",";
    json += "\"virtualization\":\"" + json_escape_string(s.virt) + "\",";
    json += "\"isElevated\":" + std::string(s.isRoot ? "true" : "false");
    json += "}";
    return json;
}
