/*
	CoD2x test mod - recovery of a lost Direct3D device (src/mss32/window.cpp)

	A server to be on while the runner tests/test_devicelost.py marks the device as lost through the control pipe of the
	game (debug_deviceLost) and looks around the map.

	Based on tests/mods/base (maps\mp\gametypes\_test.gsc): you spawn at once, no bots.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_devicelost");

	level.test_bots = 0;
}
