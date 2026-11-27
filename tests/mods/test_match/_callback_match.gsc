/*
	CoD2x test mod - match callbacks (debug builds, see codecallback_test_match_* in src/shared/gsc_match.cpp)

	Replaces bin/windows/main/_callback_match.gsc (the test mod is searched first): that one sets and uploads match data
	on its own, here the callbacks are only logged ("CALLBACK ..." in the console and games_mp.log) for tests/test_match.py.
*/

callback_match_onStartGameType()
{
	testLog("CALLBACK onStartGameType activated=" + matchIsActivated() + " map=" + getCvar("mapname"));
}

callback_match_onPlayerConnect()
{
	testLog("CALLBACK onPlayerConnect name=" + self.name);
}

// fromScript: the map change came from a script, bComplete: not a round restart, shutdown: the server stops,
// source: "map", "fast_restart", "map_restart", "map_rotate", "shutdown". Called before the match code ends a canceled match.
callback_match_onStopGameType(fromScript, bComplete, shutdown, source)
{
	testLog("CALLBACK onStopGameType fromScript=" + fromScript + " bComplete=" + bComplete + " shutdown=" + shutdown +
		" source=" + source + " activated=" + matchIsActivated());
}

testLog(text)
{
	println(text);
	logPrint(text + "\n");
}
