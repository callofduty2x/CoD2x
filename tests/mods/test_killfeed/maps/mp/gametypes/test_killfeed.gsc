/*
	CoD2x test mod - killfeed

	Tests the killfeed of the CoD2x client: the extended GSC function obituary and the cg_gameMessage* cvars.
		obituary(victim, attacker, sWeapon, sMeansOfDeath [, icon1, icon2, icon3, icon4])

	You spawn right away, bots are added and lined up in front of you. The test cases run one by one: a bot kills
	another bot (or itself, or you kill a bot) and the case calls obituary with its arguments. The case and the
	expected killfeed line are printed in the center of the screen and to the console.

	When you kill a bot yourself, the icons come from the real kill, as a mod would do it:
		wallbang  - the bullet went through a wall (sv_wallbang 1, flag 64 in iDFlags)
		no-scope  - sniper rifle without aiming down the sight
		headshot  - hit to the head

	The game has no wallbang / no-scope icons, stock materials are used as stand-ins (a real mod has its own):
		wallbang = hint_mantle, noscope = stance_stand, extra = objpoint_star, extra2 = headicon_dead

	Server cvars:
		scr_test_auto 1              run the cases one by one, 0 stops
		scr_test_interval 3          seconds between the cases
		scr_test_case <id>           run one case now, e.g. "scr_test_case e4", also the manual cases m* and x*
		                             (the x* cases end with a script error - fatal with developer_script 1)
		scr_test_list 1              print all cases to the console
		scr_test_bots 6              number of bots
		scr_test_lineup 1            line up the bots in front of you again
		scr_test_lineup_distance 256 distance of the bots
		scr_test_real_icons 1        icons for your own kills, 0 = vanilla obituary (as an old mod)
		scr_test_onehit 1            your hits kill with one shot
		scr_test_hint 1              print the case in the center of the screen

	Built on the base of the test mods (tests/mods/base, _test.gsc): it spawns you and the bots, lines the bots up and
	calls the functions below for the weapons, the damage and the obituary.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_killfeed");

	setDefaultCvar("scr_test_auto", "1");
	setDefaultCvar("scr_test_interval", "3");
	setDefaultCvar("scr_test_list", "0");
	setDefaultCvar("scr_test_bots", "6");
	setDefaultCvar("scr_test_lineup", "0");
	setDefaultCvar("scr_test_lineup_distance", "256");
	setDefaultCvar("scr_test_real_icons", "1");
	setDefaultCvar("scr_test_onehit", "1");
	setDefaultCvar("scr_test_hint", "1");

	level.test_bots = getCvarInt("scr_test_bots");
	level.test_botDistance = getCvarFloat("scr_test_lineup_distance");
	level.test_respawnDelay = 1.5;
	level.test_freeForAll = true;
	level.test_onPlayerSpawned = ::onPlayerSpawned;
	level.test_onReady = ::onReady;
	level.test_onPlayerDamage = ::onPlayerDamage;
	level.test_obituary = ::onObituary;

	level.iDFLAGS_WALLBANG = 64;	// CoD2x: the bullet went through a wall (sv_wallbang 1)

	addEventListener("onStartGameType", ::onStartKillfeedTest);
}

onStartKillfeedTest()
{
	initIcons();
	initWeapons();
	initCases();

	level.botTurn = 0;

	level thread caseLoop();
}


/****************************************************************************************************************
* Icons, weapons and the test cases
****************************************************************************************************************/

initIcons()
{
	level.testIcon = [];
	addIcon("headshot", "killiconheadshot");
	addIcon("melee", "killiconmelee");
	addIcon("wallbang", "hint_mantle");				// stand-in
	addIcon("noscope", "stance_stand");				// stand-in
	addIcon("extra", "objpoint_star");
	addIcon("extra2", "headicon_dead");
	addIcon("kar98", "gfx/icons/hud@kar98.tga");	// the kill icon of kar98k_mp
}

addIcon(key, shader)
{
	level.testIcon[key] = shader;
	precacheShader(shader);
}

initWeapons()
{
	precacheItem("kar98k_mp");					// wide icon
	precacheItem("kar98k_sniper_mp");
	precacheItem("m1garand_mp");
	precacheItem("springfield_mp");
	precacheItem("thompson_mp");
	precacheItem("colt_mp");					// square icon
	precacheItem("frag_grenade_american_mp");	// square icon
	precacheItem("frag_grenade_german_mp");
	precacheItem("smoke_grenade_american_mp");	// no kill icon
}

