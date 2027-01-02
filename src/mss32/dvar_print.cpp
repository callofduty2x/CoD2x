/*
 * con_printCvars 1: every changed cvar is printed into the console as "set <name> <value>" - by a menu, the game, the
 * server or a script, to see what sets what. Off by default, the game sets cvars all the time (m_rinput_hz 10 times
 * a second, the ui_ state of the menus, the cvars a mod sets on the client).
 *
 * Vanilla: Dvar_SetVariant (00437090), the function every set of a cvar goes through, writes "      dvar set <name>
 * <value>" at its start with Com_PrintMessage channel 4 - only into console_mp.log, before it checks the value (a value
 * out of the domain, a read only, cheat protected or latched cvar, the same value).
 *
 * CoD2x: that call is replaced. It still writes the line into the log; it also remembers the cvar and its value before
 * the change. dvar_print_frame prints the cvars whose value is different now. A change from the console (source 1: a
 * typed command, an executed config, "exec" of a menu) is not printed - the command is in the console already. Printed
 * a frame later: one line for more changes of a cvar in a frame, and the cvars the game sets while it starts are skipped.
 */

#include "dvar_print.h"

#include <string.h>

#include "shared.h"
#include "../shared/cod2_dvars.h"
#include "debug_pipe.h"


#define DVAR_PRINT_MAX              128     // cvars changed in a frame
#define DVAR_PRINT_SOURCE_CONSOLE   1       // source of Dvar_SetVariant: 0 the game, 1 a console command, 2 a script

// A cvar changed in this frame and its value before the change
static struct {
    dvar_t* dvar;
    char value[1024];   // whole value (MAX_STRING_CHARS), a cut one would differ from the current value and print every set
} dvar_print_changed[DVAR_PRINT_MAX];
static int dvar_print_changedCount = 0;

static dvar_t* con_printCvars = NULL;       // 0 = changed cvars are not printed

static bool dvar_print_started = false;    // the first frame ran, the game started


/** Remembers the cvar and its current value, once in a frame. */
static void dvar_print_remember(dvar_t* dvar)
{
    for (int i = 0; i < dvar_print_changedCount; i++) {
        if (dvar_print_changed[i].dvar == dvar)
            return; // the value of the frame start is kept
    }
    if (dvar_print_changedCount >= DVAR_PRINT_MAX)
        return;

    dvar_print_changed[dvar_print_changedCount].dvar = dvar;
    snprintf(dvar_print_changed[dvar_print_changedCount].value, sizeof(dvar_print_changed[0].value), "%s",
        Dvar_ValueToString(dvar, dvar->value));
    dvar_print_changedCount++;
}

/**
 * Called instead of Com_PrintMessage(4, "      dvar set <name> <value>\n") at the start of Dvar_SetVariant, the cvar still
 * has its old value. Dvar_SetVariant keeps its cvar in esi and its argument source in ebp at that call:
 *   00437098  mov ebp, dword [esp+0x41c]   source
 *   004370a8  mov esi, eax                 dvar
 *   004370c9  call Com_PrintMessage
 */
// 00431d10    void Com_PrintMessage(int32_t channel, char* msg)
static void dvar_print_setVariantMessage(esi<dvar_t*> dvar, ebp<int> source, int channel, const char* msg)
{
    #if DEBUG
    debug_pipe_consoleText(msg); // the line for !log of the control pipe, like the other calls of Com_PrintMessage
    #endif

    call(0x00431d10, channel, msg);

    if (!dvar_print_started || !con_printCvars->value.boolean || source == DVAR_PRINT_SOURCE_CONSOLE)
        return;

    dvar_print_remember(dvar);
}


/** Called every frame on frame start: prints the cvars changed since the last frame. */
void dvar_print_frame()
{
    for (int i = 0; i < dvar_print_changedCount; i++) {
        dvar_t* dvar = dvar_print_changed[i].dvar;
        const char* value = Dvar_ValueToString(dvar, dvar->value);
        if (strcmp(value, dvar_print_changed[i].value) == 0)
            continue; // not changed (the same value, rejected or latched)

        if (!value[0] || strchr(value, ' '))
            Com_Printf("set %s \"%s\"\n", dvar->name, value);
        else
            Com_Printf("set %s %s\n", dvar->name, value);
    }
    dvar_print_changedCount = 0;
    dvar_print_started = true;
}

/** Called only once on game start after common inicialization. Used to initialize variables, cvars, etc. */
void dvar_print_init()
{
    con_printCvars = Dvar_RegisterBool("con_printCvars", false, (enum dvarFlags_e)(DVAR_ARCHIVE | DVAR_CHANGEABLE_RESET));
}

/** Called before the entry point is called. Used to patch the memory. */
void dvar_print_patch()
{
    // Dvar_SetVariant: Com_PrintMessage(4, "      dvar set %s %s\n") at its start
    patch_call<dvar_print_setVariantMessage>(0x004370c9);
}
