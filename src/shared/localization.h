#ifndef LOCALIZATION_H
#define LOCALIZATION_H

// Protocol of the servers that make localized messages the CoD2x way (every parameter its own placeholder, empty and
// left out parameters, arrays, nested messages - see localization.cpp). The client translates them the CoD2x way on
// these servers (language_message.cpp).
#define LOCALIZATION_PROTOCOL           7

// Markers of a localized message (the string Scr_ConstructMessageString makes, the client translates it)
#define LOCALIZATION_MARKER_LOCALIZED   0x14    // a key of a .str file follows
#define LOCALIZATION_MARKER_PLAIN       0x15    // a text follows
#define LOCALIZATION_MARKER_NOCOUNT     0x16    // vanilla: the placeholders of the next part are not filled
#define LOCALIZATION_MARKER_OPEN        0x17    // CoD2x: a nested message starts (its key follows), one parameter
#define LOCALIZATION_MARKER_CLOSE       0x18    // CoD2x: the nested message ends

#define LOCALIZATION_MAX_DEPTH          4       // nested messages in nested messages (localizedMessage)
#define LOCALIZATION_MESSAGE_MAX        1024    // bytes of a localized message, the markers included

bool localization_isCoD2x();
int localization_getNestedDepth(const char* text);
bool localization_hasMarkers(const char* text);
bool localization_constructMessage(int firstParmIndex, int lastParmIndex, const char* errorContext, char* string, unsigned int stringLimit);
bool localization_constructNestedMessage(int firstParmIndex, int lastParmIndex, const char* errorContext, char* string, unsigned int stringLimit);

void localization_localizedMessage();

void localization_patch();

#endif