/*
	Icons of a case, separated by space:
		name of level.testIcon, or a shader name as is
		-   undefined
		_   empty string ""
		#5  integer 5 (converted to "5", script error - not precached)

	Attacker of a case:
		bot         a bot kills another bot
		you         you kill a bot
		you_victim  a bot kills you
		self        a bot kills itself
		world       a bot dies without an attacker (falling)

	Expected line: [weapon] is the kill icon of the weapon, [name] an icon of level.testIcon.
*/
initCases()
{
	level.cases = [];

	// Vanilla - no icons, the killfeed is the same as with an old mod
	addCase("v1", true, "bot", "kar98k_mp", "MOD_RIFLE_BULLET", "torso_upper", "",
		"Vanilla: rifle", "[kar98k]");
	addCase("v2", true, "bot", "kar98k_mp", "MOD_HEAD_SHOT", "head", "",
		"Vanilla: headshot", "[headshot] only, no weapon");
	addCase("v3", true, "bot", "kar98k_mp", "MOD_MELEE", "torso_upper", "",
		"Vanilla: melee", "[melee] only, no weapon");
	addCase("v4", true, "bot", "colt_mp", "MOD_PISTOL_BULLET", "torso_upper", "",
		"Vanilla: pistol", "[colt] square");
	addCase("v5", true, "bot", "frag_grenade_german_mp", "MOD_GRENADE_SPLASH", "none", "",
		"Vanilla: grenade", "[grenade] square");
	addCase("v6", true, "self", "none", "MOD_SUICIDE", "none", "",
		"Vanilla: suicide", "victim only, [suicide]");
	addCase("v7", true, "world", "none", "MOD_FALLING", "none", "",
		"Vanilla: falling", "victim only, [falling]");
	addCase("v8", true, "bot", "kar98k_mp", "MOD_HEAD_SHOT", "head", "- _ -",
		"Only undefined and empty icons", "[headshot] only - same as vanilla");

	// Extended - the mod passes icons
	addCase("e1", true, "bot", "kar98k_mp", "MOD_HEAD_SHOT", "head", "headshot",
		"Headshot with the weapon", "[kar98k] [headshot]");
	addCase("e2", true, "bot", "kar98k_sniper_mp", "MOD_RIFLE_BULLET", "torso_upper", "noscope",
		"No-scope", "[scoped kar98k] [noscope]");
	addCase("e3", true, "bot", "m1garand_mp", "MOD_HEAD_SHOT", "head", "wallbang headshot",
		"Wallbang + headshot", "[m1garand] [wallbang] [headshot]");
	addCase("e4", true, "bot", "springfield_mp", "MOD_HEAD_SHOT", "head", "wallbang noscope headshot extra",
		"4 icons", "[springfield] [wallbang] [noscope] [headshot] [extra]");
	addCase("e5", true, "bot", "springfield_mp", "MOD_RIFLE_BULLET", "torso_upper", "extra wallbang noscope headshot extra2 melee",
		"6 icons - only the first 4", "[springfield] [extra] [wallbang] [noscope] [headshot]");
	addCase("e6", true, "bot", "kar98k_mp", "MOD_RIFLE_BULLET", "torso_upper", "- wallbang _ headshot",
		"Undefined and empty icons between", "[kar98k] [wallbang] [headshot]");
	addCase("e7", true, "bot", "kar98k_mp", "MOD_HEAD_SHOT", "head", "kar98 headshot",
		"Weapon icon passed as an icon", "[kar98k] [headshot] - the weapon icon is not doubled");
	addCase("e8", true, "bot", "kar98k_mp", "MOD_HEAD_SHOT", "head", "headshot headshot",
		"Same icon twice", "[kar98k] [headshot] [headshot]");
	addCase("e9", true, "bot", "kar98k_mp", "MOD_MELEE", "torso_upper", "melee",
		"Melee with the weapon", "[kar98k] [melee]");
	addCase("e10", true, "bot", "thompson_mp", "MOD_MELEE", "torso_upper", "wallbang",
		"Melee without the melee icon", "[thompson] [wallbang] - no melee icon");
	addCase("e11", true, "bot", "colt_mp", "MOD_HEAD_SHOT", "head", "headshot",
		"Pistol - square weapon icon", "[colt] square [headshot]");
	addCase("e12", true, "bot", "frag_grenade_american_mp", "MOD_GRENADE_SPLASH", "none", "wallbang",
		"Grenade - square weapon icon", "[grenade] square [wallbang]");
	addCase("e13", true, "bot", "smoke_grenade_american_mp", "MOD_GRENADE", "none", "extra",
		"Weapon without a kill icon", "the vanilla icon (as v-cases) [extra]");
	addCase("e14", true, "self", "frag_grenade_german_mp", "MOD_GRENADE_SPLASH", "none", "extra",
		"Suicide with an icon", "victim only, [grenade] [extra]");
	addCase("e15", true, "world", "none", "MOD_FALLING", "none", "extra",
		"Falling with an icon - no weapon", "victim only, [falling] [extra]");
	addCase("e16", true, "you", "kar98k_sniper_mp", "MOD_HEAD_SHOT", "head", "noscope headshot",
		"You as the attacker", "you [scoped kar98k] [noscope] [headshot] bot");
	c = addCase("e17", true, "bot", "kar98k_mp", "MOD_HEAD_SHOT", "head", "wallbang headshot",
		"Between normal game messages", "message, [kar98k] [wallbang] [headshot], message");
	c.special = "message";
	c = addCase("e18", true, "bot", "thompson_mp", "MOD_PISTOL_BULLET", "head", "wallbang noscope headshot extra",
		"All bots killed at once", "one line per bot, each with 4 icons");
	c.special = "burst";

	// Manual only (scr_test_case <id>)
	addCase("m1", false, "you_victim", "kar98k_mp", "MOD_HEAD_SHOT", "head", "wallbang headshot",
		"A bot kills you", "bot [kar98k] [wallbang] [headshot] you");
	addCase("x1", false, "bot", "kar98k_mp", "MOD_RIFLE_BULLET", "torso_upper", "objpoint_radio",
		"Error: icon not precached", "script error - shader not precached");
	addCase("x2", false, "bot", "kar98k_mp", "MOD_RIFLE_BULLET", "torso_upper", "#5",
		"Error: icon is a number", "script error - shader \"5\" not precached (the number is converted to a string)");
}

