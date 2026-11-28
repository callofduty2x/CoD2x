/*
	CoD2x test mod - match system

	A gametype for a dedicated server that runs the GSC match functions (src/shared/gsc_match.cpp) on command, for the
	runner tests/test_match.py. The runner creates the matches itself ("match create" through the control pipe, the match
	data from the local match server tools/match_server) and checks what the server uploads; this gametype adds bots with
	match logins (test_playerSetUserinfo, debug build) and calls the match functions.

	zPAM's events are logged as "EVENT onStartGameType ...", "EVENT onConnecting ..." and "EVENT onStopGameType ...".
	Every start of the map writes "READY map=<map> activated=<0|1>". Commands come in the cvar scr_test_cmd as
	"<seq> <command> <args...>", one at a time; each writes its results as "RESULT <seq> <key>=<value>" lines and then
	"DONE <seq>" (console and games_mp.log):

		get <key>...                   matchGetData(key) of each key (arrays as "a,b,c")
		activated                      matchIsActivated()
		set <key> <value> [<key> <value>]   matchSetData (one call with both pairs)
		clear                          matchClearData()
		upload                         matchUploadData(done, error), waits for the callback: result=done | error:<error> | timeout
		redownload                     matchRedownloadData()
		cancel [reason...]             matchCancel(reason) / matchCancel() without a reason
		finish                         matchFinish()
		bots <login|-> ...             adds a bot per login ("-" = no login) with match_login in its userinfo
		removebots                     kicks the bots
		player <login> <key>...        matchPlayerIsAllowed() and matchPlayerGetData(key) of the bot with the login
		pset <login> <key> <value> [<key> <value>]   matchPlayerSetData of the bot (one call with both pairs)

	The bots stay spectators. zPAM kicks bots on a map change (they would stay in the connecting state), the runner adds
	them again.
*/

#include maps\mp\gametypes\global\_global;

main()
{
	initTestSystems();

	addEventListener("onStartGameType", ::onStartGameType);
	addEventListener("onConnecting", ::onConnecting);
	addEventListener("onPlayerDamaging", ::onPlayerDamaging);
	addEventListener("onStopGameType", ::onStopGameType);

	level.onAfterConnected = ::onAfterConnected;
	level.onAfterPlayerDamaged = ::onAfterPlayerDamaged;
	level.onAfterPlayerKilled = ::onAfterPlayerKilled;
	level.spawnSpectator = ::spawnSpectator;

	maps\mp\gametypes\_bots::Init();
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
	allowed[0] = "dm";
	maps\mp\gametypes\_gameobjects::main(allowed);

	level.testSpot = getent("mp_global_intermission", "classname");

	testLog("EVENT onStartGameType activated=" + matchIsActivated() + " map=" + getCvar("mapname"));

	level thread commandLoop();
}

// CodeCallback_StopGameType (CoD2x) through zPAM's event: called before a map change / restart / shutdown, before the
// match code ends a canceled match. source: "map", "fast_restart", "map_restart", "map_rotate", "shutdown"
onStopGameType(fromScript, bComplete, shutdown, source)
{
	testLog("EVENT onStopGameType fromScript=" + fromScript + " bComplete=" + bComplete + " shutdown=" + shutdown +
		" source=" + source + " activated=" + matchIsActivated());
}

testLog(text)
{
	println(text);
	logPrint(text + "\n");
}

result(seq, key, value)
{
	testLog("RESULT " + seq + " " + key + "=" + value);
}


/****************************************************************************************************************
* Commands
****************************************************************************************************************/

commandLoop()
{
	setCvar("scr_test_cmd", "");
	wait 0.05;
	testLog("READY map=" + getCvar("mapname") + " activated=" + matchIsActivated());

	for(;;)
	{
		wait 0.05;
		line = getCvar("scr_test_cmd");
		if(line == "")
			continue;
		setCvar("scr_test_cmd", "");

		args = strTok(line, " ");
		seq = args[0];
		cmd = "";
		if(args.size > 1)
			cmd = args[1];
		rest = [];
		for(i = 2; i < args.size; i++)
			rest[rest.size] = args[i];

		runCommand(seq, cmd, rest);
		testLog("DONE " + seq);
	}
}

