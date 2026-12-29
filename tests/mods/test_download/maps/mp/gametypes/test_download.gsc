/*
	CoD2x test mod - downloads of missing files

	A gametype for a dedicated server whose files a connecting client does not have, for the runner
	tests/test_download.py. The client downloads only the IWD files the server has read a file from, so the gametype
	runs one script of each of the two files of a case. They are not in this mod, the runner writes them:

	  main/zpam9NN.iwd            maps/mp/gametypes/_test_download_zpam.gsc     a zPAM iwd by its name
	  mods/test/extra_9NN.iwd     maps/mp/gametypes/_test_download_extra.gsc    a file of the server, not zPAM

	Every case adds a pair with a higher number and restarts the map: the newest files are in front of the older
	ones, so only they are read and asked from the client.

	Everyone who connects is a spectator (the base, tests/mods/base). "FILES zpam=<text> extra=<text>" is logged once
	the map starts, with the texts of the two scripts.
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	initSpectators("test_download");

	addEventListener("onStartGameType", ::onStartFiles);
}

onStartFiles()
{
	testLog("FILES zpam=" + maps\mp\gametypes\_test_download_zpam::getText() + " extra=" + maps\mp\gametypes\_test_download_extra::getText());
}
