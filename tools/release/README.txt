Call of Duty 4: Modern Warfare Enhanced {VERSION} (commit {COMMIT})
Campaign co-op for two players. Source code and details: https://github.com/stxlvn/cod4_enhanced

{NOTE}EARLY ALPHA: tested with two game copies on one PC; a session between two real PCs has not been played yet.

=== Install (on both PCs) ===
1. Call of Duty 4: Modern Warfare 1.0 (Steam).
{INSTALL_EN}

=== Play ===
Start iw3sp_mod.exe on both PCs.
- Host: main menu, "Two-player online": From the checkpoint (the last co-op checkpoint, when your partner has the same one),
  Continue (your next mission), New campaign or Mission select. Then the lobby: Ready, and Start when both are ready.
- Partner: main menu, "Join a game": the games found on your network, or "Enter an address..." (UDP port 28960 must reach the
  host), then Ready.
- Console (~) does the same: coop_host <map>, coop_connect <host's IP>, coop_resume (host the last co-op checkpoint),
  coop_stop, coop_name <nickname>.
- Split screen (two players on one PC, still in development): main menu, "Split screen". The first device pressed plays the
  top half (a keyboard or a gamepad), the next one the bottom half: an XInput gamepad, a second keyboard (then a right click
  on his mouse), or the keyboard and mouse when player 1 is on a gamepad. Player 2's options: Options, IW3SP-MOD,
  "Split screen: player 2's gamepad".

=== Saves ===
Co-op checkpoints are the game's own, taken on both PCs at the same moment, only when it is safe for both players (enough
health and ammo, nobody under fire, nobody down). They are kept apart from your own saves, in
players\profiles\<your profile>\save\coop: a co-op session never overwrites a single-player save, and the main menu's
"Resume game" keeps loading your own game. "From the checkpoint" continues the last co-op checkpoint; both PCs load their own
copy, so both players need the same last checkpoint (the lobby says so otherwise). A death or a failed mission reloads the
checkpoint on both PCs; if the two games ever drift apart, both reload the last common checkpoint by themselves.
Alone (no co-op session) the game runs its own scripts, as without this mod.

=== What works ===
Lockstep co-op (both PCs run the level, only input goes over the network), co-op menus and lobby (back to the lobby when a
session ends), partner bodies with animations and jumps, nicknames over heads, last stand and revive, checkpoints and saves
for two, the next level for both. Reworked for two: F.N.G., Crew Expendable, The Coup, Blackout, Charlie Don't Surf, The Bog,
Hunted (cellar, Stinger, AC-130 zones), Death from Above (two AC-130 gunners), Shock and Awe (rides), All In (ropes),
Game Over (ride), the stealth missions, the dog takedown. The other scripted scenes still follow player 1.
Split screen as in MW2 Enhanced: each half its own HUD, player 2's aim assist, vibration on both gamepads, the Friendly fire
row. Options, IW3SP-MOD, Enhanced: borderless full screen, the HUD during subtitles, dxwrapper's brightness in a window,
anisotropic filtering, frame limit and counter.

=== Known issues ===
- Not yet played between two real PCs.
- Arcade mode is off in co-op (One Shot, One Kill needs the room).
- Ambient sounds follow player 1 on both PCs.
- Split screen: player 1 does not see player 2's muzzle flash. Two keyboards and mice were tested with simulated devices
  only; both players use the same key bindings.

