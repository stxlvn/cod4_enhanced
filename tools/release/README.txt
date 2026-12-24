Call of Duty 4: Modern Warfare Enhanced {VERSION} (commit {COMMIT})
Campaign co-op for two players. Source code and details: https://github.com/stxlvn/cod4_enhanced

{NOTE}BETA: tested by bots with two game copies on one PC. On two real PCs only older builds and a few missions have been played.

=== Install (on both PCs, the same build) ===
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
- In the game: tap Z marks what you look at for your partner (hold: a wheel of signals), T is the chat, CapsLock held talks.
  Pause menu, "Report a bug": a zip with both PCs' logs in cod4coop\reports (the logs hold the IP addresses you connected by).
- The wheel's "On me" brings a partner who is far away or stuck to your side. The lobby's "If not revived" row: the mission fails,
  or the player comes back beside the partner after 45 seconds.
- At its start the mod asks GitHub whether a newer release is out (Options, IW3SP-MOD, "Enable autoupdate" turns it off);
  nothing is installed without your yes.
- While you host, the router is asked over UPnP to forward UDP port 28960 to your PC; coop_upnp 0 in the console turns it off.
- At a mission's start both players choose their looks and starting weapons in a fitting room (W/S the row, A/D change it,
  Use when done); the host's lobby row "Change of looks" sets it to each mission, once a session or off.
- Through Steam (new): with the Steam client running, the lobby of a Steam friend shows up in "Join a game" with [Steam] after
  it, and joining it needs no open port and no address: the game's packets go through Steam. The two players must be Steam
  friends. For Steam the mod runs as Spacewar (Valve's free test app), so that is what your Steam status shows from the first
  co-op menu on. coop_steam 0 in the console turns it off; coop_steam_status writes what the mod sees of Steam into the log.
- Split screen (two players on one PC, still in development): main menu, "Split screen". The first device pressed plays the
  top half (a keyboard or a gamepad), the next one the bottom half: a gamepad, a second keyboard (then a right click
  on his mouse), or the keyboard and mouse when player 1 is on a gamepad. Player 2's options: Options, IW3SP-MOD,
  "Split screen: player 2's gamepad"; there too, "Split screen: players in opposite corners".
- Linux and Steam Deck: cod4coop/cod4coop-linux.sh installs, updates and removes the mod; Steam then has to start
  iw3sp_mod.exe (the script shows the line for the game's launch options). See the page of the project, "Linux and Steam Deck".

=== Saves ===
Co-op checkpoints are the game's own, taken on both PCs at the same moment, only when it is safe for both players (enough
health and ammo, nobody under fire, nobody down). They are kept apart from your own saves, in
players\profiles\<your profile>\save\coop: a co-op session never overwrites a single-player save, and the main menu's
"Resume game" keeps loading your own game. "From the checkpoint" continues the last co-op checkpoint; both PCs load their own
copy. A partner who does not have the checkpoint is asked in the lobby whether to get the host's (a save runs inside the game:
only take one from somebody you know). A death or a failed mission reloads the checkpoint on both PCs; if the two games ever drift apart, both reload the last common checkpoint by themselves.
Alone (no co-op session) the game runs its own scripts, as without this mod.

=== What works ===
Lockstep co-op (both PCs run the level, only input goes over the network), co-op menus and lobby (back to the lobby when a
session ends), partner bodies with animations and jumps, nicknames over heads, last stand and revive, checkpoints and saves
for two, the next level for both. Reworked for two: F.N.G., Crew Expendable, The Coup, Blackout, Charlie Don't Surf, The Bog,
Hunted (cellar, Stinger, AC-130 zones), Death from Above (two AC-130 gunners), Shock and Awe (rides), All In (ropes),
Game Over (ride), the stealth missions, the dog takedown. The other missions have their co-op changes too; a scripted scene
that is not named here may still follow player 1.
Split screen as in MW2 Enhanced: each half its own HUD, player 2's aim assist, vibration on both gamepads, the Friendly fire
row, a difficulty for each player. Gamepads: Xbox, and PlayStation, Switch or 8BitDo pads through SDL 3 (not yet tried with
a real PlayStation pad). Options, IW3SP-MOD, Enhanced: borderless full screen, the HUD during subtitles, dxwrapper's brightness in a window,
anisotropic filtering, frame limit and counter.

