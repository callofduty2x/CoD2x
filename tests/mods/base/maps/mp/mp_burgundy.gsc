/*
	Map script of mp_burgundy for the test mods (tests/mods/base), in place of the one of zPAM / the game.

	Only what the map needs to work: no effects (maps\mp\mp_burgundy_fx is not loaded: the burning tank, dust wind,
	fog banks), no scripted fog (setExpFog), no ambient sound and no kill triggers - the same clear picture every run.
*/

main()
{
	// Fix of texture bugs of the map (zPAM)
	maps\mp\_bug_fix::burgundy();

	maps\mp\_load::main();

	// The look of the map, as its script sets it
	setcvar("r_glowbloomintensity0", "1");
	setcvar("r_glowbloomintensity1", "1");
	setcvar("r_glowskybleedintensity0", ".25");

	game["allies"] = "american";
	game["axis"] = "german";
	game["attackers"] = "allies";
	game["defenders"] = "axis";
	game["american_soldiertype"] = "normandy";
	game["german_soldiertype"] = "normandy";
}
