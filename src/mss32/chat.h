#ifndef CHAT_H
#define CHAT_H

// True on servers whose players send chat messages in UTF-8 (CoD2x since 1.4.7.x)
bool chat_isUtf8Server();
// Chat message from the server in the code page of the texts (UTF-8 of CoD2x players converted), returns text if
// unchanged. The result is valid until the next call.
const char* chat_convertMessage(const char* text);

// The server of the client changed (g_cod2x)
void chat_serverChanged();
void chat_patch();

#endif
