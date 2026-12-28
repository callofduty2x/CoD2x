/*
	CoD2x test mod - config editor of the Options menu (src/mss32/config_editor.cpp)

	A server to be on while the runner tests/test_config_editor.py uses the menu Options - Game - Config: the cvars of cgame
	and of the server are registered only when a map is loaded.

	Based on tests/mods/base (maps\mp\gametypes\_test.gsc).
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_config_editor");
	level.test_bots = 0;
}
