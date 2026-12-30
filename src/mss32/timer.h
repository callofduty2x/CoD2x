#ifndef TIMER_H
#define TIMER_H

struct dvar_s;

extern struct dvar_s* com_timerResolution;
extern struct dvar_s* com_timerResolutionValue;

bool timer_getResolution(float* requestedMs, float* currentMs);
void timer_frame();
void timer_init();

#endif
