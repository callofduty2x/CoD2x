#ifndef TEXT_H
#define TEXT_H

#include <stdint.h>

// Localizes the text (a localization reference like "WEAPON_KAR98K", or a text with references), the original hooked in CG_ServerCommand
char* SEH_LocalizeTextMessage(const char* pszInputBuffer, const char* pszMessageType, int32_t errType);

// While true, texts are drawn and measured as they are, their codes as characters (the value of an edit field of a menu)
void text_setLiteral(bool literal);

void text_frame();
void text_unload();
void text_init();
void text_patch();

#endif