=== Licence ===
GPL-3.0 (LICENSE), as IW3SP-MOD. Fonts: h1-mod's, SIL Open Font License (cod4coop\fonts\H1MOD-FONTS.txt).
dxwrapper by Elisha Riedlinger (https://github.com/elishacloud/dxwrapper), its own licence: cod4coop\dxwrapper\License.txt.
Call of Duty and Modern Warfare are trademarks of Activision; fan project, you need your own copy of the game.


Call of Duty 4: Modern Warfare Enhanced {VERSION} (коммит {COMMIT})
Совместное прохождение кампании на двоих. Исходники: https://github.com/stxlvn/cod4_enhanced

РАННЯЯ АЛЬФА: проверено на двух копиях игры на одном ПК; между двумя настоящими ПК ещё не играли.

=== Установка (на обоих ПК) ===
1. Call of Duty 4: Modern Warfare 1.0 (Steam).
{INSTALL_RU}

=== Игра ===
Запустить iw3sp_mod.exe на обоих ПК.
- Хост: главное меню, «Сетевая игра вдвоем»: «С контрольной точки» (последняя кооперативная точка, если у напарника та же),
  «Продолжить» (ваша следующая миссия), «Новая кампания» или «Выбор задания». Потом лобби: «Готов», и «Старт», когда готовы оба.
- Партнёр: главное меню, «Присоединиться к игре»: игры в вашей сети или «Ввести адрес вручную...» (до хоста должен доходить
  UDP-порт 28960), потом «Готов».
- В консоли (~) то же самое: coop_host <карта>, coop_connect <IP хоста>, coop_resume (хост с последней кооперативной точки),
  coop_stop, coop_name <ник>.
- Разделённый экран (двое на одном ПК, ещё в разработке): главное меню, «Разделение экрана». Первое нажатое устройство играет
  верхнюю половину (клавиатура или геймпад), следующее — нижнюю: геймпад XInput, вторая клавиатура (потом правая кнопка его
  мыши) или клавиатура и мышь, если первый игрок на геймпаде. Настройки второго игрока: «Настройки», «IW3SP-MOD»,
  «Разделённый экран: геймпад игрока 2».

=== Сохранения ===
Кооперативные контрольные точки — родные точки игры: они делаются на обоих ПК в один момент и только когда это безопасно для
обоих (хватает здоровья и патронов, никто не под огнём, никто не лежит раненым). Они хранятся отдельно от ваших сохранений, в
players\profiles\<ваш профиль>\save\coop: кооперативная сессия никогда не затирает одиночное сохранение, и «Продолжить игру»
в главном меню загружает вашу одиночную игру. «С контрольной точки» продолжает последнюю кооперативную точку; каждый ПК
загружает свою копию, поэтому последняя точка должна быть одна у обоих (иначе лобби об этом скажет). После смерти или
проваленной миссии оба ПК загружают точку; если игры когда-нибудь разойдутся, оба сами загрузят последнюю общую точку.
Одному (без кооперативной сессии) игра идёт на своих родных скриптах, как без мода.

=== Что работает ===
Синхронный кооператив (оба ПК считают уровень, по сети идут только действия), меню и лобби кооператива (возврат в лобби после
сессии), тела партнёров с анимациями и прыжками, ники над головой, «последний рубеж» и поднятие, контрольные точки и
сохранения на двоих, общий переход на следующий уровень. Переделаны под двоих: F.N.G., Crew Expendable, The Coup, Blackout,
Charlie Don't Surf, The Bog, Hunted (подвал, Stinger, зоны AC-130), Death from Above (два стрелка AC-130), Shock and Awe
(поездки), All In (спуск), Game Over (поездка), стелс-миссии, сцена с собакой. Остальные скриптовые сцены пока под первого игрока.
Разделённый экран как в MW2 Enhanced: у каждой половины свой HUD, помощь в прицеливании для второго игрока, вибрация обоих
геймпадов, строка «Огонь по своим». «Настройки», «IW3SP-MOD», Enhanced: окно без рамки на весь экран, HUD при субтитрах,
яркость в окне через dxwrapper, анизотропная фильтрация, ограничение и счётчик кадров.

=== Известные проблемы ===
- Между двумя настоящими ПК ещё не играли.
- Аркадный режим в кооперативе выключен (One Shot, One Kill не хватает места).
- Звуки окружения на обоих ПК следуют за первым игроком.
- Разделённый экран: первый игрок не видит вспышку выстрела второго. Две клавиатуры и мыши проверены только на
  имитации устройств; раскладка клавиш у обоих игроков одна.

=== Лицензия ===
GPL-3.0 (LICENSE), как у IW3SP-MOD. Шрифты из h1-mod, SIL Open Font License. dxwrapper — Elisha Riedlinger
(https://github.com/elishacloud/dxwrapper), своя лицензия: cod4coop\dxwrapper\License.txt. Call of Duty и Modern Warfare —
товарные знаки Activision; фанатский проект, нужна своя копия игры.
