#ifndef FREEZE_H
#define FREEZE_H

void freeze_errorDialogShown();
void freeze_setMainThreadBlocked(bool blocked);
void freeze_frame();
void freeze_init();
void freeze_unload();
void freeze_patch();

#endif