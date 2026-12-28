/*
	Base of the test mods (tests/mods/base, zipped into the IWD of the selected test mod).

	A test mod is a zPAM gametype: it runs on top of zPAM in the main folder (the mod itself is fs_game mods/test) and
	uses zPAM's systems (events, cvars, the code callbacks in _callbacksetup.gsc), but none of zPAM's game modules
	(readyup, menus, ...). The map is mp_toujane by default, without the effects and the fog of its script
	(maps/mp/mp_toujane.gsc of the base) and, as in a zPAM match, without the mounted machine guns.

	Two ways to start, in main() of the gametype:

	1. init("test_example") - a test with a player. You spawn at once when you connect, at the sd spawnpoint of the
	   allies with the most free room in front of it; the bots are added and stand in a row in front of you; then the
	   test of the mod starts. Killed players respawn at their place. Set after init(), all optional:

			level.test_bots = 2;								// number of bots (default 2)
			level.test_botDistance = 200;						// distance of the row of bots (default 200)
			level.test_playerOrigin = (1560, 520, 8);			// your place (default: see above)
			level.test_playerAngles = (0, 90, 0);
			level.test_respawnDelay = 1;						// seconds a killed player waits (default 1)
			level.test_freeForAll = true;						// no teams (sessionteam "none"), the bots are allies and axis in turns (default: you allies, bots axis)
			level.test_gameobject = "bombzone";					// keeps the map entities with this script_gameobjectname (default: all are deleted)
			level.test_onPlayerSpawned = ::onPlayerSpawned;		// self = the spawned player or bot: weapons, ...
			level.test_onReady = ::onReady;						// self = you, spawned, the bots stand: start the test
			level.test_onPlayerDamage = ::onPlayerDamage;		// self = the victim (eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, sHitLoc), returns the damage to do
			level.test_onPlayerDamaged = ::onPlayerDamaged;		// self = the victim (eAttacker, iDamage, sMeansOfDeath, sWeapon, sHitLoc), after the damage
			level.test_obituary = ::onObituary;					// self = the victim (attacker, sMeansOfDeath, sWeapon, sHitLoc), in place of obituary()
			level.test_onPlayerKilled = ::onPlayerKilled;		// self = the victim (attacker, sMeansOfDeath, sWeapon, sHitLoc)

	2. initSpectators("test_example") - only the systems: everyone who connects is a spectator, nobody is hurt, no bots.
	   For a dedicated server test, or a mod with its own players: it replaces the callbacks it needs after
	   initSpectators() (level.onAfterConnected, level.onAfterPlayerKilled, ...) and adds its own event listeners
	   (they run after the ones of the base).

	Helpers: testLog(text), setDefaultCvar(name, value), getHuman(), getBots(), isTestBot(player), addBots(),
	placeBots(player), waitForBots(), getTestSpawnpoint(), spawnSpectator(), waitCase(), scaleVector(vec, scale),
	getTestColor(index).
	The base logs "READY ...", "BOT ..." and "DAMAGE ..." lines (init() only). testLog writes to the console and to
	games_mp.log, where the runner (tests/test_<name>.py) reads it.

	Do not give a function of the gametype a name of this file (GSC names are case-insensitive).
*/

#include maps\mp\gametypes\global\_global;

// A test with a player: you and the bots spawn, see the comment above
init(name)
{
	initSpectators(name);
	level.test_play = true;
}

