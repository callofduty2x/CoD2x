# Dutch translation of CoD2 multiplayer - glossary

Source of the CoD2x text language `dutch` (loc_textLanguage dutch). The files in `localizedstrings/` are UTF-8 and have
only `REFERENCE` + `LANG_DUTCH` lines; `build_language_iwd.py` merges them into the CoD2x language IWD.
Check with `python language/check_translation.py --translation <repo>/src/translations/dutch --language dutch ...`.

## Style
- Informal address (je/jij), like most Dutch games: "Druk op", "Kies een team".
- Natural gaming Dutch: English terms Dutch players use every day stay English (map, server, team, kill, killcam,
  score, ping, mod, respawn, friendly fire, spectator mode is "toeschouwer", game mode names stay English).
- Menu labels short, capitalized like the English (first word only, Dutch style: `Enable Console` -> `Console inschakelen`);
  ALL CAPS stays ALL CAPS; trailing colons and spaces as in English.
- Keep every code exactly: `&&1` (argument), `^1`..`^7` (color), `%s` `%i`, `[{+attack}]` (key binding), `\n`,
  `@REFERENCE` (another string). The order of `&&1` / `&&2` may change if the sentence needs it.
- Characters: cp1252 (é ë ï ö are fine). No typographic quotes, dashes or ellipsis characters - use `"` only escaped
  as `\"`, `-` and `...`.
- Names stay: Call of Duty, CoD2x, PunkBuster, Activision, map names (Toujane, Carentan, ...), weapon model names
  (Kar98k, M1 Garand, Thompson, ...), key names (Shift, Ctrl, Alt, Enter, Tab; Space -> Spatie).
- Key names in prompts written in caps stay caps: USE -> GEBRUIKEN, FIRE -> VUREN.
- References whose Dutch text equals the English are left out (shown in English).

## Terms
| English | Dutch |
| --- | --- |
| Deathmatch / Team Deathmatch | Deathmatch / Team Deathmatch |
| Search and Destroy / Capture the Flag | Search and Destroy / Capture the Flag |
| Headquarters / Behind Enemy Lines / Retrieval | Headquarters / Behind Enemy Lines / Retrieval |
| Allies / Axis | Geallieerden / Asmogendheden (short: As) |
| American / British / Russian / German | Amerikaans / Brits / Russisch / Duits (people: Amerikanen, Britten, Russen, Duitsers) |
| Spectator / Spectate | Toeschouwer / Toekijken |
| Auto-Assign | Automatisch |
| Killcam | Killcam |
| Kill / Kills / Death / Deaths / Score / Ping | Kill / Kills / Dood / Doden / Score / Ping |
| Round / Map / Server / Game type | Ronde / Map / Server / Spelmodus |
| Player / Team / Squad | Speler / Team / Squad |
| Objective / Bomb / Explosives / Plant / Defuse | Doel / Bom / Explosieven / Plaatsen / Onschadelijk maken |
| Weapon / Rifle / Bolt-action rifle | Wapen / Geweer / Grendelgeweer |
| Semi-automatic rifle / Sniper rifle | Semi-automatisch geweer / Sluipschuttersgeweer |
| Submachine gun / Machine gun / Pistol / Shotgun | Machinepistool / Machinegeweer / Pistool / Shotgun |
| Grenade / Frag grenade / Smoke grenade | Granaat / Scherfgranaat / Rookgranaat |
| Sniper (person) / Rifleman | Sluipschutter / Schutter |
| Reload / Melee / Aim down the sight | Herladen / Melee-aanval / Richten |
| Stand / Crouch / Prone / Lean / Sprint | Staan / Hurken / Liggen / Leunen / Sprinten |
| Health / Ammo | Gezondheid / Munitie |
| Options / Controls / Graphics / Sound / Settings | Opties / Besturing / Graphics / Geluid / Instellingen |
| Join Game / Start New Server | Spel joinen / Nieuwe server starten |
| Server browser / Refresh / Filter | Serverlijst / Vernieuwen / Filter |
| Apply / Cancel / Back / Quit / Yes / No / OK | Toepassen / Annuleren / Terug / Afsluiten / Ja / Nee / OK |
| Enable / Disable / On / Off | Inschakelen / Uitschakelen / Aan / Uit |
| Vote / Call vote / Kick / Map Restart | Stemmen / Stemming starten / Kicken / Map herstarten |
| Mod / Profile / Password | Mod / Profiel / Wachtwoord |
| Friendly fire / Teamkill | Friendly fire / Teamkill |
| Respawn / Spawn | Respawnen (noun: respawn) / Spawnen |
| Download | Downloaden |
| Key / Bind | Toets / Toewijzen |
| Mouse / Keyboard / Sensitivity | Muis / Toetsenbord / Gevoeligheid |
| Look / Move / Strafe | Kijken / Bewegen / Zijwaarts |
| Quick message / Chat / Voice chat | Snelbericht / Chat / Voicechat |
| Clan | Clan |
