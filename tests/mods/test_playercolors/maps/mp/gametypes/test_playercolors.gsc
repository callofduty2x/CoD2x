/*
	CoD2x test mod - player colors

	Tests the player colors of a match: every player of a team has its own color, by its position in the team list of the
	match data, sent by the server in the entity state of the player (es.playerColor, see src/shared/playercolor.h). The
	client draws teammates of a playing or dead player in that color (name over the head, arrow on the compass),
	spectators keep the team colors.

	The match comes from the local match server (tools/match_server, the predefined match matches/5v5.json):
		team 1: tc-a1 (you), tc-a2 .. tc-a6         -> colors 0 .. 5 (red, green, blue, yellow, orange, purple)
		team 2: tc-b1 .. tc-b6                      -> colors 0 .. 5 (the bots use tc-b1 .. tc-b3)
	You are logged in as tc-a1 (match login in the cfg), the bots get their match_login with test_playerSetUserinfo (debug build).
	Allies bots: tc-a2 .. tc-a6 and one bot without a login (team color). Axis bots: tc-b1 .. tc-b3.

	Places: the bots stand on the spawnpoints of the allies in search and destroy (mp_sd_spawn_attacker - the allies attack
	on toujane and burgundy), the ones nearest to each other, and face the camera spot: a place in front of them from which
	every bot is in the view and not behind a wall (searched with traces). Every bot has another weapon, the cfg turns on the
	weapon icon over the head of playing players too.

	Scenes, switched by the cvar scr_test_scene (the runner tests/test_playercolors.py sets it through the
	control pipe of the debug game, tools/game_pipe.py):
		alive       you play on allies at the camera spot, looking at the bots
		dead        you are dead and follow a teammate (tc-a2, green) who stands at the camera spot
		spectator   you are a spectator at the camera spot (team colors)
		nomatch     after the match ended, nobody has a color

	A map change of the match: zPAM kicks the bots (they would stay in the connecting state) and new bots log in again in the
	same order - the colors follow the logins, like real players who reconnect with their match_login.

	Each scene writes the expected color of every player ("EXPECT <scene> <map> <name> <color> <login>", -1 = none) and then
	"SCENE <scene> READY on <map>" to the console and games_mp.log. The runner waits for READY and compares the colors the
	client received (the color column of the pipe command "players") with the expected ones, then takes a screenshot
	(debug_screenshot). The expected colors are the same on every map of the match.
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

	// Spawnpoints of the allies in search and destroy (the map script sets game["attackers"])
	spawnName = "mp_sd_spawn_attacker";
	if(isDefined(game["attackers"]) && game["attackers"] != "allies")
		spawnName = "mp_sd_spawn_defender";
	level.spawnpoints = getentarray(spawnName, "classname");
	if(!level.spawnpoints.size)
	{
		testLog("FAIL test_playercolors: the map has no " + spawnName + " spawnpoints");
		return;
	}
	for(i = 0; i < level.spawnpoints.size; i++)
		level.spawnpoints[i] placeSpawnpoint();

	allowed[0] = "dm";
	maps\mp\gametypes\_gameobjects::main(allowed);

	mptype\american_normandy::precache();
	mptype\german_normandy::precache();
	game["allies_model"] = mptype\american_normandy::main;
	game["axis_model"] = mptype\german_normandy::main;
	precacheItem("m1garand_mp");

	setDefaultCvar("scr_test_scene", "alive");

	// Logins of the bots in the order they connect, "" = not logged in (team color). Index = expected color.
	level.allyLogins = [];
	level.allyLogins[0] = "tc-a2";
	level.allyLogins[1] = "tc-a3";
	level.allyLogins[2] = "tc-a4";
	level.allyLogins[3] = "tc-a5";
	level.allyLogins[4] = "tc-a6";
	level.allyLogins[5] = "";
	level.axisLogins = [];
	level.axisLogins[0] = "tc-b1";
	level.axisLogins[1] = "tc-b2";
	level.axisLogins[2] = "tc-b3";
	// Showcase (scr_test_showcase 4): only that many teammates in front of you, no enemies - a picture of a team of 5. You log in as
	// tc-a5 (the runner: match login tc-a5), the teammates are tc-a1 .. tc-a4 with the first colors (red, green, blue, yellow).
	level.showcase = getCvarInt("scr_test_showcase") > 0;
	if(level.showcase)
	{
		level.allyLogins = [];
		for(i = 0; i < getCvarInt("scr_test_showcase") && i < 4; i++)
			level.allyLogins[i] = "tc-a" + (i + 1);
		level.axisLogins = [];
	}
	level.botsWanted = level.allyLogins.size + level.axisLogins.size;

	// Weapons of the bots by slot - another icon over every head
	level.allyWeapons = [];
	level.allyWeapons[0] = "thompson_mp";
	level.allyWeapons[1] = "bar_mp";
	level.allyWeapons[2] = "springfield_mp";
	level.allyWeapons[3] = "m1carbine_mp";
	level.allyWeapons[4] = "greasegun_mp";
	level.allyWeapons[5] = "shotgun_mp";
	level.axisWeapons = [];
	level.axisWeapons[0] = "kar98k_mp";
	level.axisWeapons[1] = "mp40_mp";
	level.axisWeapons[2] = "mp44_mp";
	for(i = 0; i < level.allyWeapons.size; i++)
		precacheItem(level.allyWeapons[i]);
	for(i = 0; i < level.axisWeapons.size; i++)
		precacheItem(level.axisWeapons[i]);

	testLog("test_playercolors: map " + getCvar("mapname") + ", match " + matchIsActivated());

	level thread startTest();
}

// Traces need the first server frame (bulletTrace in onStartGameType crashes in the skeleton cache, G_DObjCalcPose)
startTest()
{
	wait 0.05;
	setupPlaces();
	level thread addBots();
	level thread sceneLoop();
}

setDefaultCvar(name, value)
{
	if(getCvar(name) == "")
		setCvar(name, value);
}

testLog(text)
{
	println(text);
	logPrint(text + "\n");
}

scaleVector(vec, scale)
{
	return (vec[0] * scale, vec[1] * scale, vec[2] * scale);
}


/****************************************************************************************************************
* Bots and their match logins
****************************************************************************************************************/

