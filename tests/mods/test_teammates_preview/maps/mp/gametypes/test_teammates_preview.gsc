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

	A zPAM gametype like test_killfeed (see its comment): zPAM's systems without its game modules.
*/

#include maps\mp\gametypes\global\_global;

main()
{
	initTestSystems();

	addEventListener("onStartGameType", ::onStartGameType);
	addEventListener("onConnecting", ::onConnecting);
	addEventListener("onPlayerDamaging", ::onPlayerDamaging);

	level.onAfterConnected = ::onAfterConnected;
	level.onAfterPlayerDamaged = ::onAfterPlayerDamaged;
	level.onAfterPlayerKilled = ::onAfterPlayerKilled;
	level.spawnSpectator = ::spawnSpectator;

	maps\mp\gametypes\_bots::Init();
	maps\mp\gametypes\_weapons::init();
	maps\mp\gametypes\_damagefeedback::init();
}

// zPAM's InitSystems() without rules::Init() and the installation check, see test_killfeed.gsc
initTestSystems()
{
	thread maps\mp\gametypes\_callbacksetup::Init();

	game["firstInit"] = !isDefined(game["firstInit"]);
	level thread resetTestFirstInit();

	maps\mp\gametypes\global\events::Init();
	maps\mp\gametypes\global\cvar_system::Init();

	onStartGameType = level.events.onStartGameType;
	maps\mp\gametypes\global\pam::Init();
	level.events.onStartGameType = onStartGameType;

	game["rules_leagueString"] = &"CoD2x test";
	game["rules_formatString"] = &"";
	game["rules_stringColor"] = (0.9, 1, 1);
	game["leagueOptionsString"] = &"";
	if(game["firstInit"])
	{
		precacheString(game["rules_leagueString"]);
		precacheString(game["rules_formatString"]);
	}

	maps\mp\gametypes\global\cvars::Init();
	if(game["firstInit"])
		maps\mp\gametypes\global\precache::Init();
	maps\mp\gametypes\global\hud_system::Init();
	level thread maps\mp\gametypes\global\developer::init();
}

resetTestFirstInit()
{
	wait 0;
	game["firstInit"] = false;
}

onStartGameType()
{
	setClientNameMode("auto_change");

	level.spawnpoints = getentarray("mp_dm_spawn", "classname");
	if(!level.spawnpoints.size)
	{
		testLog("^1test_teammates_preview: the map has no mp_dm_spawn spawnpoints");
		exitLevel(false);
		return;
	}
	for(i = 0; i < level.spawnpoints.size; i++)
		level.spawnpoints[i] placeSpawnpoint();

	allowed[0] = "dm";
	maps\mp\gametypes\_gameobjects::main(allowed);

	character\mp_british_africa_paul::precache();
	game["allies_model"] = character\mp_british_africa_paul::main;
	precacheHeadIcon("headicon_british");

	setCvar("scr_test_bot_move", "0");

	level thread addBot();
	level thread moveLoop();
}

// To the console (developer_script 1) and to games_mp.log
testLog(text)
{
	println(text);
	logPrint(text + "\n");
}

addBot()
{
	setCvar("sv_reconnectlimit", "0");
	wait 2;
	for(tries = 0; !isDefined(getBot()) && tries < 5; tries++)
	{
		maps\mp\gametypes\_bots::addBot(true);	// true = no zPAM bot logic
		wait 0.5;
	}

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

// pers["isBot"] is set by zPAM's _bots.gsc
getBot()
{
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		if(isDefined(players[i].pers["isBot"]) && players[i].pers["isBot"])
			return players[i];
	}
	return;
}

getHuman()
{
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		if(!isDefined(players[i].pers["isBot"]) || !players[i].pers["isBot"])
			return players[i];
	}
	return;
}

// Before "begin", zPAM's _force_download.gsc (not used) would set these, _callbacksetup.gsc reads them
onConnecting(firstTime)
{
	self.pers["modDownloaded"] = true;
	self.pers["downloadDisableResponse"] = false;
}

// zPAM's CodeCallback_PlayerConnect after "begin": the bot plays, you are a spectator
onAfterConnected()
{
	self endon("disconnect");

	wait 0.05;	// a bot is connected inside addtestclient, pers["isBot"] is set after it returns

	if(isDefined(self.pers["isBot"]) && self.pers["isBot"])
		self spawnBot();
	else
		self spawnSpectator();
}

// Nobody is hurt
onPlayerDamaging(eInflictor, eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, vPoint, vDir, sHitLoc, psOffsetTime)
{
	return true;
}

onAfterPlayerDamaged(eInflictor, eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, vPoint, vDir, sHitLoc, psOffsetTime)
{
}

onAfterPlayerKilled(eInflictor, attacker, iDamage, sMeansOfDeath, sWeapon, vDir, sHitLoc, psOffsetTime, deathAnimDuration)
{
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
		spawnpoint = level.spawnpoints[randomInt(level.spawnpoints.size)];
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

spawnSpectator(origin, angles)
{
	self notify("spawned");

	self.sessionteam = "spectator";
	self.sessionstate = "spectator";
	self.spectatorclient = -1;
	self.archivetime = 0;

	if(!isDefined(origin))
	{
		spawnpoint = level.spawnpoints[randomInt(level.spawnpoints.size)];
		origin = spawnpoint.origin;
		angles = spawnpoint.angles;
	}
	self spawn(origin, angles);

	self notify("spawned_spectator");
}
