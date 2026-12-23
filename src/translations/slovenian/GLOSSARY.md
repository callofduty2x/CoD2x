# Slovenian translation of CoD2 multiplayer - glossary

Source of the CoD2x text language `slovenian` (loc_textLanguage slovenian). The files in `localizedstrings/` are UTF-8 and have
only `REFERENCE` + `LANG_SLOVENIAN` lines; `build_language_iwd.py` merges them into the CoD2x language IWD.
Check with `python language/check_translation.py --translation <repo>/src/translations/slovenian --language slovenian ...`.

## Style
- Informal address (tikanje), like most Slovenian games: "Pritisni", "Izberi ekipo". Imperative 2nd person singular.
- Menu labels short, capitalized like the English, but only the first word capitalized as usual in Slovenian
  (`Enable Console` -> `Omogoči konzolo`); ALL CAPS stays ALL CAPS. Trailing colons and spaces as in the English.
- Keep every code exactly: `&&1` (argument), `^1`..`^7` (color), `%s` `%i`, `[{+attack}]` (key binding), `\n`,
  `@REFERENCE` (another string). The order of `&&1` / `&&2` may change if the sentence needs it.
- An inserted name or number (`&&1`) never needs a case ending: use the "Label: &&1" form when the sentence
  would decline it (`You killed &&1` -> `Ubil si: &&1`, `Killed by &&1` -> `Ubil te je: &&1`).
- Past tense of the player is masculine (`Ubil si`, `Bil si ubit`), like other Slovenian games.
- Characters: Slovenian letters (č š ž, capitals too) are fine (cp1250); do not use ć/đ except in names. No
  typographic quotes, dashes or ellipsis characters - use `"` only escaped as `\"`, `-` and `...`.
- Names stay: Call of Duty, CoD2x, PunkBuster, Activision, map names (Toujane, Carentan, ...), weapon model names
  (Kar98k, Thompson, MP40, ...), key names on the keyboard (Shift, Ctrl, Alt, Enter, Tab; Space -> Preslednica).

## Terms
| English | Slovenian |
| --- | --- |
| Deathmatch / Team Deathmatch | Deathmatch / Team Deathmatch |
| Search and Destroy / Capture the Flag | Search and Destroy / Capture the Flag |
| Headquarters | Headquarters (štab in sentences) |
| Behind Enemy Lines | Za sovražnimi linijami |
| Retrieval | Pridobitev |
| Allies / Axis | Zavezniki / Sile osi |
| American / British / Russian / German | Ameriški / Britanski / Ruski / Nemški (Američani / Britanci / Rusi / Nemci) |
| Spectator / Spectate | Gledalec / Opazuj |
| Auto-Assign | Samodejno |
| Killcam | Killcam (kamera smrti when explained) |
| Kill / Death / Score / Ping | Uboj / Smrt / Točke / Ping |
| Round / Map / Server / Game type | Runda / Mapa / Strežnik / Način igre |
| Player / Team / Teammate / Squad | Igralec / Ekipa / Soigralec / Odred |
| Objective / Bomb / Plant / Defuse | Cilj / Bomba / Postavi / Onesposobi |
| Explosives | Eksploziv |
| Weapon / Rifle / Bolt-action rifle | Orožje / Puška / Repetirka |
| Semi-automatic rifle / Sniper rifle | Polavtomatska puška / Ostrostrelna puška |
| Submachine gun / Machine gun / Pistol / Shotgun | Brzostrelka / Mitraljez / Pištola / Šibrenica |
| Grenade / Frag grenade / Smoke grenade | Granata / Razpršilna granata / Dimna granata |
| Scoped (rifle) | z daljnogledom (Kar98k z daljnogledom) |
| Binoculars | Daljnogled |
| Reload / Melee / Aim down the sight | Polnjenje / Udarec / Merjenje |
| Stand / Crouch / Prone / Lean | Vstani / Počepni / Lezi / Nagib |
| Attack / Use (key actions) | Napad / UPORABI |
| Health / Ammo | Zdravje / Strelivo |
| Options / Controls / Graphics / Sound | Nastavitve / Kontrole / Grafika / Zvok |
| Join Game / Start New Server | Pridruži se igri / Zaženi nov strežnik |
| Apply / Cancel / Back / Quit / Yes / No | Uveljavi / Prekliči / Nazaj / Izhod / Da / Ne |
| OK | OK |
| Vote / Kick / Map Restart | Glasovanje / Izključi / Ponovni zagon mape |
| Mod / Profile / Password | Mod / Profil / Geslo |
| Clan / Leader / Admin / Member | Klan / Vodja / Skrbnik / Član |
| Friendly fire | Streljanje na soigralce |
| Respawn / Spawn | Ponovni vstop / Vstop (v igro) |
| Download | Prenos |
| Connect / Disconnect | Poveži / Prekini povezavo |
| Settings / Default | Nastavitve / Privzeto |
| Enable / Disable / On / Off | Omogoči / Onemogoči / Vklop / Izklop |