addCase(id, auto, attacker, weapon, mod, hitloc, icons, name, expect)
{
	c = spawnstruct();
	c.id = id;
	c.auto = auto;
	c.attacker = attacker;
	c.weapon = weapon;
	c.mod = mod;
	c.hitloc = hitloc;
	c.icons = icons;
	c.name = name;
	c.expect = expect;
	c.special = "";
	level.cases[level.cases.size] = c;
	return c;
}

findCase(id)
{
	for(i = 0; i < level.cases.size; i++)
	{
		if(level.cases[i].id == id)
			return level.cases[i];
	}
	return;
}

printCases()
{
	testLog("^3test_killfeed cases (scr_test_case <id>):");
	for(i = 0; i < level.cases.size; i++)
	{
		c = level.cases[i];
		auto = "";
		if(!c.auto)
			auto = " (manual)";
		testLog("  " + c.id + " - " + c.name + auto + ": " + c.weapon + " " + c.mod + " icons '" + c.icons + "' -> " + c.expect);
	}
}


/****************************************************************************************************************
* Running the cases
****************************************************************************************************************/

caseLoop()
{
	wait 3;

	if(level.pam_installation_error)
		testLog("^1test_killfeed: zPAM reports an installation error, players are spawned outside the map");

	printCases();

	next = 0;
	lastRun = 0;
	for(;;)
	{
		wait 0.25;

		if(getCvarInt("scr_test_list"))
		{
			setCvar("scr_test_list", "0");
			printCases();
		}

		if(getCvarInt("scr_test_lineup"))
		{
			setCvar("scr_test_lineup", "0");
			human = getPlayingHuman();
			if(isDefined(human))
			{
				level.test_botDistance = getCvarFloat("scr_test_lineup_distance");
				placeBots(human);
			}
		}

		id = getCvar("scr_test_case");
		if(id != "")
		{
			setCvar("scr_test_case", "");
			c = findCase(id);
			if(isDefined(c))
				runCase(c);
			else
				testLog("^1test_killfeed: unknown case '" + id + "', see scr_test_list 1");
			lastRun = getTime();
			continue;
		}

		if(!getCvarInt("scr_test_auto"))
			continue;
		if(getTime() - lastRun < getCvarFloat("scr_test_interval") * 1000)
			continue;

		// Next automatic case
		c = level.cases[next];
		next = (next + 1) % level.cases.size;
		if(!c.auto)
			continue;

		runCase(c);
		lastRun = getTime();
	}
}

