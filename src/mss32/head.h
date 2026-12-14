#ifndef HEAD_H
#define HEAD_H

#include "../shared/cod2_definitions.h"

bool head_testPoint(int clientNum, vec3_t point, float* screenX, float* screenY, float* depth);

void head_init();
void head_patch();

#endif
