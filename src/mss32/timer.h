#ifndef TIMER_H
#define TIMER_H

struct dvar_s;

extern struct dvar_s* com_timerResolution;

void timer_frame();
void timer_init();

#endif
