/*
	CoD2x test mod - languages, translations and fonts

	How a mod shows text in the language of each player:

	1. Localized strings &"TEST_LANGUAGE_<REFERENCE>" - translated by the game of the player
	   The translations are in localizedstrings/test_language.str (the file name is the prefix of the reference).
	   The server sends only the reference, every client looks it up in its own .str files, so each player sees his
	   own language. All languages are in one file:
	       REFERENCE           HELLO
	       LANG_ENGLISH        "Hello!"
	       LANG_CZECH          "Ahoj!"
	   Vanilla CoD2 ignores the language of a LANG_ line and keeps the last one for everybody (in the example every
	   player would see "Ahoj!"). CoD2x keeps the line of the language of the player, LANG_ENGLISH when there is none.
	   Works for:
	       - hud elements: setText(&"..."), label = &"..."      (precacheString first, max 256 strings per map)
	       - iprintln / iprintlnbold / centerprint style messages: iprintln(&"...", arg1, ...)
	         &&1, &&2, ... in the translation are replaced by the arguments, a player entity gives his name
	         (no precache needed, the client translates the message)
	       - menus (text "@TEST_LANGUAGE_HELLO" in .menu files)

	2. Plain strings - the server must know the language: player getLanguage() (CoD2x)
	   Returns the language of the texts of the player ("english", "czech", "hungarian", ...) or undefined (bots, clients
	   without CoD2x).
	   For text built on the server (names, numbers, generated text) that can not be a localized string.

	3. Fonts - the bytes of a text are drawn by the font of the player
	   The game has no Unicode. A western install (english, french, german, italian, spanish) has fonts with the
	   cp1252 characters, polish and czech installs cp1250, russian cp1251. The same byte 0xE8 is e-grave for an english
	   player and c-caron for a czech one. Write the .str file in UTF-8: CoD2x converts it to the code page of the
	   player when it is loaded. Plain strings are sent as they are, keep them ASCII.

	Client cvars to try (or the binds of test_language.cfg):
		cl_fontStyle cod4      CoD4 fonts (the files fonts/cod4/* of the CoD2x language IWD), applied by vid_restart
		cl_fontStyle arial     Arial fonts (fonts/arial/*)
		cl_fontStyle original  the look of the fonts of the game (fonts/original/*)
		loc_textLanguage       CoD2x text language (hungarian, ...), applied by vid_restart
		cl_language            read-only, the language of your texts as the server sees it

	Server cvars:
		scr_test_bots 2              number of bots (their language is undefined)
		scr_test_print_interval 15   seconds between the plain-string prints, 0 = off
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

// The base (tests/mods/base, _test.gsc): you spawn at once, the bots stand in front of you
main()
{
	init("test_language");

	setDefaultCvar("scr_test_bots", "2");
	setDefaultCvar("scr_test_print_interval", "15");

	level.test_bots = getCvarInt("scr_test_bots");
	level.test_onPlayerSpawned = ::onPlayerSpawned;
	level.test_onReady = ::onReady;

	addEventListener("onStartGameType", ::onStartLanguageTest);
}

onStartLanguageTest()
{
	precacheItem("m1garand_mp");

	// Localized strings used by hud elements must be precached (they become config strings)
	precacheString(&"TEST_LANGUAGE_HELLO");
	precacheString(&"TEST_LANGUAGE_BOTS");
	precacheString(&"TEST_LANGUAGE_SAME");
	precacheString(&"TEST_LANGUAGE_ORDER");
	precacheString(&"TEST_LANGUAGE_ONLY_ENGLISH");
	precacheString(&"TEST_LANGUAGE_FONT_WESTERN");
	precacheString(&"TEST_LANGUAGE_FONT_LANGUAGE");

	initPlainTexts();

	level thread printLoop();
}


/****************************************************************************************************************
* Plain strings in the language of the player (getLanguage)
****************************************************************************************************************/

// The texts are ASCII only: a plain string is drawn by the font of the player, so the characters of one language
// would be wrong for players of another (a czech c-caron is an e-grave with the english font).
initPlainTexts()
{
	level.plainText = [];

	addPlainText("english", "hello",   "Plain string from the server, picked for your language (english)");
	addPlainText("french",  "hello",   "Texte simple du serveur, choisi pour votre langue (francais)");
	addPlainText("german",  "hello",   "Einfacher Text vom Server, fuer deine Sprache gewaehlt (Deutsch)");
	addPlainText("czech",   "hello",   "Obycejny text ze serveru, vybrany pro tvuj jazyk (cestina)");
	addPlainText("polish",  "hello",   "Zwykly tekst z serwera, wybrany dla twojego jezyka (polski)");

	addPlainText("english", "unknown", "Your language is unknown (bot or client without CoD2x), english is used");
}