addBots()
{
	setCvar("sv_reconnectlimit", "0");

	wait 2;

	// After a map change zPAM kicks the old bots while they reconnect, their slots are free a moment later
	for(tries = 0; getBots().size < level.botsWanted && tries < 100; tries++)
	{
		maps\mp\gametypes\_bots::addBot(true);
		wait 0.2;
	}
	if(getBots().size < level.botsWanted)
		testLog("FAIL test_playercolors: only " + getBots().size + " of " + level.botsWanted + " bots, raise sv_maxclients");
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

isTestBot(player)
{
	return isDefined(player.pers["isBot"]) && player.pers["isBot"];
}

getHuman()
{
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		if(!isTestBot(players[i]))
			return players[i];
	}
	return;
}

// Team and match login of a new bot (kept in pers over map changes, the userinfo stays in the client too)
assignBot()
{
	if(isDefined(self.pers["testLogin"]))
		return;

	if(!isDefined(level.allyAssigned))
		level.allyAssigned = 0;
	if(!isDefined(level.axisAssigned))
		level.axisAssigned = 0;

	// Count the bots assigned on the previous maps
	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		if(bots[i] == self || !isDefined(bots[i].pers["testLogin"]))
			continue;
		if(bots[i].pers["team"] == "allies")
			level.allyAssigned = maxInt(level.allyAssigned, bots[i].pers["testSlot"] + 1);
		else
			level.axisAssigned = maxInt(level.axisAssigned, bots[i].pers["testSlot"] + 1);
	}

	if(level.allyAssigned < level.allyLogins.size)
	{
		self.pers["team"] = "allies";
		self.pers["testSlot"] = level.allyAssigned;
		self.pers["testLogin"] = level.allyLogins[level.allyAssigned];
		level.allyAssigned++;
	}
	else
	{
		self.pers["team"] = "axis";
		self.pers["testSlot"] = level.axisAssigned;
		self.pers["testLogin"] = level.axisLogins[level.axisAssigned];
		level.axisAssigned++;
	}

	// Color = index in the team list of the match data (5v5.json): tc-a2 = 1 (tc-a1 is you), tc-b1 = 0
	self.pers["testColor"] = -1;
	if(self.pers["testLogin"] != "")
	{
		if(level.showcase)
			self.pers["testColor"] = self.pers["testSlot"];	// tc-a1 .. tc-a4
		else if(self.pers["team"] == "allies")
			self.pers["testColor"] = self.pers["testSlot"] + 1;
		else
			self.pers["testColor"] = self.pers["testSlot"];
	}

	self test_playerSetUserinfo("match_login", self.pers["testLogin"]);
}

