/*
	CoD2x test mod - custom binds of the Options menu (src/mss32/custom_binds.cpp)

	A server to be on while the runner tests/test_custom_binds.py uses the menu Options - Controls - Custom through the
	control pipe of the game. The chat messages of the binds are read from games_mp.log ("say;..."), the results of the
	cheat keys (Controls - Interact) from the lines "AMMO frag=<n> smoke=<n> weapon=<n>", logged when a number changes.
	"scr_test_menu 1" opens the menu of the mod with key rows (ui_mp/scriptmenus/test_custom_binds.menu).

	Based on tests/mods/base (maps\mp\gametypes\_test.gsc): you spawn at once, with a rifle and without grenades.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_custom_binds");

	level.test_bots = 0;
	setCvar("scr_test_menu", 0);
	precacheMenu("test_custom_binds");
	level.test_onPlayerSpawned = ::onPlayerSpawned;
	level.test_onReady = ::onReady;
}

// self = the player
onPlayerSpawned()
{
	self giveWeapon("enfield_mp");
	self setSpawnWeapon("enfield_mp");
}

// self = the player
onReady()
{
	self endon("disconnect");
	self thread onMenuResponse();

	last = "";
	for (;;)
	{
		if (getCvarInt("scr_test_menu"))
		{
			setCvar("scr_test_menu", 0);
			self openMenu("test_custom_binds");
		}
		frag = self getAmmoCount("frag_grenade_british_mp");
		smoke = self getAmmoCount("smoke_grenade_british_mp");
		text = "AMMO frag=" + frag + " smoke=" + smoke + " weapon=" + self getAmmoCount("enfield_mp");
		if (text != last)
			testLog(text);
		last = text;
		wait 0.1;
	}
}

// self = the player, "openscriptmenu <menu> <response>"
onMenuResponse()
{
	self endon("disconnect");
	for (;;)
	{
		self waittill("menuresponse", menu, response);
		testLog("MENURESPONSE " + menu + " " + response);
	}
}
