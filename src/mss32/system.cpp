#include "system.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <cpuid.h>

#include "shared.h"

char SYS_WIN_BUILD[64] = {0};
char SYS_WIN_EDITION[64] = {0};
char SYS_WIN_DISPLAY_VERSION[32] = {0};
char SYS_WINE_VERSION[64] = {0};
char SYS_WINE_BUILD[64] = {0};
char SYS_VERSION_INFO[256] = {0};
char SYS_VM_NAME[64] = {0};
char SYS_COMPATIBILITY_FLAGS[64] = {0};
char SYS_LANGUAGE_CODE[8] = {0};
char SYS_VIRTUALIZATION[128] = {0};
char SYS_GPU_INFO[512] = {0};
char SYS_CPU_BRAND[128] = {0};
bool SYS_IS_ELEVATED = false;

// CPU brand string from CPUID leaves 0x80000002-0x80000004 (e.g. "Intel(R) Core(TM) i7-9700K ...").
static void system_getCpuBrand() {
    unsigned int r[12] = {0};
    if (__get_cpuid(0x80000002, &r[0], &r[1], &r[2], &r[3]) &&
        __get_cpuid(0x80000003, &r[4], &r[5], &r[6], &r[7]) &&
        __get_cpuid(0x80000004, &r[8], &r[9], &r[10], &r[11])) {
        char brand[49];
        memcpy(brand, r, 48);
        brand[48] = '\0';
        const char* p = brand; while (*p == ' ') p++;   // CPUID often left-pads with spaces
        snprintf(SYS_CPU_BRAND, sizeof(SYS_CPU_BRAND), "%s", p);
    }
}

extern bool admin_isElevated();


// Retrieves Windows version information from the registry to get the real data (to bypass compatibility modes).
void system_getWindowsVersionInfoFromRegistry() {
    HKEY hKey;
    LONG status;

    // Try 64-bit registry view first
    status = RegOpenKeyExA(
        HKEY_LOCAL_MACHINE,
        "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
        0,
        KEY_READ | KEY_WOW64_64KEY,
        &hKey
    );

    if (status != ERROR_SUCCESS) {
        // Fallback: try 32-bit view (or 32-bit OS)
        status = RegOpenKeyExA(
            HKEY_LOCAL_MACHINE,
            "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
            0,
            KEY_READ,
            &hKey
        );
    }

    if (status != ERROR_SUCCESS) {
        // Failed to open registry key
        return;
    }

    DWORD size;

    // Build number (required)
    size = sizeof(SYS_WIN_BUILD);
    RegQueryValueExA(hKey, "CurrentBuildNumber", NULL, NULL, (LPBYTE)SYS_WIN_BUILD, &size);

    // EditionID (optional)
    size = sizeof(SYS_WIN_EDITION);
    RegQueryValueExA(hKey, "EditionID", NULL, NULL, (LPBYTE)SYS_WIN_EDITION, &size);

    // DisplayVersion (optional)
    size = sizeof(SYS_WIN_DISPLAY_VERSION);
    RegQueryValueExA(hKey, "DisplayVersion", NULL, NULL, (LPBYTE)SYS_WIN_DISPLAY_VERSION, &size);

    RegCloseKey(hKey);
}

// Retrieves the Wine version string and build info if running under Wine.
bool system_getWineVersion() {
    SYS_WINE_VERSION[0] = '\0';

    HMODULE hNtDll = GetModuleHandleA("ntdll.dll");
    if (!hNtDll) return false;

    typedef const char* (__cdecl *wine_get_version_t)(void);
    typedef const char* (__cdecl *wine_get_build_id_t)(void);

    wine_get_version_t wine_get_version = (wine_get_version_t)(void*)GetProcAddress(hNtDll, "wine_get_version");
    wine_get_build_id_t wine_get_build_id = (wine_get_build_id_t)(void*)GetProcAddress(hNtDll, "wine_get_build_id");

    if (!wine_get_version) return false;

    const char* version = wine_get_version();
    const char* build_id = wine_get_build_id ? wine_get_build_id() : NULL;

    // Copy strings
    if (version) {
        snprintf(SYS_WINE_VERSION, sizeof(SYS_WINE_VERSION), "%s", version);
    }
    if (build_id) {
        snprintf(SYS_WINE_BUILD, sizeof(SYS_WINE_BUILD), "%s", build_id);
    }

    return true;
}