addPlainText(language, key, text)
{
	if(!isDefined(level.plainText[language]))
		level.plainText[language] = [];
	level.plainText[language][key] = text;
}

languageToString(language)
{
	if(!isDefined(language))
		return "undefined";
	return language;
}

// Text in the language of the player, english when it has no translation
plainText(player, key)
{
	language = player getLanguage();
	if(isDefined(language) && isDefined(level.plainText[language]) && isDefined(level.plainText[language][key]))
		return level.plainText[language][key];
	return level.plainText["english"][key];
}

printLoop()
{
	for(;;)
	{
		interval = getCvarFloat("scr_test_print_interval");
		if(interval <= 0)
		{
			wait 1;
			continue;
		}
		wait interval;

		players = getentarray("player", "classname");
		for(i = 0; i < players.size; i++)
		{
			player = players[i];
			language = player getLanguage();

			// Plain string, chosen on the server
			if(isDefined(language))
				player iprintln(plainText(player, "hello"));
			else if(!isTestBot(player))
				player iprintln(plainText(player, "unknown"));

			testLog("test_language: " + player.name + " language=" + languageToString(language));
		}
	}
}


/****************************************************************************************************************
* Hud elements with localized strings
****************************************************************************************************************/

createHud()
{
	self.testHud = [];

	y = 60;
	y = self addHudLine(&"TEST_LANGUAGE_HELLO",         "default", 1.2, y, (1, 1, 1));
	y = self addHudLine(&"TEST_LANGUAGE_ORDER",         "default", 1.0, y, (0.8, 0.9, 1));
	y = self addHudLine(&"TEST_LANGUAGE_ONLY_ENGLISH",  "default", 1.0, y, (0.8, 0.9, 1));
	y = self addHudLine(&"TEST_LANGUAGE_SAME",          "default", 1.0, y, (0.8, 0.9, 1));
	y = self addHudLine(&"TEST_LANGUAGE_FONT_WESTERN",  "default", 1.2, y, (1, 1, 0.6));
	y = self addHudLine(&"TEST_LANGUAGE_FONT_WESTERN",  "bigfixed", 0.8, y, (1, 1, 0.6));
	y = self addHudLine(&"TEST_LANGUAGE_FONT_WESTERN",  "smallfixed", 1.0, y, (1, 1, 0.6));
	y = self addHudLine(&"TEST_LANGUAGE_FONT_LANGUAGE", "default", 1.2, y, (1, 1, 0.6));

	// Label + number: the label is a localized string, the number is added by the client
	hud = newClientHudElem(self);
	hud.x = 20;
	hud.y = y + 6;
	hud.alignX = "left";
	hud.alignY = "top";
	hud.font = "default";
	hud.fontScale = 1.2;
	hud.label = &"TEST_LANGUAGE_BOTS";
	hud setValue(getBots().size);
	self.testHud[self.testHud.size] = hud;
	self.testHudBots = hud;
}

addHudLine(text, font, scale, y, color)
{
	hud = newClientHudElem(self);
	hud.x = 20;
	hud.y = y;
	hud.alignX = "left";
	hud.alignY = "top";
	hud.font = font;
	hud.fontScale = scale;
	hud.color = color;
	hud setText(text);
	self.testHud[self.testHud.size] = hud;
	return y + 22 * scale;
}

updateBotsHud()
{
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		if(isDefined(players[i].testHudBots))
			players[i].testHudBots setValue(getBots().size);
	}
}


/****************************************************************************************************************
* Players and bots
****************************************************************************************************************/

// The base: self = the spawned player or bot
onPlayerSpawned()
{
	if(!isDefined(self.testLanguageLogged))
	{
		self.testLanguageLogged = true;
		testLog("test_language: " + self.name + " connected, getLanguage() = " + languageToString(self getLanguage()));
	}

	if(isTestBot(self))
	{
		updateBotsHud();
		return;
	}

	self giveWeapon("m1garand_mp");
	self giveMaxAmmo("m1garand_mp");
	self setSpawnWeapon("m1garand_mp");
}

// The base: self = you, spawned, the bots stand
onReady()
{
	self endon("disconnect");

	self createHud();

	// Localized message with an argument: every player sees it in his language, &&1 is the name of the player
	iprintln(&"TEST_LANGUAGE_WELCOME", self);

	// Plain string chosen on the server for this player
	wait 1;
	if(isDefined(self getLanguage()))
		self iprintlnbold(plainText(self, "hello"));
	else
		self iprintlnbold(plainText(self, "unknown"));
}