maxInt(a, b)
{
	if(a > b)
		return a;
	return b;
}


/****************************************************************************************************************
* Places
****************************************************************************************************************/

// The places of the bots (level.botSpots, allies slots first, then axis) and the camera spot (level.testSpot) in front of them
setupPlaces()
{
	count = level.botsWanted;

	if(level.showcase)
	{
		setupShowcasePlaces(count);
		return;
	}

	// The spawnpoints nearest to the center of all of them (a map may have them in groups)
	center = averageOrigin(level.spawnpoints);
	spawns = sortByDistance(level.spawnpoints, center);
	used = [];
	for(i = 0; i < spawns.size && i < count; i++)
		used[used.size] = spawns[i];
	center = averageOrigin(used);

	// Where they look: the average of their directions
	sum = (0, 0, 0);
	for(i = 0; i < used.size; i++)
		sum = sum + anglesToForward((0, used[i].angles[1], 0));
	yaw = vectorToAngles(sum)[1];

	// More bots than spawnpoints: the rest stands next to them
	level.botSpots = [];
	right = anglesToRight((0, yaw, 0));
	for(i = 0; i < count; i++)
	{
		s = spawnstruct();
		s.origin = used[i % used.size].origin + scaleVector(right, int(i / used.size) * 40);
		level.botSpots[i] = s;
	}

	level.testSpot = findCameraSpot(level.botSpots, center, yaw);

	// The bots face the camera
	for(i = 0; i < count; i++)
		level.botSpots[i].angles = (0, vectorToAngles(level.testSpot.origin - level.botSpots[i].origin)[1], 0);

	testLog("test_playercolors: " + used.size + " spawnpoints of " + level.spawnpoints.size + ", camera " + level.testSpot.origin +
		" angles " + level.testSpot.angles[0] + " " + level.testSpot.angles[1] + ", " + level.testSpot.visible + " of " + count + " bots visible, all in view " + level.testSpot.fits);
}

