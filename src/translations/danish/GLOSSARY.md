# Danish translation of CoD2 multiplayer - glossary

Source of the CoD2x text language `danish` (loc_textLanguage danish). The files in `localizedstrings/` are UTF-8 and have
only `REFERENCE` + `LANG_DANISH` lines; `build_language_iwd.py` merges them into the CoD2x language IWD.
Check with `python language/check_translation.py --translation <repo>/src/translations/danish --language danish ...`.

## Style
- Informal address (du), like Danish games: "Tryk på", "Vælg et hold".
- Menu labels short, capitalized like Danish (only the first word): `Enable Console` -> `Aktivér konsol`;
  ALL CAPS stays ALL CAPS. Trailing colons and spaces as in the English.
- Keep every code exactly: `&&1` (argument), `^1`..`^7` (color), `%s` `%i`, `[{+attack}]` (key binding), `\n`,
  `@REFERENCE` (another string). The order of `&&1` / `&&2` may change if the sentence needs it.
- Characters: Danish letters (æ ø å, capitals too) are fine (cp1252). No typographic quotes, dashes
  or ellipsis characters - use `"` only escaped as `\"`, `-` and `...`.
- Names stay: Call of Duty, CoD2x, PunkBuster, Activision, map names (Toujane, Carentan, ...), weapon model names
  (M1 Garand, Kar98k, PPSh, ...), key names (Shift, Ctrl, Alt, Enter, Tab; Space -> Mellemrum).
- English gaming terms Danish players use as-is stay English: Killcam, Ping, Mod, Deathmatch, Team Deathmatch,
  Capture the Flag, Headquarters, Search and Destroy, PunkBuster, FPS, Bot.
- Imperative for actions ("Gem", "Annullér", "Vælg"), infinitive-free short nouns for settings.

## Terms
| English | Danish |
| --- | --- |
| Deathmatch | Deathmatch |
| Team Deathmatch | Team Deathmatch |
| Search and Destroy | Search and Destroy |
| Capture the Flag | Capture the Flag |
| Headquarters | Headquarters (hovedkvarter in sentences) |
| Behind Enemy Lines | Behind Enemy Lines |
| Retrieval | Retrieval |
| Allies / Axis | Allierede / Akse(magterne) |
| American / British / Russian / German | Amerikanske / Britiske / Russiske / Tyske |
| Spectator / Spectate | Tilskuer / Se på |
| Auto-Assign | Automatisk |
| Killcam | Killcam |
| Kill / Death / Score / Ping | Drab / Død / Point / Ping |
| Kills / Deaths | Drab / Dødsfald |
| Round / Map / Server / Game type | Runde / Bane / Server / Spiltype |
| Player / Team / Squad | Spiller / Hold / Gruppe |
| Objective / Bomb / Plant / Defuse | Mål / Bombe / Plantér / Desarmér |
| Weapon / Rifle / Bolt-action rifle | Våben / Riffel / Repetergevær |
| Semi-automatic rifle / Sniper rifle | Halvautomatisk riffel / Snigskytteriffel |
| Submachine gun / Machine gun / Pistol / Shotgun | Maskinpistol / Maskingevær / Pistol / Haglgevær |
| Grenade / Smoke grenade | Granat / Røggranat |
| Reload / Melee / Aim down the sight | Genlad / Nærkamp / Sigt |
| Stand / Crouch / Prone / Lean | Stå / Duk (på hug, not "på huk" - Norwegian / Swedish) / Ligge ned / Læn |
| Health / Ammo | Liv / Ammunition |
| Options / Controls / Graphics / Sound | Indstillinger / Styring / Grafik / Lyd |
| Join Game / Start New Server | Deltag i spil / Start ny server |
| Apply / Cancel / Back / Quit / Yes / No | Anvend / Annullér / Tilbage / Afslut / Ja / Nej |
| Vote / Kick / Map Restart | Afstemning / Smid ud / Genstart bane |
| Mod / Profile / Password | Mod / Profil / Adgangskode |
| Friendly fire | Friendly fire (egenbeskydning when explained) |
| Respawn | Genopstå |
| Default | Standard |
| Enable / Disable / On / Off | Aktivér / Deaktivér / Til / Fra |
| Favorites / Refresh | Favoritter / Opdatér |
| Time limit / Score limit | Tidsgrænse / Pointgrænse |