// Only the systems: everyone is a spectator
initSpectators(name)
{
	level.test_name = name;
	level.test_play = false;
	level.test_bots = 2;
	level.test_botDistance = 200;
	level.test_respawnDelay = 1;
	level.test_freeForAll = false;

	// zPAM systems: events, cvars, precache, hud
	initTestSystems();

	addEventListener("onStartGameType", ::onStartGameType);
	addEventListener("onConnecting", ::onConnecting);
	addEventListener("onPlayerDamaging", ::onPlayerDamaging);

	// Called by zPAM's _callbacksetup.gsc after the events
	level.onAfterConnected = ::onAfterConnected;
	level.onAfterPlayerDamaged = ::onAfterPlayerDamaged;
	level.onAfterPlayerKilled = ::onAfterPlayerKilled;
	level.spawnSpectator = ::spawnSpectator;	// also used by zPAM when it is not installed correctly

	// Only the zPAM modules the callbacks need, not InitModules()
	maps\mp\gametypes\_bots::Init();			// adding bots, pers["isBot"]
	maps\mp\gametypes\_weapons::init();			// cvars of the damage callback (hitbox fixes, ...)
	maps\mp\gametypes\_damagefeedback::init();	// hit marker of the damage callback

	setDefaultCvar("scr_test_case", "");
}

// zPAM's global\_init.gsc::InitSystems() with two changes:
//  - no rules::Init(): it loads the rules of zPAM's gametypes (sd, dm, ...) only and asserts for any other
//  - no installation check: pam::Init() adds CheckInstallation, it fails for a main folder with old zPAM iwds
//    and spawns everyone outside the map - not what a test is about
// (GSC names are case-insensitive, initSystems would clash with InitSystems of _global.gsc)
initTestSystems()
{
	thread maps\mp\gametypes\_callbacksetup::Init();

	game["firstInit"] = !isDefined(game["firstInit"]);
	level thread resetTestFirstInit();

	maps\mp\gametypes\global\events::Init();
	maps\mp\gametypes\global\cvar_system::Init();

	onStartGameType = level.events.onStartGameType;
	maps\mp\gametypes\global\pam::Init();
	level.events.onStartGameType = onStartGameType;	// drops pam::onStartGameType -> CheckInstallation

	// What rules::Init() defines, read by zPAM's hud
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
	setCvar("g_debugDamage", 1);	// zPAM forces 0, the damage callback prints every hit with it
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

	// The sd spawnpoints of the allies; the map script says which side they are
	spawnpointName = "mp_sd_spawn_attacker";
	if(isDefined(game["defenders"]) && game["defenders"] == "allies")
		spawnpointName = "mp_sd_spawn_defender";
	level.spawnpoints = getentarray(spawnpointName, "classname");
	for(i = 0; i < level.spawnpoints.size; i++)
		level.spawnpoints[i] placeSpawnpoint();
	if(!level.spawnpoints.size && level.test_play)
	{
		testLog("^1" + level.test_name + ": the map has no " + spawnpointName + " spawnpoints");
		exitLevel(false);
		return;
	}

	// No objects of a gametype (bomb zones, flags, radios)
	allowed[0] = "dm";
	if(isDefined(level.test_gameobject))
		allowed[1] = level.test_gameobject;
	maps\mp\gametypes\_gameobjects::main(allowed);

	// No mounted machine guns, as in a zPAM match (its rules set scr_allow_turrets 0, the base loads no rules)
	deleteTurrets("misc_turret");
	deleteTurrets("misc_mg42");

	mptype\american_normandy::precache();
	mptype\german_normandy::precache();
	game["allies_model"] = mptype\american_normandy::main;
	game["axis_model"] = mptype\german_normandy::main;
	precacheItem("kar98k_mp");	// weapon of the bots

	// All bots have the same address, the engine rejects a bot that connects "too soon" after the previous one
	setCvar("sv_reconnectlimit", "0");
}


/****************************************************************************************************************
* Helpers
****************************************************************************************************************/

setDefaultCvar(name, value)
{
	if(getCvar(name) == "")
		setCvar(name, value);
}

// To the console (developer_script 1) and to games_mp.log
testLog(text)
{
	println(text);
	logPrint(text + "\n");
}

