#ifndef REGISTRY_H
#define REGISTRY_H

// Registry key of the game (HKEY_LOCAL_MACHINE), created by registry_init
#define REGISTRY_COD2_PATH "SOFTWARE\\Activision\\Call of Duty 2"

// Version of CoD2x of the last start, "" = first start or 1.4.4.2 and older. Set by registry_init.
extern char registry_previous_version[64];

bool registry_setVersion(const char* version);
void registry_frame();
void registry_init();

#endif // REGISTRY_H