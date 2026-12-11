#ifndef FPS_H
#define FPS_H

// FPS counter of the game (cg_drawFPS) with a number-only mode, a position and a size, see fps.cpp

// Values of cg_drawFPS
#define FPS_MODE_OFF        0
#define FPS_MODE_SIMPLE     1       // "125fps(118-131,2)"
#define FPS_MODE_VERBOSE    2       // Simple + statistics of the renderer under it
#define FPS_MODE_TIME       3       // milliseconds per frame + the statistics
#define FPS_MODE_NUMBER     4       // CoD2x: "125"
#define FPS_MODE_NUMBER_MIN 5       // CoD2x: "125fps(98)" - the number and the lowest one of the last second

// cg_drawFPS (FPS_MODE_...), registered as the enum of cgame also before the first map (fps_init)
int fps_getMode();

// Draws the counter of the mode Simple, Number or NumberMin (fpsMin is then the lowest number of the last second) at its position and in its size (cg_drawFPSPositionX / Y, cg_drawFPSScale)
// on a 640x480 screen that starts at originX, originY (real screen pixels) and has units of unitX, unitY pixels.
void fps_drawString(int mode, int fps, int fpsMin, int fpsMax, int deviation, float originX, float originY, float unitX, float unitY);

void fps_init();
void fps_patch();

#endif