runCommand(seq, cmd, args)
{
	switch(cmd)
	{
		case "get":
			for(i = 0; i < args.size; i++)
			{
				value = matchGetData(args[i]);
				if(isArrayKey(args[i]))
					value = join(value);
				result(seq, args[i], value);
			}
			break;

		case "activated":
			result(seq, "activated", matchIsActivated());
			break;

		case "set":
			if(args.size >= 4)
				ok = matchSetData(args[0], args[1], args[2], args[3]);
			else
				ok = matchSetData(args[0], args[1]);
			result(seq, "ok", ok);
			break;

		case "clear":
			result(seq, "ok", matchClearData());
			break;

		case "upload":
			level.testUpload = undefined;
			ok = matchUploadData(::onUploadDone, ::onUploadError);
			result(seq, "ok", ok);
			for(i = 0; ok && !isDefined(level.testUpload) && i < 200; i++)
				wait 0.05;
			if(!ok)
				level.testUpload = "none";
			else if(!isDefined(level.testUpload))
				level.testUpload = "timeout";
			result(seq, "result", level.testUpload);
			break;

		case "redownload":
			result(seq, "ok", matchRedownloadData());
			break;

		case "cancel":
			if(args.size)
				ok = matchCancel(joinWords(args));
			else
				ok = matchCancel();
			result(seq, "ok", ok);
			break;

		case "finish":
			result(seq, "ok", matchFinish());
			break;

		case "bots":
			for(i = 0; i < args.size; i++)
			{
				bot = maps\mp\gametypes\_bots::addBot(true);
				if(!isDefined(bot))
				{
					result(seq, "error", "no free slot for bot " + i);
					break;
				}
				login = args[i];
				if(login == "-")
					login = "";
				bot.pers["testLogin"] = login;
				bot test_playerSetUserinfo("match_login", login);
				result(seq, "bot" + i, bot.name + " " + args[i]);
				wait 0.05;
			}
			break;

		case "removebots":
			bots = getBots();
			for(i = 0; i < bots.size; i++)
				kick(bots[i] getEntityNumber());
			result(seq, "removed", bots.size);
			break;

		case "player":
			bot = getBotByLogin(args[0]);
			if(!isDefined(bot))
			{
				result(seq, "error", "no bot with login " + args[0]);
				break;
			}
			result(seq, "allowed", bot matchPlayerIsAllowed());
			for(i = 1; i < args.size; i++)
				result(seq, args[i], bot matchPlayerGetData(args[i]));
			break;

		case "pset":
			bot = getBotByLogin(args[0]);
			if(!isDefined(bot))
			{
				result(seq, "error", "no bot with login " + args[0]);
				break;
			}
			if(args.size >= 5)
				ok = bot matchPlayerSetData(args[1], args[2], args[3], args[4]);
			else
				ok = bot matchPlayerSetData(args[1], args[2]);
			result(seq, "ok", ok);
			break;

		default:
			result(seq, "error", "unknown command '" + cmd + "'");
	}
}

onUploadDone()
{
	level.testUpload = "done";
}

onUploadError(error)
{
	level.testUpload = "error:" + error;
}

isArrayKey(key)
{
	return key == "maps" || key == "team1_player_uuids" || key == "team2_player_uuids" || key == "team1_player_names" || key == "team2_player_names";
}

join(array)
{
	text = "";
	for(i = 0; i < array.size; i++)
	{
		if(i > 0)
			text += ",";
		text += array[i];
	}
	return text;
}

joinWords(words)
{
	text = "";
	for(i = 0; i < words.size; i++)
	{
		if(i > 0)
			text += " ";
		text += words[i];
	}
	return text;
}


/****************************************************************************************************************
* Bots
****************************************************************************************************************/

getBots()
{
	bots = [];
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		if(isDefined(players[i].pers["isBot"]) && players[i].pers["isBot"])
			bots[bots.size] = players[i];
	}
	return bots;
}

getBotByLogin(login)
{
	if(login == "-")
		login = "";
	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		if(isDefined(bots[i].pers["testLogin"]) && bots[i].pers["testLogin"] == login)
			return bots[i];
	}
	return undefined;
}


/****************************************************************************************************************
* Players: everyone is a spectator
****************************************************************************************************************/

onConnecting(firstTime)
{
	testLog("EVENT onConnecting name=" + self.name);
	self.pers["modDownloaded"] = true;
	self.pers["downloadDisableResponse"] = false;
}

onAfterConnected()
{
	self spawnSpectator();
}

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
		if(isDefined(level.testSpot))
		{
			origin = level.testSpot.origin;
			angles = level.testSpot.angles;
		}
	}
	self spawn(origin, angles);

	self notify("spawned_spectator");
}
