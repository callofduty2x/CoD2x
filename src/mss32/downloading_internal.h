#ifndef DOWNLOADING_INTERNAL_H
#define DOWNLOADING_INTERNAL_H

// Parts of the downloads that use each other, only for downloading*.cpp:
//   downloading.cpp          the download of a missing file: server first, cod2x.me for zPAM iwds, https
//   downloading_screen.cpp   the download screen: percent, time left, transfer rate

void downloading_screen_init();
void downloading_screen_patch();

#endif