// Showcase: you on the allies' spawnpoint with the longest view into the map, the teammates as a squad advancing ahead of you
// (staggered two columns down the street, all in view, looking forward)
setupShowcasePlaces(count)
{
	// Your spawnpoint: the longest free view forward
	best = level.spawnpoints[0];
	bestLength = -1;
	for(i = 0; i < level.spawnpoints.size; i++)
	{
		s = level.spawnpoints[i];
		eye = s.origin + (0, 0, 60);
		trace = bulletTrace(eye, eye + scaleVector(anglesToForward((0, s.angles[1], 0)), 3000), false, undefined);
		if(trace["fraction"] > bestLength)
		{
			bestLength = trace["fraction"];
			best = s;
		}
	}
	yaw = best.angles[1];
	eye = best.origin + (0, 0, 60);

	// Squad advancing: the places on the ground in front of you where you see the whole body (the compass shows teammates up to
	// cg_hudCompassMaxRange, arrows of players closer than ~300 units to each other overlap). All look forward.
	grid = buildShowcaseGrid(best, eye, yaw);
	// Your view along the middle of the free ground (the street), so the pairs are symmetric in the street, then the grid again
	if(grid.points.size)
	{
		sum = (0, 0, 0);
		for(i = 0; i < grid.points.size; i++)
			sum = sum + grid.points[i];
		yaw = vectorToAngles(scaleVector(sum, 1 / grid.points.size) - eye)[1];
		grid = buildShowcaseGrid(best, eye, yaw);
	}
	points = grid.points;
	valid = grid.valid;
	forward = anglesToForward((0, yaw, 0));

	// Symmetric squad: a near pair and a far pair, each left and right of your view line at the same distance (both places of a pair
	// must be valid). The far pair is narrower in the view, so nobody stands behind another one, and far enough for the compass.
	near = findShowcasePair(valid, 200, 400, 250, 75, 300, 200, 90);
	far = undefined;
	if(isDefined(near))
		far = findShowcasePair(valid, near.depth + 200, 950, near.depth + 200, 50, 300, 160, near.angle - 7);

	// Slots (colors): near left, near right, far left, far right - red, green, blue, yellow
	places = [];
	turns = [];
	if(isDefined(near))
	{
		places[0] = near.left;    turns[0] = 8;
		places[1] = near.right;   turns[1] = -8;
	}
	if(isDefined(far))
	{
		places[2] = far.left;     turns[2] = 4;
		places[3] = far.right;    turns[3] = -4;
	}

	level.botSpots = [];
	for(i = 0; i < count; i++)
	{
		s = spawnstruct();
		if(isDefined(places[i]))
		{
			s.origin = places[i];
			s.angles = (0, yaw + turns[i], 0);
		}
		else
		{
			s.origin = best.origin + scaleVector(forward, 200 + i * 60);
			s.angles = (0, yaw, 0);
		}
		level.botSpots[i] = s;
	}
	nearText = "none";
	if(isDefined(near))
		nearText = near.depth + " side " + near.side + " angle " + near.angle;
	farText = "none";
	if(isDefined(far))
		farText = far.depth + " side " + far.side + " angle " + far.angle;
	testLog("test_playercolors: showcase " + points.size + " places in the view, near pair " + nearText + ", far pair " + farText);

	level.testSpot = spawnstruct();
	level.testSpot.origin = best.origin;
	level.testSpot.angles = (3, yaw, 0);
	level.testSpot.visible = count;
	level.testSpot.fits = true;

	testLog("test_playercolors: showcase camera spawnpoint " + best.origin + " angles " + level.testSpot.angles[0] + " " +
		level.testSpot.angles[1] + ",");
}

// A place in front of the spots (in the direction yaw from their center) from which most of them are visible and all fit in the view
findCameraSpot(spots, center, yaw)
{
	offsets = [];
	offsets[0] = 0;
	offsets[1] = 20;
	offsets[2] = -20;
	offsets[3] = 40;
	offsets[4] = -40;
	offsets[5] = 60;
	offsets[6] = -60;
	offsets[7] = 90;
	offsets[8] = -90;

	best = undefined;
	bestScore = -1;
	for(o = 0; o < offsets.size; o++)
	{
		forward = anglesToForward((0, yaw + offsets[o], 0));
		for(dist = 250; dist <= 1100; dist += 50)
		{
			// Not through a wall from the group, further is blocked too
			pos = center + scaleVector(forward, dist);
			trace = bulletTrace(center + (0, 0, 60), pos + (0, 0, 60), false, undefined);
			if(trace["fraction"] < 1)
				break;

			// Floor
			trace = bulletTrace(pos + (0, 0, 60), pos - (0, 0, 512), false, undefined);
			if(trace["fraction"] >= 1)
				continue;
			floor = trace["position"];
			// On the ground of the group, not on top of a tank or a box
			if(absFloat(floor[2] - center[2]) > 32)
				continue;
			eye = floor + (0, 0, 60);
			viewYaw = vectorToAngles(center - floor)[1];

			// Visible heads, all in the view (horizontal field of view 80 with cg_fov 80 at 4:3, a margin for the bodies)
			visible = 0;
			fits = true;
			for(i = 0; i < spots.size; i++)
			{
				trace = bulletTrace(eye, spots[i].origin + (0, 0, 64), false, undefined);
				if(trace["fraction"] >= 0.99)
					visible++;
				if(absFloat(angleDiff(vectorToAngles(spots[i].origin - floor)[1], viewYaw)) > 32)
					fits = false;
			}
			score = visible * 2;
			if(fits)
				score++;
			if(score > bestScore)
			{
				bestScore = score;
				best = spawnstruct();
				best.origin = floor;
				best.visible = visible;
				best.fits = fits;
				// Looking at the middle of the bodies
				best.angles = (vectorToAngles(center + (0, 0, 40) - eye)[0], viewYaw, 0);
			}
			if(visible == spots.size && fits)
				return best;
		}
	}
	return best;
}

