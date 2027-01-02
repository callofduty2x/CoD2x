/*
	CoD2x test mod - fast reload fix (src/shared/weapons.cpp, PM_Weapon_ReloadDelayedAction)

	The bug: fire a bolt action weapon, press reload, switch the weapon twice (wheel down 2x) - the reload cycles the
	bolt after rechamberBoltTime and the double switch cancels the rest, the weapon fires sooner than after
	fireTime + rechamberTime.

	The runner tests/test_fastreload.py plays it through the control pipe of the game; this gametype prepares the
	weapon for a case and logs every shot with the server time:

		scr_test_case <weapon>			e.g. "scr_test_case kar98k_mp": you get the weapon (full, in the hands) and
										the m1 garand as the second weapon

		CASE kar98k_mp READY 12350
		SHOT kar98k_mp 12900 clip 4
		SWITCH kar98k_mp -> m1garand_mp 13750
		SHOT kar98k_mp 14250 clip 3

	Based on tests/mods/base (maps\mp\gametypes\_test.gsc): you spawn at once, 2 bots stand in front of you.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_fastreload");

	level.test_onReady = ::onReady;

	// The bolt action weapons of all teams, the map precaches only the ones of its teams
	level.testWeapons = [];
	level.testWeapons[level.testWeapons.size] = "kar98k_mp";
	level.testWeapons[level.testWeapons.size] = "kar98k_sniper_mp";
	level.testWeapons[level.testWeapons.size] = "enfield_mp";
	level.testWeapons[level.testWeapons.size] = "enfield_scope_mp";
	level.testWeapons[level.testWeapons.size] = "mosin_nagant_mp";
	level.testWeapons[level.testWeapons.size] = "mosin_nagant_sniper_mp";
	level.testWeapons[level.testWeapons.size] = "springfield_mp";
	level.testWeapons[level.testWeapons.size] = "shotgun_mp";
	level.testWeapons[level.testWeapons.size] = "colt_mp";		// not a bolt action weapon, for tests/test_sensitivity.py
	level.testSecondWeapon = "m1garand_mp";

	if(game["firstInit"])
	{
		for(i = 0; i < level.testWeapons.size; i++)
			precacheItem(level.testWeapons[i]);
		precacheItem(level.testSecondWeapon);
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

		// The weapon full and in the hands, the second weapon for the switch
		self takeAllWeapons();
		self giveWeapon(weapon);
		self giveMaxAmmo(weapon);
		self giveWeapon(level.testSecondWeapon);
		self giveMaxAmmo(level.testSecondWeapon);
		self switchToWeapon(weapon);

		for(i = 0; i < 60 && self getCurrentWeapon() != weapon; i++)
			wait 0.05;
		wait 1;		// the weapon is raised

		self thread watchWeapon(weapon);
		testLog("CASE " + weapon + " READY " + getTime());
	}
}

// Logs the shots of the weapon (its clip gets smaller), the reloads and the weapon in the hands
watchWeapon(weapon)
{
	self endon("disconnect");
	self endon("test_case");

	lastClip = self getWeaponSlotClipAmmo("primary");
	lastWeapon = self getCurrentWeapon();

	for(;;)
	{
		wait 0.05;

		clip = self getWeaponSlotClipAmmo("primary");
		if(clip < lastClip)
			testLog("SHOT " + weapon + " " + getTime() + " clip " + clip);
		else if(clip > lastClip)
			testLog("RELOAD " + weapon + " " + getTime() + " clip " + clip);
		lastClip = clip;

		current = self getCurrentWeapon();
		if(current != lastWeapon)
			testLog("SWITCH " + lastWeapon + " -> " + current + " " + getTime());
		lastWeapon = current;
	}
}