/**
 * Check if "Run as Administrator" or compatibility flag is set for the specified executable.
 * Returns true if any flag is set, false otherwise.
 */
void system_getCompatibilityFlags() {
    HKEY hKey;
    const char* registryPath = "Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers";
    LONG result;
    char valueData[512] = {0};
    DWORD valueSize = sizeof(valueData);

    // Open the Layers registry key for querying value
    result = RegOpenKeyExA(HKEY_CURRENT_USER, registryPath, 0, KEY_QUERY_VALUE, &hKey);
    if (result != ERROR_SUCCESS) return; // Key does not exist, so no flags are set

    // Query the value for the specified executable path
    result = RegQueryValueExA(hKey, EXE_PATH, NULL, NULL, (LPBYTE)valueData, &valueSize);

    RegCloseKey(hKey);

    if (result != ERROR_SUCCESS) return; // Value does not exist, so no flags are set

    // List of known compatibility flags to check
    // "RUNASADMIN", "WIN95", "WIN98", "WINXPSP2", "WINXPSP3", "VISTARTM", "VISTASP1", "WIN7RTM", "WIN8RTM",

    strncpy(SYS_COMPATIBILITY_FLAGS, valueData, sizeof(SYS_COMPATIBILITY_FLAGS) - 1);
}


// Checks if the system is running under a virtual machine by checking the BIOS information.
bool system_isVirtualMachineBios() {
    char buffer[256] = {0};
    DWORD bufferSize = sizeof(buffer);

    SYS_VM_NAME[0] = '\0';

    LSTATUS result = RegGetValueA(
        HKEY_LOCAL_MACHINE,
        "HARDWARE\\DESCRIPTION\\System\\BIOS",
        "SystemManufacturer",
        RRF_RT_REG_SZ,
        NULL,
        buffer,
        &bufferSize
    );

    if (result != ERROR_SUCCESS)
        return false;

    // Convert to lowercase for case-insensitive match
    CharLowerA(buffer);

    if (strstr(buffer, "vmware") != NULL) {
        strncpy(SYS_VM_NAME, "VMware", sizeof(SYS_VM_NAME) - 1);
        return true;
    }
    if (strstr(buffer, "virtualbox") != NULL) {
        strncpy(SYS_VM_NAME, "VirtualBox", sizeof(SYS_VM_NAME) - 1);
        return true;
    }
    if (strstr(buffer, "qemu") != NULL) {
        strncpy(SYS_VM_NAME, "QEMU", sizeof(SYS_VM_NAME) - 1);
        return true;
    }
    if (strstr(buffer, "microsoft corporation") != NULL) { // Hyper-V
        strncpy(SYS_VM_NAME, "Hyper-V", sizeof(SYS_VM_NAME) - 1);
        return true;
    }
    if (strstr(buffer, "parallels") != NULL) {
        strncpy(SYS_VM_NAME, "Parallels", sizeof(SYS_VM_NAME) - 1);
        return true;
    }

    return false;
}

void system_getLanguageCode(char *buffer, int bufferSize) {
    if (!GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_SISO3166CTRYNAME, buffer, bufferSize)) {
        snprintf(buffer, bufferSize, "??");
    }
}