averageOrigin(ents)
{
	sum = (0, 0, 0);
	for(i = 0; i < ents.size; i++)
		sum = sum + ents[i].origin;
	return scaleVector(sum, 1 / ents.size);
}

sortByDistance(ents, point)
{
	sorted = [];
	for(i = 0; i < ents.size; i++)
		sorted[i] = ents[i];
	for(i = 0; i < sorted.size; i++)
	{
		for(j = i + 1; j < sorted.size; j++)
		{
			if(distance(sorted[j].origin, point) < distance(sorted[i].origin, point))
			{
				t = sorted[i];
				sorted[i] = sorted[j];
				sorted[j] = t;
			}
		}
	}
	return sorted;
}

// Showcase: the best pair of places at the same depth left and right of your view line (valid["<depth>_<side>"] = floor), the depth
// near wantDepth, the side as wide as possible up to capSide, at most maxAngle degrees from the view line. Undefined if there is none.
findShowcasePair(valid, minDepth, maxDepth, wantDepth, minSide, maxSide, capSide, maxAngle)
{
	pair = undefined;
	pairScore = 0;
	for(d = minDepth; d <= maxDepth; d += 50)
	{
		for(l = minSide; l <= maxSide; l += 25)
		{
			if(!isDefined(valid[d + "_" + l]) || !isDefined(valid[d + "_" + (0 - l)]))
				continue;
			angle = vectorToAngles((d, l, 0))[1];
			if(angle > maxAngle)
				continue;
			side = l;
			if(side > capSide)
				side = capSide;
			score = side - absFloat(d - wantDepth) * 1.0;
			if(!isDefined(pair) || score > pairScore)
			{
				pair = spawnstruct();
				pair.depth = d;
				pair.angle = angle;
				pair.side = l;
				pair.right = valid[d + "_" + l];
				pair.left = valid[d + "_" + (0 - l)];
				pairScore = score;
			}
		}
	}
	return pair;
}

// Showcase: the places on the ground in front of you (eye, view yaw) where you see the whole body, as a grid by depth and side:
// grid.valid["<depth>_<side>"] = floor (side > 0 = right), grid.points = all of them
buildShowcaseGrid(best, eye, yaw)
{
	forward = anglesToForward((0, yaw, 0));
	right = anglesToRight((0, yaw, 0));
	points = [];
	valid = [];
	for(d = 200; d <= 950; d += 50)
	{
		for(l = -600; l <= 600; l += 25)
		{
			pos = eye + scaleVector(forward, d) + scaleVector(right, l);
			// In the view (horizontal field of view ~90 at 16:9, a margin)
			if(absFloat(angleDiff(vectorToAngles(pos - eye)[1], yaw)) > 36)
				continue;
			trace = bulletTrace(pos, pos - (0, 0, 512), false, undefined);
			if(trace["fraction"] >= 1 || trace["fraction"] <= 0)
				continue;
			floor = trace["position"];
			// On the ground of the street, not on a tank, a box or a roof
			if(absFloat(floor[2] - best.origin[2]) > 24)
				continue;
			// Room around the body
			body = floor + (0, 0, 40);
			if(bulletTrace(body, body + scaleVector(right, 28), false, undefined)["fraction"] < 1 ||
				bulletTrace(body, body - scaleVector(right, 28), false, undefined)["fraction"] < 1 ||
				bulletTrace(body, body + scaleVector(forward, 28), false, undefined)["fraction"] < 1 ||
				bulletTrace(body, body - scaleVector(forward, 28), false, undefined)["fraction"] < 1)
				continue;
			// Outdoors (not in a house or a doorway)
			if(bulletTrace(floor + (0, 0, 64), floor + (0, 0, 1200), false, undefined)["fraction"] < 1)
				continue;
			// The whole body visible: head, feet and both shoulders
			if(bulletTrace(eye, floor + (0, 0, 64), false, undefined)["fraction"] < 0.99 ||
				bulletTrace(eye, floor + (0, 0, 16), false, undefined)["fraction"] < 0.99 ||
				bulletTrace(eye, floor + (0, 0, 52) + scaleVector(right, 18), false, undefined)["fraction"] < 0.99 ||
				bulletTrace(eye, floor + (0, 0, 52) - scaleVector(right, 18), false, undefined)["fraction"] < 0.99)
				continue;
			points[points.size] = floor;
			valid[d + "_" + l] = floor;
		}
		wait 0.05;	// many traces
	}
	grid = spawnstruct();
	grid.points = points;
	grid.valid = valid;
	return grid;
}