runCase(c)
{
	if(getCvarInt("scr_test_hint"))
	{
		iprintlnbold("^3" + c.id + " ^7" + c.name);
		iprintlnbold("^2" + c.expect);
	}
	testLog("^3test_killfeed " + c.id + "^7 " + c.name + " -> " + c.expect);

	if(c.special == "burst")
	{
		attacker = nextBot(undefined);
		bots = getAliveBots();
		killed = 0;
		for(i = 0; i < bots.size; i++)
		{
			if(isDefined(attacker) && bots[i] != attacker)
			{
				bots[i] killByCase(attacker, c);
				killed++;
			}
		}
		if(!killed)
			skipCase("not enough living bots");
		return;
	}

	victim = undefined;
	attacker = undefined;
	switch(c.attacker)
	{
		case "bot":
			victim = nextBot(undefined);
			attacker = nextBot(victim);
			break;
		case "you":
			attacker = getPlayingHuman();
			victim = nextBot(undefined);
			break;
		case "you_victim":
			victim = getPlayingHuman();
			attacker = nextBot(undefined);
			break;
		case "self":
			victim = nextBot(undefined);
			attacker = victim;
			break;
		case "world":
			victim = nextBot(undefined);
			break;
	}

	if(!isDefined(victim) || (!isDefined(attacker) && c.attacker != "world"))
	{
		skipCase("no living player for this case");
		return;
	}

	if(c.special == "message")
		iprintln("^5Normal game message before the kill");

	victim killByCase(attacker, c);

	if(c.special == "message")
		iprintln("^5Normal game message after the kill");
}

// Kills self through the engine, Callback_PlayerKilled then calls obituary of the case
killByCase(attacker, c)
{
	damageMod = c.mod;
	if(damageMod == "MOD_HEAD_SHOT")
		damageMod = "MOD_RIFLE_BULLET";

	attackerName = "world";
	if(isDefined(attacker))
		attackerName = attacker.name;
	testLog("  " + attackerName + "^7 kills " + self.name);

	self.testCase = c;
	self finishPlayerDamage(attacker, attacker, 1000, level.iDFLAGS_NO_KNOCKBACK, damageMod, c.weapon, self.origin, undefined, c.hitloc, 0);
	self.testCase = undefined;
}

skipCase(reason)
{
	iprintlnbold("^1Skipped - " + reason);
	testLog("  ^1skipped - " + reason);
}

// obituary with the icons of the case, the number of arguments is the number of icons
caseObituary(attacker, c)
{
	icons = [];
	if(c.icons != "")
		icons = strtok(c.icons, " ");

	switch(icons.size)
	{
		case 0:
			obituary(self, attacker, c.weapon, c.mod);
			break;
		case 1:
			obituary(self, attacker, c.weapon, c.mod, iconArg(icons[0]));
			break;
		case 2:
			obituary(self, attacker, c.weapon, c.mod, iconArg(icons[0]), iconArg(icons[1]));
			break;
		case 3:
			obituary(self, attacker, c.weapon, c.mod, iconArg(icons[0]), iconArg(icons[1]), iconArg(icons[2]));
			break;
		case 4:
			obituary(self, attacker, c.weapon, c.mod, iconArg(icons[0]), iconArg(icons[1]), iconArg(icons[2]), iconArg(icons[3]));
			break;
		case 5:
			obituary(self, attacker, c.weapon, c.mod, iconArg(icons[0]), iconArg(icons[1]), iconArg(icons[2]), iconArg(icons[3]), iconArg(icons[4]));
			break;
		default:
			obituary(self, attacker, c.weapon, c.mod, iconArg(icons[0]), iconArg(icons[1]), iconArg(icons[2]), iconArg(icons[3]), iconArg(icons[4]), iconArg(icons[5]));
			break;
	}
}

iconArg(token)
{
	if(token == "-")
		return;			// undefined
	if(token == "_")
		return "";
	if(token == "#5")
		return 5;
	if(isDefined(level.testIcon[token]))
		return level.testIcon[token];
	return token;
}

// The base: self = the victim, in place of obituary()
onObituary(attacker, sMeansOfDeath, sWeapon, sHitLoc)
{
	if(isDefined(self.testCase))
		self caseObituary(attacker, self.testCase);
	else
		self realObituary(attacker, sMeansOfDeath, sWeapon, sHitLoc);
}