// Reads the display adapters and their driver versions from the registry.
// Format: "<adapter> (driver <version>, <date>)", multiple adapters separated by "; ".
void system_getGpuInfo() {
    size_t pos = 0;
    SYS_GPU_INFO[0] = '\0';

    for (DWORD i = 0; i < 16 && pos + 1 < sizeof(SYS_GPU_INFO); i++) {
        DISPLAY_DEVICEA dd = {};
        dd.cb = sizeof(dd);
        if (!EnumDisplayDevicesA(NULL, i, &dd, 0))
            break;
        if ((dd.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) || dd.DeviceString[0] == '\0')
            continue;

        // The same adapter is listed once per output
        if (strstr(SYS_GPU_INFO, dd.DeviceString))
            continue;

        // DeviceKey: \Registry\Machine\System\CurrentControlSet\Control\Video\{GUID}\0000
        char driverVersion[64] = {0};
        char driverDate[32] = {0};
        const char* prefix = "\\Registry\\Machine\\";
        size_t prefixLen = strlen(prefix);
        HKEY hKey;
        if (_strnicmp(dd.DeviceKey, prefix, prefixLen) == 0 &&
            RegOpenKeyExA(HKEY_LOCAL_MACHINE, dd.DeviceKey + prefixLen, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            DWORD size = sizeof(driverVersion) - 1;
            RegQueryValueExA(hKey, "DriverVersion", NULL, NULL, (LPBYTE)driverVersion, &size);
            size = sizeof(driverDate) - 1;
            RegQueryValueExA(hKey, "DriverDate", NULL, NULL, (LPBYTE)driverDate, &size);
            RegCloseKey(hKey);
        }

        int wrote = snprintf(SYS_GPU_INFO + pos, sizeof(SYS_GPU_INFO) - pos, "%s%s (driver %s, %s)%s",
            pos > 0 ? "; " : "", dd.DeviceString,
            driverVersion[0] ? driverVersion : "?",
            driverDate[0] ? driverDate : "?",
            (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) ? " [primary]" : "");
        if (wrote < 0)
            break;
        pos += (size_t)wrote;
        if (pos >= sizeof(SYS_GPU_INFO))
            break;
    }
}


// D3DKMT structures of d3dkmthk.h (not in the MinGW headers)
typedef struct {
    UINT hAdapter;
    LUID AdapterLuid;
    ULONG NumOfSources;
    BOOL bPrecisePresentRegionsPreferred;
} system_adapterInfo_t;
typedef struct {
    ULONG NumAdapters;
    system_adapterInfo_t* pAdapters;
} system_enumAdapters2_t;
typedef struct {
    UINT hAdapter;
    int Type;
    void* pPrivateDriverData;
    UINT PrivateDriverDataSize;
} system_queryAdapterInfo_t;
typedef struct {
    UINT hAdapter;
} system_closeAdapter_t;

typedef LONG (APIENTRY *D3DKMTEnumAdapters2_t)(system_enumAdapters2_t* enumAdapters);
typedef LONG (APIENTRY *D3DKMTQueryAdapterInfo_t)(const system_queryAdapterInfo_t* queryAdapterInfo);
typedef LONG (APIENTRY *D3DKMTCloseAdapter_t)(const system_closeAdapter_t* closeAdapter);

#define SYSTEM_KMTQAITYPE_WDDM_2_7_CAPS     70          // D3DKMT_WDDM_2_7_CAPS: bit 0 HwSchSupported, bit 1 HwSchEnabled
#define SYSTEM_ADAPTERS                     16

/**
 * State of the hardware-accelerated GPU scheduling, SYSTEM_GPU_SCHEDULING_*. Asked from the graphics drivers: the registry value
 * (HwSchMode) is missing when the default of the driver is used, and it says nothing about a driver that does not support it.
 * The setting is used only after a restart of Windows, so it is read once.
 */
int system_getGpuScheduling() {
    static int state = -1;
    if (state >= 0)
        return state;
    state = SYSTEM_GPU_SCHEDULING_UNKNOWN;

    // Windows 8 and newer, the caps since Windows 10 2004 (WDDM 2.7)
    HMODULE gdi = GetModuleHandleA("gdi32.dll");
    D3DKMTEnumAdapters2_t enumAdapters = gdi ? (D3DKMTEnumAdapters2_t)(void*)GetProcAddress(gdi, "D3DKMTEnumAdapters2") : NULL;
    D3DKMTQueryAdapterInfo_t queryAdapterInfo = gdi ? (D3DKMTQueryAdapterInfo_t)(void*)GetProcAddress(gdi, "D3DKMTQueryAdapterInfo") : NULL;
    D3DKMTCloseAdapter_t closeAdapter = gdi ? (D3DKMTCloseAdapter_t)(void*)GetProcAddress(gdi, "D3DKMTCloseAdapter") : NULL;
    if (!enumAdapters || !queryAdapterInfo || !closeAdapter)
        return state;

    system_adapterInfo_t adapters[SYSTEM_ADAPTERS] = {};
    system_enumAdapters2_t enumInfo = { SYSTEM_ADAPTERS, adapters };
    if (enumAdapters(&enumInfo) < 0)
        return state;

    // The setting is one for all graphics cards, the ones that support it follow it (the software renderer does not)
    bool answered = false, supported = false, enabled = false;
    for (ULONG i = 0; i < enumInfo.NumAdapters && i < SYSTEM_ADAPTERS; i++) {
        UINT caps = 0;
        system_queryAdapterInfo_t query = { adapters[i].hAdapter, SYSTEM_KMTQAITYPE_WDDM_2_7_CAPS, &caps, sizeof(caps) };
        if (queryAdapterInfo(&query) >= 0) {
            answered = true;
            if (caps & 1) {
                supported = true;
                if (caps & 2) enabled = true;
            }
        }
        system_closeAdapter_t close = { adapters[i].hAdapter };
        closeAdapter(&close);
    }

    if (answered)
        state = !supported ? SYSTEM_GPU_SCHEDULING_UNSUPPORTED : (enabled ? SYSTEM_GPU_SCHEDULING_ON : SYSTEM_GPU_SCHEDULING_OFF);
    return state;
}

const char* system_getGpuSchedulingName(int state) {
    switch (state) {
        case SYSTEM_GPU_SCHEDULING_ON:          return "on";
        case SYSTEM_GPU_SCHEDULING_OFF:         return "off";
        case SYSTEM_GPU_SCHEDULING_UNSUPPORTED: return "not supported";
        default:                                return "unknown";
    }
}


void system_getInfo() {
    // Get Windows version info
    system_getWindowsVersionInfoFromRegistry();

    // Get Wine version if running under Wine
    bool isWine = system_getWineVersion();

    // Get virtualization info
    bool isVM = system_isVirtualMachineBios();

    char virtualization[128];
    if (isWine) {
        snprintf(virtualization, sizeof(virtualization), "wine-%s-%s", SYS_WINE_VERSION, SYS_WINE_BUILD);
    } else if (isVM) {
        snprintf(virtualization, sizeof(virtualization), "VM-%s", SYS_VM_NAME);
    } else {
        snprintf(virtualization, sizeof(virtualization), "0");
    }

    // Get language code
    char languageCode[8] = {0};
    system_getLanguageCode(languageCode, sizeof(languageCode)); 

    // Get compatibility flags
    system_getCompatibilityFlags();

    // Get display adapters and driver versions (used in crash and error reports)
    system_getGpuInfo();

    // Get CPU brand string
    system_getCpuBrand();

    // If running with admin rights, append "admin" to the virtualization string
    bool isElevated = admin_isElevated();

    // Store computed values as globals
    strncpy(SYS_LANGUAGE_CODE, languageCode, sizeof(SYS_LANGUAGE_CODE) - 1);
    strncpy(SYS_VIRTUALIZATION, virtualization, sizeof(SYS_VIRTUALIZATION) - 1);
    SYS_IS_ELEVATED = isElevated;

    // Compose final version info string
    // Format: "<build>-<edition>-<displayVersion>-<language>-<virtualization>-<compatibilityFlags>-<admin>"
    snprintf(SYS_VERSION_INFO, sizeof(SYS_VERSION_INFO), "%s\n%s\n%s\n%s\n%s\n%s\n%s", SYS_WIN_BUILD, SYS_WIN_EDITION, SYS_WIN_DISPLAY_VERSION, SYS_LANGUAGE_CODE, virtualization, SYS_COMPATIBILITY_FLAGS, isElevated ? "admin" : "user");

    //MessageBoxA(NULL, SYS_VERSION_INFO, "System Info", MB_OK | MB_ICONINFORMATION);
}