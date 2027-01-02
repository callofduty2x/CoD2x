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
	level.test_gameobject = "bombzone";	// the bomb trigger, for the hint strings

	addEventListener("onStartGameType", ::onStartLanguageTest);
	addEventListener("onConnecting", ::onConnectingLanguageTest);
	addEventListener("onDisconnect", ::onDisconnectLanguageTest);
}

onStartLanguageTest()
{
	precacheItem("m1garand_mp");

	// Localized strings used by hud elements must be precached (they become config strings)
	// Long localized references for the overflow test (raw 0x15 / 0x16 markers): a long plain part crashed the client
	precacheString(&"K00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000");
	precacheString(&"K00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000");
	precacheString(&"TEST_LANGUAGE_HELLO");
	precacheString(&"TEST_LANGUAGE_BOTS");
	precacheString(&"TEST_LANGUAGE_SAME");
	precacheString(&"TEST_LANGUAGE_ORDER");
	precacheString(&"TEST_LANGUAGE_ONLY_ENGLISH");
	precacheString(&"TEST_LANGUAGE_FONT_WESTERN");
	precacheString(&"TEST_LANGUAGE_FONT_LANGUAGE");

	// Hud texts with parameters (CoD2x): only the key is precached, the texts with the values are not
	precacheString(&"TEST_LANGUAGE_P1");
	precacheString(&"TEST_LANGUAGE_P3");
	precacheString(&"TEST_LANGUAGE_NESTED");
	precacheString(&"TEST_LANGUAGE_MANY");

	precacheMenu("test_language_params");

	testLog("test_language: map start g_cod2x=" + getCvar("g_cod2x"));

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

// A hud element of the cases with parameters (scr_test_case hud...), the lines right of the other texts
paramHud(i)
{
	if(!isDefined(self.paramHud))
		self.paramHud = [];
	if(!isDefined(self.paramHud[i]))
	{
		hud = newClientHudElem(self);
		hud.x = 20;
		hud.y = 300 + i * 22;
		hud.alignX = "left";
		hud.alignY = "top";
		hud.font = "default";
		hud.fontScale = 1.0;
		hud.color = (0.6, 1, 0.6);
		self.paramHud[i] = hud;
	}
	return self.paramHud[i];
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
* Messages with parameters - "scr_test_case <id>" in the console of the server
*
* A CoD2x server gives every plain parameter its own placeholder (src/shared/localization.cpp), the CoD2x client
* removes placeholders without a parameter and translates the localized cvars of menu items
* (src/mss32/language_message.cpp). Vanilla: plain parameters in a row fill one placeholder.
****************************************************************************************************************/

// self = you
overflowHud()
{
	if(!isDefined(self.overflowHud))
	{
		self.overflowHud = newClientHudElem(self);
		self.overflowHud.x = 10;
		self.overflowHud.y = 120;
		self.overflowHud.alpha = 1;
	}
	return self.overflowHud;
}

paramsCases()
{
	self endon("disconnect");

	for(;;)
	{
		id = waitCase();
		testLog("test_language: case " + id);

		switch(id)
		{
			case "p1":      iprintln(&"TEST_LANGUAGE_P1", 7); break;

			// A long localized message drawn on a hud element: the client must not crash (the original
			// SEH_LocalizeTextMessage copied a plain part into a stack buffer of 1024 bytes without a length check)
			case "overflow":          self overflowHud() setText(&"K00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"); break;
			case "overflow_nocount":  self overflowHud() setText(&"K00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"); break;
			case "p3":      iprintln(&"TEST_LANGUAGE_P3", "a", 2, "c"); break;
			case "p8":      iprintln(&"TEST_LANGUAGE_P8", 1, 2, 3, 4, 5, 6, 7, 8); break;
			case "mixed":   iprintln(&"TEST_LANGUAGE_MIXED", &"TEST_LANGUAGE_TEAM", self, 2, "05"); break;
			case "plain":   iprintln("plain ", "only ", 3); break;
			case "unused":  iprintln(&"TEST_LANGUAGE_UNUSED", "x"); break;
			case "extra":   iprintln(&"TEST_LANGUAGE_P1", 1, 2, 3); break;
			case "bold":    self iprintlnbold(&"TEST_LANGUAGE_P3", "a", "b", "c"); break;

			// Empty parameters fill their placeholder with nothing (vanilla client: the next parameter takes it)
			case "empty_mid":   iprintln(&"TEST_LANGUAGE_EMPTY", "", "b"); break;       // EMPTY [][b] end
			case "empty_end":   iprintln(&"TEST_LANGUAGE_EMPTY", "a", ""); break;       // EMPTY [a][] end
			case "empty_all":   iprintln(&"TEST_LANGUAGE_P3", "", "", ""); break;       // P3 a=[] b=[] c=[]

			// Undefined parameters are left out, the elements of an array are parameters
			case "undefined":   iprintln(&"TEST_LANGUAGE_P3", "a", undefined, "c"); break;  // P3 a=[a] b=[c] c=[]
			case "array":
				list = [];
				list[0] = "a";
				list[1] = 2;
				list[2] = self;
				iprintln(&"TEST_LANGUAGE_P3", list);                // P3 a=[a] b=[2] c=[<your name>]
				break;
			case "array_mix":
				list = [];
				list[0] = &"TEST_LANGUAGE_TEAM";
				list[1] = "";
				iprintln(&"TEST_LANGUAGE_P3", "x", list);           // P3 a=[x] b=[Allies] c=[]
				break;
			case "array_empty":
				list = [];
				iprintln(&"TEST_LANGUAGE_P3", "a", list, "c");      // P3 a=[a] b=[c] c=[]
				break;

			// Nested messages: a translated part with its own parameters is one parameter
			case "nested":
				iprintln(&"TEST_LANGUAGE_NESTED",
					localizedMessage(&"TEST_LANGUAGE_PART", "a", 1),
					localizedMessage(&"TEST_LANGUAGE_PART", &"TEST_LANGUAGE_TEAM", localizedMessage(&"TEST_LANGUAGE_PART", "x", "")),
					"z");
				// NESTED first={part(a,1)} second={part(Allies,part(x,))} last=z
				break;
			case "many":
				iprintln(&"TEST_LANGUAGE_MANY",
					localizedMessage(&"TEST_LANGUAGE_P8", 1, 2, 3, 4, 5, 6, 7, 8),
					localizedMessage(&"TEST_LANGUAGE_P8", 9, 10, 11, 12, 13, 14, 15, 16));
				// MANY P8 1-2-3-4-5-6-7-8 / P8 9-10-11-12-13-14-15-16
				break;
			case "nested_bold":
				self iprintlnbold(&"TEST_LANGUAGE_P1", localizedMessage(&"TEST_LANGUAGE_PART", self, &"TEST_LANGUAGE_TEAM"));
				break;
			case "deep":
				self thread deepCase();  // a script error: at most 4 levels
				break;

			// A missing placeholder number: the parameter without a placeholder goes to the end
			case "gap":     iprintln(&"TEST_LANGUAGE_GAP", "a", "b", "c"); break;  // GAP [a] [c]b

			// Your name (cvar name, with text codes) as a string, the way of the stock scripts, is the same as the entity:
			// without its codes, "^7" after it. tests/test_language.py
			case "name_joined":         iprintln(&"MP_JOINED_AXIS", self.name); break;
			case "name_joined_ent":     iprintln(&"MP_JOINED_AXIS", self); break;
			case "name_connected":      iprintln(&"MP_CONNECTED", self.name); break;
			case "name_connected_ent":  iprintln(&"MP_CONNECTED", self); break;
			case "name_array":
				list = [];
				list[0] = self.name;
				list[1] = self;
				iprintln(&"TEST_LANGUAGE_P3", list, "x");
				break;
			case "name_two":
				bots = getBots();
				if(bots.size > 0)
					iprintln(&"TEST_LANGUAGE_P3", self.name, bots[0].name, self);
				break;
			case "name_nested":        iprintln(&"TEST_LANGUAGE_P1", localizedMessage(&"TEST_LANGUAGE_PART", self.name, 1)); break;
			case "name_plain":          iprintln(self.name, " plain"); break;
			case "name_other":          iprintln(&"MP_JOINED_AXIS", self.name + "x"); break;  // not a name: keeps its codes
			case "name_disconnect":     // onDisconnectLanguageTest prints MP_DISCONNECTED
				bots = getBots();
				if(bots.size > 0)
					kick(bots[0] getEntityNumber());
				break;

			// The CoD2x codes of a parameter end behind it, "^N" works on like in vanilla
			case "style_param":     iprintln(&"TEST_LANGUAGE_STYLED", "@+$2x"); break;
			case "style_vanilla":   iprintln(&"TEST_LANGUAGE_STYLED", "^2x"); break;
			case "style_mixed":     iprintln(&"TEST_LANGUAGE_STYLED", "^2$5x"); break;
			case "style_ended":     iprintln(&"TEST_LANGUAGE_STYLED", "@+x@-"); break;
			case "style_bar":       iprintln(&"TEST_LANGUAGE_STYLED_BAR", "@=x"); break;
			case "style_extra":     iprintln(&"TEST_LANGUAGE_P1", "&3a", "$4b", "c"); break;
			case "style_plain":     iprintln("@+", "x", " y"); break;

			// A placeholder in a plain parameter is filled by a parameter after it, like vanilla (the game's own
			// "You killed" of a teammate, old mods). Not its own number, not in a nested message.
			case "fill_plain":      iprintln(&"TEST_LANGUAGE_P1", "^1&&2^7 x", &"TEST_LANGUAGE_TEAM"); break;
			case "fill_text":       iprintln(&"TEST_LANGUAGE_P1", "a &&2 b", "c"); break;
			case "fill_self":       iprintln(&"TEST_LANGUAGE_P3", "a", "&&1 &&2", "c"); break;
			case "fill_nested":     iprintln(&"TEST_LANGUAGE_P1", localizedMessage(&"TEST_LANGUAGE_P1", "&&2"), "z"); break;

			// Longer than 255 bytes after the translation, and over 1023 bytes (cut at a whole UTF-8 letter)
			case "long":
				part = "0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopq";
				iprintln(&"TEST_LANGUAGE_LONG", part, part, part);
				break;
			case "cut":
				// 4 nested messages of 150 letters (300 bytes in UTF-8): over 1023 bytes, cut at a whole letter
				fill = localizedMessage(&"TEST_LANGUAGE_FILL");
				iprintln(&"TEST_LANGUAGE_CUT", fill, fill, fill, fill);
				break;

			// Kick with a localized reason: every player reads it in his language
			case "kickbot":
				bots = getBots();
				if(bots.size > 0)
					kick(bots[0] getEntityNumber(), &"TEST_LANGUAGE_KICK", localizedMessage(&"TEST_LANGUAGE_KICK_REASON_AFK"), 60);
				break;
			case "kickplain":
				bots = getBots();
				if(bots.size > 0)
					kick(bots[0] getEntityNumber(), "was kicked with a plain reason");
				break;
			case "kickplayer":
				// The other client (not you, not a bot) - a second game connected to this listen server
				players = getentarray("player", "classname");
				for(i = 0; i < players.size; i++)
				{
					if(players[i] != self && !isTestBot(players[i]))
						kick(players[i] getEntityNumber(), &"TEST_LANGUAGE_KICK", localizedMessage(&"TEST_LANGUAGE_KICK_REASON_AFK"), 60);
				}
				break;
			case "kickplayerplain":
				players = getentarray("player", "classname");
				for(i = 0; i < players.size; i++)
				{
					if(players[i] != self && !isTestBot(players[i]))
						kick(players[i] getEntityNumber(), "was kicked with a plain reason");
				}
				break;

			case "cod2x":
				testLog("test_language: g_cod2x=" + getCvar("g_cod2x"));
				break;

			// Hud texts with parameters: hud setText(&"KEY", params...) like iprintln, only the key is precached
			case "hud":
				h = self paramHud(0);
				h setText(&"TEST_LANGUAGE_P3", "a", 2, "");                      // P3 a=[a] b=[2] c=[]
				list = [];
				list[0] = localizedMessage(&"TEST_LANGUAGE_PART", &"TEST_LANGUAGE_TEAM", 3);
				list[1] = "z";
				h = self paramHud(1);
				h setText(&"TEST_LANGUAGE_NESTED", localizedMessage(&"TEST_LANGUAGE_PART", "a", 1), list);
				// NESTED first={part(a,1)} second={part(Allies,3)} last=z
				h = self paramHud(2);
				h setText(&"TEST_LANGUAGE_MANY",
					localizedMessage(&"TEST_LANGUAGE_P8", 1, 2, 3, 4, 5, 6, 7, 8),
					localizedMessage(&"TEST_LANGUAGE_P8", 9, 10, 11, 12, 13, 14, 15, 16));
				h = self paramHud(3);
				h setText(&"TEST_LANGUAGE_P1", undefined);                       // all left out: the key alone, P1 one=[]
				break;
			case "hud_timer":
				// A text that changes often must keep its configstring (the old text is replaced)
				h = self paramHud(0);
				for(i = 0; i < 300; i++)
				{
					h setText(&"TEST_LANGUAGE_P1", i);
					wait 0.05;
				}
				testLog("test_language: hud_timer done");
				break;
			case "hud_plain":
				// Without parameters: the original setText, setValue, setTimer
				h = self paramHud(0);
				h setText(&"TEST_LANGUAGE_HELLO");
				h = self paramHud(1);
				h.label = &"TEST_LANGUAGE_BOTS";
				h setValue(42);
				h = self paramHud(2);
				h.label = &"TEST_LANGUAGE_BOTS";
				h setTimer(90);
				h = self paramHud(3);
				h setText(&"TEST_LANGUAGE_SAME");
				break;
			case "hud_overflow":
				// More different texts than free localized strings: 32 are set at once, the others in the next frames
				// (32 per second, no "reliable command was cycled out"), then an error is printed, nothing crashes
				huds = [];
				for(i = 0; i < 300; i++)
				{
					huds[i] = newHudElem();
					huds[i].alpha = 0;
					huds[i] setText(&"TEST_LANGUAGE_P1", "overflow " + i);
				}
				testLog("test_language: hud_overflow created " + huds.size);
				wait 10;
				for(i = 0; i < huds.size; i++)
					huds[i] destroy();
				testLog("test_language: hud_overflow destroyed");
				break;
			case "hud_reuse":
				// The budget of changes (32 at once) is used up, so the text of the second element waits. It is destroyed
				// and a new element takes its place: it shows only its label "Bots: ", never "P1 one=[old]"
				filler = newHudElem();
				filler.alpha = 0;
				for(i = 0; i < 40; i++)
					filler setText(&"TEST_LANGUAGE_P1", "filler " + i);
				h = newHudElem();
				h setText(&"TEST_LANGUAGE_P1", "old");
				h destroy();
				h = newHudElem();
				h.x = 20;
				h.y = 300;
				h.label = &"TEST_LANGUAGE_BOTS";
				testLog("test_language: hud_reuse created");
				wait 5;
				h destroy();
				filler destroy();
				break;
			case "hud_all":
				// One hud element for all players: the same text, each player sees it in his language
				if(!isDefined(level.paramHudAll))
				{
					level.paramHudAll = newHudElem();
					level.paramHudAll.x = 20;
					level.paramHudAll.y = 400;
					level.paramHudAll.alignX = "left";
					level.paramHudAll.alignY = "top";
					level.paramHudAll.font = "default";
					level.paramHudAll.color = (1, 0.8, 0.4);
				}
				level.paramHudAll setText(&"TEST_LANGUAGE_NESTED", localizedMessage(&"TEST_LANGUAGE_PART", &"TEST_LANGUAGE_TEAM", 1), "x", 5);
				break;
			case "hud_destroy":
				if(isDefined(self.paramHud))
				{
					for(i = 0; i < self.paramHud.size; i++)
						self.paramHud[i] destroy();
				}
				self.paramHud = undefined;
				break;

			// Hint strings of a trigger: a &&1 without a parameter is the key of +activate, put in by the game of the player
			case "hint_plant":      self showHint(); level.hintTrigger setHintString(&"PLATFORM_HOLD_TO_PLANT_EXPLOSIVES"); break;
			case "hint_defuse":     self showHint(); level.hintTrigger setHintString(&"PLATFORM_HOLD_TO_DEFUSE_EXPLOSIVES"); break;
			case "hint_param":      self showHint(); level.hintTrigger setHintString(&"TEST_LANGUAGE_P1", 7); break;
			case "hint_params":     self showHint(); level.hintTrigger setHintString(&"TEST_LANGUAGE_P3", "a", 2, "c"); break;
			case "hint_plain":      self showHint(); level.hintTrigger setHintString("Press &&1 to buy"); break;
			case "hint_param_key":  self showHint(); level.hintTrigger setHintString(&"TEST_LANGUAGE_P1", "&&1"); break;
			case "hint_localized":  self showHint(); level.hintTrigger setHintString(&"TEST_LANGUAGE_P1", &"PLATFORM_HOLD_TO_USE"); break;
			case "hint_nested":     self showHint(); level.hintTrigger setHintString(&"TEST_LANGUAGE_NESTED", localizedMessage(&"PLATFORM_HOLD_TO_USE"), "b", "c"); break;
			case "hint_styled":     self showHint(); level.hintTrigger setHintString(&"TEST_LANGUAGE_EMPTY", "&&1", "$2x"); break; // EMPTY [<key>][$2x^7] end
			case "hint_missing":   self showHint(); level.hintTrigger setHintString(&"TEST_LANGUAGE_EMPTY"); break; // EMPTY [<key>][] end

			// Old mods run the same: the objective text of the scoreboard as the stock gametypes set it
			case "objective":       self setClientCvar("cg_objectiveText", &"MP_OBJ_TEXT_NOSCORE"); break;
			case "objective_score": self setClientCvar("cg_objectiveText", &"MP_OBJ_TEXT", 10); break;

			case "menu":
				self setClientCvar("ui_test_params", &"TEST_LANGUAGE_MENU", self, 12);
				self setClientCvar("ui_test_unused", &"TEST_LANGUAGE_UNUSED", "x");
				self setClientCvar("ui_test_plain", "plain value [&&1]");
				self setClientCvar("ui_test_at", "@TEST_LANGUAGE_HELLO");
				self setClientCvar("ui_test_bare", &"TEST_LANGUAGE_HELLO");
				self setClientCvar("ui_test_long", &"TEST_LANGUAGE_MENU_LONG", self, 4);
				self setClientCvar("ui_test_empty", &"TEST_LANGUAGE_EMPTY", "", "b");
				self setClientCvar("ui_test_nested", &"TEST_LANGUAGE_P1", localizedMessage(&"TEST_LANGUAGE_PART", &"TEST_LANGUAGE_TEAM", 3));
				self setClientCvar("ui_test_at7", "@2Cvar text with the color code @2 (green)");
				self setClientCvar("ui_test_names", "^4- ^7cz ^1- ^7yeah@____#\n^^00.\ndrunk\n");
				wait 0.5;
				self openMenu("test_language_params");
				break;

			case "closemenu":
				self closeMenu();
				break;
		}
	}
}


// The defuse trigger of the bomb (16x16 units, the player looks at it) in front of the player's eyes
showHint()
{
	if(!isDefined(level.hintTrigger))
		level.hintTrigger = getent("bombtrigger", "targetname");

	angles = self getPlayerAngles();
	angles = (0, angles[1], 0);
	self setPlayerAngles(angles);
	level.hintTrigger.origin = self.origin + (0, 0, 52) + scaleVector(anglesToForward(angles), 40);
}

// 5 levels of nested messages - a script error (at most 4)
deepCase()
{
	m = localizedMessage(&"TEST_LANGUAGE_PART", "a", "b");
	for(i = 0; i < 4; i++)
		m = localizedMessage(&"TEST_LANGUAGE_PART", m, i);
	iprintln(&"TEST_LANGUAGE_P1", m);
	testLog("test_language: deep not stopped");
}

// The protocol the server and its scripts read while a player connects (on a listen server also while its own
// client connects - the client must not reset it)
onConnectingLanguageTest(firstTime)
{
	testLog("test_language: connecting " + self.name + " g_cod2x=" + getCvar("g_cod2x"));
}

// Called in Callback_PlayerDisconnect, the name is still the name of a client
onDisconnectLanguageTest()
{
	iprintln(&"MP_DISCONNECTED", self.name);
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

	// The cases run for you (the host), not for a second client connected to the listen server
	if(self == getHuman())
		self thread paramsCases();

	// Localized message with an argument: every player sees it in his language, &&1 is the name of the player
	iprintln(&"TEST_LANGUAGE_WELCOME", self);

	// Plain string chosen on the server for this player
	wait 1;
	if(isDefined(self getLanguage()))
		self iprintlnbold(plainText(self, "hello"));
	else
		self iprintlnbold(plainText(self, "unknown"));
}
