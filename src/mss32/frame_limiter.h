#ifndef FRAME_LIMITER_H
#define FRAME_LIMITER_H

struct dvar_s;

// Values of com_frameSleepType
enum {
    FRAME_LIMITER_GAME,         // the game: timeGetTime clock, Sleep(0) while waiting
    FRAME_LIMITER_SPIN,         // precise clock, waits without giving the processor away
    FRAME_LIMITER_SLEEP,        // precise clock, sleeps on a high resolution timer, then waits like SPIN
    FRAME_LIMITER_COUNT
};

extern struct dvar_s* com_frameSleepType;

const char* frame_limiter_getName(int mode);
float frame_limiter_takeWaitMsec();
long long frame_limiter_getFrameStart();
void frame_limiter_frame();
void frame_limiter_init();
void frame_limiter_unload();

#endif
