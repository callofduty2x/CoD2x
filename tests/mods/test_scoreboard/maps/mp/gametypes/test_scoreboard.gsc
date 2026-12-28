/*
	CoD2x test mod - teams, scoreboard and context menu defined by the script (teamsAdd, scoreboardAddColumnText, contextMenuAddItem, ..., see
	src/shared/gsc_teams.cpp, gsc_scoreboard.cpp and gsc_context_menu.cpp)

	You are an ally of the match "5v5" (tc-a1), the bots are tc-a2 .. tc-a5 and tc-b1 .. tc-b5. Their numbers are made of their slot, so every
	run is the same. scr_test_case <scene> restarts the scripts with the table of the scene:

		sd			icons in front of and behind the names, a column only for the own team, own team first, half of a match with a time-out, footer
		original	no definition: the scoreboard of the game
		score		2 columns, the leading team first, second overtime
		short		one round in a half: the boxes of the rounds are not stretched
		wide		540 wide, 11 columns with the headings in two lines and an icon between them
		many		48 players, the list is scrolled
		dm			no teams
		zpam		the scoreboard of zPAM (_menu_scoreboard.gsc, scoreboard_sd.menu): its columns, the ready-up at the half time
		names		very long names in the columns of zPAM: they are smaller to fit
		edge		unusual values and mistakes: numbers with a color code are sorted as numbers, "nan" is a text, a very long wrong value, an item
					of a context menu without its parent
		match		a match of zPAM with a group of missing players (rows of the script) and streamers: spectators that have their own group
		four		4 teams, all players are allies in the game, some fields are wrong
		fournone	the same, the players have no team in the game
		cell		columns in the place of another one: the arrows of the mates under the marks of the enemies, a text under a hidden one
		rows		backgrounds of the rows: the player colors for the mates, marks for the enemies, one that is not with TAB; columns with margins
	Only in the table rows, without a restart:
		rows_wrong	a fifth background and wrong fields and values of the backgrounds and margins
	Only in the table cell, without a restart:
		cell_tab	the marks are not in the scoreboard opened with TAB, the arrows are
		cell_all	and they are there again
		cell_hide	both have autohide and nobody has an arrow
		cell_empty	... and nobody has a mark
		cell_wrong	columns with a wrong field cell
	Only in the tables four and fournone, without a restart:
		alliance	red with blue against green with yellow
		nonemates	the players without a team are mates of each other, of green and yellow
		leader		green has the highest score
		remove		the team yellow is removed
	You see it as another player, without a restart (the runner compares what you got with what he may see):
		as_<team>	you are in the team (not in the game, only teamsSetTeam)
		as_allies, as_axis	the team of the game
		as_spectator, as_follow		a spectator, one that follows the first bot
		as_streamer, as_streamer_follow		the same in the team "streamer" (table match)
	Only in the table match, without a restart:
		overflow	missing players with long texts: over the empty cells, up to a hidden value, too long for the whole row
	Only in the table edge, without a restart:
		huge		so long values that the table can not be sent: the players keep the last one
		small		the long values are removed again, the first bot has another number
		teams		the most teams the script can have (64), you are in the last one
	Only in the table zpam, without a restart:
		zpam_live	the round is played: two dead players, no ready-up
		zpam_menu	opens the ESC menu of zPAM, enemies are marked as sniper / shotgun for the whole team (logged as "MARK <name> <mark>")
		zpam_left	a teammate and an enemy leave
		zpam_end	end of the map with the best players
	Without a restart:
		fonts_big, fonts_small, fonts_default	font sizes of all parts, only in the table sd
		footer_off, footer_on	the first section of the text under the players is removed / set again
		targets		other columns, sections of the footer and widths with TAB, in a menu and at the end of the map, only in the table sd
		long		the text under the players has 7923 characters, it is sent in more parts
		fields		the script changes the fields of the columns, some are wrong (yellow lines in the console)
		kick		the second bot leaves, the script keeps his row
		leave		the third bot leaves
		enemy		you are axis for the rest of the scene
		menu		opens the menu with the scoreboard (ownerdraw 506), a clicked item is logged as "CLICK <path> <entity number>"
		submenu		the same, but the scoreboard is in a submenu and another menu, opened after it, has the focus (as the ESC menu of zPAM)
		admin		the submenu "admin" is shown to you, also for a while after the next restart (set again 0.3 s after it)
		nopraise	the item "praise" is disabled for you, only when you click the first bot
		snap_one, snap_two	the scoreboard is saved as "map1" / "map2"
		snap_again	saved as "map1" once more, the old one is replaced
		snap_many	12 are saved, only the last 10 are kept
		snap_remove	all saved ones are removed
		end			end of the map: everybody sees everything

	The runner tests/test_scoreboard.py waits for "SCENE <scene> READY".
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_scoreboard");

	level.table = getCvar("scr_test_table");
	if(level.table == "")
		level.table = "sd";

	level.test_bots = 9;
	if(level.table == "many")
		level.test_bots = 47;
	if(level.table == "dm" || level.table == "fournone")
		level.test_freeForAll = true;
	level.test_botDistance = 450;
	level.test_onPlayerSpawned = ::onRowSpawned;
	level.test_onReady = ::onTableReady;
	level.onAfterConnected = ::onAfterConnectedTable;

	addEventListener("onStartGameType", ::onStartTableTest);
}

onStartTableTest()
{
	precacheStatusIcon("hud_status_dead");
	precacheShader("scoreboard_bomb");
	precacheShader("scoreboard_defuse");
	precacheShader("scoreboard_disconnected");
	precacheShader("scoreboard_timeout");
	precacheShader("killiconheadshot");
	precacheShader("killiconmelee");
	precacheShader("hudicon_american");
	precacheShader("hudicon_british");
	precacheShader("hudicon_russian");
	precacheShader("hudicon_german");
	// The script of the game sets the names, colors and flags of the nations of the map, the test base does not run it
	maps\mp\gametypes\_scoreboard::init();
	precacheMenu("test_scoreboard_menu");
	precacheMenu("test_scoreboard_submenu");
	precacheMenu("test_scoreboard_zpam");
	precacheStatusIcon("party_ready");
	precacheStatusIcon("party_notready");
	precacheShader("zpam_icon_sniper");
	precacheShader("zpam_icon_shotgun");

	level.sb = [];			// columns by their names
	level.sbNames = [];
	level.sbAuto = [];		// the columns CoD2x fills in
	level.sbRows = [];		// rows of the players that left, by their slots
	level.sbValues = [];	// the last values of the bots, by their slots

	if(level.table == "original")
		return;

	scoreboardReset();
	level.sbLeft = scoreboardAddBackground("left");		// the row of a player that left
	level.sbLeft.alpha = 0.28;
	switch(level.table)
	{
		case "sd":			defineSd(); break;
		case "score":		defineScore(); break;
		case "short":		defineShort(); break;
		case "wide":		defineWide(); break;
		case "many":		defineSd(); break;
		case "dm":			defineDm(); break;
		case "zpam":		defineZpam(); break;
		case "names":		defineZpam(); break;
		case "edge":		defineEdge(); break;
		case "match":		defineMatch(); break;
		case "four":		defineFour(); break;
		case "fournone":	defineFour(); break;
		case "cell":		defineCell(); break;
		case "rows":		defineRows(); break;
	}
	level thread updateTable();
}

// ------------------------------------------------------------------------------------------------------------------------------- columns

addText(name, heading, width)
{
	column = scoreboardAddColumnText(name);
	column.heading = heading;
	column.width = width;
	level.sb[name] = column;
	level.sbNames[level.sbNames.size] = name;
	return column;
}

addIcon(name)
{
	column = scoreboardAddColumnIcon(name);
	level.sb[name] = column;
	level.sbNames[level.sbNames.size] = name;
	return column;
}

// Where a column or a section of the footer is shown
showIn(item, tab, menu, intermission)
{
	item.showTab = tab;
	item.showMenu = menu;
	item.showIntermission = intermission;
}

// CoD2x fills in the names and pings of the players, the script only the ones of its own rows
addName()
{
	level.sb["name"] = scoreboardAddColumnNick();
	level.sbNames[level.sbNames.size] = "name";
	level.sbAuto["name"] = true;
}

addPing(heading, width)
{
	column = scoreboardAddColumnPing();
	column.heading = heading;
	column.width = width;
	level.sb["ping"] = column;
	level.sbNames[level.sbNames.size] = "ping";
	level.sbAuto["ping"] = true;
	return column;
}

// The mark of a player for his enemies. A player without one has the arrow in his player color there, only for his mates.
addMark()
{
	addIcon("mark");
	level.sbArrow = "mark";
}

// The script gives CoD2x the values of the players
updateTable()
{
	for(;;)
	{
		players = getentarray("player", "classname");
		for(i = 0; i < players.size; i++)
		{
			if(isDefined(players[i].stats))
				players[i] updateRow();
		}
		wait 0.25;
	}
}

updateRow()
{
	values = [];
	for(i = 0; i < level.sbNames.size; i++)
	{
		name = level.sbNames[i];
		value = self getColumnValue(name);
		if(!isDefined(value) && isDefined(level.sbArrow) && level.sbArrow == name)
			self setArrow();
		else if(name == "mark" && level.table != "cell")
			self scoreboardSetColumnValue(level.sb[name], value, undefined, "enemy");
		else if(name == "note")
			self scoreboardSetColumnValue(level.sb[name], value, undefined, "team");
		else if(!isDefined(level.sbAuto[name]))
			self scoreboardSetColumnValue(level.sb[name], value);
		if(isDefined(value))
			values[name] = value;
	}
	if(level.table == "rows")
		self setBackgrounds();
	if(isTestBot(self))
	{
		values["team"] = self.pers["team"];
		level.sbValues[self.pers["slot"]] = values;
	}
}

// The arrow of the compass in the color of the player, a bit smaller. Only for his mates, also at the end of the map.
setArrow()
{
	color = self getPlayerColor();
	if(isDefined(color))
		self scoreboardSetColumnValue(level.sb[level.sbArrow], "compass_friendly_w", color, "team", 0.8);
	else
		self scoreboardSetColumnValue(level.sb[level.sbArrow], undefined);
}

getColumnValue(name)
{
	switch(name)
	{
		case "name":	return self.name;
		case "ping":	return self getPing();
		case "status":	return self.statusicon;
		case "mark":	return self getMark();
	}
	if(isDefined(self.stats[name]))
		return self.stats[name];
	return undefined;
}

// CoD2x removes the row of a player that left, the script adds a red one with his last values
keepRow()
{
	slot = self.pers["slot"];
	if(isDefined(level.sbRows[slot]))		// he is back
	{
		scoreboardRemoveRow(level.sbRows[slot]);
		level.sbRows[slot] = undefined;
	}
	self waittill("disconnect");

	values = level.sbValues[slot];
	if(!isDefined(values) || level.table == "sd" && slot == 2)		// scene "leave"
		return;
	row = scoreboardAddRow(values["team"]);
	scoreboardSetRowBackground(row, level.sbLeft, (1, 0.2, 0.2));
	for(i = 0; i < level.sbNames.size; i++)
	{
		name = level.sbNames[i];
		if(name == "status")
			scoreboardSetRowValue(row, level.sb[name], "scoreboard_disconnected", (0.8, 0.6, 0.6), undefined, 0.5);
		else if(name != "ping" && name != "mark" && isDefined(values[name]))
			scoreboardSetRowValue(row, level.sb[name], values[name]);
	}
	level.sbRows[slot] = row;
}

// ------------------------------------------------------------------------------------------------------------------------------- context menu

defineContextMenu()
{
	contextMenuReset();
	item = contextMenuAddItem("player", "title");
	item.text = "^3{name}^7 ({nick})";
	item.state = "info";
	contextMenuAddItem("player", "-");
	item = contextMenuAddItem("player", "sniper");
	item.text = "Mark as sniper";
	item.icon = "^1zpam_icon_sniper";
	item.who = "enemy";
	item = contextMenuAddItem("player", "shotgun");
	item.text = "Mark as shotgun";
	item.icon = "^4zpam_icon_shotgun";
	item.who = "enemy";
	item = contextMenuAddItem("player", "follow");
	item.text = "Follow the player";
	item.who = "spectator";
	item = contextMenuAddItem("player", "praise");
	item.text = "Well done!";
	item.who = "team";
	contextMenuAddItem("player", "-");

	// Only texts, more than one configstring of the game (1024 characters) takes
	item = contextMenuAddItem("player", "match");
	item.text = "Match player";
	for(i = 0; i < 8; i++)
	{
		item = contextMenuAddItem("player", "match/line" + i);
		item.text = "Line " + i + " {nick}: this text of the match is too long for one line of the menu, so it is wrapped to more of them.";
		item.state = "info";
	}
	contextMenuAddItem("player", "match/-");
	item = contextMenuAddItem("player", "match/reload");
	item.text = "Reload";

	item = contextMenuAddItem("player", "admin");
	item.text = "Admin";
	item.state = "hidden";
	item = contextMenuAddItem("player", "admin/kick");
	item.text = "Kick {name}";
	item.icon = "scoreboard_disconnected";
	item = contextMenuAddItem("player", "Admin/ban");		// the letter case does not matter
	item.text = "Ban {name}";
	item.state = "disabled";
	scoreboardSetContextMenu("player");
}

// Clicked items of the menu: "contextmenu:<menu>:<path>:<entity number>"
logClicks()
{
	self endon("disconnect");
	for(;;)
	{
		self waittill("menuresponse", menu, response);
		parts = strTok(response, ":");
		if(parts.size == 4 && parts[0] == "contextmenu")
		{
			testLog("CLICK " + parts[2] + " " + parts[3] + " from " + menu);
			if(level.table == "zpam" && (parts[2] == "sniper" || parts[2] == "shotgun"))
				self markPlayer(parts[2], int(parts[3]));
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------- the scoreboard of zPAM

// Columns of zPAM: enemies see only the kills and deaths, the rest might tell where the player is
defineZpam()
{
	addMark();
	addName();
	if(level.table == "zpam")
	{
		scoreboardSetWidth(459);
		column = addText("nick", undefined, 60);	// name of the player in the match system
		column.align = "left";
		column.autohide = true;
		column.visibility = "team";
	}
	addZpamText("score", "Score", 30, 1, "team");
	addZpamText("kills", "Kills", 26, 2, "all");
	addZpamText("deaths", "Deaths", 26, 1, "all");
	addZpamText("assists", "Assists", 26, 2, "team");
	addZpamText("hits", "Hits", 28, 1, "team");
	addZpamText("grenades", "Grenades", 28, 2, "team");
	addZpamText("plants", "Plants", 26, 1, "team");
	addZpamText("defuses", "Defuses", 26, 2, "team");
	column = addPing("Ping", 28);
	column.line = true;
	addIcon("status");
	scoreboardSetSort("score desc, kills desc, deaths asc, name asc");
	scoreboardSetTeamOrder("score");
	teamsGet("allies").heading = "eSuba";
	teamsGet("axis").heading = "Dignitas";
	defineContextMenu();

	// The match info of zPAM, the rules of the score only in the menu
	scoreboardSetFooter("match", "**Match:** eSuba vs Dignitas, map 2 of 3, score 1:0  \n**Players:** 10 of 10, all of them are logged in  \n**Rules:** MR12, overtime MR3, 1:45 a round  \n**Server time:** 20:15, the match started at 19:30");
	footer = scoreboardSetFooter("score", "**Score:** kill ^2+1^7, assist, plant and defuse ^2+0.5^7, team kill ^1-1^7  \nEnemies see only your kills and deaths until the end of the map.");
	showIn(footer, false, true, false);

	scoreboardShowProgress(12);
	scoreboardClearProgress();
	addRounds("x. xd x. ab x. xd a. ab TO a. x. a. xd");
	scoreboardAddProgress("halftime");
	addRounds("x. ab a. DR xd");
	setTeamScore("allies", 9);
	setTeamScore("axis", 7);
}

addZpamText(name, heading, width, headingRow, visibility)
{
	column = addText(name, heading, width);
	column.headingRow = headingRow;
	column.line = headingRow == 1;
	column.visibility = visibility;
}

// Statistics as zPAM counts them: score = kills + half of the assists, plants and defuses, hits = damage / 100 in color
setZpamStats(slot)
{
	self.stats["kills"] = (slot * 7 + 5) % 19;
	self.stats["deaths"] = 6 + (slot * 5) % 9;
	self.stats["assists"] = slot % 5;
	self.stats["plants"] = slot % 4;
	self.stats["defuses"] = slot % 3;
	self.stats["grenades"] = (slot * 3) % 6;
	self.stats["score"] = self.stats["kills"] + (self.stats["assists"] + self.stats["plants"] + self.stats["defuses"]) * 0.5;

	damage = self.stats["kills"] * 80 + slot * 13;
	color = "";
	if(damage >= 500)
		color = "^3";
	if(damage >= 1000)
		color = "^1";
	self.stats["hits"] = color + format_fractional(damage / 100, 1, 1);
}

// The mark of the player, shown to his enemies. It is kept in pers, so it stays for the next rounds.
getMark()
{
	if(level.table != "zpam")
	{
		if(isDefined(self.stats["mark"]))
			return self.stats["mark"];
		return undefined;
	}
	if(!isDefined(self.pers["scoreboard_color"]) || self.sessionstate == "intermission")
		return undefined;
	if(self.pers["scoreboard_color"] == 1)
		return "^1zpam_icon_sniper";
	return "^4zpam_icon_shotgun";
}

// self clicked "sniper" / "shotgun" on the player, the same mark again removes it
markPlayer(action, number)
{
	players = getentarray("player", "classname");
	player = undefined;
	for(i = 0; i < players.size; i++)
	{
		if(players[i] getEntityNumber() == number)
			player = players[i];
	}
	// The client can send anything: only an enemy
	if(!isDefined(player) || player.pers["team"] == self.pers["team"] || (player.pers["team"] != "allies" && player.pers["team"] != "axis"))
	{
		testLog("MARK refused");
		return;
	}

	mark = 1;
	if(action == "shotgun")
		mark = 2;
	if(isDefined(player.pers["scoreboard_color"]) && player.pers["scoreboard_color"] == mark)
	{
		player.pers["scoreboard_color"] = undefined;
		mark = 0;
	}
	else
		player.pers["scoreboard_color"] = mark;
	player updateRow();
	testLog("MARK " + number + " " + mark);
}

setZpamState(state)
{
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		player = players[i];
		slot = 20;
		if(isTestBot(player))
			slot = player.pers["slot"];

		player.statusicon = "";
		if(state == "readyup")
		{
			player.statusicon = "party_ready";
			if(slot == 1 || slot == 5 || slot == 20)
				player.statusicon = "party_notready";
		}
		else if(state == "live" && (slot == 2 || slot == 6))
			player.statusicon = "hud_status_dead";
		else if(state == "end")
			player.sessionstate = "intermission";
	}
}

// The best player, planter and grenadier under the players, as at the end of the map in zPAM
showZpamBest()
{
	players = getentarray("player", "classname");
	best = players[0];
	bomb = players[0];
	grenade = players[0];
	for(i = 1; i < players.size; i++)
	{
		player = players[i];
		if(player.stats["score"] > best.stats["score"])
			best = player;
		if(player.stats["plants"] + player.stats["defuses"] > bomb.stats["plants"] + bomb.stats["defuses"])
			bomb = player;
		if(player.stats["grenades"] > grenade.stats["grenades"])
			grenade = player;
	}
	footer = scoreboardSetFooter("best", "**Top player:** " + best.name + "^7  \n**Bomb expert:** " + bomb.name + "^7  \n**Grenade expert:** " + grenade.name);
	showIn(footer, false, false, true);
}

kickSlot(slot)
{
	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		if(bots[i].pers["slot"] == slot)
			kick(bots[i] getEntityNumber());
	}
}

getBotName(slot)
{
	// The widest letters, 31 is the longest name. The 24 are a real name of a player.
	if(level.table == "names")
	{
		names[0] = "@@@@@@@@@@@@@@@@@@@@@@@@";
		names[1] = "@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@";
		names[2] = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
		names[3] = "^1@@@@@@@@@^2@@@@@@@@@^3@@@@@@@";
		names[4] = "@@@@@@@@@@@@@@@@@@@@@@@@";
		names[5] = "@+WWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
		names[6] = "iiiiiiiiiiiiiiiiiiiiiiiiiiiiiii";
		names[7] = "A little longer name";
		names[8] = "Havran";
		return names[slot];
	}

	names = strTok("^1Pepik ^2Franta^7K kubik ^4blue^7Moon ^3zlaty^7Bazant Vejvoda ^6Mara^7thon sn1per^1. Havran", " ");
	if(slot < names.size)
		return names[slot];
	return "bot" + slot;
}

// The lowest number no other bot has: a bot that replaces a kicked one is him again
getFreeSlot()
{
	bots = getBots();
	for(slot = 0; ; slot++)
	{
		used = false;
		for(i = 0; i < bots.size; i++)
		{
			if(isDefined(bots[i].pers["slot"]) && bots[i].pers["slot"] == slot)
				used = true;
		}
		if(!used)
			return slot;
	}
}

// ---------------------------------------------------------------------------------------------------------------------- the other tables

defineSd()
{
	addMark();
	column = addIcon("secret");			// only the enemies have a value and it is not for you: the column is not there
	column.visibility = "team";
	column.autohide = true;
	addName();
	column = addIcon("medal");			// behind the name
	column.autohide = true;
	addText("score", &"CGAME_SB_SCORE", 40);
	addText("kills", "Kills", 32);
	addText("deaths", &"CGAME_SB_DEATHS", 40);
	addText("hits", "Hits", 32);
	column = addText("grenades", "Nades", 34);
	column.visibility = "team";
	addPing(&"CGAME_SB_PING", 34);
	addIcon("status");
	column = addText("nick");			// only for the context menu
	showIn(column, false, false, false);

	scoreboardSetSort("score desc, kills desc, deaths asc, name asc");
	scoreboardSetTeamOrder("own");
	allies = teamsGet("allies");
	allies.heading = "Wolves of Toujane";
	allies.icon = "hudicon_" + game["allies"];
	teamsGet("axis").heading = "^3Desert ^1Foxes";
	scoreboardSetFooter("score", getScoreRules());
	scoreboardSetFooter("rules", "Rules of the match: [example.com/rules](https://example.com/rules)");
	footer = scoreboardSetFooter("click", "Click a player for more.");
	showIn(footer, false, true, false);
	footer = scoreboardSetFooter("tab", "Not in a menu.");
	showIn(footer, true, false, true);
	defineContextMenu();

	scoreboardShowProgress(12);
	scoreboardClearProgress();
	addRounds("x. xd x. ab x. xd a. ab TO a. x. a. xd");
	scoreboardAddProgress("halftime");
	addRounds("x. ab a. DR xd");
	setTeamScore("allies", 9);
	setTeamScore("axis", 7);
}

getScoreRules()
{
	return "**Score:** kill ^2+1^7, assist, plant and defuse ^2+0.5^7, team kill ^1-1^7";
}

// Columns to compare what the players may see: "mark" only the enemies, "grenades", "arrow" and "note" only the mates (the last two by the
// visibility of their values)
defineTeamColumns()
{
	column = addIcon("mark");
	column.visibility = "enemy";
	addIcon("arrow");					// the arrow in the player color
	level.sbArrow = "arrow";
	column = addText("note");
	showIn(column, false, false, false);
	addName();
	addText("score", "Score", 40);
	column = addText("grenades", "Nades", 40);
	column.visibility = "team";
	addPing("Ping", 40);
	column = addText("nick");
	showIn(column, false, false, false);
	scoreboardSetSort("score desc, name asc");
	defineContextMenu();
}

// Missing players = rows of the script under the playing teams, streamers = spectators in the game, under them
defineMatch()
{
	defineTeamColumns();
	teamsGet("allies").heading = "eSuba";
	teamsGet("axis").heading = "Dignitas";

	missing = teamsAdd("missing");
	missing.heading = "Missing players";
	missing.order = 1;
	streamer = teamsAdd("streamer");
	streamer.heading = "Streamers";
	streamer.order = 3;
	streamer.seesAll = true;

	names = strTok("Karel Lojza", " ");
	for(i = 0; i < names.size; i++)
	{
		row = scoreboardAddRow("missing");
		scoreboardSetRowValue(row, level.sb["name"], names[i]);
	}
	setTeamScore("allies", 3);
	setTeamScore("axis", 5);
}

// 5 columns of icons in 4 places, and two texts in one. The widths, headings, ... of the columns in the place of another one are not used.
defineCell()
{
	streamer = teamsAdd("streamer");
	streamer.heading = "Streamers";
	streamer.order = 3;
	streamer.seesAll = true;

	column = addIcon("mark");
	column.visibility = "enemy";
	column = addIcon("color");			// the arrow in the player color, only for the mates
	column.cell = level.sb["mark"];
	column.width = 100;
	column.align = "right";
	level.sbArrow = "color";
	addName();
	addIcon("medal");
	addIcon("secret");
	addText("score", "Score", 40);
	column = addText("grenades", "Nades", 34);
	column.visibility = "team";
	column = addText("bonus", "Not a heading", 99);
	column.cell = level.sb["grenades"];
	column.fontSize = 0.5;
	column.line = true;
	addPing("Ping", 34);
	addIcon("status");
	scoreboardSetSort("score desc, name asc");
	scoreboardSetTeamOrder("own");
	defineContextMenu();
}

// Every new column has a wrong cell, they keep their own places
addWrongCells()
{
	level.sb["medal"].cell = addIcon("wrong_later");		// added behind it
	column = addIcon("wrong_guest");
	column.cell = level.sb["color"];						// it does not have its own place
	column = addIcon("wrong_kind");
	column.cell = level.sb["score"];
	column = addIcon("wrong_undefined");
	column.cell = level.sb["nothing"];
	column = addIcon("wrong_footer");
	column.cell = scoreboardSetFooter("wrong", "Not a column.");
	column = addIcon("wrong_self");
	column.cell = column;
}

// The content of a column starts or ends at its margin. "kills" is in the center, "bonus" in the place of another column: their margins are not used.
// Backgrounds: "left" is the first one (onStartTableTest), then the ones of the players (setBackgrounds).
defineRows()
{
	streamer = teamsAdd("streamer");
	streamer.heading = "Streamers";
	streamer.order = 3;
	streamer.seesAll = true;

	addName();
	level.sb["name"].heading = "Player";
	level.sb["name"].margin = 1;
	level.sb["name"].line = true;
	column = addIcon("medal");
	column.width = 24;
	column.align = "right";
	column.margin = 2.5;
	column = addIcon("status");
	column.width = 24;
	column.align = "left";
	column.margin = 0;
	column = addText("score", "Score", 40);
	column.align = "right";
	column.margin = 0;
	column = addText("kills", "Kills", 40);
	column.margin = 12;
	column = addText("grenades", "Nades", 40);
	column.align = "left";
	column.visibility = "team";
	column = addText("bonus");
	column.cell = level.sb["grenades"];
	column.margin = 9;
	addPing("Ping", 34);

	level.bg = [];
	level.bg["mates"] = scoreboardAddBackground("mates");
	level.bg["mates"].style = "gradient";
	level.bg["mates"].length = 0.6;
	level.bg["mates"].alpha = 0.35;
	level.bg["mark"] = scoreboardAddBackground("mark");
	level.bg["mark"].style = "gradient";
	level.bg["mark"].length = 0.4;
	level.bg["mark"].alpha = 0.5;
	level.bg["mark"].visibility = "enemy";
	level.bg["menu"] = scoreboardAddBackground("menu");
	level.bg["menu"].showTab = false;

	// Its long name goes on over the empty cells
	row = scoreboardAddRow("axis");
	scoreboardSetRowValue(row, level.sb["name"], repeat("Missing player ", 8));
	scoreboardSetRowBackground(row, level.sbLeft, (1, 0, 0), undefined, 1);
	scoreboardSetRowBackground(row, level.bg["mates"], (0, 1, 0), "team");		// under the next one
	scoreboardSetRowBackground(row, level.bg["mark"], (0, 0, 1), "enemy", 1);

	scoreboardSetSort("score desc, name asc");
	scoreboardSetTeamOrder("own");
	defineContextMenu();
}

// self = a player of the table "rows"
setBackgrounds()
{
	slot = 20;		// you
	if(isTestBot(self))
		slot = self.pers["slot"];

	self scoreboardSetBackground(level.bg["mates"], self getPlayerColor(), "team");
	if(slot == 1 || slot == 6)
		self scoreboardSetBackground(level.bg["mark"], (1, 1, 0));
	if(slot == 5)
		self scoreboardSetBackground(level.bg["mark"], (1, 0.5, 0), undefined, 0.8);
	if(slot == 2 || slot == 6 || slot == 20)
		self scoreboardSetBackground(level.bg["menu"], (0, 0.4, 1));
	if(slot == 3)		// set and removed again
	{
		self scoreboardSetBackground(level.bg["menu"], (0, 0.4, 1));
		self scoreboardSetBackground(level.bg["menu"], undefined);
	}
}

// Everything is printed once, the defaults are used
setWrongRows()
{
	level.sb["name"].margin = -1;
	level.sb["score"].margin = 25;
	level.sb["grenades"].margin = "x";

	fifth = scoreboardAddBackground("fifth");
	testLog("FIFTH defined " + isDefined(fifth));
	self scoreboardSetBackground(fifth, (1, 1, 1));
	level.bg["mates"].style = "round";
	level.bg["mates"].length = 2;
	level.bg["mates"].alpha = -0.5;
	level.bg["mates"].colour = 1;
	level.bg["mark"].visibility = "nobody";

	bots = getBots();
	for(i = 0; i < bots.size; i++)
	{
		if(bots[i].pers["slot"] == 7)
			bots[i] scoreboardSetBackground(level.bg["menu"], "red");
		if(bots[i].pers["slot"] == 8)
			bots[i] scoreboardSetBackground(level.bg["menu"], (1, 1, 1), "friends", 3);
	}
	row = scoreboardAddRow("axis");
	row.color = (1, 0, 0);		// it was the background, not any more
	scoreboardSetRowValue(row, level.sb["name"], "Old");
}

// The game knows nothing about these teams: the players are all allies in it, or have no team
defineFour()
{
	defineTeamColumns();
	level.teamNames = strTok("red blue green yellow", " ");
	icons = strTok("american british russian german", " ");
	colors[0] = (1, 0.3, 0.3);
	colors[1] = (0.4, 0.6, 1);
	colors[2] = (0.4, 1, 0.4);
	colors[3] = (1, 0.9, 0.3);
	scores[0] = 3;
	scores[1] = 7;
	scores[2] = 5;
	scores[3] = 0;
	for(i = 0; i < 4; i++)
	{
		team = teamsAdd(level.teamNames[i]);
		team.heading = "Team " + level.teamNames[i];
		team.icon = "hudicon_" + icons[i];
		team.color = colors[i];
		team.score = scores[i];
	}

	reserve = teamsAdd("reserve");
	reserve.heading = &"CGAME_SPECTATORS";
	reserve.order = 5;
	reserve.showEmpty = true;

	// Mistakes, printed into the console
	teamsGet("red").colour = 1;
	teamsGet("green").order = "high";

	row = scoreboardAddRow("yellow");		// who left
	scoreboardSetRowBackground(row, level.sbLeft, (1, 0.2, 0.2));
	scoreboardSetRowValue(row, level.sb["name"], "Gone");
	scoreboardSetRowValue(row, level.sb["score"], 1);
	scoreboardSetRowValue(row, level.sb["grenades"], 1);

	scoreboardShowProgress(6, "red", "blue");
	scoreboardClearProgress();
	scoreboardAddProgress("win", "red");
	scoreboardAddProgress("win", "blue", "scoreboard_bomb");
	scoreboardAddProgress("timeout", "red");
	scoreboardAddProgress("win", "blue");
	scoreboardAddProgress("win", "draw");
	scoreboardAddProgress("halftime");		// they are not sides of the game, their colors stay
	scoreboardAddProgress("win", "red");
	scoreboardSetFooter("info", localizedMessage(&"MP_MAXHOLDTIME_SECONDS", localizedMessage(&"CGAME_SPECTATORS"), 100));
}

setAlliance()
{
	teamsGet("red").group = "a";
	teamsGet("blue").group = "a";
	teamsGet("green").group = "b";
	teamsGet("yellow").group = "b";
}

// self sees the scoreboard as another player: "as_green", "as_follow", ...
setViewer(who)
{
	follow = who == "follow" || who == "streamer_follow";
	if(who == "spectator" || who == "streamer" || follow)
	{
		bots = getBots();
		bot = undefined;
		for(i = 0; i < bots.size; i++)
		{
			if(bots[i].pers["slot"] == 0)
				bot = bots[i];
		}
		self spawnSpectator(self.origin, self getPlayerAngles());
		self.sessionteam = "spectator";
		self allowSpectateTeam("allies", true);
		self allowSpectateTeam("axis", true);
		self allowSpectateTeam("none", true);
		self allowSpectateTeam("freelook", !follow);
		if(follow)
			self.spectatorclient = bot getEntityNumber();
		self teamsSetTeam(undefined);
		if(who == "streamer" || who == "streamer_follow")
			self teamsSetTeam("streamer");
	}
	else if(who == "allies" || who == "axis")
	{
		self teamsSetTeam(undefined);
		self.sessionteam = who;
	}
	else
		self teamsSetTeam(who);
}

defineScore()
{
	addName();
	addText("score", &"CGAME_SB_SCORE", 60);
	addText("deaths", &"CGAME_SB_DEATHS", 60);
	scoreboardShowProgress(12);
	scoreboardClearProgress();
	addRounds("a. xd a. ab x. xd a. ab x. a. xd a.");
	scoreboardAddProgress("halftime");
	addRounds("a. ab x. xd a. ab x. ab a. xd TA x. a.");	// 12:12
	scoreboardAddProgress("overtime", 3);
	addRounds("a. xd x.");
	scoreboardAddProgress("halftime");
	addRounds("a. x. xd");									// 15:15
	scoreboardAddProgress("overtime", 3);
	addRounds("xd a. ab");
	scoreboardAddProgress("halftime");
	addRounds("xd");										// 18:16 for the team that started as allies, axis now
	setTeamScore("allies", 16);
	setTeamScore("axis", 18);
}

defineWide()
{
	scoreboardSetWidth(540);
	addName();
	names = strTok("score kills deaths assists hits plants defuses", " ");
	headings = strTok("Score Kills Deaths Assists Hits Plants Defuses", " ");
	for(i = 0; i < names.size; i++)
	{
		column = addText(names[i], headings[i], 30);
		column.headingRow = 1 + i % 2;
		column.line = !(i % 2);
	}
	level.sb["kills"].headingFontSize = 0.3;
	column = addIcon("medal");
	column.width = 20;
	column = addText("grenades", "Nades", 30);
	column.visibility = "team";
	column = addText("weapon", "Weapon", 34);
	column.align = "left";
	column = addText("ping", "Ping", 26);
	column.align = "right";
	scoreboardSetSort("kills desc");
	scoreboardSetTeamOrder("fixed");
	scoreboardShowProgress(12);
	scoreboardClearProgress();
	addRounds("a. xd");
	setTeamScore("allies", 1);
	setTeamScore("axis", 1);
}

setFonts(players, headings, teams, footer)
{
	scoreboardSetFontSize("players", players);
	scoreboardSetFontSize("headings", headings);
	scoreboardSetFontSize("teams", teams);
	scoreboardSetFontSize("footer", footer);
}

// One round in a half: the boxes keep their width and are in the center
defineShort()
{
	addName();
	addText("score", "Score", 40);
	addText("deaths", "Deaths", 40);
	scoreboardShowProgress(1);
	scoreboardClearProgress();
	addRounds("ab");
	scoreboardSetFooter("info", localizedMessage(&"MP_MAXHOLDTIME_SECONDS", "Pepik", 30));
	scoreboardAddProgress("halftime");
	setTeamScore("allies", 0);
	setTeamScore("axis", 1);
}

defineDm()
{
	addName();
	addText("score", "Score", 40);
	addText("kills", "Kills", 40);
	addText("deaths", "Deaths", 40);
	addText("ping", "Ping", 40);			// set by the script: self getPing()
	scoreboardSetSort("score desc, deaths asc");
	scoreboardSetFooter("info", localizedMessage(&"MP_MAXHOLDTIME_SECONDS", localizedMessage(&"CGAME_SPECTATORS"), 100));	// one in another, also in the demo
}

defineEdge()
{
	addName();
	addText("value", "Value", 1000000000000.0);		// the widest one
	scoreboardSetSort("value desc");
	for(i = 0; i < 24; i++)
	{
		level.sbLong[i] = scoreboardAddColumnText("long" + i);
		showIn(level.sbLong[i], false, false, false);
	}

	// Longer than the 1024 characters the engine can print at once
	level.sb["value"].align = repeat("wrong", 400);
	contextMenuReset();
	item = contextMenuAddItem("player", "lost/item");
	item.text = "Without its parent";
	scoreboardSetContextMenu("player");
}

getEdgeValue(slot)
{
	switch(slot)
	{
		case 0:		return "^19.0";
		case 1:		return "^310.5";
		case 2:		return "nan";
		case 3:		return "inf";
		case 4:		return 8;
		case 5:		return "^2-1.5";
		case 6:		return "abc";
		case 7:		return "12";
		case 20:	return 10;
	}
	return "";
}

setLongValues(value)
{
	players = getentarray("player", "classname");
	for(i = 0; i < players.size; i++)
	{
		for(j = 0; j < level.sbLong.size; j++)
			players[i] scoreboardSetColumnValue(level.sbLong[j], value);
	}
}

repeat(text, count)
{
	result = "";
	for(i = 0; i < count; i++)
		result += text;
	return result;
}

// Random text of 7923 characters: a string of the script can have at most 8191 (the game crashes when it prints the error of a longer one).
// Every ":" has 3 characters in the data, so the client gets 9363. It is made from pieces, every addition makes a new string.
getLongText()
{
	text = "";
	for(i = 0; i < 18; i++)
	{
		piece = "";
		for(j = 0; j < 40; j++)
			piece += "" + (1000 + randomInt(9000)) + (10000 + randomInt(60000)) + ": ";
		text += piece;
	}
	return text + "END";
}

// An admin that is still logged in after map_restart(true): the open submenu must not blink until the state is set again
keepAdmin()
{
	self endon("disconnect");
	game["test_admin"] = undefined;
	wait 0.3;
	self contextMenuSetState("player", "admin", "enabled");
	wait 1;
	self contextMenuSetState("player", "admin", undefined);
}

// The fields can be changed at any time. The wrong ones are printed once, the rest is used.
changeFields()
{
	level.sb["ping"].showTab = false;
	level.sb["kills"].heading = "Frags";
	level.sb["kills"].width = 50;
	level.sb["secret"].autohide = false;
	level.sb["score"].colour = 1;
	level.sb["deaths"].align = "middle";
	level.sb["deaths"].width = "wide";
	level.sb["mark"].playerColor = true;		// removed from CoD2x

	// Mistakes in the options of a value: the icon is there without them
	row = scoreboardAddRow("allies");
	scoreboardSetRowValue(row, level.sb["name"], "Wrong", (1, 0, 0), "mates", 0.5);
	scoreboardSetRowValue(row, level.sb["medal"], "killiconmelee", "red", undefined, 3);
	scoreboardSetRowValue(row, level.sb["status"], "hud_status_dead", undefined, undefined, 0.1);
}

// TAB: a short scoreboard. Menu: everything but the ping. End of the map: wide, the ping is there and the medals are not.
changeTargets()
{
	level.sb["hits"].showTab = false;
	level.sb["grenades"].showTab = false;
	level.sb["ping"].showMenu = false;
	level.sb["medal"].showIntermission = false;
	level.sb["secret"].showMenu = true;			// still hidden by autohide, it is empty for you

	footer = scoreboardSetFooter("score", getScoreRules());		// the same structure as before
	footer.showTab = false;
	footer.showIntermission = false;
	footer = scoreboardSetFooter("rules", "Not at the end of the map.");
	footer.showIntermission = false;
	footer.colour = 1;							// wrong
	showIn(scoreboardSetFooter("nowhere", "Nowhere."), false, false, false);

	scoreboardSetWidth(360);
	scoreboardSetWidth(500, "intermission");
}

// a / x = allies / axis win, b = the bomb exploded, d = defused, DR = draw, TA / TO = time-out of allies / axis
addRounds(text)
{
	rounds = strTok(text, " ");
	for(i = 0; i < rounds.size; i++)
	{
		if(rounds[i] == "TA")
			scoreboardAddProgress("timeout", "allies", "scoreboard_timeout");
		else if(rounds[i] == "TO")
			scoreboardAddProgress("timeout", "axis", "scoreboard_timeout");
		else if(rounds[i] == "DR")
			scoreboardAddProgress("win", "draw");
		else
		{
			team = "allies";
			if(getSubStr(rounds[i], 0, 1) == "x")
				team = "axis";
			how = getSubStr(rounds[i], 1, 2);
			if(how == "b")
				scoreboardAddProgress("win", team, "scoreboard_bomb");
			else if(how == "d")
				scoreboardAddProgress("win", team, "scoreboard_defuse");
			else
				scoreboardAddProgress("win", team);
		}
	}
}

// Team, name and match login of a bot, then the base spawns it
onAfterConnectedTable()
{
	self endon("disconnect");

	wait 0.05;	// pers["isBot"] is set after addtestclient returns

	if(isTestBot(self))
	{
		if(!isDefined(self.pers["slot"]))
			self.pers["slot"] = getFreeSlot();
		slot = self.pers["slot"];
		self test_playerSetUserinfo("name", getBotName(slot));		// used from the next restart of the scripts
		if(slot < 4 || (slot > 8 && slot % 2))
			self.pers["team"] = "allies";
		else
			self.pers["team"] = "axis";
		if(level.table == "four")
			self.pers["team"] = "allies";
		if(slot < 4)
			self test_playerSetUserinfo("match_login", "tc-a" + (slot + 2));
		else if(slot < 9)
			self test_playerSetUserinfo("match_login", "tc-b" + (slot - 3));
		self thread keepRow();
	}

	self maps\mp\gametypes\_test::onAfterConnected();
}

// The numbers of the row
onRowSpawned()
{
	slot = 20;
	if(isTestBot(self))
		slot = self.pers["slot"];
	else
	{
		self giveWeapon("kar98k_mp");
		self setSpawnWeapon("kar98k_mp");
	}

	stats = [];
	stats["kills"] = (slot * 7 + 3) % 19;
	stats["deaths"] = (slot * 5 + 2) % 14;
	stats["assists"] = slot % 5;
	stats["plants"] = slot % 4;
	stats["defuses"] = slot % 3;
	stats["grenades"] = 1 + slot % 4;
	stats["hits"] = stats["kills"] * 0.9;
	stats["weapon"] = "K98";
	stats["score"] = stats["kills"] + stats["assists"];
	stats["nick"] = "nick" + slot;
	stats["note"] = "a/b " + slot;		// "/" has a meaning in the data
	stats["value"] = getEdgeValue(slot);
	self.score = stats["score"];
	self.deaths = stats["deaths"];

	// The position in the team of the match 5v5
	if(slot == 20)
		self setPlayerColor(getTestColor(0));
	else if(slot < 4)
		self setPlayerColor(getTestColor(slot + 1));
	else if(slot < 9)
		self setPlayerColor(getTestColor(slot - 4));

	// The first bot has a medal, one enemy a mark and one an icon only for his team
	if(slot == 0)
		stats["medal"] = "killiconheadshot";
	if(slot == 5)
		stats["medal"] = "^1killiconmelee";
	if(slot == 6)
		stats["mark"] = "^4scoreboard_bomb";
	if(slot == 7)
		stats["secret"] = "scoreboard_defuse";
	if(level.table == "cell" && slot == 1)		// also one of your mates
		stats["mark"] = "^1killiconmelee";
	if((level.table == "cell" || level.table == "rows") && (slot == 1 || slot == 5))
		stats["bonus"] = 100 + slot;
	self.stats = stats;

	if(level.table == "match" || level.table == "four" || level.table == "fournone")
	{
		self.stats["mark"] = "^4scoreboard_bomb";
		if(level.table != "match")
			self teamsSetTeam(level.teamNames[slot % 4]);		// you (20) are red
		else if(slot == 7 || slot == 8)
		{
			self.sessionteam = "spectator";
			if(slot == 8)
				self teamsSetTeam("streamer");
		}
		return;
	}

	if(level.table == "zpam" || level.table == "names")
		self setZpamStats(slot % 10);
	else if(slot == 2 || slot == 7)
		self.statusicon = "hud_status_dead";
}

// self = you, spawned, the bots stand in front of you
onTableReady()
{
	self endon("disconnect");

	self thread logClicks();
	if(isDefined(game["test_admin"]) && level.table == "sd")
		self thread keepAdmin();
	self setClientCvar("cg_objectiveText", "Destroy one of the two objectives or eliminate the enemy team, this text is longer than one line of the scoreboard.");
	if(level.table == "short")		// the names of the bound keys, a new line and a written one
		self setClientCvar("cg_objectiveText", "Press ^3[{+activate}]^7 to ready up.\nHold ^3[{+melee_breath}]^7 to aim.\\nThird line");
	if(level.table == "edge")		// 400 bytes, the value is cut at 255: a half of a letter must not be left
		self scoreboardSetColumnValue(level.sbLong[0], repeat("ř", 200));
	if(level.table == "zpam")
	{
		self setClientCvar("cg_objectiveText", "");
		setZpamState("readyup");
	}
	wait 1.5;
	testLog("SCENE " + level.table + " READY");

	for(;;)
	{
		id = waitCase();
		if(getSubStr(id, 0, 3) == "as_")
		{
			self setViewer(getSubStr(id, 3, id.size));
			wait 1.5;
			testLog("SCENE " + id + " READY");
			continue;
		}
		switch(id)
		{
			case "fields":
				changeFields();
				break;

			case "targets":
				changeTargets();
				break;

			case "cell_tab":
				level.sb["mark"].showTab = false;
				break;

			case "cell_all":
				level.sb["mark"].showTab = true;
				break;

			case "cell_hide":
				level.sb["mark"].autohide = true;
				level.sb["color"].autohide = true;
				level.sbArrow = undefined;
				break;

			case "cell_empty":
				bots = getBots();
				for(i = 0; i < bots.size; i++)
					bots[i].stats["mark"] = undefined;
				break;

			case "cell_wrong":
				addWrongCells();
				break;

			case "rows_wrong":
				self setWrongRows();
				break;

			case "kick":
				kickSlot(1);
				break;

			case "leave":
				kickSlot(2);
				break;

			case "zpam_live":
				setZpamState("live");
				break;

			case "zpam_menu":
				self openMenu("test_scoreboard_zpam");
				break;

			case "zpam_left":
				kickSlot(1);
				kickSlot(5);
				break;

			case "zpam_end":
				showZpamBest();
				setZpamState("end");
				break;

			case "enemy":
				self.sessionteam = "axis";
				break;

			case "menu":
				self openMenu("test_scoreboard_menu");
				break;

			case "submenu":
				self openMenu("test_scoreboard_submenu");
				break;

			case "admin":
				self contextMenuSetState("player", "admin", "enabled");
				game["test_admin"] = true;
				break;

			case "huge":
				setLongValues(repeat("%", 255));		// 3 characters for each one in the data
				break;

			case "small":
				setLongValues(undefined);
				bots = getBots();
				for(i = 0; i < bots.size; i++)
				{
					if(bots[i].pers["slot"] == 0)
						bots[i].stats["value"] = 77;
				}
				break;

			case "teams":
				for(i = 0; i < 64; i++)
				{
					team = teamsAdd("team" + i);
					team.heading = "Team number " + i;
					team.color = (0, 1, 0);
				}
				self teamsSetTeam("team63");
				break;

			case "alliance":
				setAlliance();
				break;

			case "nonemates":
				teamsGet("none").solo = false;
				teamsGet("none").group = "b";
				break;

			case "leader":
				teamsGet("green").score = 9;
				break;

			case "remove":
				teamsRemove("yellow");
				break;

			case "objective":		// a word that is too long and more than the 8 lines that are drawn
				self setClientCvar("cg_objectiveText", repeat("W", 80) + repeat(" Destroy one of the two objectives", 24));
				break;

			case "overflow":
				text =" - ^1Karel^7, Lojza, Franta, Pepik, blueMoon, zlatyBazant, Havran";
				row = scoreboardAddRow("missing");
				scoreboardSetRowValue(row, level.sb["name"], "A eSuba" + text);
				row = scoreboardAddRow("missing");
				scoreboardSetRowValue(row, level.sb["name"], "B eSuba" + text);
				scoreboardSetRowValue(row, level.sb["grenades"], 1);	// "-" for the players
				row = scoreboardAddRow("missing");
				scoreboardSetRowValue(row, level.sb["name"], "C eSuba" + text + text);
				break;

			case "fonts_big":
				setFonts(0.33, 0.315, 0.465, 0.3);
				level.sb["score"].fontSize = 0.44;		// the largest one makes the rows higher
				level.sb["status"].fontSize = 0.3;		// wrong: an icon
				level.sb["deaths"].fontSize = 7;		// wrong
				break;

			case "fonts_small":
				level.sb["score"].fontSize = undefined;
				setFonts(0.165, 0.15, 0.22, 0.15);
				break;

			case "fonts_default":
				setFonts(0.22, 0.21, 0.31, 0.2);
				break;

			case "snap_one":
				scoreboardSaveSnapshot("map1", "Toujane ^313:7");
				break;

			case "snap_two":
				scoreboardSaveSnapshot("map2", &"CGAME_SB_SCORE");	// translated by the client: Score
				break;

			case "snap_again":						// the same name: replaces the first one
				scoreboardSaveSnapshot("map1", "Toujane again");
				break;

			case "snap_many":
				for(i = 1; i <= 12; i++)
					scoreboardSaveSnapshot("many" + i, "Long name of a map " + i);
				break;

			case "snap_remove":
				scoreboardRemoveSnapshots();
				break;

			case "footer_off":
				scoreboardSetFooter("score", undefined);
				break;

			case "footer_on":
				scoreboardSetFooter("score", getScoreRules());
				break;

			case "long":
				scoreboardSetFooter("score", undefined);
				scoreboardSetFooter("rules", undefined);
				scoreboardSetFooter("click", undefined);
				scoreboardSetFooter("tab", undefined);
				scoreboardSetFooter("long", getLongText());
				break;

			case "nopraise":
				bots = getBots();
				for(i = 0; i < bots.size; i++)
				{
					if(bots[i].pers["slot"] == 0)
						self contextMenuSetState("player", "praise", "disabled", bots[i]);
				}
				break;

			case "end":
				players = getentarray("player", "classname");
				for(i = 0; i < players.size; i++)
				{
					players[i].sessionstate = "intermission";
					players[i].statusicon = "";
				}
				break;

			default:
				setCvar("scr_test_table", id);
				level.table = id;
				bots = getBots();
				for(i = 0; i < bots.size; i++)
					bots[i] test_playerSetUserinfo("name", getBotName(bots[i].pers["slot"]));	// used after the restart
				map_restart(true);
				return;
		}
		wait 1.5;
		testLog("SCENE " + id + " READY");
	}
}
