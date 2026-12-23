# Turkish translation of CoD2 multiplayer - glossary

Source of the CoD2x text language `turkish` (loc_textLanguage turkish). The files in `localizedstrings/` are UTF-8 and have
only `REFERENCE` + `LANG_TURKISH` lines; `build_language_iwd.py` merges them into the CoD2x language IWD.
Check with `python language/check_translation.py --translation <repo>/src/translations/turkish --language turkish ...`.

## Style
- Informal address (sen), like most Turkish games: "Tuşa bas", "Takım seç". Imperatives in the singular form.
- Menu labels short, capitalized like the English (`Enable Console` -> `Konsolu Etkinleştir`); ALL CAPS stays ALL CAPS
  with correct Turkish casing: i -> İ, ı -> I (`OYUNCU`, `İSİM`, `SKOR`).
- Keep every code exactly: `&&1` (argument), `^1`..`^7` (color), `%s` `%i`, `[{+attack}]` (key binding), `\n`,
  `@REFERENCE` (another string). The order of `&&1` / `&&2` may change if the sentence needs it.
- Arguments: Turkish suffixes follow vowel harmony and can not be attached to `&&1` (unknown word). Reword so the argument
  stands alone: `&&1 killed you` -> `Seni öldüren: &&1`, `Kicked &&1` -> `Atıldı: &&1`, numbers before a noun need no
  suffix (`&&1 saniye`).
- Characters: Turkish letters (ç ğ ı İ ö ş ü, capitals too) are fine (cp1254). No typographic quotes, dashes
  or ellipsis characters - use `"` only escaped as `\"`, `-` and `...`.
- Names stay: Call of Duty, CoD2x, PunkBuster, Activision, map names (Toujane, Carentan, ...), weapon model names
  (M1 Garand, Kar98k, MP44, PPSh, ...), key names on the keyboard (Shift, Ctrl, Alt, Enter, Tab; Space -> Boşluk).

## Terms
| English | Turkish |
| --- | --- |
| Deathmatch / Team Deathmatch | Deathmatch / Team Deathmatch |
| Search and Destroy / Capture the Flag | Search and Destroy / Capture the Flag |
| Headquarters | Headquarters (karargah in sentences) |
| Behind Enemy Lines | Düşman Hatları Gerisinde |
| Retrieval | Geri Alma |
| Allies / Axis | Müttefikler / Mihver |
| American / British / Russian / German | Amerikan / İngiliz / Sovyet (Rus) / Alman |
| Spectator / Spectate | İzleyici / İzle |
| Auto-Assign | Otomatik |
| Killcam | ÖLÜM KAMERASI |
| Kill / Death / Score / Ping | Leş (öldürme) / Ölüm / Skor / Ping |
| Round / Map / Server / Game type | Raunt / Harita / Sunucu / Oyun Modu |
| Player / Team / Squad | Oyuncu / Takım / Tim |
| Objective / Bomb / Plant / Defuse | Hedef / Bomba / Kurmak / İmha etmek (etkisiz hale getirmek) |
| Weapon / Rifle / Bolt-action rifle | Silah / Tüfek / Sürgülü tüfek |
| Semi-automatic rifle / Sniper rifle | Yarı otomatik tüfek / Keskin nişancı tüfeği |
| Submachine gun / Machine gun / Pistol / Shotgun | Hafif makineli tüfek / Makineli tüfek / Tabanca / Pompalı tüfek |
| Grenade / Smoke grenade | El bombası / Sis bombası |
| Reload / Melee / Aim down the sight | Şarjör değiştir / Yakın dövüş / Nişan al |
| Stand / Crouch / Prone / Lean | Ayakta / Çömel / Yere yat / Eğil |
| Health / Ammo | Sağlık / Cephane |
| Options / Controls / Graphics / Sound | Seçenekler / Kontroller / Grafik / Ses |
| Join Game / Start New Server | Oyuna Katıl / Yeni Sunucu Başlat |
| Apply / Cancel / Back / Quit / Yes / No | Uygula / İptal / Geri / Çıkış / Evet / Hayır |
| Vote / Kick / Map Restart | Oylama / At (sunucudan) / Haritayı Yeniden Başlat |
| Mod / Profile / Password | Mod / Profil / Şifre |
| Friendly fire | Dost ateşi |
| Respawn | Yeniden doğma |
| Attack / Use (buttons) | Ateş / Kullan |
| Loading / Connecting | Yükleniyor / Bağlanıyor |
