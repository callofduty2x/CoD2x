/*
	CoD2x test mod - semi-automatic click fix (src/shared/weapons.cpp, PM_Weapon_WeaponTimeAdjust)

	Vanilla ignores a click in the fireTime of the last shot of a semi-automatic weapon. CoD2x remembers one click and
	fires it at the end of fireTime.

	The runner tests/test_semiauto.py clicks through the control pipe of the game; this gametype prepares the weapon for
	a case and logs the shots with the server time:

		scr_test_case <weapon>			e.g. "scr_test_case m1garand_mp": you get the weapon, full and in the hands

		CASE m1garand_mp READY 12350 clip 8
		SHOT m1garand_mp 12900 clip 7

	Based on tests/mods/base (maps\mp\gametypes\_test.gsc): you spawn at once, 2 bots stand in front of you.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_semiauto");

	level.test_onReady = ::onReady;

	// Of all teams, the map precaches only the ones of its teams. The ones after tt30_mp have to stay as they were.
	level.testWeapons = [];
	level.testWeapons[level.testWeapons.size] = "m1garand_mp";
	level.testWeapons[level.testWeapons.size] = "m1carbine_mp";
	level.testWeapons[level.testWeapons.size] = "g43_mp";
	level.testWeapons[level.testWeapons.size] = "svt40_mp";
	level.testWeapons[level.testWeapons.size] = "colt_mp";
	level.testWeapons[level.testWeapons.size] = "luger_mp";
	level.testWeapons[level.testWeapons.size] = "webley_mp";
	level.testWeapons[level.testWeapons.size] = "tt30_mp";
	level.testWeapons[level.testWeapons.size] = "kar98k_mp";
	level.testWeapons[level.testWeapons.size] = "shotgun_mp";
	level.testWeapons[level.testWeapons.size] = "thompson_mp";
	level.testWeapons[level.testWeapons.size] = "bar_mp";

	if(game["firstInit"])
	{
		for(i = 0; i < level.testWeapons.size; i++)
			precacheItem(level.testWeapons[i]);
	}
}

// self = you, spawned, the bots stand in front of you
onReady()
{
	self endon("disconnect");

	for(;;)
	{
		weapon = waitCase();
		self notify("test_case");

		known = false;
		for(i = 0; i < level.testWeapons.size; i++)
		{
			if(level.testWeapons[i] == weapon)
				known = true;
		}
		if(!known)
		{
			testLog("^1unknown weapon '" + weapon + "'");
			continue;
		}

		// The weapon full and in the hands
		self takeAllWeapons();
		self giveWeapon(weapon);
		self giveMaxAmmo(weapon);
		self switchToWeapon(weapon);

		for(i = 0; i < 60 && self getCurrentWeapon() != weapon; i++)
			wait 0.05;
		wait 1;		// the weapon is raised

		self thread watchWeapon(weapon);
		testLog("CASE " + weapon + " READY " + getTime() + " clip " + self getWeaponSlotClipAmmo("primary"));
	}
}

// Logs every shot of the weapon (its clip gets smaller)
watchWeapon(weapon)
{
	self endon("disconnect");
	self endon("test_case");

	slot = "primary";
	if(self getWeaponSlotWeapon("primaryb") == weapon)
		slot = "primaryb";
	lastClip = self getWeaponSlotClipAmmo(slot);

	for(;;)
	{
		wait 0.05;

		clip = self getWeaponSlotClipAmmo(slot);
		if(clip < lastClip)
			testLog("SHOT " + weapon + " " + getTime() + " clip " + clip);
		lastClip = clip;
	}
}
