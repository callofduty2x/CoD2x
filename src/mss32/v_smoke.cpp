// Volumetric smoke simulation by FiR3

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstring>
#include <string>

#include "v_smoke.h"
#include "v_smoke_policy.h"
#include "v_smoke/smoke_backend.h"
#include "v_smoke/resolution.hpp"
#include "../shared/cod2_cmd.h"
#include "../shared/cod2_common.h"
#include "../shared/patch.h"
#include "../shared/v_smoke_settings.h"

extern "C" void v_smoke_scheduleFx();

namespace {
constexpr uintptr_t scheduler = 0x00499740;
unsigned char fxPrologue[] = {0x83, 0xec, 0x4c, 0x8b, 0x15, 0x84, 0x76, 0x5d, 0x00};
bool fxInstalled = false;
bool ready = false;
bool policyActive = false;
std::string activeMap;
int beginSceneCmd = -1;
int endSceneCmd = -1;
const char* qualities[] = {"full", "half", "quarter", "auto", nullptr};
dvar_t* quality = nullptr;

int qualityIndex() {
    const int index = quality ? quality->value.integer : cod2_smoke::auto_resolution_index;
    return index >= 0 && index <= cod2_smoke::auto_resolution_index ? index : cod2_smoke::auto_resolution_index;
}

unsigned resolution() {
    return cod2_smoke::resolution_divisor(qualityIndex());
}

const std::string& serverPolicy() {
    static std::string lastSystem, lastServer, policy;
    const char* system = clientState == CLIENT_STATE_ACTIVE ? CL_GetConfigString(CS_SYSTEMINFO) : "";
    const char* server = clientState == CLIENT_STATE_ACTIVE ? CL_GetConfigString(CS_SERVERINFO) : "";
    if (!system) system = "";
    if (!server) server = "";
    if (lastSystem == system && lastServer == server)
        return policy;
    lastSystem = system;
    lastServer = server;
    // mapname is a server dvar. A remote client gets it through CS_SERVERINFO.
    activeMap = v_smoke::policy_from_info(lastServer, "mapname");

    if (v_smoke::policy_from_info(lastSystem, "sv_v_smoke") != "1") {
        // Older servers can opt in with sets sv_v_smoke_policy "v1".
        policy = v_smoke::policy_from_info(lastServer);
        return policy;
    }
    policy = "v1";
    const char* fields[] = {
#define SMOKE_NAME(name, value, low, high) #name,
        COD2_SMOKE_POLICY_FIELDS(SMOKE_NAME)
#undef SMOKE_NAME
    };
    for (const char* field : fields) {
        auto value = v_smoke::policy_from_info(lastSystem, std::string("sv_v_smoke_") + field);
        if (value.empty()) continue;
        if (value.find_first_not_of("0123456789.-+eE") != std::string::npos) {
            policy.clear();
            break;
        }
        policy += " ";
        policy += field;
        policy += "=";
        policy += value;
    }
    return policy;
}

void status() {
    if (!ready) {
        Com_Printf("v_smoke: renderer or FX hook unavailable\n");
        return;
    }
    if (serverPolicy().empty()) {
        Com_Printf("v_smoke: no server policy, using stock smoke\n");
        return;
    }
    char line[1024]{};
    if (Smoke_Status(line, sizeof(line)) > 0)
        Com_Printf("v_smoke: %s\n", line);
    Com_Printf("v_smoke_resolution: %s\n", qualities[qualityIndex()]);
}

void finishScene(const void*) {
    Smoke_EndScene();
}

void afterScene(const refdef_t*) {
    if (ready && policyActive)
        renderer_addCmd(endSceneCmd, 0);
}
} // namespace

void v_smoke_patch() {
    // The assembly entry point replays these two complete instructions for stock FX.
    if (std::memcmp(reinterpret_cast<void*>(scheduler), fxPrologue, sizeof(fxPrologue)) != 0)
        return;
    patch_jump(scheduler, (uintptr_t)v_smoke_scheduleFx);
    fxInstalled = true;
}

void v_smoke_init() {
    beginSceneCmd = renderer_registerCmd(Smoke_BeginScene);
    endSceneCmd = renderer_registerCmd(finishScene);
    renderer_addSceneCallback(afterScene);
    renderer_addReleaseCallback(Smoke_ReleaseDevice);
    quality = Dvar_RegisterEnum("v_smoke_resolution", qualities, cod2_smoke::auto_resolution_index, DVAR_ARCHIVE);
    Cmd_AddCommand("v_smoke_status", status);
}

void v_smoke_rendered(uintptr_t gfxBase) {
    ready = fxInstalled && beginSceneCmd >= 0 && endSceneCmd >= 0 && renderer_cmdsAvailable();
    if (ready) Smoke_Init(gfxBase);
}

void v_smoke_mapChanged() {
    policyActive = false;
    if (ready) {
        Smoke_Settings("", resolution(), "");
        Smoke_MapReload();
    }
}

void v_smoke_unload() {
    if (fxInstalled) {
        patch_copy(scheduler, fxPrologue, sizeof(fxPrologue));
        fxInstalled = false;
    }
    Cmd_RemoveCommand("v_smoke_status");
    v_smoke_mapChanged();
    Smoke_Shutdown();
    ready = false;
}

void v_smoke_scene(const refdef_t* view) {
    if (!ready) return;
    const auto& policy = serverPolicy();
    policyActive = false;
    if (!policy.empty() && view && view->width >= 100 && view->height >= 100) {
        auto* cmd = static_cast<refdef_t*>(renderer_addCmd(beginSceneCmd, sizeof(refdef_t)));
        if (cmd) {
            *cmd = *view;
            policyActive = true;
        }
    }
    Smoke_Settings(policyActive ? policy.c_str() : "", resolution(), activeMap.c_str());
    char line[512]{};
    for (int i = 0; i < 8 && Smoke_PopConsole(line, sizeof(line)) > 0; ++i)
        Com_Printf("^3v_smoke:^7 %s\n", line);
}
