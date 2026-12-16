#ifndef SYSTEM_H
#define SYSTEM_H

extern char SYS_WIN_BUILD[64];
extern char SYS_WIN_EDITION[64];
extern char SYS_WIN_DISPLAY_VERSION[32];
extern char SYS_WINE_VERSION[64];
extern char SYS_WINE_BUILD[64];
extern char SYS_VERSION_INFO[256];
extern char SYS_VM_NAME[64];
extern char SYS_COMPATIBILITY_FLAGS[64];
extern char SYS_LANGUAGE_CODE[8];
extern char SYS_VIRTUALIZATION[128];
extern char SYS_GPU_INFO[512];
extern char SYS_CPU_BRAND[128];
extern bool SYS_IS_ELEVATED;

// Hardware-accelerated GPU scheduling of Windows (system_getGpuScheduling)
enum {
    SYSTEM_GPU_SCHEDULING_UNKNOWN,          // older than Windows 10 2004, Wine, or the driver did not answer
    SYSTEM_GPU_SCHEDULING_UNSUPPORTED,      // no graphics card / driver supports it
    SYSTEM_GPU_SCHEDULING_OFF,
    SYSTEM_GPU_SCHEDULING_ON,
};

int system_getGpuScheduling();
const char* system_getGpuSchedulingName(int state);
void system_getInfo();

#endif