"""Print the co-op lobby text table for src/Components/Modules/Coop/CoopLobbyStrings.inc: python -I tools/menus/lobby_strings.py > that file.

Keys COOP_* become localized strings the .menu files use ("@COOP_..."); keys T_* are lines CoopLobby.cpp writes into ui_coop_* dvars
(printf formats). The wording follows MW2 Enhanced's lobby (content/release/localizedstrings/mw2coop.str there).
"""
import sys

S = [
    # key, English, Russian
    ("COOP_MENU_ONLINE", "Two-player online", "Сетевая игра вдвоем"),
    ("COOP_MENU_LOBBY_TITLE", "Online game", "Сетевая игра"),
    ("COOP_MENU_NEW_CAMPAIGN", "New campaign", "Новая кампания"),
    ("COOP_MENU_CANCEL", "Cancel", "Отмена"),
    ("COOP_MENU_LOBBIES", "Games on the network", "Игры в сети"),
    ("COOP_MENU_BY_ADDRESS", "Enter an address...", "Ввести адрес вручную..."),
    ("COOP_MENU_SEARCH_AGAIN", "Search again", "Искать снова"),
    ("COOP_MENU_ADDRESS_TITLE", "Host address", "Адрес хоста"),
    ("COOP_MENU_ADDRESS_LABEL", "Address:", "Адрес:"),
    ("COOP_MENU_CONNECT", "Connect", "Подключиться"),
    ("COOP_MENU_PASSWORD_TITLE", "Session password", "Пароль сессии"),
    ("COOP_MENU_PASSWORD_LABEL", "Password:", "Пароль:"),
    ("COOP_MENU_JOIN", "Join", "Войти"),
    ("COOP_MENU_SAVE", "Save", "Сохранить"),
    ("COOP_MENU_NICK_TITLE", "Your nickname", "Ваш ник"),
    ("COOP_MENU_NICK_LABEL", "Nickname:", "Ник:"),
    ("COOP_MENU_PLAYERS", "Players", "Игроки"),
    ("COOP_MENU_DIFFICULTY", "Difficulty:", "Сложность:"),
    ("COOP_MENU_FF", "Friendly fire:", "Огонь по своим:"),
    ("COOP_MENU_DOWN", "If not revived:", "Не подняли:"),
    ("COOP_MENU_ABOUT", "About the mod", "О моде"),
    ("COOP_ABOUT_TITLE", "About the mod", "О моде"),
    ("COOP_ABOUT_DEV", "DEVELOPER", "РАЗРАБОТЧИК"),
    ("COOP_ABOUT_BASE", "BUILT ON", "ОСНОВА"),
    ("COOP_ABOUT_THANKS", "SPECIAL THANKS", "ОСОБАЯ БЛАГОДАРНОСТЬ"),
    ("COOP_ABOUT_GITHUB", "Source code and builds on GitHub", "Исходный код и сборки на GitHub"),
    ("COOP_MENU_OK", "OK", "ОК"),
    ("COOP_MENU_YES", "Yes", "Да"),
    ("COOP_MENU_NO", "No", "Нет"),
    # the pause menu's "Report a bug" row (CoopReport.cpp)
    ("COOP_MENU_REPORT", "Report a Bug", "Сообщить об ошибке"),
    # the host's Windows Firewall popup (CoopFirewall.cpp, coop_firewall)
    ("COOP_FIREWALL_TITLE", "Windows Firewall", "Брандмауэр Windows"),
    ("COOP_FIREWALL_TEXT1", "The other player cannot get in.", "Второй игрок не сможет войти."),
    ("COOP_FIREWALL_TEXT2", "Allow access?", "Разрешить доступ?"),
    # the host's saves: each playthrough (its own saves, the partners who played it), MW2 Enhanced's "Pick a save"
    ("COOP_MENU_PICK_SAVE", "Pick a save...", "Выбрать сохранение..."),
    ("COOP_MENU_SAVES", "Saves", "Сохранения"),
    # in-game hints (the scripts' &"COOP_HINT_..."): Shock and Awe's gunner swap (maps/_coop_airlift.gsc)
    ("COOP_HINT_TAKE_MARK19", "Hold [{+activate}] to take the Mark 19", "Удерживайте [{+activate}], чтобы встать за Mark 19"),
    ("COOP_HINT_AIR_SUPPORT_BUSY", "Your partner is calling in the air support", "Авиаподдержку уже вызывает напарник"),
    # Ultimatum's power tower, one leg per player (maps/_coop_icbm.gsc)
    ("COOP_HINT_C4_OTHER_LEG", "Your partner plants the other leg", "Вторую опору минирует напарник"),
    # Heat's minigun: a player is refused the gun while his partner stands in the gunner's place (maps/_coop_village_defend.gsc)
    ("COOP_HINT_MG_TAKEN", "Your partner is in the gunner's place", "Место стрелка занято напарником"),
    # One Shot, One Kill: who takes the Barrett, chosen at the level start (maps/_coop_sniperescape.gsc)
    ("COOP_HINT_BARRETT_CHOOSE", "Who takes the Barrett?", "Кто будет за снайперкой?"),
    ("COOP_HINT_BARRETT_ME", "[{+activate}]  Me", "[{+activate}]  Я"),
    ("COOP_HINT_BARRETT_PARTNER", "[{+melee}]  My partner", "[{+melee}]  Напарник"),
    ("COOP_HINT_BARRETT_USE", "Press ^3[{+activate}]^7 to get behind the M82", "Нажмите ^3[{+activate}]^7, чтобы встать за M82"),
    ("COOP_HINT_PUT_MACMILLAN", "Press ^3[{+activate}]^7 to put MacMillan down", "Нажмите ^3[{+activate}]^7, чтобы опустить МакМиллана на землю"),
    ("COOP_HINT_BARRETT_DEFAULT", "No answer in 15 seconds: the host", "Без ответа через 15 секунд: хост"),
    ("COOP_HINT_BARRETT_YOU", "You take the Barrett", "За снайперкой вы"),
    ("COOP_HINT_BARRETT_WATCH", "Your partner takes the Barrett: watch through your scope", "За снайперкой напарник: смотрите в свой прицел"),
    # lines CoopLobby.cpp writes (printf formats)
    ("T_JOIN_IDLE", "Join a game", "Присоединиться к игре"),
    ("T_JOIN_SEARCHING", "Searching the network...", "Поиск игр в сети..."),
    ("T_JOIN_NONE", "No games found", "Игр в сети не найдено"),
    ("T_JOIN_CONNECTING", "Connecting...", "Подключение..."),
    ("T_CONTINUE", "Continue: %s", "Продолжить: %s"),
    ("T_RESUME", "From the checkpoint: %s", "С контрольной точки: %s"),
    ("T_MISSION_CHECKPOINT", "From the last co-op checkpoint", "С последней контрольной точки"),
    ("T_START_NO_CHECKPOINT", "Start: your partner has another checkpoint", "Старт: у напарника другая контрольная точка"),
    # a checkpoint from another version of the mod's scripts: the game refuses to load it, so its mission starts from the beginning
    ("T_RESUME_OLD", "Mission from the start: %s", "Миссия с начала: %s"),
    ("T_MISSION_CHECKPOINT_OLD", "The checkpoint is from another version of the mod: the mission starts from the beginning",
     "Контрольная точка от другой версии мода: миссия начнётся сначала"),
    # a save's row in the list: "<mission> - <the partners who played it>"; a checkpoint from another version of the mod
    ("T_SAVE_NOBODY", "no partner yet", "без напарника"),
    ("T_SAVE_OLD", " (from the start)", " (с начала)"),
    ("T_PLAYED_WITH", "Played with: %s", "Играли с: %s"),
    ("T_START_NOT_HELD", "Start: your partner did not play this save", "Старт: напарник не играл это сохранение"),
    ("T_START_GO", "Start", "Старт"),
    ("T_START_NEED_PARTNER", "Start: a second player is needed", "Старт: нужен второй игрок"),
    ("T_START_WAIT_YOU", "Start: you are not ready", "Старт: вы не готовы"),
    ("T_START_WAIT_PARTNER", "Start: your partner is not ready", "Старт: напарник не готов"),
    ("T_START_WAIT_BOTH", "Start: waiting for both players", "Старт: ждём готовности"),
    ("T_START_NEED_PW", "Start: set the password", "Старт: задайте пароль"),
    ("T_START_HOST", "Waiting for the host to start", "Ждём старта от хоста"),
    ("T_READY_SET", "Ready", "Готов"),
    ("T_READY_UNSET", "Not ready", "Не готов"),
    ("T_SKILL", "Difficulty: %s", "Сложность: %s"),
    ("T_SKILL_P1", "Difficulty, Alpha: %s", "Сложность, Альфа: %s"),
    ("T_SKILL_P2", "Difficulty, Bravo: %s", "Сложность, Браво: %s"),
    ("T_FF_ON", "Friendly fire: on", "Огонь по своим: вкл"),
    ("T_FF_OFF", "Friendly fire: off", "Огонь по своим: выкл"),
    # a player not revived in time (CoopNet::Respawn)
    ("T_DOWN_FAIL", "If not revived: mission failed", "Не подняли: провал миссии"),
    ("T_DOWN_BACK", "If not revived: back in action", "Не подняли: вернётся в строй"),
    ("T_DOWN_FAIL_NAME", "mission failed", "провал миссии"),
    ("T_DOWN_BACK_NAME", "back in action", "вернётся в строй"),
    ("T_ON", "on", "вкл"),
    ("T_OFF", "off", "выкл"),
    ("T_VERSION", "Build %s", "Сборка %s"),
    ("T_NICK", "Nickname: %s", "Ник: %s"),
    ("T_ACCESS_OPEN", "Access: open", "Доступ: свободный"),
    ("T_ACCESS_PASSWORD", "Access: password", "Доступ: по паролю"),
    ("T_PW_UNSET", "Password: not set", "Пароль: не задан"),
    ("T_PW_SET", "Password: set", "Пароль: задан"),
    ("T_ROLE_HOST", "Host", "Хост"),
    ("T_ROLE_PARTNER", "Partner", "Напарник"),
    ("T_STATE_READY", "Ready", "Готов"),
    ("T_STATE_NOTREADY", "Not ready", "Не готов"),
    ("T_WAITING", "Waiting for a player...", "Ожидание игрока..."),
    ("T_LOCK", " (password)", " (пароль)"),
    ("T_FOUND", "Games found: %d", "Найдено игр: %d"),
    ("T_CONNECTING", "Connecting to %s...", "Подключение к %s..."),
    ("T_NOANSWER", "No answer from %s", "%s не отвечает"),
    ("T_BADPASS", "Wrong password", "Неверный пароль"),
    ("T_NEEDPASS", "This game has a password", "У этой игры есть пароль"),
    ("T_LOCKED", "The host has not set the password yet", "Хост ещё не задал пароль"),
    ("T_FULL", "This game is full", "Эта игра уже занята"),
    ("T_PROTO", "The other player has another version of the mod", "У другого игрока другая версия мода"),
    ("T_HOSTLEFT", "The host left the lobby", "Хост вышел из лобби"),
    ("T_PLAYERLEFT", "The other player left the lobby", "Второй игрок вышел из лобби"),
    ("T_JOINED", "%s joined", "%s подключился"),
    ("T_PORTBUSY", "Port %d is busy", "Порт %d занят"),
    ("T_STARTING", "Starting...", "Запуск..."),
    ("T_HOSTWAIT", "Waiting for a second player to join", "Ждём, когда подключится второй игрок"),
    ("T_BADADDR", "Not an address: %s", "Это не адрес: %s"),
    # the note after a session (back to the lobby)
    ("T_END_LOST", "The connection with the other player was lost", "Связь со вторым игроком потеряна"),
    ("T_END_PARTNER_LEFT", "The other player left the mission", "Второй игрок вышел из миссии"),
    ("T_END_PARTNER_QUIT", "The other player closed the game", "Второй игрок закрыл игру"),
    ("T_END_HOST_LOST", "The connection with the host was lost", "Связь с хостом потеряна"),
    ("T_END_HOST_LEFT", "The host went back to the lobby", "Хост вернулся в лобби"),
    ("T_END_HOST_QUIT", "The host closed the game", "Хост закрыл игру"),
    ("T_END_HOST_STOPPED", "The host ended the session", "Хост завершил сессию"),
    ("T_REJOINING", "Returning to the host's lobby...", "Возвращаемся в лобби хоста..."),
    ("T_REJOIN_FAILED", "The host does not answer", "Хост не отвечает"),
    ("T_END_ERROR", "A game error stopped the mission", "Миссия прервалась из-за ошибки игры"),
    # a session that broke off goes on by itself (MW2's MW2COOP_REJOIN_* wording): the host's lobby, the partner's, the question
    # at the next start after a crash
    ("T_BACK_WAIT", "Waiting for your partner: you go on from the last checkpoint", "Ждём напарника: продолжите с последней контрольной точки"),
    ("T_BACK_GO", "%s is back: going on in %d s", "%s снова в лобби: продолжаем через %d с"),
    ("T_BACK_OTHER", "Another player is in the lobby: your partner is not back yet", "В лобби другой игрок: напарник ещё не вернулся"),
    ("T_BACK_HERE", "Back in the lobby: the game goes on from the last checkpoint", "Снова в лобби: игра продолжится с последней контрольной точки"),
    ("COOP_MENU_REJOIN_TITLE", "The co-op game broke off", "Совместная игра прервалась"),
    ("T_REJOIN_WHO_PARTNER", "Partner: %s", "Напарник: %s"),
    ("T_REJOIN_WHO_HOST", "Host: %s", "Хост: %s"),
    ("T_REJOIN_ASK_HOST", "Open the lobby again and go on", "Открыть лобби снова и продолжить"),
    ("T_REJOIN_ASK_PARTNER", "Join the host again and go on", "Войти к хосту снова и продолжить"),
    ("COOP_MENU_REJOIN_FROM", "from the last checkpoint?", "с последней контрольной точки?"),
    # markers for the partner (CoopPing.cpp; MW2 Enhanced's MW2COOP_PING_* wording): the line is "<nick>: <text>", %s a weapon's name
    ("T_PING_PLACE", "here", "сюда"),
    ("T_PING_ENEMY", "enemy!", "враг!"),
    ("T_PING_ENEMY_VEHICLE", "enemy vehicle!", "вражеская техника!"),
    ("T_PING_VEHICLE", "vehicle", "техника"),
    ("T_PING_ENEMY_TURRET", "enemy gunner!", "пулемётчик!"),
    ("T_PING_TURRET", "turret here", "здесь пулемёт"),
    ("T_PING_GRENADE", "grenade!", "граната!"),
    ("T_PING_MINE", "mine!", "мина!"),
    ("T_PING_EXPLOSIVE", "explosive!", "взрывоопасно!"),
    ("T_PING_WEAPON", "%s here", "здесь %s"),
    ("T_PING_AMMO", "ammo here", "здесь патроны"),
    ("T_PING_DANGER", "danger!", "опасность!"),
    ("T_PING_ATTACK", "attacking!", "атакую!"),
    ("T_PING_GO", "going here", "иду сюда"),
    ("T_PING_WAIT", "wait here", "жди здесь"),
    ("T_PING_FALLBACK", "fall back!", "отступаем!"),
    ("T_PING_WATCH", "watching here", "смотрю сюда"),
    ("T_PING_COVER", "covering", "прикрываю"),
    ("T_PING_BACK", "back in action", "снова в строю"),
    ("T_PING_CANCEL", "never mind", "отбой"),
    ("T_PING_W_ENEMY", "Enemy", "Враг"),
    ("T_PING_W_ATTACK", "Attacking", "Атакую"),
    ("T_PING_W_GO", "Going here", "Иду сюда"),
    ("T_PING_W_WAIT", "Wait here", "Жди здесь"),
    ("T_PING_W_DANGER", "Danger", "Опасность"),
    ("T_PING_W_FALLBACK", "Fall back", "Отступаем"),
    ("T_PING_W_WATCH", "Watching", "Смотрю сюда"),
    ("T_PING_W_COVER", "Covering", "Прикрываю"),
    ("T_PING_W_HINT", "Let go to mark; in the middle: cancel", "Отпустите, чтобы поставить метку; в центре: отмена"),
    # the co-op chat (CoopChat.cpp): the open line's prompt
    ("T_CHAT_PROMPT", "Say:", "Сказать:"),
    # the bug report (CoopReport.cpp): the chat area's line when the zip is written (%s: its path in the game's folder)
    ("T_REPORT_DONE", "Bug report saved: %s", "Отчёт об ошибке сохранён: %s"),
    # the voice (CoopVoice.cpp): the chat area's line when the other player starts talking (%s: the nickname)
    ("T_VOICE_TALKS", "%s talks", "%s говорит"),
    ("T_VOICE_OTHER", "The other player", "Напарник"),
    # the split screen lobby (CoopLobby.cpp, coop_split.menu): MW2 Enhanced's wording (mw2coop.str MW2COOP_SPLIT_*)
    ("COOP_MENU_SPLIT", "Split screen", "Разделение экрана"),
    ("COOP_MENU_SPLIT_TITLE", "Split screen", "Разделение экрана"),
    ("T_START_NEED_DEVICES", "Start: the players choose their devices", "Старт: игроки выбирают устройства"),
    ("COOP_SPLIT_PLAYER1", "Alpha", "Альфа"),
    ("COOP_SPLIT_PLAYER2", "Bravo", "Браво"),
    ("T_SPLIT_PRESS", "Press a button: keyboard or gamepad", "Нажмите кнопку: клавиатура или геймпад"),
    ("T_SPLIT_PRESS_PAD", "Press a button: another keyboard or a gamepad", "Нажмите кнопку: другая клавиатура или геймпад"),
    ("T_SPLIT_KEYBOARD", "Keyboard and mouse", "Клавиатура и мышь"),
    ("T_SPLIT_PAD", "Gamepad %d", "Геймпад %d"),
    ("T_SPLIT_CANCEL_PAD", "Back: cancel", "Back: отменить"),
    ("T_SPLIT_CANCEL_KB", "Backspace: cancel", "Backspace: отменить"),
    ("COOP_SPLIT_TOP", "Top half", "Верхняя половина"),
    ("COOP_SPLIT_BOTTOM", "Bottom half", "Нижняя половина"),
    ("T_SPLIT_EV_KB", "Player 1 plays on the keyboard and mouse", "Игрок 1 играет на клавиатуре и мыши"),
    ("T_SPLIT_EV_PAD1", "Player 1 plays on gamepad %d", "Игрок 1 играет на геймпаде %d"),
    ("T_SPLIT_EV_PAD2", "Player 2 plays on gamepad %d", "Игрок 2 играет на геймпаде %d"),
    ("T_SPLIT_KEYBOARD2", "Keyboard and mouse 2", "Клавиатура и мышь 2"),
    ("T_SPLIT_CLICK_MOUSE", "Right-click with your mouse", "Нажмите правую кнопку своей мыши"),
    ("T_SPLIT_EV_KB2", "Player 2 plays on the second keyboard: now his mouse", "Игрок 2 играет на второй клавиатуре: теперь его мышь"),
    ("T_SPLIT_EV_KB2ALL", "Player 2 plays on the keyboard and mouse", "Игрок 2 играет на клавиатуре и мыши"),
    ("T_SPLIT_EV_MOUSE2", "Player 2's mouse is chosen", "Мышь игрока 2 выбрана"),
    ("T_SPLIT_EV_MOVED", "The keyboard and mouse play player 1: gamepad %d goes to player 2",
     "Клавиатура и мышь у игрока 1: геймпад %d переходит к игроку 2"),
    ("T_SPLIT_EV_BACK1", "Player 1 released the device", "Игрок 1 освободил устройство"),
    ("T_SPLIT_EV_BACK2", "Player 2 released the device", "Игрок 2 освободил устройство"),
    ("T_SPLIT_STARTING", "Starting: %s", "Запуск: %s"),
    # the Enhanced rows on IW3SP-MOD's options page (ui/coop_options.menu; MW2 Enhanced's MW2COOP_ENH_*)
    ("COOP_ENH_TITLE", "Enhanced", "Enhanced"),
    ("COOP_ENH_BORDERLESS", "Borderless full screen", "На весь экран без рамки"),
    ("COOP_ENH_SUBHUD", "Keep the HUD during subtitles", "Не скрывать HUD при субтитрах"),
    ("COOP_ENH_SPLITHUD", "Split screen HUD size", "Размер HUD при разделении"),
    ("COOP_ENH_DXWRAPPER", "dxwrapper*", "dxwrapper*"),
    ("COOP_ENH_GAMMA", "Brightness in a window*", "Яркость в окне*"),
    ("COOP_ENH_ANISO", "Anisotropic filtering*", "Анизотропная фильтрация*"),
    ("COOP_ENH_MAXFPS", "Frame rate limit*", "Ограничение частоты кадров*"),
    ("COOP_ENH_FPSCOUNTER", "Frame rate counter*", "Счётчик кадров*"),
    ("COOP_ENH_LOWLAT", "Lower frame latency*", "Меньше задержка кадра*"),
    ("COOP_ENH_RESTART_NOTE", "* after the game is restarted", "* после перезапуска игры"),
    ("COOP_ENH_PARTNER", "Partner marker", "Метка напарника"),
    ("COOP_ENH_RUMBLE", "Gamepad vibration", "Вибрация геймпада"),
    ("COOP_ENH_PAD2", "Split screen: player 2's gamepad", "Разделённый экран: геймпад игрока 2"),
    ("COOP_PAD2_TITLE", "Player 2's gamepad (split screen)", "Геймпад игрока 2 (разделённый экран)"),
    ("COOP_PAD2_SENS", "Look sensitivity", "Чувствительность обзора"),
    ("COOP_PAD2_INVERT", "Invert look", "Инверсия обзора"),
    ("COOP_PAD2_AIMASSIST", "Aim assist", "Помощь в прицеливании"),
    ("COOP_PAD2_RUMBLE", "Vibration", "Вибрация"),
]


def esc(s):
    out = []
    prev_esc = False
    for b in s.encode("utf-8"):
        if b >= 0x80 or b in (0x22, 0x5C):
            out.append("\\x%02X" % b)
            prev_esc = True
        else:
            c = chr(b)
            if prev_esc and c in "0123456789abcdefABCDEF":
                out.append('" "')
            out.append(c)
            prev_esc = False
    return "".join(out)


print("// Generated by tools/menus/lobby_strings.py (key, English, Russian as UTF-8): do not edit by hand.")
for k, en, ru in S:
    print('\t\t\t{ "%s", "%s", "%s" },' % (k, esc(en), esc(ru)))