// Difference of two angles in degrees, -180 .. 180
angleDiff(a, b)
{
	d = a - b;
	while(d > 180)
		d -= 360;
	while(d < -180)
		d += 360;
	return d;
}

absFloat(x)
{
	if(x < 0)
		return 0 - x;
	return x;
}

// Place of a bot: its spawnpoint, or the camera spot for the bot you follow in the dead scene
botSpot(bot)
{
	if(isDefined(level.cameraBot) && level.cameraBot == bot)
		return level.testSpot;
	if(bot.pers["team"] == "allies")
		return level.botSpots[bot.pers["testSlot"]];
	return level.botSpots[level.allyLogins.size + bot.pers["testSlot"]];
}


/****************************************************************************************************************
* Scenes
****************************************************************************************************************/

sceneLoop()
{
	last = "";
	for(;;)
	{
		wait 0.25;
		scene = getCvar("scr_test_scene");
		if(scene == last)
			continue;

		// Everybody is here (again after a map change). After the match ended (fast_restart) zPAM replaces the bots again while the
		// kicked ones still hold their slots - "nomatch" needs only some players, nobody may have a color.
		human = getHuman();
		if(!isDefined(human) || !allAssigned())
			continue;
		if(scene == "nomatch")
		{
			if(getBots().size < 1)
				continue;
			wait 3;	// the bots that are coming are in
		}
		else if(getBots().size < level.botsWanted)
			continue;

		last = scene;
		runScene(scene, human);
	}
}

allAssigned()
{
	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		if(!isDefined(bots[i].pers["testLogin"]) || bots[i].sessionstate != "playing")
			return false;
	}
	return true;
}

runScene(scene, human)
{
	testLog("SCENE " + scene + " START on " + getCvar("mapname"));

	level.cameraBot = undefined;
	if(scene == "alive" || scene == "nomatch" || scene == "showcase")
	{
		human.pers["team"] = "allies";
		human spawnPlayer();
	}
	else if(scene == "dead")
	{
		// Dead player of allies following a teammate (A2, green)
		follow = undefined;
		bots = getBots();
		for(i = 0; i < bots.size; i++)
		{
			if(bots[i].pers["team"] == "allies" && bots[i].pers["testSlot"] == 0)
				follow = bots[i];
		}
		// The followed bot stands at the camera spot, so you see the others like when alive
		level.cameraBot = follow;
		human.pers["team"] = "allies";
		human spawnSpectator(level.testSpot.origin + (0, 0, 60), level.testSpot.angles);
		human.sessionteam = "allies";
		human allowSpectateTeam("allies", true);
		human allowSpectateTeam("axis", false);
		human allowSpectateTeam("freelook", false);
		human allowSpectateTeam("none", false);
		if(isDefined(follow))
			human.spectatorclient = follow getEntityNumber();
	}
	else if(scene == "spectator")
	{
		// Free look only, at the camera spot (it would keep following the player of the dead scene)
		human.pers["team"] = "spectator";
		human allowSpectateTeam("allies", false);
		human allowSpectateTeam("axis", false);
		human allowSpectateTeam("freelook", true);
		human allowSpectateTeam("none", true);
		human spawnSpectator(level.testSpot.origin + (0, 0, 60), level.testSpot.angles);
	}

	// Every bot on its place (the followed one moves to the camera spot and back)
	bots = getBots();
	for(i = 0; i < bots.size; i++)
		bots[i] spawnPlayer();

	// The colors are sent by the server every frame
	wait 1;
	logExpectedColors(scene, human);

	testLog("SCENE " + scene + " READY on " + getCvar("mapname"));
}

