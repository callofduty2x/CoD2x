/*
	CoD2x test mod - film tweaks (src/mss32/filmtweak.cpp)

	A server to be on while the runner tests/test_filmtweak.py sets the r_filmTweak* cvars through the control pipe of the
	game and reads the warning (ui_filmTweakWarning, the console, Options - Graphics - Filmtweaks).

	Based on tests/mods/base (maps\mp\gametypes\_test.gsc): you spawn at once, no bots.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_filmtweak");

	level.test_bots = 0;
}
