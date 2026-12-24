/*
	CoD2x test mod - player colors

	Tests the player colors of a match: every player of a team has its own color, by its position in the team list of the
	match data, sent by the server (see src/shared/playercolor.h). The client draws teammates of a playing or dead player in
	that color (name over the head, arrow on the compass) and your own color as the arrow in the middle of the compass.

	The match comes from the local match server (tools/match_server, the predefined match matches/5v5.json). You are logged
	in as tc-a1 (color 0, match login in the cfg) and stand on a spawnpoint of the allies, 8 bots stand in a row in front of
	you (the base, _test.gsc). Bots by slot, their match_login is set with test_playerSetUserinfo (debug build):
		0 .. 4   allies tc-a2 .. tc-a6, colors 1 .. 5
		5        allies without a login, no color (team color)
		6, 7     axis tc-b1, tc-b2, colors 0 and 1 (drawn for nobody of the allies)

	The runner tests/test_playercolors.py waits for "SCENE <scene> READY" in the console and compares the colors the client
	received with the lines "EXPECT <name> <color>" (-1 = none). Scenes:
		alive   after the start
		dead    scr_test_case dead: you are dead and follow the first bot (color 1), who stands at your place
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_playercolors");

	level.test_bots = 8;
	level.test_botDistance = 450;
	level.test_onPlayerSpawned = ::onColorPlayerSpawned;
	level.test_onReady = ::onColorsReady;
	level.onAfterConnected = ::onAfterConnectedColors;

	addEventListener("onStartGameType", ::onStartColorsTest);

	level.botLogins = [];
	level.botLogins[0] = "tc-a2";
	level.botLogins[1] = "tc-a3";
	level.botLogins[2] = "tc-a4";
	level.botLogins[3] = "tc-a5";
	level.botLogins[4] = "tc-a6";
	level.botLogins[5] = "";
	level.botLogins[6] = "tc-b1";
	level.botLogins[7] = "tc-b2";

	// Another weapon icon over every head
	level.botWeapons = [];
	level.botWeapons[0] = "thompson_mp";
	level.botWeapons[1] = "bar_mp";
	level.botWeapons[2] = "springfield_mp";
	level.botWeapons[3] = "m1carbine_mp";
	level.botWeapons[4] = "greasegun_mp";
	level.botWeapons[5] = "shotgun_mp";
	level.botWeapons[6] = "mp40_mp";
	level.botWeapons[7] = "mp44_mp";

	level.botSlots = 0;
}

onStartColorsTest()
{
	precacheItem("m1garand_mp");
	for(i = 0; i < level.botWeapons.size; i++)
		precacheItem(level.botWeapons[i]);
}

// Team and match login of a bot, then the base spawns it
onAfterConnectedColors()
{
	self endon("disconnect");

	wait 0.05;	// pers["isBot"] is set after addtestclient returns

	if(isTestBot(self))
	{
		self.testSlot = level.botSlots % level.botLogins.size;
		level.botSlots++;

		if(self.testSlot < 6)
			self.pers["team"] = "allies";
		else
			self.pers["team"] = "axis";
		self test_playerSetUserinfo("match_login", level.botLogins[self.testSlot]);
	}

	self maps\mp\gametypes\_test::onAfterConnected();
}

onColorPlayerSpawned()
{
	if(!isTestBot(self))
	{
		self giveWeapon("m1garand_mp");
		self giveMaxAmmo("m1garand_mp");
		self setSpawnWeapon("m1garand_mp");
		return;
	}

	self takeAllWeapons();
	self giveWeapon(level.botWeapons[self.testSlot]);
	self setSpawnWeapon(level.botWeapons[self.testSlot]);
	self setWeaponSlotAmmo("primary", 0);
	self setWeaponSlotClipAmmo("primary", 0);

	// Frozen in the frame of the spawn, the model stays in its base pose (arms out) - frozen again after the weapon is raised
	self freezeControls(false);
	self thread freezeBot();
}

freezeBot()
{
	self endon("disconnect");
	self endon("spawned");

	wait 1;
	self freezeControls(true);
	if(isDefined(self.testSpot))	// it may have moved meanwhile
	{
		self setOrigin(self.testSpot);
		self setPlayerAngles(self.testSpotAngles);
	}
}

// self = you, spawned, the bots stand in front of you
onColorsReady()
{
	self endon("disconnect");

	wait 1.5;	// the bots are frozen on their places
	logExpectedColors();
	testLog("SCENE alive READY");

	for(;;)
	{
		if(waitCase() == "dead")
			self followFirstBot();
	}
}

// You are dead and follow the first bot, it stands at your place, so you see the others as before
followFirstBot()
{
	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		if(bots[i].testSlot != 0)
			continue;

		origin = self.origin;
		angles = self getPlayerAngles();

		self spawnSpectator(origin, angles);
		self.sessionteam = "allies";
		self allowSpectateTeam("allies", true);
		self allowSpectateTeam("axis", false);
		self allowSpectateTeam("freelook", false);
		self allowSpectateTeam("none", false);
		self.spectatorclient = bots[i] getEntityNumber();

		bots[i] setOrigin(origin);
		bots[i] setPlayerAngles(angles);
		wait 0.5;
		testLog("SCENE dead READY " + bots[i].name);
		return;
	}
	testLog("FAIL test_playercolors: the first bot is not in the game");
}

// The color of a login is its index in the team list of the match data
logExpectedColors()
{
	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		slot = bots[i].testSlot;
		if(slot < 5)
			color = slot + 1;
		else if(slot == 5)
			color = -1;
		else
			color = slot - 6;
		testLog("EXPECT " + bots[i].name + " " + color);
	}
}