// Expected color of every player for the runner: the color of its login in the match data (5v5.json), -1 = none (no login, no match)
logExpectedColors(scene, human)
{
	map = getCvar("mapname");
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		color = -1;
		login = "-";
		if(players[i] == human)
		{
			color = 0;
			login = "tc-a1";
		}
		else if(isDefined(players[i].pers["testColor"]))
		{
			color = players[i].pers["testColor"];
			if(players[i].pers["testLogin"] != "")
				login = players[i].pers["testLogin"];
		}
		if(scene == "nomatch")
			color = -1;
		testLog("EXPECT " + scene + " " + map + " " + players[i].name + " " + color + " " + login);
	}
}


/****************************************************************************************************************
* Callbacks
****************************************************************************************************************/

onConnecting(firstTime)
{
	self.pers["modDownloaded"] = true;
	self.pers["downloadDisableResponse"] = false;
}

onAfterConnected()
{
	self endon("disconnect");

	wait 0.05;	// pers["isBot"] is set after addtestclient returns

	if(isTestBot(self))
	{
		self assignBot();
		self spawnPlayer();
		return;
	}

	// You: the scene puts you in place
	if(!isDefined(self.pers["team"]))
		self.pers["team"] = "allies";
	self spawnPlayer();
}

// No damage at all, the bots stand still
onPlayerDamaging(eInflictor, eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, vPoint, vDir, sHitLoc, psOffsetTime)
{
	return true;
}

onAfterPlayerDamaged(eInflictor, eAttacker, iDamage, iDFlags, sMeansOfDeath, sWeapon, vPoint, vDir, sHitLoc, psOffsetTime)
{
}

onAfterPlayerKilled(eInflictor, attacker, iDamage, sMeansOfDeath, sWeapon, vDir, sHitLoc, psOffsetTime, deathAnimDuration)
{
	self endon("disconnect");
	wait 1;
	self thread spawnPlayer();
}

spawnPlayer()
{
	self endon("disconnect");
	self notify("spawned");

	resettimeout();

	while(!isDefined(level.testSpot))
		wait 0.05;

	self.sessionteam = self.pers["team"];
	self.sessionstate = "playing";
	self.spectatorclient = -1;
	self.archivetime = 0;
	self.psoffsettime = 0;
	self.statusicon = "";
	self.maxhealth = 100;
	self.health = self.maxhealth;

	if(isTestBot(self))
		spot = botSpot(self);
	else
		spot = level.testSpot;
	self spawn(spot.origin, spot.angles);

	self detachAll();
	if(self.pers["team"] == "axis")
		[[game["axis_model"] ]]();
	else
		[[game["allies_model"] ]]();

	if(isTestBot(self))
	{
		if(self.pers["team"] == "allies")
			weapon = level.allyWeapons[self.pers["testSlot"] % level.allyWeapons.size];
		else
			weapon = level.axisWeapons[self.pers["testSlot"] % level.axisWeapons.size];
		self giveWeapon(weapon);
		self setSpawnWeapon(weapon);
		self setPlayerAngles(spot.angles);
		self freezeControls(false);
		// Frozen in the frame of the spawn, the player model stays in its base pose (arms out, the weapon not in the hands) - frozen
		// after the weapon is raised
		self thread freezeLater(spot.origin, spot.angles);
		return;
	}

	self giveWeapon("m1garand_mp");
	self giveMaxAmmo("m1garand_mp");
	self setSpawnWeapon("m1garand_mp");
	self setPlayerAngles(level.testSpot.angles);

	waittillframeend;
	self notify("spawned_player");
}

freezeLater(origin, angles)
{
	self endon("disconnect");
	self endon("spawned");
	wait 1.5;
	// The bot may have moved meanwhile (zPAM's bot logic) - back to its place
	self setOrigin(origin);
	self setPlayerAngles(angles);
	self freezeControls(true);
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
		origin = level.testSpot.origin + (0, 0, 60);
		angles = level.testSpot.angles;
	}
	self spawn(origin, angles);

	self notify("spawned_spectator");
}
