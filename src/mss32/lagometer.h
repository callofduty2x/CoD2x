#ifndef LAGOMETER_H
#define LAGOMETER_H

// lagometer.cpp
void lagometer_renderBegin();
void lagometer_renderEnd();
void lagometer_frame();
void lagometer_init();
void lagometer_patch();
void lagometer_unload();

// lagometer_record.cpp
void lagometer_record_draw();
bool lagometer_record_startLight();
void lagometer_record_stopLight();

#endif
