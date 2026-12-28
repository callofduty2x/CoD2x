/*
	CoD2x test mod - anti-wallhack (src/shared/antiwallhack.cpp)

	The server tests for every pair of players if the viewer can see the target. With sv_antiWallhack_debug 1 the
	console command antiwallhack_status prints the result of every pair, with 2 the listen server also draws the boxes
	of the other players through the walls: green = visible, red = hidden.

	The runner tests/test_antiwallhack.py moves the players and reads antiwallhack_status:

		scr_test_case front						the bots stand in a row in front of you
		scr_test_case behind					the bots stand in the streets behind the houses
		scr_test_case <x> <y> <z>				the first bot is moved to the ground under the place (scan of a map)
		scr_test_case bot <n> <x> <y> <z>		the bot n (0, 1) is moved to the ground under the place
		scr_test_case air <n> <x> <y> <z>		the bot n is moved exactly to the place (bots do not fall)
		scr_test_case you <x> <y> <z> <yaw> <pitch>		you are moved to the place and look that way
		scr_test_case move <n> <x> <y> <z> <x> <y> <z> <speed>	the bot n goes from the first place to the second
												in a straight line, speed in units per second
		scr_test_case perf <bots> <speed>		cost of the test: bots are added up to that number, all the players are
												spread over the map; with a speed the bots run forward and back

		CASE behind READY 12350

	Based on tests/mods/base (maps\mp\gametypes\_test.gsc): you spawn at once, 2 bots stand in front of you.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_antiwallhack");

	level.test_onReady = ::onReady;
	level.test_respawnDelay = 0.05;
}

// self = you, spawned, the bots stand in front of you
onReady()
{
	self endon("disconnect");

	for(;;)
	{
		id = waitCase();
		tokens = strTok(id, " ");
		bots = getBots();
		settle = 0.5;	// the "stands at" lines are logged after it

		if(id == "front")
			placeBots(self);
		else if(id == "behind")
			self placeBotsBehindWall();
		else if(tokens.size == 3 && tokens[0] == "perf")
		{
			// More bots are added (they stay for the rest of the run), then all the players are spread over the map
			level notify("perf_stop");
			level.test_bots = int(tokens[1]);
			addBots();
			waitForBots();
			wait 0.5;	// a new bot is put into the row in front of you first (onAfterConnected)
			placePerf(int(tokens[2]));
		}
		else if(tokens.size == 3 && bots.size)
		{
			// The last place could have killed it (under the map)
			for(i = 0; i < 60 && bots[0].sessionstate != "playing"; i++)
				wait 0.05;
			bots[0] testMoveBot((int(tokens[0]), int(tokens[1]), int(tokens[2])), true);
		}
		else if(tokens.size == 5 && (tokens[0] == "bot" || tokens[0] == "air") && int(tokens[1]) < bots.size)
		{
			bots[int(tokens[1])] testMoveBot((int(tokens[2]), int(tokens[3]), int(tokens[4])), tokens[0] == "bot");
			settle = 0.05;
		}
		else if(tokens.size == 9 && tokens[0] == "move" && int(tokens[1]) < bots.size)
		{
			// The bot goes in a straight line at the speed, moved every server frame
			from = (int(tokens[2]), int(tokens[3]), int(tokens[4]));
			to = (int(tokens[5]), int(tokens[6]), int(tokens[7]));
			frames = int(distance(from, to) / int(tokens[8]) * 20);
			testLog("MOVE " + id + " START " + getTime());
			for(i = 0; i <= frames; i++)
			{
				bots[int(tokens[1])] setOrigin(from + scaleVector(to - from, i / frames));
				wait 0.05;
			}
			settle = 0.05;
		}
		else if(tokens.size == 6 && tokens[0] == "you")
		{
			self setOrigin((int(tokens[1]), int(tokens[2]), int(tokens[3])));
			self setPlayerAngles((int(tokens[5]), int(tokens[4]), 0));
			settle = 0.05;
		}
		else
		{
			testLog("^1unknown case '" + id + "'");
			continue;
		}

		wait settle;
		bots = getBots();
		for(i = 0; i < bots.size; i++)
			testLog("BOT " + bots[i].name + " (" + bots[i].sessionstate + ") stands at " + bots[i].origin);
		testLog("YOU stand at " + self.origin);
		testLog("CASE " + id + " READY " + getTime());
	}
}

// The bots in the streets behind the houses around your place on mp_toujane
// (found with: python tests/test_antiwallhack.py --scan 1344 --step 192)
placeBotsBehindWall()
{
	spots = [];
	spots[0] = (970, 893, 40);
	spots[1] = (394, 509, 40);

	bots = getBots();
	for(i = 0; i < bots.size && i < spots.size; i++)
		bots[i] testMoveBot(spots[i], true);
}

// Cost of the test with many players: you and the bots at the team deathmatch spawnpoints of the map, spread evenly over
// their list - the same places every run, some players see each other and some do not. With a speed the bots run from
// their spawnpoint up to 200 units forward and back, all the time (until the next perf case).
placePerf(speed)
{
	spawns = getentarray("mp_tdm_spawn", "classname");
	players = getentarray("player", "classname");
	if(!spawns.size)
	{
		testLog("^1perf: the map has no mp_tdm_spawn");
		return;
	}

	for(i = 0; i < players.size; i++)
	{
		spawn = spawns[int(i * spawns.size / players.size)];
		players[i] setOrigin(spawn.origin);
		players[i] setPlayerAngles((0, spawn.angles[1], 0));
		testLog("PERF player " + i + " " + players[i].name + " at " + spawn.origin);

		if(isTestBot(players[i]))
		{
			// Two teams: the bots with an even number are in your team (the model stays the one of the axis)
			if((players[i] getEntityNumber() & 1) == 0)
			{
				players[i].pers["team"] = "allies";
				players[i].sessionteam = "allies";
			}
			players[i].testSpot = spawn.origin;
			if(speed > 0)
				players[i] thread perfRun(spawn, speed);
		}
	}
}

// self = the bot
perfRun(spawn, speed)
{
	self endon("disconnect");
	level endon("perf_stop");

	forward = anglesToForward((0, spawn.angles[1], 0));
	eye = spawn.origin + (0, 0, 40);
	trace = bulletTrace(eye, eye + scaleVector(forward, 232), false, self);
	length = 232 * trace["fraction"] - 32;
	if(length < 16)
		return;

	frames = int(length / speed * 20);
	if(frames < 1)
		frames = 1;

	for(;;)
	{
		for(i = 0; i <= frames; i++)
		{
			self setOrigin(spawn.origin + scaleVector(forward, length * i / frames));
			wait 0.05;
		}
		for(i = frames; i >= 0; i--)
		{
			self setOrigin(spawn.origin + scaleVector(forward, length * i / frames));
			wait 0.05;
		}
	}
}

// self = the bot, moved to the place or to the ground under it (bots do not fall). It respawns there too.
testMoveBot(spot, toGround)
{
	if(toGround)
	{
		trace = bulletTrace(spot, spot - (0, 0, 1024), false, undefined);
		if(trace["fraction"] < 1)
			spot = trace["position"];
	}

	self.testSpot = spot;
	self setOrigin(spot);
	testLog("BOT " + self.name + " moved to " + spot);
}
