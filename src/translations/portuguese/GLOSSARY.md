# Brazilian Portuguese translation of CoD2 multiplayer - glossary

Source of the CoD2x text language `portuguese` (loc_textLanguage portuguese), Brazilian Portuguese (pt-BR). The files in
`localizedstrings/` are UTF-8 and have only `REFERENCE` + `LANG_PORTUGUESE` lines; `build_language_iwd.py` merges them
into the CoD2x language IWD.
Check with `python language/check_translation.py --translation <repo>/src/translations/portuguese --language portuguese ...`.

## Style
- Informal address with "você", like most Brazilian games: "Pressione", "Escolha um time", "Você foi morto".
  Imperative in the "você" form (Pressione, Selecione, Digite, Aguarde), never "tu".
- Menu labels short (fixed-width columns), capitalized like the English: first word capitalized, the rest lowercase
  (`Enable Console` -> `Ativar console`); ALL CAPS stays ALL CAPS. Trailing colons and spaces as in English.
- Keep every code exactly: `&&1` (argument), `^1`..`^7` (color), `%s` `%i`, `[{+attack}]` (key binding), `\n`,
  `@REFERENCE` (another string). The order of `&&1` / `&&2` may change if the sentence needs it. An argument can be
  a player, team or weapon name, so avoid articles/gender that only fit one word ("&&1 venceu", "Time vencedor: &&1").
- Sentences split over several references must still read correctly when joined.
- Characters: Windows-1252 only (á à â ã ç é ê í ó ô õ ú ü and capitals). No typographic quotes, dashes or ellipsis
  characters - use `"` only escaped as `\"`, `-` and `...`.
- Names stay: Call of Duty, CoD2x, PunkBuster, Activision, map names (Toujane, Carentan, ...), weapon model names
  (M1 Garand, Kar98k, Thompson, MP44, PPSh, ...), key names printed on the keyboard (Shift, Ctrl, Alt, Enter, Tab,
  Home, End ...). Generic key words are translated (Space -> Espaço, Arrow -> Seta, Mouse button -> Botão do mouse).
- Gamer terms common in Brazil stay or use the usual Brazilian form: Killcam, ping, mod, clã, servidor, host.

## Terms
| English | Brazilian Portuguese |
| --- | --- |
| Deathmatch | Mata-mata |
| Team Deathmatch | Mata-mata em equipe |
| Search and Destroy | Buscar e destruir |
| Capture the Flag | Capture a bandeira |
| Headquarters | Quartel-general (QG) |
| Behind Enemy Lines | Atrás das linhas inimigas |
| Retrieval | Recuperação |
| Squad Warfare | Guerra de esquadrões |
| Allies / Axis | Aliados / Eixo |
| American / British / Russian / German | Americano / Britânico / Russo / Alemão |
| Team / Squad | Time (equipe in game-mode names) / Esquadrão |
| Spectator / Spectate | Espectador / Assistir |
| Auto-Assign | Automático |
| Killcam | Killcam |
| Kill / Death / Score / Ping | Abate / Morte / Pontos / Ping |
| Round / Map / Server / Game type | Rodada / Mapa / Servidor / Modo de jogo |
| Match / Time limit / Score limit | Partida / Limite de tempo / Limite de pontos |
| Player / Opponent / Enemy | Jogador / Oponente / Inimigo |
| Objective / Bomb / Plant / Defuse | Objetivo / Bomba / Plantar / Desarmar |
| Flag / Radio | Bandeira / Rádio |
| Weapon / Rifle / Bolt-action rifle | Arma / Fuzil / Fuzil de ferrolho |
| Semi-automatic rifle / Sniper rifle | Fuzil semiautomático / Fuzil de precisão |
| Submachine gun / Machine gun / Pistol / Shotgun | Submetralhadora / Metralhadora / Pistola / Escopeta |
| Grenade / Smoke grenade | Granada / Granada de fumaça |
| Ammo / Health | Munição / Saúde |
| Fire / Reload / Melee / Aim down the sight | Atirar / Recarregar / Corpo a corpo / Mirar |
| Stand / Crouch / Prone / Lean | Em pé / Agachar / Deitar / Inclinar |
| Sprint / Jump / Use | Correr / Pular / Usar |
| Options / Controls / Graphics / Sound | Opções / Controles / Gráficos / Som |
| Join Game / Start New Server | Entrar no jogo / Criar servidor |
| Apply / Cancel / Back / Quit / Yes / No | Aplicar / Cancelar / Voltar / Sair / Sim / Não |
| Vote / Kick / Map Restart | Votação / Expulsar / Reiniciar mapa |
| Mod / Profile / Password / Name | Mod / Perfil / Senha / Nome |
| Friendly fire | Fogo amigo |
| Respawn | Renascer |
| Enable / Disable / On / Off | Ativar / Desativar / Ligado / Desligado |
| Mouse sensitivity / Invert mouse | Sensibilidade do mouse / Inverter mouse |
| Resolution / Brightness / Texture | Resolução / Brilho / Textura |
| Download / Connect / Disconnect | Download / Conectar / Desconectar |
| Favorites / Refresh / Filter | Favoritos / Atualizar / Filtro |
| Loading / Waiting | Carregando / Aguardando |
