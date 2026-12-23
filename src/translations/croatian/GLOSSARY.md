# Croatian translation of CoD2 multiplayer - glossary

Source of the CoD2x text language `croatian` (loc_textLanguage croatian). The files in `localizedstrings/` are UTF-8 and have
only `REFERENCE` + `LANG_CROATIAN` lines; `build_language_iwd.py` merges them into the CoD2x language IWD.
Check with `python language/check_translation.py --translation <repo>/src/translations/croatian --language croatian ...`.

The language is also offered to Bosnian and Serbian (Latin) players, so where a neutral word exists it is preferred over
a strongly regional one (`Opcije` instead of `Postavke`/`Podešavanja`, `Municija` instead of `Streljivo`, `Server` instead
of `Poslužitelj`, `Nazad` instead of `Natrag`). Otherwise standard Croatian (ijekavica) is used.

## Style
- Informal address (ti), like most games: "Pritisni", "Odaberi tim", "Ubio si".
- Masculine forms where the gender of the player is unknown ("Ubijen si", "Spreman si").
- Inserted arguments (`&&1` = player, team, weapon or number) never need a case ending: reword with a colon or put the
  argument in the nominative position ("Ubio te: &&1", "Igrač &&1 je ...", "Pobjednik: &&1").
- Menu labels short, capitalized like the English, but only the first word upper case (Croatian style:
  `Enable Console` -> `Uključi konzolu`); ALL CAPS stays ALL CAPS. Trailing colons and spaces kept.
- Keep every code exactly: `&&1` (argument), `^1`..`^7` (color), `%s` `%i`, `[{+attack}]` (key binding), `\n`,
  `\"`, `@REFERENCE` (another string). The order of `&&1` / `&&2` may change if the sentence needs it.
- Characters: Croatian letters (č ć đ š ž, capitals too) are fine (cp1250). No typographic quotes, dashes or ellipsis
  characters - use `"` only escaped as `\"`, `-` and `...`.
- Names stay: Call of Duty, CoD2x, PunkBuster, Activision, Infinity Ward, map names (Toujane, Carentan, ...), weapon
  model names (Kar98k, M1 Garand, Thompson, ...), key names printed on the keyboard (Shift, Ctrl, Alt, Enter, Tab).

## Terms
| English | Croatian |
| --- | --- |
| Deathmatch / Team Deathmatch | Deathmatch / Team Deathmatch |
| Search and Destroy / Capture the Flag | Search and Destroy / Capture the Flag |
| Headquarters | Headquarters (stožer in sentences) |
| Behind Enemy Lines | Iza neprijateljskih linija |
| Retrieval | Povrat dokumenata (short: Povrat) |
| Allies / Axis | Saveznici / Sile Osovine (short: Osovina) |
| American / British / Russian / German | Američki / Britanski / Sovjetski (ruski) / Njemački |
| Spectator / Spectate | Promatrač / Promatranje |
| Auto-Assign | Automatski |
| Killcam | Killcam (kamera smrti when explained) |
| Kills / Deaths / Score / Ping | Ubojstva / Smrti / Bodovi / Ping |
| Round / Map / Server / Game type | Runda / Mapa / Server / Način igre |
| Player / Team / Squad | Igrač / Tim / Odred |
| Objective / Bomb / Plant / Defuse | Cilj / Bomba / Postaviti / Deaktivirati |
| Weapon / Rifle / Bolt-action rifle | Oružje / Puška / Repetirka |
| Semi-automatic rifle / Sniper rifle | Poluautomatska puška / Snajperska puška |
| Submachine gun / Machine gun / LMG | Strojnica / Mitraljez / Puškomitraljez |
| Pistol / Shotgun | Pištolj / Sačmarica |
| Grenade / Frag / Smoke grenade | Granata / Rasprskavajuća granata / Dimna granata |
| Rifleman / Sniper / Support gunner / Engineer / Medic | Strijelac / Snajperist / Mitraljezac / Inženjerac / Bolničar |
| Scoped (weapon) | (weapon) s optikom |
| Fire / Attack | Pucanje / Napad |
| Reload / Melee / Aim down the sight | Punjenje / Udarac / Nišanjenje |
| Stand / Crouch / Prone / Lean | Stajanje / Čučanj / Ležanje / Naginjanje |
| Health / Ammo | Zdravlje / Municija |
| Options / Controls / Graphics / Sound | Opcije / Kontrole / Grafika / Zvuk |
| Join Game / Start New Server | Pridruži se igri / Pokreni novi server |
| Apply / Cancel / Back / Quit / Yes / No | Primijeni / Odustani / Nazad / Izlaz / Da / Ne |
| OK | OK |
| Save / Load / Delete | Spremi / Učitaj / Obriši |
| Enable / Disable / On / Off | Uključi / Isključi / Uključeno / Isključeno |
| Default | Zadano |
| Vote / Kick / Map Restart | Glasanje / Izbaci / Ponovno pokretanje mape |
| Mod / Profile / Password | Mod / Profil / Lozinka |
| Download / Connect / Disconnect | Preuzimanje / Spoji se / Prekini vezu |
| Friendly fire | Prijateljska vatra |
| Respawn | Ponovno pojavljivanje |
| Clan / Leader / Member | Klan / Vođa / Član |
| Key binding / Unbound | Tipka / Nije dodijeljeno |
| Sensitivity / Brightness / Resolution / Volume | Osjetljivost / Svjetlina / Rezolucija / Glasnoća |
