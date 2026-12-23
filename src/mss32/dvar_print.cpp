/*
 * A changed cvar is printed into the console as "set <name> <value>" - by a menu, the game, the server or a script, so the
 * player sees what a setting did.
 *
 * Vanilla: Dvar_SetVariant (00437090), the function every set of a cvar goes through, writes "      dvar set <name>
 * <value>" at its start with Com_PrintMessage channel 4 - only into console_mp.log, before it checks the value (a value
 * out of the domain, a read only, cheat protected or latched cvar, the same value).
 *
 * CoD2x: that call is replaced. It still writes the line into the log; it also remembers the cvar and its value before
 * the change. dvar_print_frame prints the cvars whose value is different now. A change from the console (source 1: a
 * typed command, an executed config, "exec" of a menu) is not printed - the command is in the console already. Printed
 * a frame later: one line for more changes of a cvar in a frame, and the cvars the game sets while it starts are skipped.
 * The ui_* state of the menus is not printed, only the ui_ copies of cvars (ui_r_swapinterval of r_swapinterval).
 * A cvar created by a script and set by a script is not printed either, it is the data of the script (sv_match_totaltime
 * of zPAM, set every second); a cvar of the engine set by a script is (g_speed, g_deadChat).
 * A read only cvar is not printed, only the game sets it (m_rinput_hz, the measured rate of the mouse).
 */

#include "dvar_print.h"

#include <string.h>

#include "shared.h"
#include "../shared/cod2_dvars.h"
#include "debug_pipe.h"


#define DVAR_PRINT_MAX              128     // cvars changed in a frame
#define DVAR_PRINT_SOURCE_CONSOLE   1       // source of Dvar_SetVariant: 0 the game, 1 a console command, 2 a script
#define DVAR_PRINT_SOURCE_SCRIPT    2

// A cvar changed in this frame and its value before the change
static struct {
    dvar_t* dvar;
    char value[1024];   // whole value (MAX_STRING_CHARS), a cut one would differ from the current value and print every set
} dvar_print_changed[DVAR_PRINT_MAX];
static int dvar_print_changedCount = 0;

static bool dvar_print_started = false;     // the first frame ran, the game started


/** Remembers the cvar of the name and its current value, once in a frame. The source is the one of Dvar_SetVariant. */
static void dvar_print_remember(const char* name, int source)
{
    // ui_* is the state of the menus (ui_background_gradient_show, ui_options_section), set while they are opened and switched -
    // not a setting. A ui_ copy of a cvar is printed: the graphics menu edits ui_r_swapinterval, Apply copies it into
    // r_swapinterval.
    if (strncmp(name, "ui_", 3) == 0 && !Dvar_GetDvarByName(name + 3))
        return;

    dvar_t* dvar = Dvar_GetDvarByName(name);
    if (!dvar)
        return;

    // A read only cvar is a value the game shows, not a setting: m_rinput_hz is measured 10 times a second
    if (dvar->flags & DVAR_ROM)
        return;

    // A cvar the engine does not know, created by "set" or setcvar() of a script (DVAR_EXTERNAL), and set by a script is
    // the data of that script - zPAM sets sv_match_totaltime every second. A cvar of the engine set by a script is printed.
    if (source == DVAR_PRINT_SOURCE_SCRIPT && (dvar->flags & DVAR_EXTERNAL))
        return;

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
 * has its old value. The source (an argument of Dvar_SetVariant) is read from the stack of the caller: Dvar_SetVariant
 * has 0x41c bytes of its frame and 2 pushed arguments under it at the call, its arguments are dvarValue_t newValue,
 * int source after the return address.
 */
// 00431d10    void Com_PrintMessage(int32_t channel, char* msg)
static void dvar_print_setVariantMessage(int channel, const char* msg)
{
    #if DEBUG
    debug_pipe_consoleText(msg); // the line for !log of the control pipe, like the other calls of Com_PrintMessage
    #endif

    ASM_CALL(RETURN_VOID, 0x00431d10, 2, PUSH(channel), PUSH(msg));

    if (!dvar_print_started)
        return;

    const char* frame = (const char*)&channel + 8 + 0x41c;     // the stack at the entry of Dvar_SetVariant
    int source = *(const int*)(frame + 8);
    if (source == DVAR_PRINT_SOURCE_CONSOLE)
        return;

    // "      dvar set <name> <value>\n" - the name has no spaces
    const char* name = strstr(msg, "dvar set ");
    if (!name)
        return;
    name += 9;
    char dvarName[128];
    size_t length = strcspn(name, " \n");
    if (length == 0 || length >= sizeof(dvarName))
        return;
    memcpy(dvarName, name, length);
    dvarName[length] = '\0';

    dvar_print_remember(dvarName, source);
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

/** Called before the entry point is called. Used to patch the memory. */
void dvar_print_patch()
{
    // Dvar_SetVariant: Com_PrintMessage(4, "      dvar set %s %s\n") at its start
    patch_call(0x004370c9, (unsigned int)dvar_print_setVariantMessage);
}
