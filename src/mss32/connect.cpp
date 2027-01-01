// Fix: connecting to a remote server while a local (listen) server is running left the game stuck in
// "CONNECTING" forever. CoD2's CL_Connect_f (0x004b3900) never shuts the local server down (unlike the
// Quake 3 engine it descends from), so com_sv_running stayed set, the client never sent "getchallenge"
// and the connection hung. A "disconnect" (which stops the local server) before the "connect" was the
// only way out. Reproducible from a devmap in this build and in 1.4.6.8, so it is a pre-existing engine
// bug, not a regression. "reconnect" is affected too, but it runs through this same command
// (CL_Reconnect_f only does Cbuf_AddText("connect <addr>")), so it is covered automatically.
//
// We redirect the "connect" command (registered with a push of CL_Connect_f at 0x004114cf, the same
// place CoD2x already redirects "record"/"demo"/"localservers"/"globalservers") to a wrapper that shuts
// the local server down first, then runs the original CL_Connect_f.
//
// The decision mirrors what CL_Connect_f itself does: it resolves the target and treats it as local
// only when NET_IsLocalAddress is true, which (see its disassembly at 0x00448710) means the resolved
// type is NA_LOOPBACK. So we resolve the target the same way and shut the local server down only for a
// genuine, resolvable, non-local address:
//   - a bad or misspelled target does not resolve, so the local game is kept (connect just prints an
//     error, exactly as before);
//   - "localhost" resolves to NA_LOOPBACK (a reconnect to our own listen server), so it is kept too;
//   - any real address shuts the local server down and the connect now proceeds.

#include "shared.h"
#include "assembly.h"
#include "../shared/cod2_net.h"     // netaddr_s, NA_LOOPBACK, NA_INIT, NA_BAD
#include "../shared/cod2_dvars.h"   // sv_running
#include "../shared/cod2_cmd.h"     // Cmd_Argc, Cmd_Argv
#include "../shared/patch.h"
#include "connect.h"

void SV_Shutdown(const char* error); // src/shared/server.cpp

// 004b3900    void CL_Connect_f()   - the handler of the command "connect"
static void connect_cmd() {
    if (sv_running && sv_running->value.boolean && Cmd_Argc() >= 2) {
        const char* target = Cmd_Argv(1);

        netaddr_s adr;
        adr.type = NA_BAD;
        netaddr_s* padr = &adr;
        int resolved = 0;

        // 00448d50   int NET_StringToAdr(const char* str /*eax*/, netaddr_s* out /*ebx*/)
        { ASM_CALL(RETURN(resolved), 0x00448d50, 0, EAX(target), EBX(padr)); }

        // NET_IsLocalAddress (0x00448710) is true only for NA_LOOPBACK / NA_INIT.
        bool isLocal = (adr.type == NA_LOOPBACK || adr.type == NA_INIT);
        if (resolved && !isLocal) {
            SV_Shutdown("Connecting to a remote server");
        }
    }

    // Call the original function
    { ASM_CALL(RETURN_VOID, 0x004b3900); }
}

void connect_patch() {
    // 004114cf  68 00 39 4b 00   push CL_Connect_f   - the registration of the command "connect"
    patch_int32(0x004114cf + 1, (int32_t)&connect_cmd);
}
