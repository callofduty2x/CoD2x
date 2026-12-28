#ifndef TEXT_H
#define TEXT_H

#include <stdint.h>

#include <string>
#include <vector>

// cg_hudChatPosition (the left bottom of the chat, 640x480 units), also out of a match where cgame did not register it yet
void text_getChatPosition(float* x, float* y);

// While true, texts are drawn and measured as they are, their codes as characters (the value of an edit field of a menu)
void text_setLiteral(bool literal);

// The codes that end the CoD2x styles of a text put into another text, "" if nothing has to be ended
#define TEXT_RESTORE_CODES_SIZE 16
void text_getRestoreCodes(const char* before, const char* inserted, char out[TEXT_RESTORE_CODES_SIZE]);

// The codes that are on at the end of the text, to continue it in the same style (wrapped lines), "" if none
void text_getEndCodes(const char* text, char out[TEXT_RESTORE_CODES_SIZE]);

// Length of the color code at the start of the text ("^1" = 2) and its color (4 floats), 0 and white if there is none
int text_getColorCode(const char* text, float color[4]);

// The text cut so it is not wider than maxWidth (units of UI_TextWidth), a cut one ends with "..."
std::string text_shorten(const std::string& text, float maxWidth, void** font, float scale);

// The text in lines not wider than maxWidth, divided at the spaces (a longer word is cut), the colors go on in the next line
std::vector<std::string> text_wrap(const std::string& text, float maxWidth, void** font, float scale);

// True if the CoD2x codes and name rules are used: in the menus and on a server since 1.4.7.x (older servers: vanilla)
bool text_usesCoD2xCodes();

void text_frame();
void text_unload();
void text_init();
void text_patch();

#endif
