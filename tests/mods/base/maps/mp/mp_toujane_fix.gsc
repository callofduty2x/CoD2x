/*
	Map script of mp_toujane_fix (zPAM map pack) for the test mods (tests/mods/base), in place of the one of the map pack.
	A match with the map mp_toujane loads this map.

	Only what the map needs to work: no effects, no scripted fog, no ambient sound (the script of the map pack has
	none of them either), no headquarters radios and no bomb zone fix - the same clear picture every run.
*/

main()
{
	// Entities of the map pack: the training targets are deleted, the posters are set
	maps\mp\_preload::main();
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

	// Fix of the map: the bug under the roof of A (a player was not visible from the allies)
	precacheModel("xmodel/toujane_underA_bug");
	// First ledge
	model = spawn("script_model", (1509, 2207, 120));
	model.angles = (51, 328, 90);
	model setModel("xmodel/toujane_underA_bug");
	model = spawn("script_model", (1507, 2207, 127));
	model.angles = (90, 270, 30);
	model setModel("xmodel/toujane_underA_bug");
	// Second ledge
	model = spawn("script_model", (1558, 2265, 103));
	model.angles = (51, 328, 90);
	model setModel("xmodel/toujane_underA_bug");
	model = spawn("script_model", (1556, 2265, 110));
	model.angles = (90, 270, 30);
	model setModel("xmodel/toujane_underA_bug");
}
