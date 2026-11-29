#ifndef REGISTRY_H
#define REGISTRY_H

// Registry key of the game (HKEY_LOCAL_MACHINE), created by registry_init
#define REGISTRY_COD2_PATH "SOFTWARE\\Activision\\Call of Duty 2"

void registry_frame();
void registry_init();

#endif // REGISTRY_H