// obituary of a real kill, as a mod would do it
realObituary(attacker, sMeansOfDeath, sWeapon, sHitLoc)
{
	// Vanilla rule of the stock gametypes
	if(sHitLoc == "head" && sMeansOfDeath != "MOD_MELEE")
		sMeansOfDeath = "MOD_HEAD_SHOT";

	wallbang = undefined;
	noscope = undefined;
	headshot = undefined;

	if(isDefined(self.testDFlags) && (self.testDFlags & level.iDFLAGS_WALLBANG))
		wallbang = level.testIcon["wallbang"];

	ads = -1;
	if(isPlayer(attacker) && attacker != self && isSniper(sWeapon) && isBullet(sMeansOfDeath))
	{
		ads = attacker playerADS();
		if(ads < 1)
			noscope = level.testIcon["noscope"];
	}

	if(sMeansOfDeath == "MOD_HEAD_SHOT")
		headshot = level.testIcon["headshot"];

	dflags = "undefined";
	if(isDefined(self.testDFlags))
		dflags = self.testDFlags;
	testLog("^3test_killfeed real kill: " + sWeapon + " " + sMeansOfDeath + " hitloc " + sHitLoc + " iDFlags " + dflags + " ads " + ads);

	if(!getCvarInt("scr_test_real_icons"))
	{
		obituary(self, attacker, sWeapon, sMeansOfDeath);	// as an old mod
		return;
	}

	// Undefined icons are skipped, without any icon the killfeed is vanilla
	obituary(self, attacker, sWeapon, sMeansOfDeath, wallbang, noscope, headshot);
}

isSniper(weapon)
{
	switch(weapon)
	{
		case "kar98k_sniper_mp":
		case "springfield_mp":
		case "mosin_nagant_sniper_mp":
		case "enfield_scope_mp":
			return true;
	}
	return false;
}

isBullet(mod)
{
	return (mod == "MOD_RIFLE_BULLET" || mod == "MOD_PISTOL_BULLET" || mod == "MOD_HEAD_SHOT");
}


/****************************************************************************************************************
* Players and bots
****************************************************************************************************************/

getAliveBots()
{
	alive = [];
	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		if(bots[i].sessionstate == "playing")
			alive[alive.size] = bots[i];
	}
	return alive;
}

// The bots take turns
nextBot(exclude)
{
	bots = getAliveBots();
	for(i = 0; i < bots.size; i++)
	{
		level.botTurn = (level.botTurn + 1) % bots.size;
		bot = bots[level.botTurn];
		if(!isDefined(exclude) || bot != exclude)
			return bot;
	}
	return;
}

// You, when you are alive
getPlayingHuman()
{
	human = getHuman();
	if(isDefined(human) && human.sessionstate == "playing")
		return human;
	return;
}

// The base: self = you, spawned, the bots stand
onReady()
{
	self iprintlnbold("^3CoD2x killfeed test^7 - see the console, scr_test_list 1");
}

// The base: self = the victim, returns the damage to do
onPlayerDamage(eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, sHitLoc)
{
	if(getCvarInt("scr_test_onehit") && isPlayer(eAttacker) && eAttacker != self)
		iDamage = 1000;

	// Read by realObituary (wallbang flag 64)
	self.testDFlags = iDFlags;

	return iDamage;
}

// The base: self = the spawned player or bot (the bots have their kar98k from the base)
onPlayerSpawned()
{
	self.testDFlags = undefined;
	self.testCase = undefined;

	if(isTestBot(self))
		return;

	self giveWeapon("kar98k_sniper_mp");
	self giveMaxAmmo("kar98k_sniper_mp");
	self giveWeapon("m1garand_mp");		// 2 weapon slots, a pistol would take one of them
	self giveMaxAmmo("m1garand_mp");
	self giveWeapon("frag_grenade_american_mp");
	self setWeaponClipAmmo("frag_grenade_american_mp", 3);
	self setSpawnWeapon("kar98k_sniper_mp");

	self thread refillAmmo();
}

refillAmmo()
{
	self endon("disconnect");
	self endon("spawned");
	self endon("killed_player");

	for(;;)
	{
		wait 2;
		weapon = self getCurrentWeapon();
		if(weapon != "none")
			self giveMaxAmmo(weapon);
	}
}
