#ifndef TEXT_H
#define TEXT_H

#include <stdint.h>

// cg_hudChatPosition (the left bottom of the chat, 640x480 units), also out of a match where cgame did not register it yet
void text_getChatPosition(float* x, float* y);

// While true, texts are drawn and measured as they are, their codes as characters (the value of an edit field of a menu)
void text_setLiteral(bool literal);

// True if the server cleans the player names by the CoD2x rules: in the menus and on a server since 1.4.7.x
bool text_serverNameRules();

void text_frame();
void text_unload();
void text_init();
void text_patch();

#endif
