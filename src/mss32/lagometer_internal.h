#ifndef LAGOMETER_INTERNAL_H
#define LAGOMETER_INTERNAL_H

// Parts of the lagometer that use each other, only for lagometer*.cpp:
//   lagometer.cpp          graph and cause of the lags under it (cg_drawLagometer), split of the frame time
//   lagometer_record.cpp   recording of every frame (command "lagometer"), its bar on the screen and the report

#include <windows.h>

// lagometer.cpp
ULONG64 lagometer_getThreadCycles(HANDLE thread);
double lagometer_getCyclesPerMsec();

// lagometer_record.cpp
void lagometer_record_frame(float frameMsec, float graphicsOverMsec, float waitOverMsec, float limiterOverMsec);
void lagometer_record_init();
void lagometer_record_unload();

#endif
