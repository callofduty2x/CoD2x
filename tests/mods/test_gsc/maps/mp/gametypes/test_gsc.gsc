/*
	CoD2x test mod - GSC

	A gametype for a dedicated server that checks, once the map starts, the GSC functions of CoD2x that need no client,
	for the runner tests/test_gsc.py:

	  - values passed between the scripts and CoD2x: the debug functions test_return* (each type read with Scr_Get* and
	    returned with Scr_Add*) and test_getAll (every parameter type, a function pointer that CoD2x runs)
	  - stripColorCodes
	  - bulletTrace through a model before the first server frame (crashed on the first map)
	  - player methods on a bot: test_playerGetName, getIp, getHWID, getCDKeyHash, getAuthorizationStatus, getViewOrigin,
	    getStance, isUsingTurret, getPing

	The checks start with "TESTS START", every check writes "CHECK PASS <text>" or "CHECK FAIL <text>", at the end
	"TESTS DONE checks=<n> failed=<n>" (console and games_mp.log). zPAM changes the map once after the first load, which
	can cut off the first run - only the last run counts. The checks never stop the server, a script error does
	(developer_script 1).
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

// The base (tests/mods/base, _test.gsc): zPAM's systems, everyone who connects is a spectator, nobody is hurt
main()
{
	initSpectators("test_gsc");

	addEventListener("onStartGameType", ::onStartTests);
}

onStartTests()
{
	traceModel();
	level thread runTests();
}

// A bulletTrace through a model before the first server frame crashed the server on the first map after its start. As the retrieval of
// zPAM does it on mp_toujane: next to the cannon, that is in the map (the base has deleted it).
traceModel()
{
	model = spawn("script_model", (2843, 1634, 45));
	model.angles = (359.898, 179.992, 0.555071);
	model setModel("xmodel/german_artillery_flak88_destroy");
	trace = bulletTrace((3016, 1830, 94), (3016, 1830, 64), false, undefined);
	level.testTraceFraction = trace["fraction"];
	model delete();
}

check(ok, text)
{
	level.testChecks++;
	if(ok)
		testLog("CHECK PASS " + text);
	else
	{
		level.testFailed++;
		testLog("CHECK FAIL " + text);
	}
}


/****************************************************************************************************************
* Tests
****************************************************************************************************************/

runTests()
{
	level.testChecks = 0;
	level.testFailed = 0;
	wait 0.05;
	testLog("TESTS START map=" + getCvar("mapname"));

	check(isDefined(level.testTraceFraction), "bulletTrace through a model before the first server frame");
	testValues();
	testStrings();
	testPlayer();

	testLog("TESTS DONE checks=" + level.testChecks + " failed=" + level.testFailed);
}

testValues()
{
	v = test_returnUndefined();
	check(!isDefined(v), "test_returnUndefined: undefined");

	v = test_returnBool(true);
	check(v == true, "test_returnBool(true): " + v);
	v = test_returnBool(false);
	check(v == false, "test_returnBool(false): " + v);

	v = test_returnInt(42);
	check(v == 42, "test_returnInt(42): " + v);
	v = test_returnInt(-2147483647);
	check(v == -2147483647, "test_returnInt(-2147483647): " + v);

	v = test_returnFloat(3.14);
	check(v == 3.14, "test_returnFloat(3.14): " + v);

	v = test_returnString("Hello, World!");
	check(v == "Hello, World!", "test_returnString: " + v);
	v = test_returnString("");
	check(v == "", "test_returnString(\"\"): '" + v + "'");

	v = test_returnVector((1, 2.2, 333.333));
	check(v[0] == 1 && v[1] == 2.2 && v[2] == 333.333, "test_returnVector: (" + v[0] + ", " + v[1] + ", " + v[2] + ")");

	v = test_returnArray();
	check(v.size == 3 && v[0] == 10 && v[1] == 20 && v[2] == 30, "test_returnArray: size " + v.size);

	level.testGetAllCalled = false;
	error = test_getAll(true, 1, 2.222, "variable test " + "string", &"Localized text string", (1, 2, 3), ::onGetAll);
	check(error == "", "test_getAll: every parameter type read" + valueIfNotEmpty(error));
	check(level.testGetAllCalled, "test_getAll: CoD2x ran the function passed as a parameter");
}

onGetAll()
{
	level.testGetAllCalled = true;
}

testStrings()
{
	v = stripColorCodes("^1Red^7 and ^3yellow");
	check(v == "Red and yellow", "stripColorCodes: '" + v + "'");
}

testPlayer()
{
	// The engine rejects a bot right after the map start, see test_killfeed.gsc
	setCvar("sv_reconnectlimit", "0");
	wait 2;

	bot = maps\mp\gametypes\_bots::addBot(true);	// true = no zPAM bot logic
	if(!isDefined(bot))
	{
		check(false, "a bot was added");
		return;
	}
	wait 0.5;
	check(isPlayer(bot), "a bot was added: " + bot.name);

	name = bot test_playerGetName();
	check(isDefined(name) && name == bot.name, "test_playerGetName: " + toText(name));

	checkDefined(bot getIp(), "getIp");
	checkDefined(bot getHWID(), "getHWID");
	checkDefined(bot getCDKeyHash(), "getCDKeyHash");
	checkDefined(bot getAuthorizationStatus(), "getAuthorizationStatus");

	origin = bot getViewOrigin();
	check(isDefined(origin) && distance(origin, bot.origin) < 100, "getViewOrigin near the origin: " + toText(origin));
	checkDefined(bot getStance(), "getStance");
	v = bot isUsingTurret();
	check(isDefined(v) && !v, "isUsingTurret: " + toText(v));
	v = bot getPing();
	check(isDefined(v) && v == 999, "getPing of a bot: " + toText(v));

	kick(bot getEntityNumber());
}

checkDefined(value, name)
{
	check(isDefined(value), name + ": '" + toText(value) + "'");
}

toText(value)
{
	if(!isDefined(value))
		return "undefined";
	return value;
}

valueIfNotEmpty(text)
{
	if(text == "")
		return "";
	return " - " + text;
}

