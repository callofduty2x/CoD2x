#pragma once
#include "../renderer.h"
#include "../../shared/cod2_file.h"
#include "../../shared/cod2_dvars.h"

void Smoke_Init(uintptr_t base);
void Smoke_Shutdown();
void Smoke_ReleaseDevice();
void Smoke_BeginScene(const void* data);
void Smoke_EndScene();
void Smoke_Settings(const char* policy, unsigned resolution, const char* map);
void Smoke_MapReload();
int Smoke_PopConsole(char* buffer, unsigned size);
int Smoke_Status(char* buffer, unsigned size);
extern "C" int __cdecl v_smoke_effect(const char* const* definition, const float* position);
