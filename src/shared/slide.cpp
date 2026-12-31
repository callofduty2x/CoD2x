// Fix: the "slide bug". A player who is hit (takes damage with knockback) while he is in the air during a jump keeps
// his speed when he lands and slides over the ground instead of being slowed down. It is the hardest of the known CoD2
// bugs (zPAM README, 5.1), unfixed until now.
//
// Cause. pm_flags has three "timed" bits that SHARE one counter, ps->pm_time: PMF_SLIDING (0x200), the knockback time
// (0x400, no name in the engine) and PMF_JUMPING (0x80000, set by a jump, cleared on landing). A jump sets PMF_JUMPING
// with pm_time = 0. Taking damage runs the knockback in G_DamageClient: it always adds the push velocity and, when
// pm_time is 0, sets the knockback bit and pm_time to 50..200 ms. Hit in the air, the player now has PMF_JUMPING plus
// the knockback bit with pm_time set. When that timer runs out - still in the air - PM_DropTimers does
// pm_flags &= ~(0x200|0x400|0x80000), which also wipes PMF_JUMPING. So on landing Jump_ActivateSlowdown (it only starts
// the land slowdown when pm_time == 0 and does not see PMF_JUMPING anymore) never runs: the land slowdown that would
// scale the velocity by 0.65 and add extra friction is lost, and with no friction the player slides.
//
// Fix. The knockback timer only makes sense on the ground (it is the little skid when you are shot while standing).
// In the air it does nothing but destroy PMF_JUMPING, so while the player is airborne we clear the knockback bit and
// free pm_time, leaving PMF_JUMPING intact; the land slowdown then runs normally on landing. The push velocity that
// the knockback added is NOT touched, and a knockback taken on the ground is NOT touched, so nothing about how the
// game plays changes - only the lost land slowdown is restored.
//
// Where. Pmove runs both for the authoritative server and for client side movement prediction, and the knockback bit
// is only ever set by the server game code (G_DamageClient). We therefore clear it only when a local server is running
// (sv_running): on a dedicated or listen server this fixes the authoritative movement, while a pure client's
// prediction is left completely untouched. That matters because a fixed client predicting against an unfixed (vanilla)
// server would mispredict the landing and rubber-band; this way the fix is purely server side, and a vanilla client on
// a fixed server is correct too (the server simply never sends the bad state). On the Linux dedicated server there is
// no client at all, so sv_running is simply always set there. PmoveSingle has a single caller, the call in Pmove
// (Win 0051afc1, Linux 080e94ea), so redirecting that one call covers every pmove.

#include "slide.h"
#include "shared.h"
#include "assembly.h"
#include "cod2_player.h"   // pmove_t, playerState_t, PMF_JUMPING, PMF_SLIDING
#include "cod2_entity.h"   // ENTITYNUM_NONE
#include "cod2_dvars.h"    // sv_running
#include "patch.h"

// The knockback time bit of pm_flags. It shares ps->pm_time with PMF_SLIDING (0x200) and PMF_JUMPING (0x80000).
#define PMF_TIME_KNOCKBACK 0x400

// Win 0051a7a0 / Linux 080e8934    void PmoveSingle(pmove_t* pm)
static void my_PmoveSingle(pmove_t* pm) {
    playerState_t* ps = pm->ps;

    if (sv_running && sv_running->value.boolean
        && ps->groundEntityNum == ENTITYNUM_NONE
        && (ps->pm_flags & PMF_TIME_KNOCKBACK)) {
        ps->pm_flags &= ~PMF_TIME_KNOCKBACK;    // the knockback bit, which otherwise wipes PMF_JUMPING when it expires
        ps->pm_time = 0;                        // it owns pm_time while airborne; free it so the land slowdown can run
    }

    // Call the original PmoveSingle
    { ASM_CALL(RETURN_VOID, ADDR(0x0051a7a0, 0x080e8934), 1, PUSH(pm)); }
}

void slide_patch() {
    // The only call to PmoveSingle, inside Pmove - redirect it to our wrapper.
    //   Win   0051afc1  e8 da f7 ff ff   call PmoveSingle (0051a7a0), in Pmove (0051af70)
    //   Linux 080e94ea  e8 45 f4 ff ff   call PmoveSingle (080e8934), in Pmove (080e9464)
    patch_call(ADDR(0x0051afc1, 0x080e94ea), (unsigned int)&my_PmoveSingle);
}
