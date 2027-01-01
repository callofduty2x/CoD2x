/*
 * Voice chat (sv_voice 1, bind of +talk) - fixes of the original code, which records and plays the voice by DirectSound.
 *
 * Black screen at the game start
 * The game selects the microphone and sets its level by the Windows mixer (5 functions, the first one is 004b9530). They do
 * not check the result of mixerGetLineInfoA. Since Windows Vista the first mixer is usually a playback device, which has no
 * recording line: the call fails, the number of the connections stays uninitialized and is looped through, up to 4 billion
 * calls. The mixer is not needed, Windows records from its default microphone with the level set in Windows. All 5
 * functions end right away when there is no mixer, so the game is told there is none.
 *
 * Crash without a microphone
 * The error code of DirectSound is printed as a string (%s). Then 004b8dd0 leaves the player (voicePlayer_t) of each client
 * NULL when there is no recording device and writes into it.
 * They are created always, the others can be heard also without a microphone.
 *
 * Crash without a sound device
 * The players can not be created and the game uses them each frame. The voice chat is then turned off.
 *
 * Microphone always open
 * The game records all the time, from its start to its end. Windows then shows the microphone as used and Bluetooth headsets
 * switch to their low quality mode. It is opened only on a server with the voice chat, or to show its level in the menu.
 */

#include "voice.h"

#include <windows.h>
#include <dsound.h>

#include "shared.h"
#include "../shared/cod2_client.h"
#include "../shared/cod2_dvars.h"
#include "../shared/cod2_net.h"
#include "../shared/cod2_server.h"

// Playback of the voice of one client
struct voicePlayer_t {
    int unknown;
    IDirectSoundBuffer* buffer;
};

#define voice_players           (*(voicePlayer_t* (*)[MAX_CLIENTS])0x014b2f38)
// Voice recorded by the microphone, taken from the same pool as the players. Its last item, there is a place only for one
struct voiceRecorder_t {
    IDirectSoundCaptureBuffer* buffer;
    byte data[0x44];
};

#define sv_voice                (*(dvar_t**)0x00d52868)
#define cl_voice                (*(dvar_t**)0x0096b5d8)
#define voice_poolNext          (*(voiceRecorder_t**)0x014b46cc)
#define voice_recorder          (*(voiceRecorder_t**)0x019a1c10)
#define voice_isRecording       (*(bool*)0x019a1c0c)
#define voice_initialized       (*(int*)0x019a1c14)
#define voice_hasPlayback       (*(bool*)0x019a1c3c)
#define voice_hasRecording      (*(bool*)0x019a1c50)

static DWORD voice_levelTime = 0;       // the last time the level of the microphone was drawn
static bool voice_levelShown = false;


static UINT WINAPI voice_mixerGetNumDevs() {
    return 0;
}

/** Called when the sound is shut down (quit, vid_restart, snd_restart), also when it was not initialized. */
static void Voice_Shutdown() {
    if (!voice_initialized)
        return;

    // The original function releases the buffers only when there is a recording device
    for (voicePlayer_t* player : voice_players) {
        if (player && player->buffer) {
            player->buffer->Release();
            player->buffer = NULL;
        }
    }

    // No players: the original function would read them
    if (!voice_hasPlayback)
        voice_hasRecording = false;

    ASM_CALL(RETURN_VOID, 0x004b8ff0);
}

/** Called at the end of the initialization of the sound. */
static void Voice_Init() {
    ASM_CALL(RETURN_VOID, 0x004b8dd0);

    if (!voice_hasPlayback) {
        Com_Printf("Voice chat is off, there is no sound device\n");
        Voice_Shutdown();
    }
}

/** Called each frame to read the recorded data, it starts the recording when it is not running. */
static void Voice_RecordFrame() {
    if (voice_levelShown && GetTickCount() - voice_levelTime > 1000)
        voice_levelShown = false;

    bool isOnVoiceServer = clientState == CLIENT_STATE_ACTIVE && sv_voice->value.boolean && cl_voice->value.boolean;

    if (isOnVoiceServer || voice_levelShown) {
        ASM_CALL(RETURN_VOID, 0x004b9260);
        return;
    }

    if (!voice_initialized || !voice_isRecording)
        return;

    ASM_CALL(RETURN_VOID, 0x004b94e0);      // stop the recording, it does not return the item to the pool
    if (voice_recorder) {
        voice_poolNext = voice_recorder;
        voice_recorder = NULL;
    }
}

/** Level of the microphone drawn in the menu (UI_RECORDLEVEL). */
static float Voice_GetLevel() {
    voice_levelTime = GetTickCount();
    voice_levelShown = true;

    float level;
    ASM_CALL(RETURN_ST0_FLOAT(level), 0x004b9180);
    return level;
}

/**
 * Voice data from the server.
 * 0040e5d0    void CL_VoicePacket(msg_t* msg @ esi)
 */
static void CL_VoicePacket() {
    msg_t* msg;
    ASM( movr, msg, "esi" );

    if (!voice_initialized)
        return;

    ASM_CALL(RETURN_VOID, 0x0040e5d0, 0, ESI(msg));
}


/** Called before the entry point is called. Used to patch the memory. */
void voice_patch() {
    patch_int32(0x0059332c, (int32_t)voice_mixerGetNumDevs);        // import of mixerGetNumDevs, used only by the 5 functions

    patch_byte(0x005b375c, 'x');                                    // "Error initializing direct sound instance!  %s\n"  ->  %x, the argument is a number
    patch_byte(0x005b372d, 'x');                                    // "Error releasing direct sound instance!  %s\n"  ->  %x

    patch_byte(0x004b8f44, 0xeb);                                   // 7504 (jne 0x4b8f4a)  ->  eb04 (jmp 0x4b8f4a), create the player also without a microphone

    patch_jump(0x0044fe23, (unsigned int)Voice_Init);               // end of the initialization of the sound, a tail call
    patch_call(0x0044fe31, (unsigned int)Voice_Shutdown);
    patch_call(0x0040f760, (unsigned int)Voice_RecordFrame);
    patch_call(0x0040f85d, (unsigned int)Voice_RecordFrame);
    patch_call(0x005333d3, (unsigned int)Voice_GetLevel);
    patch_call(0x0040e94e, (unsigned int)CL_VoicePacket);           // CL_PacketEvent
}