// Color for setPlayerColor, the same ones are in PLAYER_COLORS in tests/testlib.py
getTestColor(index)
{
	switch(index)
	{
		case 0: return (1, 0.2, 0.2);
		case 1: return (0.2, 0.8, 0.2);
		case 2: return (0.2, 0.4, 1);
		case 3: return (1, 1, 0.4);
		case 4: return (1, 0.6, 0);
	}
	return (0.8, 0.4, 1);
}

// pers["isBot"] is set by zPAM's _bots.gsc
isTestBot(player)
{
	return isDefined(player.pers["isBot"]) && player.pers["isBot"];
}

getBots()
{
	bots = [];
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		if(isTestBot(players[i]))
			bots[bots.size] = players[i];
	}
	return bots;
}

// You: the first player that is not a bot
getHuman()
{
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		if(!isTestBot(players[i]))
			return players[i];
	}
	return undefined;
}

// Waits for "scr_test_case <id>" (set by the runner or in the console) and returns the id
waitCase()
{
	for(;;)
	{
		id = getCvar("scr_test_case");
		if(id != "")
		{
			setCvar("scr_test_case", "");
			return id;
		}
		wait 0.05;
	}
}

scaleVector(vec, scale)
{
	return (vec[0] * scale, vec[1] * scale, vec[2] * scale);
}

// Deletes the map entities of this classname (zPAM's _weapons.gsc deletePlacedEntity)
deleteTurrets(classname)
{
	entities = getentarray(classname, "classname");
	for(i = 0; i < entities.size; i++)
		entities[i] delete();
}

// Your place: the sd spawnpoint of the allies with the most free room in front of it, for the row of bots - the same
// one every run. Without such spawnpoints the intermission point of the map. Searched at the first use: a
// bulletTrace in onStartGameType of the first map crashes the game without CoD2x and with its older versions.
getTestSpawnpoint()
{
	if(isDefined(level.test_spawnpoint))
		return level.test_spawnpoint;

	if(!level.spawnpoints.size)
	{
		level.test_spawnpoint = getent("mp_global_intermission", "classname");
		return level.test_spawnpoint;
	}

	level.test_spawnpoint = level.spawnpoints[0];
	best = -1;
	for(i = 0; i < level.spawnpoints.size; i++)
	{
		eye = level.spawnpoints[i].origin + (0, 0, 60);
		forward = anglesToForward((0, level.spawnpoints[i].angles[1], 0));
		trace = bulletTrace(eye, eye + scaleVector(forward, 1000), false, undefined);
		if(trace["fraction"] > best)
		{
			best = trace["fraction"];
			level.test_spawnpoint = level.spawnpoints[i];
		}
	}
	return level.test_spawnpoint;
}


/****************************************************************************************************************
* Bots
****************************************************************************************************************/

// Adds bots until there are level.test_bots of them. init() calls it when you are in the game: a bot that connects
// before you (it gets the client number 0) was never sent to you by the server.
addBots()
{
	wanted = level.test_bots;
	for(tries = 0; getBots().size < wanted && tries < wanted * 3; tries++)
	{
		maps\mp\gametypes\_bots::addBot(true);	// true = no zPAM bot logic (team balance, ...)
		wait 0.1;
	}
	if(getBots().size < wanted)
		testLog("^1" + level.test_name + ": only " + getBots().size + " of " + wanted + " bots, raise sv_maxclients");
}

