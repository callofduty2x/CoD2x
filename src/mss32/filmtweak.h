#ifndef FILMTWEAK_H
#define FILMTWEAK_H

struct dvar_s;

// The values of the film tweaks, the ones of the edited set: the one of the map, in the menu the selected one (filmtweak_maps.cpp)
extern struct dvar_s* r_filmTweakContrast;
extern struct dvar_s* r_filmTweakBrightness;
extern struct dvar_s* r_filmTweakGamma;
extern struct dvar_s* r_filmTweakSaturation;
extern struct dvar_s* r_filmTweakSkySaturation;
extern struct dvar_s* r_filmTweakColor;
extern struct dvar_s* r_filmTweakDarkTint;
extern struct dvar_s* r_filmTweakLightTint;

void filmtweak_rendered();
void filmtweak_frame();
void filmtweak_unload();
void filmtweak_init();

#endif
