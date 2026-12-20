#ifndef IWD_H
#define IWD_H

#include "shared.h"

// File name prefix of the CoD2x localized IWDs ("localized_CoD2x_01") - the language content of the client: the .str
// files with all languages and the fonts.
// Why it is a localized series of its own and not a part of iw_CoD2x_NN (do not merge it there):
//   - "CoD2x" is not a language: vanilla and older CoD2x ignore the IWD (when CoD2x is removed or downgraded and the
//     file stays in main). In a plain IWD they would load its .str files.
//   - its .str files have all languages in one file. Vanilla does not check the language of a LANG_ line, the last line
//     of a string wins - every text would be in one wrong language.
//   - localized IWDs are not checked by pure servers; .str files only in an unpure plain IWD would fail the pure check
//     of a vanilla client.
//   - a language pack of a player (localized_<language>_*.iwd) keeps its priority over it.
// The numbering rule of iw_CoD2x_NN applies: a released file is never edited, new content gets the next number.
#define IWD_LOCALIZED_COD2X_PREFIX "localized_CoD2x_"

#if COD2X_WIN32
struct iwd_t;
enum { IWD_KIND_OTHER, IWD_KIND_STOCK, IWD_KIND_COD2X };
int iwd_getKind(iwd_t* iwd);
void iwd_beforeMapCommand();
void iwd_afterMapCommand();
#endif

void iwd_frame();
void iwd_init();
void iwd_patch();

#endif