// The bots in a row in front of the player, facing the player. A killed bot respawns at its place.
placeBots(player)
{
	bots = getBots();
	if(!bots.size)
		return;

	angles = player getPlayerAngles();
	forward = anglesToForward((0, angles[1], 0));
	right = anglesToRight((0, angles[1], 0));
	distance = level.test_botDistance;

	// Not into a wall in front of the player
	eye = player.origin + (0, 0, 60);
	trace = bulletTrace(eye, eye + scaleVector(forward, distance), false, player);
	distance = distance * trace["fraction"] - 48;
	if(distance < 64)
		distance = 64;

	for(i = 0; i < bots.size; i++)
	{
		// Seen from the eye of the player (not behind a corner), then down to the ground
		side = (i - (bots.size - 1) * 0.5) * 64;
		pos = eye + scaleVector(forward, distance) + scaleVector(right, side);
		trace = bulletTrace(eye, pos, false, player);
		if(trace["fraction"] < 1)
			pos = eye + scaleVector(pos - eye, trace["fraction"] * 0.8);
		trace = bulletTrace(pos, pos - (0, 0, 1024), false, undefined);
		spot = trace["position"];
		toPlayer = vectorToAngles(player.origin - spot);

		bots[i].testSpot = spot;
		bots[i].testSpotAngles = (0, toPlayer[1], 0);

		if(bots[i].sessionstate == "playing")
		{
			bots[i] setOrigin(bots[i].testSpot);
			bots[i] setPlayerAngles(bots[i].testSpotAngles);
		}
		testLog("BOT " + bots[i].name + " (" + bots[i].sessionstate + ") at " + spot + ", " + int(distance(spot, player.origin)) + " units from you");
	}
}

// Waits until all the bots are in the game (at most 10 seconds)
waitForBots()
{
	for(i = 0; i < 200; i++)
	{
		bots = getBots();
		playing = 0;
		for(j = 0; j < bots.size; j++)
		{
			if(bots[j].sessionstate == "playing")
				playing++;
		}
		if(playing >= level.test_bots)
			return;
		wait 0.05;
	}
	testLog("^1" + level.test_name + ": the bots did not spawn");
}


/****************************************************************************************************************
* Players
****************************************************************************************************************/

// Before "begin": the mod is "downloaded", no download question of zPAM (_callbacksetup.gsc reads these)
onConnecting(firstTime)
{
	self.pers["modDownloaded"] = true;
	self.pers["downloadDisableResponse"] = false;
}

// zPAM's CodeCallback_PlayerConnect after "begin"
onAfterConnected()
{
	self endon("disconnect");

	if(!level.test_play)
	{
		self spawnSpectator();
		return;
	}

	wait 0.05;	// a bot is connected inside addtestclient, pers["isBot"] is set after it returns

	if(!isDefined(self.pers["team"]))
	{
		if(isTestBot(self) && (!level.test_freeForAll || (self getEntityNumber() & 1)))
			self.pers["team"] = "axis";
		else
			self.pers["team"] = "allies";
	}

	self spawnPlayer();

	if(isTestBot(self))
	{
		// A bot that connected after you were ready
		human = getHuman();
		if(isDefined(human) && isDefined(human.testReady))
			placeBots(human);
		return;
	}

	addBots();
	waitForBots();
	placeBots(self);
	self.testReady = true;

	testLog("READY " + self.name + " at " + self.origin + " with " + getBots().size + " bots");
	if(isDefined(level.test_onReady))
		self thread [[level.test_onReady]]();
}

spawnPlayer()
{
	self endon("disconnect");
	self notify("spawned");

	resettimeout();

	if(level.test_freeForAll)
		self.sessionteam = "none";
	else
		self.sessionteam = self.pers["team"];
	self.sessionstate = "playing";
	self.spectatorclient = -1;
	self.archivetime = 0;
	self.psoffsettime = 0;
	self.statusicon = "";
	self.maxhealth = 100;
	self.health = self.maxhealth;

	if(isDefined(self.testSpot))
		self spawn(self.testSpot, self.testSpotAngles);
	else if(!isTestBot(self) && isDefined(level.test_playerOrigin))
	{
		angles = (0, 0, 0);
		if(isDefined(level.test_playerAngles))
			angles = level.test_playerAngles;
		self spawn(level.test_playerOrigin, angles);
	}
	else
	{
		spawnpoint = getTestSpawnpoint();
		self spawn(spawnpoint.origin, spawnpoint.angles);
	}

	self detachAll();
	if(self.pers["team"] == "axis")
		[[game["axis_model"] ]]();
	else
		[[game["allies_model"] ]]();

	if(isTestBot(self))
	{
		self giveWeapon("kar98k_mp");
		self setSpawnWeapon("kar98k_mp");
		self freezeControls(true);	// test clients move and shoot randomly
	}

	if(isDefined(level.test_onPlayerSpawned))
		self [[level.test_onPlayerSpawned]]();

	waittillframeend;
	self notify("spawned_player");
}