=== Known issues ===
- This build has not been played between two real PCs, and nobody is known to have played the whole campaign with the mod.
- Voice, the Windows Firewall fix and the UPnP port forward have not been tried for real yet.
- Co-op through Steam has not been played by two players yet: it was checked with one Steam account and a stand-in for the other.
- Arcade mode is off in co-op (One Shot, One Kill needs the room).
- Split screen: the ambient sounds are player 1's.
- Split screen: two keyboards and mice were tested with simulated devices only; both players use the same key bindings.

=== Licence ===
GPL-3.0 (LICENSE), as IW3SP-MOD. Fonts: h1-mod's, SIL Open Font License (cod4coop\fonts\FONTS.txt).
dxwrapper by Elisha Riedlinger (https://github.com/elishacloud/dxwrapper), its own licence: cod4coop\dxwrapper\License.txt.
SDL 3 (https://libsdl.org), zlib licence: cod4coop\SDL3-LICENSE.txt.
cod4coop\steam_api.dll is Valve's (Steamworks SDK), unchanged; Steam is a trademark of Valve Corporation.
Call of Duty and Modern Warfare are trademarks of Activision; fan project, you need your own copy of the game.


Call of Duty 4: Modern Warfare Enhanced {VERSION} (коммит {COMMIT})
Совместное прохождение кампании на двоих. Исходники: https://github.com/stxlvn/cod4_enhanced

БЕТА: проверено ботами на двух копиях игры на одном ПК. На двух настоящих ПК играли только на старых сборках, несколько миссий.

=== Установка (на обоих ПК, одна и та же сборка) ===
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
- В игре: короткое нажатие Z отмечает для напарника то, на что вы смотрите (удержание — колесо сигналов), T — чат, пока зажат
  CapsLock, напарник вас слышит. Меню паузы, «Сообщить об ошибке»: архив с логами обоих ПК в cod4coop\reports (в логах есть
  IP-адреса, по которым вы соединялись).
- «Ко мне» в колесе переносит к вам напарника, который далеко или застрял. Строка лобби «Не подняли»: провал миссии, или игрок
  через 45 секунд возвращается в строй рядом с напарником.
- При запуске мод спрашивает у GitHub, не вышла ли новая версия («Настройки», «IW3SP-MOD», «Автоматическое обновление» это
  выключает); без вашего согласия ничего не ставится.
- Пока вы хост, игра просит роутер по UPnP пробросить порт UDP 28960 на ваш ПК; coop_upnp 0 в консоли выключает это.
- В начале миссии оба игрока выбирают в примерочной внешность и стартовое оружие (W/S — строка, A/D — сменить,
  «Использовать» — готово); строка «Смена внешности» в лобби хоста: каждая миссия, раз за сессию или выкл.
- Через Steam (новое): когда запущен клиент Steam, лобби друга по Steam появляется в «Присоединиться к игре» с пометкой [Steam],
  и для входа не нужны ни открытый порт, ни адрес: пакеты игры идут через Steam. Игроки должны быть друзьями в Steam. Для Steam
  мод работает как Spacewar (бесплатное тестовое приложение Valve), поэтому с первого кооперативного меню ваш статус в Steam
  показывает его. coop_steam 0 в консоли выключает это; coop_steam_status пишет в лог, что мод видит от Steam.
- Разделённый экран (двое на одном ПК, ещё в разработке): главное меню, «Разделение экрана». Первое нажатое устройство играет
  верхнюю половину (клавиатура или геймпад), следующее — нижнюю: второй геймпад, вторая клавиатура (потом правая кнопка его
  мыши) или клавиатура и мышь, если первый игрок на геймпаде. Настройки второго игрока: «Настройки», «IW3SP-MOD»,
  «Разделённый экран: геймпад игрока 2»; там же «Разделённый экран: игроки по разным углам».
- Linux и Steam Deck: cod4coop/cod4coop-linux.sh ставит, обновляет и убирает мод; Steam после этого должен запускать
  iw3sp_mod.exe (строку для параметров запуска игры скрипт показывает). Подробнее на странице проекта, «Linux и Steam Deck».

=== Сохранения ===
Кооперативные контрольные точки — родные точки игры: они делаются на обоих ПК в один момент и только когда это безопасно для
обоих (хватает здоровья и патронов, никто не под огнём, никто не лежит раненым). Они хранятся отдельно от ваших сохранений, в
players\profiles\<ваш профиль>\save\coop: кооперативная сессия никогда не затирает одиночное сохранение, и «Продолжить игру»
в главном меню загружает вашу одиночную игру. «С контрольной точки» продолжает последнюю кооперативную точку; каждый ПК
загружает свою копию. Если у напарника этой точки нет, лобби предложит ему получить её от хоста (сохранение выполняется внутри
игры, поэтому принимайте его только от знакомых). После смерти или проваленной миссии оба ПК загружают точку; если игры когда-нибудь разойдутся, оба сами загрузят последнюю общую точку.
Одному (без кооперативной сессии) игра идёт на своих родных скриптах, как без мода.

=== Что работает ===
Синхронный кооператив (оба ПК считают уровень, по сети идут только действия), меню и лобби кооператива (возврат в лобби после
сессии), тела партнёров с анимациями и прыжками, ники над головой, «последний рубеж» и поднятие, контрольные точки и
сохранения на двоих, общий переход на следующий уровень. Переделаны под двоих: F.N.G., Crew Expendable, The Coup, Blackout,
Charlie Don't Surf, The Bog, Hunted (подвал, Stinger, зоны AC-130), Death from Above (два стрелка AC-130), Shock and Awe
(поездки), All In (спуск), Game Over (поездка), стелс-миссии, сцена с собакой. В остальных миссиях тоже есть правки под двоих;
не названная здесь сцена может пока идти только под первого игрока.
Разделённый экран как в MW2 Enhanced: у каждой половины свой HUD, помощь в прицеливании для второго игрока, вибрация обоих
геймпадов, строка «Огонь по своим», своя сложность у каждого. Геймпады: Xbox, а через SDL 3 ещё PlayStation, Switch и
8BitDo (с настоящим геймпадом PlayStation ещё не пробовали). «Настройки», «IW3SP-MOD», Enhanced: окно без рамки на весь экран, HUD при субтитрах,
яркость в окне через dxwrapper, анизотропная фильтрация, ограничение и счётчик кадров.

=== Известные проблемы ===
- На двух настоящих ПК эту сборку ещё не проверяли, и о полном прохождении кампании с модом пока ничего не известно.
- Голос, исправление брандмауэра Windows и проброс порта по UPnP по-настоящему ещё не пробовали.
- Кооператив через Steam вдвоём ещё не пробовали: он проверен с одним аккаунтом Steam и с программной заменой второго.
- Аркадный режим в кооперативе выключен (One Shot, One Kill не хватает места).
- Разделённый экран: звуки окружения — первого игрока.
- Разделённый экран: две клавиатуры и мыши проверены только на имитации устройств; раскладка клавиш у обоих игроков одна.

=== Лицензия ===
GPL-3.0 (LICENSE), как у IW3SP-MOD. Шрифты из h1-mod, SIL Open Font License. dxwrapper — Elisha Riedlinger
(https://github.com/elishacloud/dxwrapper), своя лицензия: cod4coop\dxwrapper\License.txt. SDL 3 (https://libsdl.org), лицензия zlib:
cod4coop\SDL3-LICENSE.txt. cod4coop\steam_api.dll — файл Valve (Steamworks SDK), без изменений; Steam — товарный знак
Valve Corporation. Call of Duty и Modern Warfare —
товарные знаки Activision; фанатский проект, нужна своя копия игры.
