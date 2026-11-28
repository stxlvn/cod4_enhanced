"""Print the co-op lobby text table for src/Components/Modules/Coop/CoopLobbyStrings.inc: python -I tools/menus/lobby_strings.py > that file (then put the header comment back)."""
import sys

S = [
    # key, English, Russian
    ("COOP_MENU_COOP", "Co-op", "Кооператив"),
    ("COOP_MENU_HOST", "Host a game", "Создать игру"),
    ("COOP_MENU_FIND", "Find a game", "Найти игру"),
    ("COOP_MENU_ADDRESS", "Connect by address", "Подключиться по адресу"),
    ("COOP_MENU_NAME", "Your name", "Ваше имя"),
    ("COOP_MENU_LOBBY", "Co-op lobby", "Кооператив: лобби"),
    ("COOP_MENU_PASSWORD", "Password", "Пароль"),
    ("COOP_MENU_START", "Start", "Начать"),
    ("COOP_MENU_LEAVE", "Leave", "Выйти"),
    ("COOP_MENU_REFRESH", "Search again", "Искать снова"),
    ("COOP_MENU_ADDRESS_FIELD", "IP[:port]", "IP[:порт]"),
    ("COOP_MENU_CONNECT", "Connect", "Подключиться"),
    ("COOP_MENU_JOIN", "Join", "Войти"),
    ("COOP_MENU_PASSWORD_Q", "This game has a password", "У этой игры есть пароль"),
    # native lines (printf formats)
    ("T_MISSION", "Mission: %s", "Миссия: %s"),
    ("T_SKILL", "Difficulty: %s", "Сложность: %s"),
    ("T_HOSTMARK", " (host)", " (хост)"),
    ("T_READYMARK", "  - ready", "  - готов"),
    ("T_WAITING", "2. waiting for a player...", "2. ожидание игрока..."),
    ("T_READY", "Ready", "Готов"),
    ("T_NOTREADY", "Not ready", "Не готов"),
    ("T_SEARCHING", "Searching...", "Поиск..."),
    ("T_FOUND", "Games found: %d", "Найдено игр: %d"),
    ("T_NONE", "No games found", "Игр не найдено"),
    ("T_CONNECTING", "Connecting to %s...", "Подключение к %s..."),
    ("T_NOANSWER", "No answer from %s", "%s не отвечает"),
    ("T_BADPASS", "Wrong password", "Неверный пароль"),
    ("T_FULL", "This game is full", "Эта игра уже занята"),
    ("T_PROTO", "The other player has another version of the mod", "У другого игрока другая версия мода"),
    ("T_HOSTLEFT", "The host left the lobby", "Хост вышел из лобби"),
    ("T_PLAYERLEFT", "The other player left the lobby", "Второй игрок вышел из лобби"),
    ("T_JOINED", "%s joined", "%s подключился"),
    ("T_PORTBUSY", "Port %d is busy", "Порт %d занят"),
    ("T_STARTING", "Starting...", "Запуск..."),
    ("T_BOTHREADY", "Both players press Ready, then the host starts", "Оба игрока нажимают «Готов», затем хост начинает"),
    ("T_HOSTWAIT", "Waiting for a player to join", "Ждём, когда подключится второй игрок"),
    ("T_LOCK", " [password]", " [пароль]"),
    ("T_BADADDR", "Not an address: %s", "Это не адрес: %s"),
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


for k, en, ru in S:
    print('\t\t\t{ "%s", "%s", "%s" },' % (k, esc(en), esc(ru)))
