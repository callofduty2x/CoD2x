/*
	Map script of mp_toujane for the test mods (tests/mods/base), in place of the one of zPAM / the game.

	Only what the map needs to work: no effects (maps\mp\mp_toujane_fx is not loaded: smoke plumes, dust wind,
	fog banks), no scripted fog (setExpFog), no ambient sound and no kill triggers - the same clear picture every run.
*/

main()
{
	// Fix of texture bugs of the map (zPAM)
	maps\mp\_bug_fix::toujane();

	maps\mp\_load::main();

	// The look of the map, as its script sets it
	setcvar("r_glowbloomintensity0", ".25");
	setcvar("r_glowbloomintensity1", ".25");
	setcvar("r_glowskybleedintensity0", ".5");

	game["allies"] = "british";
	game["axis"] = "german";
	game["attackers"] = "allies";
	game["defenders"] = "axis";
	game["british_soldiertype"] = "africa";
	game["german_soldiertype"] = "africa";
}
