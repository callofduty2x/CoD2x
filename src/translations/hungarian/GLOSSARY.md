# Hungarian translation of CoD2 multiplayer - glossary

Source of the CoD2x text language `hungarian` (loc_textLanguage hungarian). The files in `localizedstrings/` are UTF-8 and have
only `REFERENCE` + `LANG_HUNGARIAN` lines; `build_language_iwd.py` merges them into the CoD2x language IWD.
Check with `python language/check_translation.py --translation <repo>/src/translations/hungarian --language hungarian ...`.

## Style
- Informal address (tegezés), like most Hungarian games: "Nyomd meg", "Válassz csapatot".
- Menu labels short, capitalized like the English (`Enable Console` -> `Konzol engedélyezése`); ALL CAPS stays ALL CAPS.
- Keep every code exactly: `&&1` (argument), `^1`..`^7` (color), `%s` `%i`, `[{+attack}]` (key binding), `\n`,
  `@REFERENCE` (another string). The order of `&&1` / `&&2` may change if the sentence needs it.
- Characters: Hungarian letters (á é í ó ö ő ú ü ű, capitals too) are fine (cp1250). No typographic quotes, dashes
  or ellipsis characters - use `"` only escaped as `\"`, `-` and `...`.
- Names stay: Call of Duty, CoD2x, PunkBuster, Activision, map names (Toujane, Carentan, ...), key names on the
  keyboard (Shift, Ctrl, Alt, Enter, Tab, Space -> Szóköz is fine).

## Terms
| English | Hungarian |
| --- | --- |
| Deathmatch / Team Deathmatch | Deathmatch / Team Deathmatch |
| Search and Destroy / Capture the Flag | Search and Destroy / Capture the Flag |
| Headquarters | Headquarters (főhadiszállás in sentences) |
| Behind Enemy Lines | Ellenséges vonalak mögött |
| Retrieval | Visszaszerzés |
| Allies / Axis | Szövetségesek / Tengelyhatalmak |
| American / British / Russian / German | Amerikai / Brit / Szovjet (orosz) / Német |
| Spectator / Spectate | Néző / Nézés |
| Auto-Assign | Automatikus |
| Killcam | Killcam (halálkamera when explained) |
| Kill / Death / Score / Ping | Ölés / Halál / Pontszám / Ping |
| Round / Map / Server / Game type | Kör / Pálya / Szerver / Játékmód |
| Player / Team / Squad | Játékos / Csapat / Osztag |
| Objective / Bomb / Plant / Defuse | Célpont / Bomba / Élesítés / Hatástalanítás |
| Weapon / Rifle / Bolt-action rifle | Fegyver / Puska / Ismétlőpuska |
| Semi-automatic rifle / Sniper rifle | Félautomata puska / Mesterlövészpuska |
| Submachine gun / Machine gun / Pistol / Shotgun | Géppisztoly / Géppuska / Pisztoly / Sörétes puska |
| Grenade / Smoke grenade | Gránát / Füstgránát |
| Reload / Melee / Aim down the sight | Újratöltés / Közelharc / Célzás |
| Stand / Crouch / Prone / Lean | Állás / Guggolás / Hasalás / Kihajolás |
| Health / Ammo | Életerő / Lőszer |
| Options / Controls / Graphics / Sound | Beállítások / Irányítás / Grafika / Hang |
| Join Game / Start New Server | Csatlakozás / Új szerver indítása |
| Apply / Cancel / Back / Quit / Yes / No | Alkalmaz / Mégse / Vissza / Kilépés / Igen / Nem |
| Vote / Kick / Map Restart | Szavazás / Kirúgás / Pálya újraindítása |
| Mod / Profile / Password | Mod / Profil / Jelszó |
| Friendly fire | Csapattárs-sebzés |
| Respawn | Újraéledés |
