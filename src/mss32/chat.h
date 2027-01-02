#ifndef CHAT_H
#define CHAT_H

#include <string>

// A ';' in the text of a bind of the options (say, say_team, echo) is kept as this character (U+037E, it looks the same)
#define CHAT_BIND_SEMICOLON "\xCD\xBE"
std::string chat_restoreSemicolons(std::string text);

// True on servers whose players send chat messages in UTF-8 (CoD2x since 1.4.7.x)
bool chat_isUtf8Server();
// Chat message from the server in the code page of the texts (UTF-8 of CoD2x players converted), returns text if
// unchanged. The result is valid until the next call.
const char* chat_convertMessage(const char* text);

// UTF-8 text into out in the code page of the texts (a byte that is not UTF-8 is in the code page already), true if
// something changed. stopAtCut: a character the end of the text cut (the server cuts long messages) is left out.
bool chat_utf8ToCodePage(const char* text, char* out, int size, bool stopAtCut);

// The UTF-8 of a userinfo (the name) in the code page of the texts, in place: what a vanilla / older server gets
bool chat_userinfoToCodePage(char* info);

// The server of the client changed (g_cod2x)
void chat_serverChanged();
void chat_patch();

#endif