// Without a place: at the spawnpoint of the test
spawnSpectator(origin, angles)
{
	self notify("spawned");

	self.sessionteam = "spectator";
	self.sessionstate = "spectator";
	self.spectatorclient = -1;
	self.archivetime = 0;

	if(!isDefined(origin))
	{
		origin = (0, 0, 0);
		angles = (0, 0, 0);
		spawnpoint = getTestSpawnpoint();
		if(isDefined(spawnpoint))
		{
			origin = spawnpoint.origin;
			angles = spawnpoint.angles;
		}
	}
	self spawn(origin, angles);

	self notify("spawned_spectator");
}

// Event of zPAM's damage callback, true = no damage: without players nobody is hurt, the bots never hurt anyone
onPlayerDamaging(eInflictor, eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, vPoint, vDir, sHitLoc, psOffsetTime)
{
	if(!level.test_play)
		return true;
	return isPlayer(eAttacker) && isTestBot(eAttacker);
}

// zPAM's CodeCallback_PlayerDamage after its fixes and the events
onAfterPlayerDamaged(eInflictor, eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, vPoint, vDir, sHitLoc, psOffsetTime)
{
	if(!level.test_play || self.sessionstate != "playing")
		return;

	if(iDamage < 1)
		iDamage = 1;

	if(isDefined(level.test_onPlayerDamage))
		iDamage = self [[level.test_onPlayerDamage]](eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, sHitLoc);

	self finishPlayerDamage(eInflictor, eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, vPoint, vDir, sHitLoc, psOffsetTime);

	attackerName = "world";
	if(isPlayer(eAttacker))
		attackerName = eAttacker.name;
	testLog("DAMAGE " + getTime() + " " + attackerName + " -> " + self.name + " " + iDamage + " " + sHitLoc + " " + sWeapon + " " + sMeansOfDeath);

	if(isDefined(level.test_onPlayerDamaged))
		self [[level.test_onPlayerDamaged]](eAttacker, iDamage, sMeansOfDeath, sWeapon, sHitLoc);
}

// zPAM's CodeCallback_PlayerKilled after the events (sMeansOfDeath is already MOD_HEAD_SHOT for a headshot)
onAfterPlayerKilled(eInflictor, attacker, iDamage, sMeansOfDeath, sWeapon, vDir, sHitLoc, psOffsetTime, deathAnimDuration)
{
	self endon("disconnect");
	self endon("spawned");
	self notify("killed_player");

	if(!level.test_play || self.sessionstate != "playing")
		return;

	if(!isDefined(attacker))
		attacker = self;

	if(isDefined(level.test_obituary))
		self [[level.test_obituary]](attacker, sMeansOfDeath, sWeapon, sHitLoc);
	else
		obituary(self, attacker, sWeapon, sMeansOfDeath);

	self.sessionstate = "dead";
	self.statusicon = "hud_status_dead";

	// You respawn where you died, the bots at their place in the row
	if(!isTestBot(self) || !isDefined(self.testSpot))
	{
		self.testSpot = self.origin;
		self.testSpotAngles = self getPlayerAngles();
	}

	if(isDefined(level.test_onPlayerKilled))
		self [[level.test_onPlayerKilled]](attacker, sMeansOfDeath, sWeapon, sHitLoc);

	body = self cloneplayer(deathAnimDuration);

	wait level.test_respawnDelay;

	self thread spawnPlayer();
}
