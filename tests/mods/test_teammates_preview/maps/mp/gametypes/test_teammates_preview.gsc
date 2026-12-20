/*
	CoD2x test mod - teammates preview

	The scene of the preview of Options - Interface - Teammates (src/mss32/ownerdraw_teammates_preview.cpp): a teammate
	half behind the corner of a wall on mp_toujane. The runner tests/test_teammates_preview.py places the camera
	(setviewpos of the spectator) and the bot, moves the bot until the edge of the wall goes exactly through its head,
	takes the screenshots with the x-ray variants and writes the picture of the preview.

	You are a spectator (team spectator: the x-ray and the head info of cg_*Spectator), one bot plays for the allies: a british
	soldier of the africa maps (always the same character, mp_british_africa_paul), the nation icon of the british
	(headicon_british) and a Lee-Enfield, frozen.

	Server cvars, set by the runner:
		scr_test_bot_x, scr_test_bot_y, scr_test_bot_z, scr_test_bot_yaw    the place of the bot
		scr_test_bot_move <n>                                                moves the bot there, then prints "BOT MOVED <n>"

	Prints "TEAMMATES READY" when you are a spectator and the bot plays.

	Built on the base of the test mods (tests/mods/base, _test.gsc), with its own players: you stay a spectator.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	// The base: everyone is a spectator, nobody is hurt
	initSpectators("test_teammates_preview");

	level.test_bots = 1;
	level.onAfterConnected = ::onAfterConnectedPreview;	// the bot plays

	addEventListener("onStartGameType", ::onStartPreviewTest);
}

onStartPreviewTest()
{
	character\mp_british_africa_paul::precache();
	game["allies_model"] = character\mp_british_africa_paul::main;
	precacheHeadIcon("headicon_british");
	precacheItem("enfield_mp");

	setCvar("scr_test_bot_move", "0");

	level thread addPreviewBot();
	level thread moveLoop();
}

addPreviewBot()
{
	// The bot after you: a bot that connects first was never sent to you by the server (see addBots of the base)
	while(!isDefined(getHuman()) || getHuman().sessionstate != "spectator")
		wait 0.25;
	addBots();

	// Ready when the bot plays and you are a spectator
	for(;;)
	{
		wait 0.25;
		bot = getBot();
		human = getHuman();
		if(isDefined(bot) && bot.sessionstate == "playing" && isDefined(human) && human.sessionstate == "spectator")
			break;
	}
	testLog("TEAMMATES READY");
}

moveLoop()
{
	for(;;)
	{
		wait 0.05;
		id = getCvar("scr_test_bot_move");
		if(id == "" || id == "0")
			continue;
		setCvar("scr_test_bot_move", "0");

		bot = getBot();
		if(!isDefined(bot))
		{
			testLog("^1test_teammates_preview: no bot");
			continue;
		}
		// Exactly on the ground: the bot does not fall (with archivetime its moves are not run, it would stay in the air)
		spot = (getCvarFloat("scr_test_bot_x"), getCvarFloat("scr_test_bot_y"), getCvarFloat("scr_test_bot_z"));
		trace = bulletTrace(spot + (0, 0, 32), spot - (0, 0, 256), false, bot);
		bot.testSpot = trace["position"];
		bot.testSpotAngles = (0, getCvarFloat("scr_test_bot_yaw"), 0);
		bot setOrigin(bot.testSpot);
		bot setPlayerAngles(bot.testSpotAngles);
		testLog("BOT MOVED " + id + " " + bot.origin);
	}
}

getBot()
{
	bots = getBots();
	if(bots.size)
		return bots[0];
	return;
}

// zPAM's CodeCallback_PlayerConnect after "begin": the bot plays, you are a spectator
onAfterConnectedPreview()
{
	self endon("disconnect");

	wait 0.05;	// a bot is connected inside addtestclient, pers["isBot"] is set after it returns

	if(isTestBot(self))
		self spawnBot();
	else
		self spawnSpectator();
}

spawnBot()
{
	self notify("spawned");
	resettimeout();

	self.pers["team"] = "allies";
	self.sessionteam = "allies";
	self.sessionstate = "playing";
	self.spectatorclient = -1;
	self.archivetime = 1;	// SV_BotUserMove presses random buttons (stance, jump, fire) only while it is 0: the bot stands still
	self.psoffsettime = 0;
	self.statusicon = "";
	self.maxhealth = 100;
	self.health = self.maxhealth;
	self.headicon = "headicon_british";
	self.headiconteam = "allies";

	if(isDefined(self.testSpot))
		self spawn(self.testSpot, self.testSpotAngles);
	else
	{
		spawnpoint = getTestSpawnpoint();
		self spawn(spawnpoint.origin, spawnpoint.angles);
	}

	self detachAll();
	[[game["allies_model"] ]]();
	self giveWeapon("enfield_mp");
	self setSpawnWeapon("enfield_mp");
	self freezeControls(true);

	waittillframeend;
	self notify("spawned_player");
}
