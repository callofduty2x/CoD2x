#ifndef PASSWORD_MASK_H
#define PASSWORD_MASK_H

#include <string.h>
#include <string>

// Replaces the passwords, match login hashes, authorization headers and passwords of urls in a text (command line,
// console output) with "***", in place. Every text of a report that is
// sent to the master server goes through it. The text never gets longer. No heap, locks or libc, so it can be called
// from the crash handlers.
void password_mask_text(char* text);

static inline void password_mask_string(std::string& text) {
    password_mask_text(&text[0]);
    text.resize(strlen(text.c_str()));
}

#endif
