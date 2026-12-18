#pragma once

#include "../shared/cod2_client.h"

void v_smoke_patch();
void v_smoke_init();
bool v_smoke_earlyComposite();
void v_smoke_unload();
void v_smoke_rendered(uintptr_t gfxBase);
void v_smoke_scene(const refdef_t* view);
void v_smoke_mapChanged();
