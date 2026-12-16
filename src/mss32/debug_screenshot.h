#ifndef DEBUG_SCREENSHOT_H
#define DEBUG_SCREENSHOT_H

// Debug-only console command debug_screenshot <file.bmp> for automated tests: the back buffer of the next frame into a
// BMP file - see debug_screenshot.cpp. In release builds the functions are empty.

void debug_screenshot_frame();
void debug_screenshot_unload();
void debug_screenshot_init();

#endif
