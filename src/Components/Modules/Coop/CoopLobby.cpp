#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopPads.hpp"
#include "CoopLobby.hpp"
#include "CoopTexts.hpp"
#include "CoopRejoin.hpp"
#include "CoopSteam.hpp"
#include "CoopSaveShare.hpp"
#include "CoopScripts.hpp"
#include "CoopSplit.hpp"
#include "CoopInput.hpp"
#include "CoopLooks.hpp"
#include "CoopVideo.hpp"
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <random>

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12) // (mstcpip.h)
#endif

#pragma comment(lib, "iphlpapi.lib")

// The co-op lobby (design: local/cod4/LOBBY-PLAN.md), laid out like MW2 Enhanced's campaign lobby (owner 2026-11-28: "Сделай меню
// также, как на MW2"; MW2's src/menus.c, src/access.c and content/release/menus.menu):
//
// - Main menu: "Two-player online" and "Join a game" in a group of their own (MW2's Campaign page has them under Mission Select).
// - Two-player online -> the host's popup coop_host: From the checkpoint: <mission> (the newest playthrough's last co-op
//   checkpoint on this PC, save\coop\<playthrough>\progress.txt; MW2 Enhanced's Continue of a playthrough), Pick a save... (the
//   popup coop_saves: the newest four playthroughs, "<mission> - <the partners who played it>"; MW2's Pick a save), Continue:
//   <mission> (the host's own campaign progress, mis_01), New campaign, Mission select (coop_levels: the game's act pages, co-op
//   copies), Cancel -> the lobby.
//   Playthroughs (Coop.hpp SetSaveFolder): each has its own saves, so playing with another partner never overwrites one. The
//   lobby is on a playthrough (From the checkpoint, a picked save, or the last session's after it ended) or on a new one (New
//   campaign, Continue, Mission select: Start makes its key). The partner's coopPing lists the playthroughs it holds (key and
//   checkpoint tag); From the checkpoint moves the lobby to the newest one the partner holds on joining (not after a pick from the list).
//   Start from a checkpoint needs the same key and tag on both PCs ("Start: your partner does not have this save" / "... has
//   another checkpoint" otherwise: the partner's PC then offers to get the host's copy, popup coop_getsave, CoopSaveShare.cpp),
//   then coop_host <map> <key>/<save> <tag> <key> and both PCs load their own copy.
// - Join a game: the button's text turns into "Searching the network...", then the list popup coop_lobbies opens (the games
//   found, "(password)" on a locked one, and always the last rows "Enter an address..." and "Search again"). No auto-join.
// - The lobby coop_lobby (both PCs): left column Start: <state> / Ready / Mission select / Difficulty / Nickname / Access /
//   Password (the host's rows only on the host's PC); the mission's name, picture and description under it; the two players on
//   the right; the last event in yellow at the bottom right; Back (Esc) leaves.
//   MW2's rules: both players press Ready, the host presses Start; in password mode the lobby is locked until the password is
//   set (Start asks for it); the nickname row works on both PCs.
// Buttons run "uiScript coop_lobby_<action>"; the console command "coop_lobby <action> [arg]" runs the same (QA). Texts come from
// dvars ui_coop_* that the tick fills.
//
// The lobby has its own UDP socket: the host's on coop_port, a joining or searching player's on any free port, with
// SO_BROADCAST. Messages (text after 0xFFFFFFFF, like CoopNet's):
//   coopQuery <proto>                               searcher -> broadcast (every adapter) and 127.0.0.1, ports 28960 / coop_port
//   coopInfo <proto> <nonce> <map> <skill> <players> <pass> <nickhex>       host -> searcher
//   coopJoin <proto> <hash> <nickhex> <looks> <version> <files>   joiner -> host (hash = FNV-1a of "<nonce>:<password>", 0
//                                                   without password; looks: the looks add-on's fingerprint, "-" without it;
//                                                   version: the mod's, CoopNet::Version; files: CoopScripts::FilesHash)
//   coopJoinReply ok|full|proto|locked|badpass <nonce>|looks <the host's fingerprint>|version <the host's version>|
//                 files <the host's version>        host -> joiner
//   coopLobby <map> <skill> <hostready> <ready> <hostnickhex> <nickhex> <key>:<tag>|- <ff> <respawn> <looks mode>
//                                                   host -> joined player every 500 ms (from that playthrough's checkpoint; key
//                                                   "root" = save\coop itself; then the host's rows: friendly fire, If not
//                                                   revived, Change of looks)
//   coopPing <ready> <nickhex> <key>:<tag>,...|- <key>:<tag>|-   joined player -> host every second (ready flag, nickname, the
//                                                   playthroughs that PC holds with a checkpoint of this version of the mod: its
//                                                   newest 8, and the one the host's lobby is on when it holds that, however old;
//                                                   last, the host's checkpoint that list was made for: the move to the partner's newest
//                                                   playthrough waits for a list made for the lobby's current one)
//   coopSave...                                     the host's checkpoint to the partner, see CoopSaveShare.cpp
//   coopLeave                                       either way
//   coopGo <map> <skill> <key>                      host -> joined player for 1.5 s after Start (key: the session's, made at
//                                                   Start; the host's session takes only the player who sends it)
// Start: the host sets the chosen difficulty, closes the lobby socket and runs coop_host <map>; the joined player closes his and
// runs coop_connect <host>; CoopNet's handshake does the rest (coopConnect / coopAccept / coopLaunch).
// Who gets in (MW2 Enhanced's modver.c and access.c): a player with the same version of the mod and the same co-op files (the
// host's reply names its version; coop_version_check 0 on the host lets other versions with the same files in), with the
// password in password mode; the session then takes that player only (CoopNet's sessionKey).
//
// Back to the lobby (LOBBY-PLAN "Back to the lobby"; MW2 Spec Ops: a mission that ends puts the party back in the lobby): when a
// session ends, CoopNet calls OnSessionEnd. The host's PC hosts the lobby again on the mission of the session (a note says why,
// unless the host quit the mission himself); the partner's PC joins the host's lobby again by itself (for 60 s, the note shows how
// it goes), except when the partner quit the mission himself (main menu: he left the pair) or the host closed the game (a note on
// the main menu). The host lets the last session's partner (his IP) back in without the password until a player joins. Menus wait
// until this PC is out of the level and the game's main menu is up.
//
// A session that broke off goes on by itself (CoopRejoin.cpp; MW2 Enhanced's rejoin.c and rejoin_lobby_tick): the link was lost
// or a game error stopped the level. The host's lobby is ready and waits on the last checkpoint; the partner's game joins it
// again for 10 minutes and is ready; with the same checkpoint on both PCs (or none: the mission from its start) the host's
// lobby starts after 5 s. Either player stops the count with Ready or Back; a session that broke off within a minute of such
// a start is not started by itself again. After a crash, or a game closed in the lobby, the main menu asks at the next start
// (popup coop_rejoin): the host's lobby opens again, the partner joins the host again.

namespace Components
{
	namespace
	{
		constexpr int LOBBY_PROTO = 4; // 2: coopPing / coopLobby carry the co-op checkpoint tags; 3: with their playthroughs;
		                               // 4: coopJoin carries the looks add-on's fingerprint (CoopLooks::Fingerprint).
		                               // Not raised for coopJoin's version and files hash, coopGo's key and coopLobby's looks
		                               // mode: a game of another number is not listed at all (HandleFind), and the version in
		                               // coopJoin now says what differs.
		constexpr size_t MAX_SAVES = 8;    // playthroughs read for the lobby and sent in coopPing
		constexpr int SAVE_ROWS = 4;       // rows of the save list popup (MW2's had four)
		constexpr int DEFAULT_PORT = 28960;
		constexpr int MAX_FOUND = 4; // rows of the list popup (MW2's had three and the address row)
		constexpr ULONGLONG FIND_MS = 2500;

		// the campaign in the order of the game's mission select (levels.menu: an act page's offset = the mis_01 value that unlocks it)
		const char* const MISSIONS[] = { "killhouse", "cargoship", "coup", "blackout", "armada", "bog_a", "hunted", "ac130", "bog_b",
			"airlift", "aftermath", "village_assault", "scoutsniper", "sniperescape", "village_defend", "ambush", "icbm",
			"launchfacility_a", "launchfacility_b", "jeepride", "airplane" };
		constexpr int MISSION_COUNT = static_cast<int>(std::size(MISSIONS));
		const char* const SKILL_KEYS[] = { "MENU_RECRUIT", "MENU_REGULAR", "MENU_HARDENED", "MENU_VETERAN" };
		const char* const SKILL_COMMANDS[] = { "difficultyEasy", "difficultyMedium", "difficultyHard", "difficultyFu" };
		const char* const MENUS_TO_CLOSE_ON_JOIN[] = { "coop_lobbies", "coop_address", "coop_password", "coop_notice" };
		constexpr int JOIN_TRIES = 10;     // 5 s (a join request every 500 ms)
		constexpr int STEAM_JOIN_TRIES = 90; // 45 s for a host reached through Steam (MW2's JOIN_WAIT_S): two Steam clients look
		                                     // for a way past both routers first and fall back to Valve's relays after that
		constexpr ULONGLONG STEAM_FIND_MS = 8000; // the list waits this long for a Steam friend whose game says it hosts
		constexpr int REJOIN_TRIES = 120;  // 60 s: the partner's way back into the host's lobby after a session
		constexpr int BROKE_TRIES = 1200;  // 10 min: after one that broke off (the host's PC may have to start the game again)
		constexpr int GO_ON_SECONDS = 5;   // both back after a break: the host's lobby starts
		constexpr DWORD UI_MENU_TYPE = 0x1E209B4; // g_currentMenuType: 1 = UIMENU_MAIN
		constexpr DWORD CLIENT_STATE = 0x85BD7C;  // the client's connection state: 0 = none (no intro film, no level), 4 = in a level
		const char* const LEVEL_MENUS[] = { "coop_act_pre", "coop_act_one", "coop_act_two", "coop_act_three", "coop_act_ep", "coop_levels" };

		UINT GameCodePage()
		{
			return CoopNet::GameRussian() ? 1251 : 1252;
		}

		// UTF-8 to the game's code page (1251 in the Russian game, else 1252), any length
		std::string ToGame(const std::string& u8)
		{
			if (u8.empty())
				return u8;
			const int wn = MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, nullptr, 0);
			if (wn <= 0)
				return u8;
			std::wstring w(static_cast<size_t>(wn), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, w.data(), wn);
			const int n = WideCharToMultiByte(GameCodePage(), 0, w.c_str(), -1, nullptr, 0, "?", nullptr);
			if (n <= 0)
				return u8;
			std::string out(static_cast<size_t>(n), '\0');
			WideCharToMultiByte(GameCodePage(), 0, w.c_str(), -1, out.data(), n, "?", nullptr);
			out.resize(std::strlen(out.c_str()));
			return out;
		}

		// the game's code page (what its edit fields hold) to UTF-8
		std::string FromGame(const std::string& s)
		{
			if (s.empty())
				return s;
			const int wn = MultiByteToWideChar(GameCodePage(), 0, s.c_str(), -1, nullptr, 0);
			if (wn <= 0)
				return s;
			std::wstring w(static_cast<size_t>(wn), L'\0');
			MultiByteToWideChar(GameCodePage(), 0, s.c_str(), -1, w.data(), wn);
			const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
			if (n <= 0)
				return s;
			std::string out(static_cast<size_t>(n), '\0');
			WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
			out.resize(std::strlen(out.c_str()));
			return out;
		}

		// a text of cod4coop\localizedstrings (CoopTexts) in this game's language and code page
		std::string T(const char* key)
		{
			return CoopTexts::Game(key);
		}

		std::string Format(const char* key, const std::string& arg)
		{
			const std::string f = CoopTexts::GameFormat(key, "s");
			char buf[512];
			snprintf(buf, sizeof(buf), f.c_str(), arg.c_str());
			return buf;
		}

		std::string FormatInt(const char* key, int arg)
		{
			const std::string f = CoopTexts::GameFormat(key, "d");
			char buf[512];
			snprintf(buf, sizeof(buf), f.c_str(), arg);
			return buf;
		}

		std::string Translate(const char* key)
		{
			const char* s = Game::UI_SafeTranslateString(key);
			return s ? s : key;
		}

		std::string MissionKey(int index, const char* suffix = "")
		{
			return std::string("MENU_SP_") + Utils::String::ToUpper(MISSIONS[(index % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT]) + suffix;
		}

		std::string Hex(const std::string& s)
		{
			static const char* const d = "0123456789abcdef";
			std::string out;
			for (unsigned char c : s)
			{
				out += d[c >> 4];
				out += d[c & 15];
			}
			return out.empty() ? "-" : out;
		}

		std::string Unhex(const std::string& h)
		{
			std::string out;
			for (size_t i = 0; i + 1 < h.size(); i += 2)
			{
				const char pair[3] = { h[i], h[i + 1], 0 };
				out += static_cast<char>(std::strtol(pair, nullptr, 16));
			}
			return out;
		}

		std::uint32_t Fnv(const std::string& s)
		{
			std::uint32_t h = 2166136261u;
			for (unsigned char c : s)
			{
				h ^= c;
				h *= 16777619u;
			}
			return h;
		}

		std::uint32_t PassHash(std::uint32_t nonce, const std::string& pass)
		{
			return pass.empty() ? 0 : Fnv(std::to_string(nonce) + ":" + pass) | 1;
		}

		std::string DvarString(const Game::dvar_s* d)
		{
			return d && d->current.string ? d->current.string : "";
		}

		int DvarInt(const char* name, int fallback)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(name);
			if (!d)
				return fallback;
			if (d->type == Game::dvar_type::integer || d->type == Game::dvar_type::enumeration)
				return d->current.integer;
			if (d->type == Game::dvar_type::string && d->current.string)
				return std::atoi(d->current.string);
			if (d->type == Game::dvar_type::value)
				return static_cast<int>(d->current.value);
			if (d->type == Game::dvar_type::boolean)
				return d->current.enabled ? 1 : 0;
			return fallback;
		}

		enum class Mode { Off, Host, Client, Find };
		Mode mode = Mode::Off;
		SOCKET sock = INVALID_SOCKET;

		Game::dvar_s* ui_coop_password = nullptr;  // the host's session password (ASCII, typed in the game)
		Game::dvar_s* ui_coop_pwedit = nullptr;    // the password popup's field (Save copies it to ui_coop_password)
		Game::dvar_s* ui_coop_joinpass = nullptr;  // the password typed to join
		Game::dvar_s* ui_coop_address = nullptr;   // the address typed to join
		Game::dvar_s* ui_coop_nick = nullptr;      // the nickname popup's field, in the game's code page
		Game::dvar_s* ui_coop_pick = nullptr;      // the mission an act page picked

		// host
		int mapIndex = 0;
		int skill = 1;
		std::uint32_t nonce = 0;
		bool hostReady = false;
		bool accessPassword = false; // MW2's Access row: open / password
		Game::dvar_s* coop_friendlyfire = nullptr; // the host's Friendly fire row (saved; the session takes it at launch: CoopNet)
		bool remoteFriendlyFire = true;            // partner: the host's row, from coopLobby
		Game::dvar_s* coop_respawn = nullptr;      // the host's If not revived row (saved; CoopNet::Respawn)
		bool remoteRespawn = false;                // partner: the host's row, from coopLobby
		int remoteLooksMode = -1;                  // partner: the host's Change of looks row, from coopLobby (-1: not heard)
		struct Partner
		{
			bool joined = false;
			sockaddr_in addr{};
			std::string nick;
			bool ready = false;
			ULONGLONG lastSeen = 0;
			std::vector<std::string> holds; // the playthroughs the partner holds, "<key>:<tag>" (coopPing)
			bool heard = false;             // a coopPing came since the partner joined
			std::string checked;            // the checkpoint of this lobby that list was made for ("<key>:<tag>", "" = none)
		} partner;
		// continue a playthrough from its last co-op checkpoint (MW2 Enhanced's Continue of a playthrough): this PC's playthroughs
		// (save\coop\<key>\progress.txt, re-read every second, the newest first), the one the host's lobby is on and whether it
		// continues from its checkpoint, and on the partner's PC the playthrough and checkpoint the host's lobby continues from
		std::vector<Coop::Progress> saves;
		std::vector<Coop::Progress> splitSaves; // the split screen's own (MW2 Enhanced: a split screen goes on from a split screen's save)
		bool splitMenu = false;     // the host's popup (and its saves and act pages) was opened by the main menu's Split screen
		Coop::Progress progress;     // host: the lobby's playthrough's checkpoint
		bool haveProgress = false;
		ULONGLONG lastProgressRead = 0;
		bool resume = false;
		bool onSave = false;         // host: the lobby is on the playthrough saveKey (else Start makes a new one)
		std::string saveKey;
		bool savePicked = false;     // host: picked in the list or the last session's: not moved to the partner's newest
		bool autoMoved = false;      // host: the move to the partner's newest playthrough was decided for this partner
		std::string hostResumeToken; // partner: "<key>:<tag>" the host's lobby continues from, "" = none
		bool hostKeyHeld = false;    // partner: this PC has that playthrough (read by itself: it may be older than the newest
		bool hostTokenHeld = false;  // MAX_SAVES), and with that checkpoint the game can load
		std::string checkedToken;    // partner: the hostResumeToken those two were read for (coopPing echoes it)
		ULONGLONG lastLobbySend = 0;
		bool going = false;
		ULONGLONG goUntil = 0;
		ULONGLONG lastGoSend = 0;
		std::string goKey;           // host: the key of the session Start sets up (coopGo; CoopNet::SetSessionKey)

		// joining player
		sockaddr_in hostAddr{};
		std::uint32_t hostNonce = 0;
		std::string joinPass;
		bool joined = false;
		int joinTries = 0;
		ULONGLONG lastJoinSend = 0;
		ULONGLONG lastLobbyRecv = 0;
		ULONGLONG lastPingSend = 0;
		std::string hostNick;
		bool remoteHostReady = false;
		bool myReady = false;

		// searching player
		struct Found
		{
			sockaddr_in addr{};
			std::string nick;
			int map = 0;
			int skill = 1;
			int players = 1;
			bool pass = false;
			std::uint32_t nonce = 0;
		};
		std::vector<Found> found;
		ULONGLONG findStart = 0;
		int queriesSent = 0;
		int steamHosts = 0; // Steam friends whose games say they host (asked through Steam by this search)
		bool listShown = false;
		int pendingJoin = -1;

		// the main menu's Join row: "Join a game", "Searching the network...", "No games found", "Connecting..." (MW2's MW2COOP_JOIN)
		const char* joinLine = "T_JOIN_IDLE";
		ULONGLONG joinLineUntil = 0;

		std::string status;
		ULONGLONG lastUi = 0;

		// back to the lobby after a session
		bool afterLevel = false;       // the menus wait (pendingMenus) until this PC is out of the level and its main menu is up
		ULONGLONG afterLevelSince = 0;
		ULONGLONG outOfLevelSince = 0;
		std::vector<std::string> pendingMenus;
		std::string notice;            // the note popup's line (ui_coop_notice): why the session ended
		std::uint32_t rejoinIp = 0;    // host: the last session's partner (his IP) may come back without the password, until a player joins
		bool rejoining = false;        // partner: joining the host's lobby again after a session
		ULONGLONG goOnSince = 0;       // host: both are back after a break, the count to the start runs since then (0: not)
		bool goOnStarted = false;      // host: the count started the last session
		bool goOnHold = false;         // host: that session broke off at once: the host starts the next one
		ULONGLONG liveSince = 0;       // the running session's begin

		bool LevelRunning()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			return running && running->current.enabled;
		}

		const char* Addr(const sockaddr_in& a)
		{
			static char buf[64];
			snprintf(buf, sizeof(buf), "%s:%d", inet_ntoa(a.sin_addr), ntohs(a.sin_port));
			return buf;
		}

		bool SameAddr(const sockaddr_in& a, const sockaddr_in& b)
		{
			return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
		}

		// A name typed into the address field is looked up on its own thread: getaddrinfo can take seconds (a slow or missing DNS
		// server) and the menu would stand still. Tick hands the answer to Join; a newer request makes an older answer stale.
		struct Lookup
		{
			std::mutex lock;
			int request = 0;
			int answered = 0;
			bool found = false;
			std::string text;
			sockaddr_in addr{};
		};
		const std::shared_ptr<Lookup> lookup = std::make_shared<Lookup>();

		// 1: an address (out set), 0: not one, -1: a name to look up (out has the port)
		int ParseAddrNow(const std::string& text, sockaddr_in& out, std::string& name)
		{
			std::string host = text;
			int port = DEFAULT_PORT;
			const size_t colon = text.rfind(':');
			if (colon != std::string::npos)
			{
				host = text.substr(0, colon);
				port = std::atoi(text.c_str() + colon + 1);
			}
			while (!host.empty() && host.front() == ' ')
				host.erase(host.begin());
			while (!host.empty() && host.back() == ' ')
				host.pop_back();
			if (host.empty() || port <= 0 || port > 65535)
				return 0;
			out = {};
			out.sin_family = AF_INET;
			out.sin_port = htons(static_cast<u_short>(port));
			if (inet_pton(AF_INET, host.c_str(), &out.sin_addr) == 1)
				return 1;
			if (host.find_first_of(" \t/\\") != std::string::npos)
				return 0;
			name = host;
			return -1;
		}

		void StartLookup(const std::string& text, const std::string& name, const sockaddr_in& withPort)
		{
			int request;
			{
				std::lock_guard<std::mutex> hold(lookup->lock);
				request = ++lookup->request;
				lookup->text = text;
			}
			std::thread([state = lookup, request, name, withPort]
			{
				sockaddr_in out = withPort;
				addrinfo hints{};
				hints.ai_family = AF_INET;
				addrinfo* res = nullptr;
				const bool ok = getaddrinfo(name.c_str(), nullptr, &hints, &res) == 0 && res;
				if (ok)
					out.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
				if (res)
					freeaddrinfo(res);
				std::lock_guard<std::mutex> hold(state->lock);
				if (request != state->request)
					return;
				state->answered = request;
				state->found = ok;
				state->addr = out;
			}).detach();
		}

		int CoopPort()
		{
			const auto* d = Dvars::Functions::Dvar_FindVar("coop_port");
			return d && d->current.integer > 0 ? d->current.integer : DEFAULT_PORT;
		}

		void CloseSocket()
		{
			if (sock != INVALID_SOCKET)
				closesocket(sock);
			sock = INVALID_SOCKET;
		}

		bool OpenSocket(int port)
		{
			CloseSocket();
			WSADATA wsa;
			WSAStartup(MAKEWORD(2, 2), &wsa);
			sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			if (sock == INVALID_SOCKET)
				return false;
			u_long nb = 1;
			ioctlsocket(sock, FIONBIO, &nb);
			BOOL on = TRUE;
			setsockopt(sock, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof(on));
			// a request to a port nobody holds yet (the host's lobby while the partner comes back) must not turn the next recvfrom
			// into WSAECONNRESET
			BOOL reset = FALSE;
			DWORD bytes = 0;
			WSAIoctl(sock, SIO_UDP_CONNRESET, &reset, sizeof(reset), nullptr, 0, &bytes, nullptr, nullptr);
			// (a checkpoint's pieces arrive many at a time: CoopSaveShare)
			const int room = 256 * 1024;
			setsockopt(sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&room), sizeof(room));
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_addr.s_addr = htonl(INADDR_ANY);
			a.sin_port = htons(static_cast<u_short>(port));
			if (bind(sock, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == SOCKET_ERROR)
			{
				Coop::Log("lobby: bind to port %d failed %d", port, WSAGetLastError());
				CloseSocket();
				return false;
			}
			sockaddr_in b{};
			int bl = sizeof(b);
			getsockname(sock, reinterpret_cast<sockaddr*>(&b), &bl);
			Coop::Log("lobby: socket on port %d", ntohs(b.sin_port));
			return true;
		}

		void SendTo(const sockaddr_in& to, const std::string& text)
		{
			if (sock == INVALID_SOCKET || CoopNet::LinkCut())
				return;
			const std::string p = "\xff\xff\xff\xff" + text;
			if (CoopSteam::IsVirtual(to)) // (a Steam friend's address: through Steam, CoopSteam.cpp)
			{
				CoopSteam::Send(CoopSteam::LOBBY, to, p.data(), static_cast<int>(p.size()));
				return;
			}
			if (CoopSteam::NoDirect())
				return;
			sendto(sock, p.data(), static_cast<int>(p.size()), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
		}

		// the broadcast address of every IPv4 adapter that is up (LAN, Radmin, ...), plus 255.255.255.255 and 127.0.0.1
		std::vector<in_addr> QueryTargets()
		{
			std::vector<in_addr> out;
			in_addr a{};
			a.s_addr = INADDR_BROADCAST;
			out.push_back(a);
			a.s_addr = htonl(INADDR_LOOPBACK);
			out.push_back(a);
			ULONG size = 16 * 1024;
			std::vector<std::uint8_t> buf(size);
			auto* addrs = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
			if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, addrs,
				&size) != NO_ERROR)
				return out;
			for (auto* ad = addrs; ad; ad = ad->Next)
			{
				if (ad->OperStatus != IfOperStatusUp)
					continue;
				for (auto* u = ad->FirstUnicastAddress; u; u = u->Next)
				{
					const auto* sa = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
					if (!sa || sa->sin_family != AF_INET || u->OnLinkPrefixLength == 0 || u->OnLinkPrefixLength >= 32)
						continue;
					const std::uint32_t ip = ntohl(sa->sin_addr.s_addr);
					const std::uint32_t mask = u->OnLinkPrefixLength ? (0xFFFFFFFFu << (32 - u->OnLinkPrefixLength)) : 0;
					in_addr b{};
					b.s_addr = htonl(ip | ~mask);
					out.push_back(b);
				}
			}
			return out;
		}

		void SendQueries()
		{
			std::vector<int> ports = { DEFAULT_PORT };
			if (CoopPort() != DEFAULT_PORT)
				ports.push_back(CoopPort());
			if (queriesSent < 4) // (the LAN is asked for 2 s; Steam friends for longer, see Tick)
			{
				for (const in_addr& a : QueryTargets())
				{
					for (int port : ports)
					{
						sockaddr_in to{};
						to.sin_family = AF_INET;
						to.sin_addr = a;
						to.sin_port = htons(static_cast<u_short>(port));
						SendTo(to, "coopQuery " + std::to_string(LOBBY_PROTO));
					}
				}
			}
			// the Steam friends who play with the mod's Steam app now get the same question through Steam (its first packet also
			// begins the Steam session, MW2's HELLO, so a join after it does not wait for one)
			const std::vector<CoopSteam::Friend> friends = CoopSteam::PlayingFriends();
			steamHosts = 0;
			for (const CoopSteam::Friend& f : friends)
			{
				steamHosts += f.hosting ? 1 : 0;
				SendTo(CoopSteam::AddrOf(f.id), "coopQuery " + std::to_string(LOBBY_PROTO));
			}
			if (!queriesSent && CoopSteam::Up())
				Coop::Log("lobby: %d Steam friend(s) in the mod's Steam app asked through Steam, %d of them hosting", static_cast<int>(friends.size()),
					steamHosts);
			queriesSent++;
		}

		// the UI dvars are refreshed every 100 ms: set one only when its text changes (each set is a log line with developer 1)
		std::unordered_map<std::string, std::string> uiValues;
		void SetDvar(const char* name, const std::string& value)
		{
			auto it = uiValues.find(name);
			if (it != uiValues.end() && it->second == value && Dvars::Functions::Dvar_FindVar(name))
				return;
			uiValues[name] = value;
			Dvars::Functions::Dvar_SetStringByName(name, value.c_str());
		}

		// the looks add-on's Change of looks row (the host's online lobby and the split screen's; ui_coop_looks_here "1" shows it:
		// the add-on is there). hostMode: on the partner's PC, the host's row as coopLobby gave it (a line the partner reads, as
		// the mission panel's friendly fire: the session plays with the host's); -1: this PC's own.
		void LooksRow(const char* lineDvar, int hostMode = -1)
		{
			static const char* const KEYS[] = { "T_LOOKS_MODE_OFF", "T_LOOKS_MODE_ONCE", "T_LOOKS_MODE_EACH" };
			SetDvar(lineDvar, T(KEYS[hostMode >= 0 && hostMode <= 2 ? hostMode : CoopLooks::Mode()]));
			SetDvar("ui_coop_looks_here", CoopLooks::Active() ? "1" : "0");
		}

		// Start was pressed (host) or arrived (partner): the lobby keeps showing what was agreed until the level replaces it
		bool launching = false;

		void SetJoinLine(const char* key, ULONGLONG holdMs = 0)
		{
			joinLine = key;
			joinLineUntil = holdMs ? GetTickCount64() + holdMs : 0;
		}

		std::string HostPassword()
		{
			return DvarString(ui_coop_password);
		}

		// the password a joiner must know: none in open mode; in password mode the set one (empty = locked for everyone)
		bool Locked()
		{
			return accessPassword && HostPassword().empty();
		}

		// the host's campaign progress: mis_01 = how many missions of the list are open (the game's levels.menu shows a mission
		// when mis_01 >= its offset); the next one to play is MISSIONS[mis_01], at most the last
		int ContinueIndex()
		{
			const int m = DvarInt("mis_01", 0);
			if (m <= 0)
				return -1;
			return m >= MISSION_COUNT ? MISSION_COUNT - 1 : m;
		}

		int MissionIndex(const std::string& map);
		bool ResumeMatches();

		// a playthrough's checkpoint as the lobby messages name it: "<key>:<tag>", key "root" for save\coop itself
		std::string Token(const Coop::Progress& p)
		{
			return (p.key.empty() ? "root" : p.key) + ":" + p.tag;
		}

		bool Holds(const std::vector<std::string>& holds, const std::string& token)
		{
			return !token.empty() && std::find(holds.begin(), holds.end(), token) != holds.end();
		}

		bool HoldsKey(const std::vector<std::string>& holds, const std::string& key)
		{
			const std::string k = (key.empty() ? "root" : key) + ":";
			return std::any_of(holds.begin(), holds.end(), [&](const std::string& h) { return h.compare(0, k.size(), k) == 0; });
		}

		// this PC's playthroughs with a checkpoint the game can load (from this version of the mod's scripts), the newest first, and
		// on the partner's PC the one the host's lobby continues from when this PC holds it (however old)
		std::vector<std::string> OwnHolds()
		{
			std::vector<std::string> out;
			for (const Coop::Progress& p : saves)
			{
				if (p.current)
					out.push_back(Token(p));
			}
			if (hostTokenHeld && !Holds(out, hostResumeToken))
				out.push_back(hostResumeToken);
			return out;
		}

		bool PartnerHoldsKey(const std::string& key)
		{
			return HoldsKey(partner.holds, key);
		}

		bool OwnHoldsKey(const std::string& tokenKey)
		{
			return hostKeyHeld || HoldsKey(OwnHolds(), tokenKey == "root" ? "" : tokenKey);
		}

		// the partners who played a playthrough, in the game's code page: "A, B" (a checkpoint from before member lines: its "peer",
		// already in the game's code page)
		std::string MemberNames(const Coop::Progress& p)
		{
			std::string out;
			for (const std::string& m : p.members)
				out += (out.empty() ? "" : ", ") + ToGame(m);
			return out.empty() ? p.peer : out;
		}

		// when a playthrough's last checkpoint was taken, as Windows writes dates and times here
		std::string SaveDate(const Coop::Progress& p)
		{
			SYSTEMTIME utc{}, t{};
			char date[40] = {}, time[40] = {};
			if (!FileTimeToSystemTime(&p.time, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &t))
				return "";
			GetDateFormatA(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &t, nullptr, date, sizeof(date));
			GetTimeFormatA(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &t, nullptr, time, sizeof(time));
			return std::string(date) + " " + time;
		}

		void UpdateUi()
		{
			// what this PC's lobby is doing (QA waits for it: waitdvar ui_coop_state host / lobby)
			SetDvar("ui_coop_state", mode == Mode::Host ? "host" : mode == Mode::Find ? "find"
				: mode == Mode::Client ? (joined ? "lobby" : rejoining ? "rejoining" : "joining") : "off");
			if (launching)
			{
				SetDvar("ui_coop_status", status);
				return;
			}
			const bool isHost = mode == Mode::Host;
			const bool inLobby = isHost || (mode == Mode::Client && joined);
			const int map = (mapIndex % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT;

			// main menu and the host popup
			SetDvar("ui_coop_join_line", T(joinLine));
			const int cont = ContinueIndex();
			SetDvar("ui_coop_cancontinue", cont >= 0 ? "1" : "0");
			SetDvar("ui_coop_continue_line", cont >= 0 ? Format("T_CONTINUE", Translate(MissionKey(cont).c_str())) : "");
			SetDvar("ui_coop_host_title", T(splitMenu ? "COOP_MENU_SPLIT" : "COOP_MENU_ONLINE"));
			// the newest playthrough (From the checkpoint) and the list of the newest four (Pick a save)
			const auto& rows = splitMenu ? splitSaves : saves;
			const int resumeMap = !rows.empty() ? MissionIndex(rows[0].map) : -1;
			SetDvar("ui_coop_canresume", resumeMap >= 0 ? "1" : "0");
			// (a checkpoint from other script files cannot be loaded: the row offers its mission from the start)
			SetDvar("ui_coop_resume_line", resumeMap >= 0 ? Format(rows[0].current ? "T_RESUME" : "T_RESUME_OLD",
				Translate(MissionKey(resumeMap).c_str())) : "");
			for (int i = 0; i < SAVE_ROWS; i++)
			{
				std::string line;
				const int m = i < static_cast<int>(rows.size()) ? MissionIndex(rows[i].map) : -1;
				if (m >= 0)
				{
					// (in split screen both always play here: when it was played tells the saves apart)
					const std::string names = splitMenu ? SaveDate(rows[i]) : MemberNames(rows[i]);
					line = Translate(MissionKey(m).c_str()) + " - " + (names.empty() ? T("T_SAVE_NOBODY") : names) +
						(rows[i].current ? "" : T("T_SAVE_OLD"));
				}
				SetDvar(Utils::String::VA("ui_coop_save%d", i), line);
			}
			// the lobby continues from a checkpoint: the host's choice; on the partner's PC the host says so in coopLobby
			const bool fromCheckpoint = isHost ? resume && haveProgress : mode == Mode::Client && joined && !hostResumeToken.empty();
			SetDvar("ui_coop_resume_on", fromCheckpoint ? "1" : "0");

			// the mission panel (from a checkpoint: who played the playthrough)
			SetDvar("ui_coop_map", MISSIONS[map]);
			SetDvar("ui_coop_mission_name", Translate(MissionKey(map).c_str()));
			std::string desc = fromCheckpoint ? T(!isHost || progress.current ? "T_MISSION_CHECKPOINT" : "T_MISSION_CHECKPOINT_OLD") :
				Translate(MissionKey(map, "_DESC").c_str());
			if (isHost && onSave && haveProgress && !MemberNames(progress).empty())
				desc += "\n" + Format("T_PLAYED_WITH", MemberNames(progress));
			SetDvar("ui_coop_mission_desc", desc);
			SetDvar("ui_coop_skill_line", Format("T_SKILL", Translate(SKILL_KEYS[skill & 3])));
			SetDvar("ui_coop_skill_name", Translate(SKILL_KEYS[skill & 3]));
			const bool ffOn = isHost ? !coop_friendlyfire || coop_friendlyfire->current.enabled : remoteFriendlyFire;
			SetDvar("ui_coop_ff_line", T(ffOn ? "T_FF_ON" : "T_FF_OFF"));
			SetDvar("ui_coop_ff_name", T(ffOn ? "T_ON" : "T_OFF"));
			const bool back = isHost ? coop_respawn && coop_respawn->current.enabled : remoteRespawn;
			SetDvar("ui_coop_down_line", T(back ? "T_DOWN_BACK" : "T_DOWN_FAIL"));
			SetDvar("ui_coop_down_name", T(back ? "T_DOWN_BACK_NAME" : "T_DOWN_FAIL_NAME"));
			LooksRow("ui_coop_looks_line", isHost ? -1 : remoteLooksMode);
			// (the partner's lobby shows the host's row once it heard it)
			SetDvar("ui_coop_looks_host", !isHost && mode == Mode::Client && joined && remoteLooksMode >= 0 ? "1" : "0");
			SetDvar("ui_coop_ishost", isHost ? "1" : "0");

			// the left column
			const bool myR = isHost ? hostReady : myReady;
			const bool otherHere = isHost ? partner.joined : inLobby;
			const bool otherR = isHost ? partner.ready : remoteHostReady;
			// (continuing from a checkpoint needs the same playthrough and checkpoint on both PCs: MW2 Enhanced blocked the start the
			// same way): "did not play this save" when the other PC has no such playthrough, else "has another checkpoint"
			const char* differs = nullptr;
			if (fromCheckpoint && isHost && progress.current && !ResumeMatches())
				differs = PartnerHoldsKey(progress.key) ? "T_START_NO_CHECKPOINT" : "T_START_NOT_HELD";
			else if (fromCheckpoint && !isHost && !Holds(OwnHolds(), hostResumeToken))
				differs = "T_START_YOU_LACK";
			// (the host's checkpoint is on its way to the partner: CoopSaveShare)
			const int share = isHost ? (differs ? CoopSaveShare::Sent() : -1) : CoopSaveShare::Got();
			SetDvar("ui_coop_cangetsave", !isHost && inLobby && CoopSaveShare::CanGet() ? "1" : "0");
			const char* start;
			if (!otherHere)
				start = "T_START_NEED_PARTNER";
			else if (differs)
				start = differs;
			else if (myR && otherR)
				start = isHost ? (Locked() ? "T_START_NEED_PW" : "T_START_GO") : "T_START_HOST";
			else if (myR)
				start = "T_START_WAIT_PARTNER";
			else if (otherR)
				start = "T_START_WAIT_YOU";
			else
				start = "T_START_WAIT_BOTH";
			SetDvar("ui_coop_start_line", going ? T("T_STARTING") : share >= 0 ? FormatInt(isHost ? "T_START_SENDING" : "T_START_GETTING", share) : T(start));
			SetDvar("ui_coop_canstart", isHost && !going && !std::strcmp(start, "T_START_GO") ? "1" : "0");
			SetDvar("ui_coop_ready_line", T(myR ? "T_READY_UNSET" : "T_READY_SET"));
			const std::string me = ToGame(CoopNet::OwnNickUtf8());
			SetDvar("ui_coop_nick_line", Format("T_NICK", me));
			SetDvar("ui_coop_access_line", T(accessPassword ? "T_ACCESS_PASSWORD" : "T_ACCESS_OPEN"));
			SetDvar("ui_coop_pwmode", accessPassword ? "1" : "0");
			SetDvar("ui_coop_pw_line", T(HostPassword().empty() ? "T_PW_UNSET" : "T_PW_SET"));

			// the players on the right: player 1 is the host on both PCs
			const std::string p1 = isHost ? me : ToGame(hostNick);
			const bool p1Ready = isHost ? hostReady : remoteHostReady;
			const bool p2Here = isHost ? partner.joined : inLobby;
			const std::string p2 = isHost ? ToGame(partner.nick) : me;
			const bool p2Ready = isHost ? partner.ready : myReady;
			SetDvar("ui_coop_p1_name", p1);
			SetDvar("ui_coop_p1_role", T("T_ROLE_HOST"));
			SetDvar("ui_coop_p1_state", T(p1Ready ? "T_STATE_READY" : "T_STATE_NOTREADY"));
			SetDvar("ui_coop_p1_ready", p1Ready ? "1" : "0");
			SetDvar("ui_coop_p2_here", p2Here ? "1" : "0");
			SetDvar("ui_coop_p2_name", p2Here ? p2 : T("T_WAITING"));
			SetDvar("ui_coop_p2_role", p2Here ? T("T_ROLE_PARTNER") : "");
			SetDvar("ui_coop_p2_state", p2Here ? T(p2Ready ? "T_STATE_READY" : "T_STATE_NOTREADY") : "");
			SetDvar("ui_coop_p2_ready", p2Here && p2Ready ? "1" : "0");

			SetDvar("ui_coop_status", status);
			SetDvar("ui_coop_notice", notice);
			SetDvar("ui_coop_rejoining", rejoining && mode == Mode::Client && !joined ? "1" : "0");
			for (int i = 0; i < MAX_FOUND; i++)
			{
				std::string line;
				if (i < static_cast<int>(found.size()))
				{
					const Found& f = found[i];
					line = ToGame(f.nick) + " - " + Translate(MissionKey(f.map).c_str()) + (f.pass ? T("T_LOCK") : "") +
						(CoopSteam::IsVirtual(f.addr) ? " [Steam]" : "");
				}
				SetDvar(Utils::String::VA("ui_coop_found%d", i), line);
			}
		}

		void SetStatus(const std::string& s)
		{
			if (s == status)
				return;
			status = s;
			Coop::Log("lobby: status: %s", s.c_str());
		}

		void ForgetLookup()
		{
			std::lock_guard<std::mutex> hold(lookup->lock);
			lookup->request++;
		}

		void Stop()
		{
			ForgetLookup(); // (a name still being looked up joins nothing after a cancel)
			CloseSocket();
			mode = Mode::Off;
			partner = {};
			joined = false;
			going = false;
			hostReady = myReady = remoteHostReady = false;
			CoopSaveShare::Reset();
			rejoinIp = 0;
			rejoining = false;
		}

		void SendLobby()
		{
			if (!partner.joined)
				return;
			// (the last fields, the host's friendly fire, If not revived and Change of looks rows, are newer: an older partner does
			// not read them)
			SendTo(partner.addr, Utils::String::VA("coopLobby %d %d %d %d %s %s %s %d %d %d", mapIndex, skill, hostReady ? 1 : 0, partner.ready ? 1 : 0,
				Hex(CoopNet::OwnNickUtf8()).c_str(), Hex(partner.nick).c_str(), resume && haveProgress && progress.current ? Token(progress).c_str() : "-",
				!coop_friendlyfire || coop_friendlyfire->current.enabled ? 1 : 0, coop_respawn && coop_respawn->current.enabled ? 1 : 0,
				CoopLooks::Mode()));
		}

		void SendPing()
		{
			// (a checkpoint from other script files is no checkpoint for the lobby: the game would refuse to load it)
			std::string list;
			for (const std::string& h : OwnHolds())
				list += (list.empty() ? "" : ",") + h;
			SendTo(hostAddr, Utils::String::VA("coopPing %d %s %s %s", myReady ? 1 : 0, Hex(CoopNet::OwnNickUtf8()).c_str(),
				list.empty() ? "-" : list.c_str(), checkedToken.empty() ? "-" : checkedToken.c_str()));
		}

		// the lobby's playthrough's checkpoint from the list (it may be gone: the lobby then starts a new playthrough)
		void FindLobbySave()
		{
			haveProgress = false;
			progress = {};
			if (!onSave)
				return;
			for (const Coop::Progress& p : saves)
			{
				if (p.key == saveKey)
				{
					progress = p;
					haveProgress = true;
					return;
				}
			}
			// (not among the newest MAX_SAVES: read it by itself)
			haveProgress = Coop::ReadProgress(saveKey, progress);
		}

		// this PC's playthroughs, read again every second (a session in between writes a new checkpoint)
		void RefreshProgress(ULONGLONG now)
		{
			if (now - lastProgressRead < 1000)
				return;
			lastProgressRead = now;
			saves = Coop::ListProgress(MAX_SAVES);
			splitSaves = Coop::ListProgress(SAVE_ROWS, true);
			FindLobbySave();
			if (!haveProgress)
				resume = false;
			// partner: the host's playthrough, read by itself
			hostKeyHeld = hostTokenHeld = false;
			checkedToken = mode == Mode::Client ? hostResumeToken : "";
			const size_t colon = hostResumeToken.find(':');
			if (mode == Mode::Client && colon != std::string::npos)
			{
				const std::string key = hostResumeToken.substr(0, colon);
				Coop::Progress p;
				hostKeyHeld = Coop::ReadProgress(key == "root" ? "" : key, p);
				hostTokenHeld = hostKeyHeld && p.current && Token(p) == hostResumeToken;
			}
		}

		// the lobby goes on with a playthrough: from its checkpoint (its mission and difficulty) when it has one
		void UseSave(const Coop::Progress& p, bool picked);

		// the host continues from the checkpoint and the partner holds the same playthrough and checkpoint: both PCs can load it
		bool ResumeMatches()
		{
			return resume && haveProgress && progress.current && partner.joined && Holds(partner.holds, Token(progress));
		}

		// From the checkpoint (not a pick from the list): once the partner's list is known, the lobby moves to the newest
		// playthrough the partner holds, when the partner does not hold the one it is on (MW2 Enhanced: the lobby moves to the
		// partner's newest save)
		void MoveToPartnersSave()
		{
			if (autoMoved || !partner.joined || !partner.heard || !onSave || !resume || savePicked)
				return;
			// (only a list made after the partner knew which checkpoint this lobby is on: it then holds that one too, however old)
			if (partner.checked != (haveProgress && progress.current ? Token(progress) : ""))
				return;
			autoMoved = true;
			// (a playthrough the partner has played stays, also with another checkpoint or one from older scripts: run pt7, the
			// lobby left "Mission from the start" of their shared playthrough for another one)
			if (ResumeMatches() || PartnerHoldsKey(progress.key))
				return;
			for (const Coop::Progress& p : saves)
			{
				if (p.current && Holds(partner.holds, Token(p)))
				{
					Coop::Log("lobby: the partner holds the playthrough %s (%s): the lobby moves to it", p.key.empty() ? "root" : p.key.c_str(),
						p.tag.c_str());
					UseSave(p, false);
					return;
				}
			}
			Coop::Log("lobby: the partner holds none of this PC's playthroughs");
		}

		// an address in a text the player reads: a Steam friend's is "Steam: <name>" (the 240.x address says nothing)
		std::string Shown(const sockaddr_in& a)
		{
			return CoopSteam::IsVirtual(a) ? ToGame(CoopSteam::Label(a)) : std::string(Addr(a));
		}

		void Join(const sockaddr_in& addr, std::uint32_t n, const std::string& pass)
		{
			ForgetLookup(); // (this join, not a name looked up before it)
			if (!OpenSocket(0))
				return;
			if (CoopSteam::IsVirtual(addr) && !CoopSteam::Start())
				Coop::Log("lobby: the host's address is a Steam friend's and Steam is not there for this game");
			mode = Mode::Client;
			hostAddr = addr;
			hostNonce = n;
			joinPass = pass;
			joined = false;
			joinTries = 0;
			lastJoinSend = 0;
			myReady = false;
			remoteLooksMode = -1;
			SetJoinLine("T_JOIN_CONNECTING");
			SetStatus(Format("T_CONNECTING", Shown(addr)));
		}

		void SendReady()
		{
			SendTo(hostAddr, Utils::String::VA("coopReady %d %s", myReady ? 1 : 0, Hex(CoopNet::OwnNickUtf8()).c_str()));
		}

		void ShowNotice(const std::string& text);

		// the partner's way back into the host's lobby, under a note that says why
		void JoinAgain(const sockaddr_in& addr, std::uint32_t n, const std::string& pass, const std::string& why)
		{
			const sockaddr_in a = addr;
			const std::string p = pass;
			Stop();
			Join(a, n, p);
			rejoining = true;
			SetStatus(T("T_REJOINING"));
			ShowNotice(why);
		}

		// the host starts the session: coopGo to the partner for 1.5 s, then the level (Tick)
		void StartSession(ULONGLONG now)
		{
			going = true;
			goUntil = now + 1500;
			lastGoSend = 0;
			goOnStarted = false;
			// the session's key (CoopNet's sessionKey): 64 random bits, for this lobby's player only
			std::random_device rd;
			goKey = Utils::String::VA("%08x%08x", static_cast<unsigned>(rd()), static_cast<unsigned>(rd()));
			SetStatus(T("T_STARTING"));
		}

		// What a refusal's note says, the host's lobby's at a join or its session's at the connect (CoopNet's coopReject): the
		// note's line and the line under it. detail: the host's version (version, files, protocol) or its looks add-on's
		// fingerprint (looks).
		void RefusalTexts(const std::string& reason, const std::string& detail, std::string& line, std::string& under)
		{
			const std::string own = CoopNet::Version();
			if (reason == "COOP_WRONGLOOKS")
			{
				const bool hostOnly = CoopLooks::Fingerprint() == "-", hereOnly = detail == "-";
				line = T(hostOnly ? "T_LOOKS_JOIN_HOST" : hereOnly ? "T_LOOKS_JOIN_HERE" : "T_LOOKS_JOIN_OTHER");
				under = T(hostOnly ? "T_LOOKS_JOIN_HOST2" : hereOnly ? "T_LOOKS_JOIN_HERE2" : "T_LOOKS_JOIN_OTHER2");
			}
			else if (reason == "COOP_WRONGFILES")
			{
				line = T("T_FILES_JOIN");
				under = T("T_FILES_JOIN2");
			}
			else if (reason == "COOP_NOTINVITED")
			{
				line = T("T_NOTINVITED");
				under = T("T_NOTINVITED2");
			}
			else if (reason == "COOP_FULL")
			{
				line = T("T_FULL");
				under.clear();
			}
			else if (!detail.empty() && detail != own)
			{
				line = Format("T_VER_JOIN_FMT", detail);
				under = Format("T_VER_JOIN2_FMT", own);
			}
			else
			{
				line = T("T_PROTO");
				under = T("T_VER_SAME");
			}
		}

		// right after a session the menus wait until this PC is out of the level (Tick opens them), else the main menu that the
		// game opens on leaving it would close them
		void OpenMenu(const char* name)
		{
			if (afterLevel)
			{
				pendingMenus.erase(std::remove(pendingMenus.begin(), pendingMenus.end(), name), pendingMenus.end());
				pendingMenus.emplace_back(name);
				return;
			}
			Command::Execute(Utils::String::VA("openmenu %s", name), false);
		}

		// a join picked from the list popup (which closes on the pick, as MW2's does): when it fails, the list opens again with the
		// reason in its status line; a join from the address or password popup shows the reason in that popup, which stays open
		bool joinFromList = false;
		void JoinFailed(const std::string& why)
		{
			SetStatus(why);
			SetJoinLine("T_JOIN_IDLE");
			Stop();
			if (joinFromList)
				OpenMenu("coop_lobbies");
			joinFromList = false;
		}

		void CloseMenu(const char* name)
		{
			pendingMenus.erase(std::remove(pendingMenus.begin(), pendingMenus.end(), name), pendingMenus.end());
			Command::Execute(Utils::String::VA("closemenu %s", name), false);
		}

		// a note popup (coop_notice) with why something ended; the state line (ui_coop_status) shows under it
		void ShowNotice(const std::string& text)
		{
			notice = text;
			Coop::Log("lobby: note: %s", text.c_str());
			OpenMenu("coop_notice");
		}

		// Wrong passwords are limited (MW2 Enhanced access.c, its audit of 2026-11-18: any number of guesses a second): after PASS_TRIES
		// different wrong ones in a minute an address gets no answer for the rest of that minute; the log says it once. (A player
		// who does not know of the password yet sends an empty one first: that counts as one. The same wrong one sent again,
		// a join's resends, is not a new guess.)
		constexpr int PASS_TRIES = 6;
		struct PassGuess
		{
			std::uint32_t ip = 0, last = 0;
			ULONGLONG since = 0;
			int wrong = 0;
			bool said = false;
		} passGuess[8];
		int passGuessNext = 0;

		// a join with a password from this address: false while the address gets no answer (the right password then too: the
		// limit would not limit anything otherwise)
		bool PassTry(const sockaddr_in& from, std::uint32_t hash, bool right)
		{
			const ULONGLONG now = GetTickCount64();
			PassGuess* g = nullptr;
			for (PassGuess& one : passGuess)
			{
				if (one.since && one.ip == from.sin_addr.s_addr)
					g = &one;
			}
			if (g && now - g->since > 60000)
			{
				*g = PassGuess{};
				g = nullptr;
			}
			if (g && g->wrong > PASS_TRIES)
				return false;
			if (right)
				return true;
			if (!g)
			{
				g = &passGuess[passGuessNext];
				passGuessNext = (passGuessNext + 1) % static_cast<int>(std::size(passGuess));
				*g = PassGuess{};
				g->ip = from.sin_addr.s_addr;
				g->since = now ? now : 1;
			}
			else if (g->wrong && g->last == hash)
				return true;
			g->last = hash;
			if (g->wrong >= PASS_TRIES)
			{
				g->wrong = PASS_TRIES + 1;
				if (!g->said)
					Coop::Log("lobby: %d wrong passwords in a minute from one address: no answer to it for the rest of the minute", PASS_TRIES);
				g->said = true;
				return false;
			}
			g->wrong++;
			return true;
		}

		void HandleHost(const sockaddr_in& from, const std::string& cmd, std::istringstream& in)
		{
			if (cmd == "coopQuery")
			{
				SendTo(from, Utils::String::VA("coopInfo %d %u %d %d %d %d %s", LOBBY_PROTO, nonce, mapIndex, skill, partner.joined ? 2 : 1,
					accessPassword ? 1 : 0, Hex(CoopNet::OwnNickUtf8()).c_str()));
				return;
			}
			if (cmd == "coopJoin")
			{
				int proto = 0;
				std::uint32_t hash = 0;
				std::string nickHex, looks, version, files;
				in >> proto >> hash >> nickHex >> looks >> version >> files;
				if (proto != LOBBY_PROTO)
				{
					SendTo(from, "coopJoinReply proto");
					return;
				}
				// the same version of the mod and the same co-op files (MW2 Enhanced's join check; CoopNet's coopConnect checks them
				// again): the reply names the host's version. A request is sent every 500 ms: one log line per player and reason.
				if (!CoopNet::VersionAllowed(version) || files != CoopScripts::FilesHash())
				{
					const bool otherVersion = !CoopNet::VersionAllowed(version);
					static std::string logged;
					const std::string what = std::string(Addr(from)) + (otherVersion ? " v " + version.substr(0, 47) : " f " + files.substr(0, 32));
					if (what != logged)
					{
						logged = what;
						if (otherVersion)
							Coop::Log("lobby: a player with version %s of the mod (here %s) refused", version.empty() ? "unknown" : version.substr(0, 47).c_str(),
								CoopNet::Version().c_str());
						else
							Coop::Log("lobby: a player with other co-op files (hash %s, here %s) refused", files.substr(0, 32).c_str(),
								CoopScripts::FilesHash().c_str());
					}
					SendTo(from, Utils::String::VA("coopJoinReply %s %s", otherVersion ? "version" : "files", CoopNet::Version().c_str()));
					return;
				}
				// the looks add-on on both PCs or on neither, with the same catalog (MW2 Enhanced's join check: the level scripts and
				// the models each PC loads would differ); the player is told which PC has it
				if (looks != CoopLooks::Fingerprint())
				{
					Coop::Log("lobby: a player with the looks add-on %s (here %s) refused", looks.substr(0, 16).c_str(), CoopLooks::Fingerprint().c_str());
					SendTo(from, Utils::String::VA("coopJoinReply looks %s", CoopLooks::Fingerprint().c_str()));
					return;
				}
				if (partner.joined && !SameAddr(partner.addr, from))
				{
					SendTo(from, "coopJoinReply full");
					return;
				}
				const bool back = rejoinIp && from.sin_addr.s_addr == rejoinIp; // the last session's partner, coming back
				if (!partner.joined && Locked() && !back)
				{
					SendTo(from, "coopJoinReply locked");
					return;
				}
				if (accessPassword && !back)
				{
					const bool right = hash == PassHash(nonce, HostPassword());
					if (!PassTry(from, hash, right))
						return;
					if (!right)
					{
						SendTo(from, Utils::String::VA("coopJoinReply badpass %u", nonce));
						return;
					}
				}
				const bool fresh = !partner.joined;
				partner.joined = true;
				partner.addr = from;
				partner.nick = CoopNet::CleanNick(Unhex(nickHex));
				partner.lastSeen = GetTickCount64();
				if (fresh)
				{
					partner.ready = false;
					partner.holds.clear();
					partner.heard = false;
					autoMoved = false; // (a new partner: From the checkpoint may move to that partner's playthrough)
					if (CoopRejoin::Now() != CoopRejoin::HOST_WAIT) // (after a break until the session goes on)
						rejoinIp = 0;
					SetStatus(Format("T_JOINED", ToGame(partner.nick)));
					if (!notice.empty())
					{
						// the note said the partner was gone: a player is here again
						notice.clear();
						CloseMenu("coop_notice");
					}
				}
				SendTo(from, "coopJoinReply ok");
				SendLobby();
				return;
			}
			if (!partner.joined || !SameAddr(partner.addr, from))
				return;
			partner.lastSeen = GetTickCount64();
			if (cmd == "coopPing" || cmd == "coopReady")
			{
				int r = 0;
				std::string nickHex;
				std::string list;
				std::string checked;
				in >> r >> nickHex >> list >> checked;
				partner.checked = checked == "-" ? "" : checked;
				partner.ready = r != 0;
				// the playthroughs the partner holds: "<key>:<tag>,..." (its newest MAX_SAVES and the one this lobby is on)
				partner.holds.clear();
				if (list != "-")
				{
					std::istringstream items(list);
					std::string item;
					while (std::getline(items, item, ',') && partner.holds.size() < MAX_SAVES + 1) // (+ the one the lobby is on)
					{
						if (item.find(':') != std::string::npos)
							partner.holds.push_back(item);
					}
				}
				if (!partner.heard)
				{
					partner.heard = true;
					Coop::Log("lobby: the partner holds %d playthrough%s%s%s", static_cast<int>(partner.holds.size()),
						partner.holds.size() == 1 ? "" : "s", partner.holds.empty() ? "" : ": ", list == "-" ? "" : list.c_str());
					MoveToPartnersSave();
				}
				if (!nickHex.empty() && nickHex != "-")
				{
					const std::string n = CoopNet::CleanNick(Unhex(nickHex));
					if (!n.empty())
						partner.nick = n;
				}
			}
			else if (cmd == "coopLeave")
			{
				partner = {};
				SetStatus(T("T_PLAYERLEFT"));
			}
		}

		void HandleClient(const sockaddr_in& from, const std::string& cmd, std::istringstream& in)
		{
			if (!SameAddr(from, hostAddr))
				return;
			if (cmd == "coopJoinReply")
			{
				std::string what;
				in >> what;
				if (what == "ok")
				{
					if (!joined)
					{
						if (rejoining)
							Coop::Log("lobby: back in the host's lobby after %d request(s)", joinTries);
						const bool goOn = CoopRejoin::Now() == CoopRejoin::CLIENT_JOIN;
						joined = true;
						rejoining = false;
						notice.clear();
						joinFromList = false;
						lastLobbyRecv = GetTickCount64();
						SetJoinLine("T_JOIN_IDLE");
						SetStatus(goOn ? T("T_BACK_HERE") : "");
						if (goOn)
						{
							myReady = true;
							SendReady();
						}
						for (const char* m : MENUS_TO_CLOSE_ON_JOIN)
							CloseMenu(m);
						OpenMenu("coop_lobby");
					}
				}
				else if (what == "badpass")
				{
					std::uint32_t n = 0;
					in >> n;
					const sockaddr_in a = hostAddr;
					const bool hadPass = !joinPass.empty();
					Stop();
					hostAddr = a;
					hostNonce = n;
					pendingJoin = -2; // join hostAddr with the password typed next
					joinFromList = false;
					SetJoinLine("T_JOIN_IDLE");
					SetStatus(T(hadPass ? "T_BADPASS" : "T_NEEDPASS"));
					OpenMenu("coop_password");
				}
				else if (what == "looks")
				{
					std::string hostLooks;
					in >> hostLooks;
					const std::string own = CoopLooks::Fingerprint();
					Coop::Log("lobby: the host refused: the looks add-on there %s, here %s", hostLooks.substr(0, 16).c_str(), own.c_str());
					CoopRejoin::End("the looks add-on differs");
					// (the note's popup: what differs on its line, what to do on the status line under it; the address popup has one line)
					std::string line, under;
					RefusalTexts("COOP_WRONGLOOKS", hostLooks, line, under);
					JoinFailed(under);
					CloseMenu("coop_address");
					ShowNotice(line);
				}
				else if (what == "version" || what == "files")
				{
					// (the host's version, a word of the characters CoopNet::Version has: it goes into a menu line)
					std::string hostVersion, word;
					in >> hostVersion;
					for (const char c : hostVersion)
					{
						if (word.size() < 47 && (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-'))
							word += c;
					}
					Coop::Log("lobby: the host refused: %s (the host's mod is %s, this one %s)", what == "files" ? "other co-op files here" :
						"another version of the mod", word.empty() ? "unknown" : word.c_str(), CoopNet::Version().c_str());
					CoopRejoin::End(what == "files" ? "the co-op files differ" : "the mod's version differs");
					std::string line, under;
					RefusalTexts(what == "files" ? "COOP_WRONGFILES" : "COOP_WRONGVERSION", word, line, under);
					JoinFailed(under);
					CloseMenu("coop_address");
					ShowNotice(line);
				}
				else if (CoopRejoin::Now() != CoopRejoin::CLIENT_JOIN || what == "proto")
				{
					// (on the way back after a break "full" is asked again: the host's lobby may still hold this PC's last connection)
					JoinFailed(T(what == "full" ? "T_FULL" : what == "locked" ? "T_LOCKED" : "T_PROTO"));
				}
				return;
			}
			if (!joined)
				return;
			lastLobbyRecv = GetTickCount64();
			if (cmd == "coopLobby")
			{
				int r1 = 0, r2 = 0, ff = 1, back = 0, looksMode = -1;
				std::string h1, h2, tag;
				in >> mapIndex >> skill >> r1 >> r2 >> h1 >> h2 >> tag >> ff >> back >> looksMode;
				remoteFriendlyFire = ff != 0;
				remoteRespawn = back != 0;
				remoteLooksMode = looksMode >= 0 && looksMode <= 2 ? looksMode : -1;
				remoteHostReady = r1 != 0;
				hostResumeToken = tag == "-" || tag.find(':') == std::string::npos ? "" : tag;
				hostNick = CoopNet::CleanNick(Unhex(h1));
			}
			else if (cmd == "coopLeave")
			{
				CoopRejoin::End("the host left the lobby");
				SetStatus("");
				Stop();
				CloseMenu("coop_lobby");
				ShowNotice(T("T_HOSTLEFT"));
			}
			else if (cmd == "coopGo")
			{
				int m = 0, s = 1;
				std::string key;
				in >> m >> s >> key;
				SetStatus(T("T_STARTING"));
				SetDvar("ui_coop_start_line", T("T_STARTING"));
				launching = true;
				const std::string target = Addr(hostAddr);
				Stop();
				Coop::Log("lobby: start: connecting to %s for %s", target.c_str(), MISSIONS[(m % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT]);
				// the session's key from the host's lobby (CoopNet's sessionKey). QA (a test run, coop_qa_nokey 1): connect without
				// it, as a player who is not this lobby's would
				char qa[8];
				const auto* noKey = Dvars::Functions::Dvar_FindVar("coop_qa_nokey");
				if (noKey && noKey->current.enabled && GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
				{
					Coop::Log("lobby: QA: connecting without the session's key");
					key.clear();
				}
				CoopNet::SetSessionKey(key);
				Command::Execute(Utils::String::VA("coop_connect %s", target.c_str()), false);
			}
		}

		// the host's checkpoint to a partner who has not it (CoopSaveShare)
		void ShareMessage(const sockaddr_in& from, const std::string& packet)
		{
			if (mode == Mode::Host && partner.joined && SameAddr(partner.addr, from))
			{
				partner.lastSeen = GetTickCount64();
				const bool on = resume && haveProgress && progress.current;
				CoopSaveShare::OnPartnerPacket(packet, on ? Token(progress) : "", progress, [](const std::string& s) { SendTo(partner.addr, s); });
			}
			else if (mode == Mode::Client && joined && SameAddr(hostAddr, from))
			{
				lastLobbyRecv = GetTickCount64();
				CoopSaveShare::OnHostPacket(packet);
			}
		}

		void ShareTick()
		{
			// (a checkpoint of save\coop itself, from before playthroughs, has no folder of its own to land in)
			const bool lacks = !going && !hostResumeToken.empty() && checkedToken == hostResumeToken && !hostTokenHeld &&
				!Holds(OwnHolds(), hostResumeToken) && Coop::ValidPlaythroughKey(hostResumeToken.substr(0, hostResumeToken.find(':')));
			CoopSaveShare::Tick(hostResumeToken, lacks, hostNick, [](const std::string& s) { SendTo(hostAddr, s); });
			if (CoopSaveShare::TakeOffer())
			{
				const std::string key = hostResumeToken.substr(0, hostResumeToken.find(':'));
				SetDvar("ui_coop_getsave_1", Format("T_GETSAVE1", ToGame(hostNick)));
				SetDvar("ui_coop_getsave_2", T(OwnHoldsKey(key) ? "T_GETSAVE2_OTHER" : "T_GETSAVE2"));
				Coop::Log("lobby: the host's checkpoint %s is offered", hostResumeToken.c_str());
				OpenMenu("coop_getsave");
			}
			if (CoopSaveShare::TakeDone())
			{
				lastProgressRead = 0; // (the next tick reads it and tells the host)
				lastPingSend = 0;
				SetStatus(T("T_GETSAVE_DONE"));
			}
			if (CoopSaveShare::TakeFailed())
				SetStatus(T("T_GETSAVE_FAILED"));
		}

		void HandleFind(const sockaddr_in& from, const std::string& cmd, std::istringstream& in)
		{
			if (cmd != "coopInfo")
				return;
			Found f;
			int proto = 0, pass = 0;
			std::string nickHex;
			in >> proto >> f.nonce >> f.map >> f.skill >> f.players >> pass >> nickHex;
			if (proto != LOBBY_PROTO)
				return;
			f.addr = from;
			f.pass = pass != 0;
			f.nick = CoopNet::CleanNick(Unhex(nickHex));
			for (Found& g : found)
			{
				// the same host through two adapters (or broadcast and loopback): keep one row. Through Steam and by its address:
				// the address is kept (MW2: the direct way first, Steam for a host that cannot be reached)
				if (g.nonce == f.nonce)
				{
					if (CoopSteam::IsVirtual(g.addr) && !CoopSteam::IsVirtual(f.addr))
					{
						Coop::Log("lobby: a game found through Steam answers by its address too: the address is used");
						g.addr = f.addr;
					}
					return;
				}
			}
			if (static_cast<int>(found.size()) < MAX_FOUND)
				found.push_back(f);
		}

		namespace Split
		{
			extern bool open;
			void Tick(ULONGLONG now);
		}
		void RejoinTick(ULONGLONG now);
		void GoOnTick(ULONGLONG now);

		void Tick()
		{
			const ULONGLONG now = GetTickCount64();
			CoopSteam::SetHosting(mode == Mode::Host);
			{
				// "Join Game" on a hosting friend in Steam's friends list: that lobby is joined, from the main menu only
				sockaddr_in steamHost{};
				if (CoopSteam::TakeJoinRequest(steamHost))
				{
					if (mode == Mode::Off && !CoopNet::Active() && !LevelRunning() && !Split::open)
					{
						Coop::Log("lobby: joining the Steam friend's lobby");
						pendingJoin = -1;
						Join(steamHost, 0, "");
					}
					else
						Coop::Log("lobby: Steam's \"Join Game\" left alone: a lobby, a session or a level is open here");
				}
			}
			{
				// a name looked up for the address field: join it, unless another join began meanwhile
				std::unique_lock<std::mutex> hold(lookup->lock);
				if (lookup->answered && lookup->answered == lookup->request)
				{
					const bool resolved = lookup->found;
					const sockaddr_in addr = lookup->addr;
					const std::string text = lookup->text;
					lookup->answered = 0;
					lookup->request++; // (answered once)
					hold.unlock();
					if (resolved)
						Join(addr, 0, "");
					else
						SetStatus(Format("T_BADADDR", text));
					UpdateUi();
				}
			}
			Split::Tick(now);
			RejoinTick(now);
			if (mode != Mode::Off || !LevelRunning()) // (not in a mission: the folders are not listed every second while one runs)
				RefreshProgress(now);
			// single player's last save back in sv_lastSaveGame once no session and no level runs (Coop::KeepSoloLastSave)
			static ULONGLONG lastKeep = 0;
			if (now - lastKeep > 1000)
			{
				lastKeep = now;
				const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
				if (!CoopNet::Active() && (!running || !running->current.enabled) && !CoopVideo::Restoring())
					Coop::KeepSoloLastSave();
			}
			if (sock != INVALID_SOCKET)
			{
				char buf[2048];
				bool steam = false; // the socket's packets first, then the lobby's from Steam friends (their addresses are 240.x)
				for (;;)
				{
					if (sock == INVALID_SOCKET) // (a packet closed the lobby)
						break;
					sockaddr_in from{};
					int fl = sizeof(from);
					int len = 0;
					if (!steam)
					{
						len = recvfrom(sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fl);
						if (len <= 0)
						{
							steam = true;
							continue;
						}
						// (an address of the Steam range never comes from a real network: nobody passes for a Steam friend)
						if (CoopSteam::NoDirect() || CoopSteam::IsVirtual(from))
							continue;
					}
					else
					{
						len = CoopSteam::Receive(CoopSteam::LOBBY, buf, sizeof(buf) - 1, from);
						if (len <= 0)
							break;
					}
					if (len < 5 || *reinterpret_cast<std::uint32_t*>(buf) != 0xFFFFFFFF || CoopNet::LinkCut())
						continue;
					buf[len] = 0;
					std::istringstream in(std::string(buf + 4, len - 4));
					std::string cmd;
					in >> cmd;
					if (cmd.rfind("coopSave", 0) == 0)
					{
						ShareMessage(from, std::string(buf + 4, len - 4));
						continue;
					}
					if (mode == Mode::Host)
						HandleHost(from, cmd, in);
					else if (mode == Mode::Client)
						HandleClient(from, cmd, in);
					else if (mode == Mode::Find)
						HandleFind(from, cmd, in);
				}
			}

			if (mode == Mode::Host)
			{
				// (lastSeen is read from the clock while the packets are handled, after now: now - lastSeen would wrap to a huge
				// number when the clock ticked in between, a partner who just spoke counted as silent for 6 s; back_hquit guard1)
				if (partner.joined && now > partner.lastSeen + 6000)
				{
					partner = {};
					SetStatus(T("T_PLAYERLEFT"));
				}
				MoveToPartnersSave(); // (once per partner; also when From the checkpoint comes after the partner's list)
				GoOnTick(now);
				if (partner.joined && now - lastLobbySend > 500)
				{
					lastLobbySend = now;
					SendLobby();
				}
				if (going)
				{
					if (now - lastGoSend > 200)
					{
						lastGoSend = now;
						SendTo(partner.addr, Utils::String::VA("coopGo %d %d %s", mapIndex, skill, goKey.c_str()));
					}
					if (now >= goUntil)
					{
						const std::string map = MISSIONS[(mapIndex % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT];
						const int s = skill & 3;
						UpdateUi(); // the last look of the lobby ("Starting...") stays until the level loads
						// (decided before Stop: it forgets the partner, run bog4 lobby_resume started the mission from its start)
						const bool fromCheckpoint = ResumeMatches();
						// the playthrough the session saves into: the lobby's, else a new one
						std::string key = onSave && haveProgress ? progress.key : onSave ? saveKey : Coop::NewPlaythroughKey();
						launching = true;
						Stop();
						Coop::Log("lobby: start: hosting %s at difficulty %d%s, playthrough %s%s", map.c_str(), s, fromCheckpoint ? ", from the checkpoint" : "",
							key.empty() ? "root" : key.c_str(), onSave ? "" : " (new)");
						if (key.empty())
							key = "-";
						Command::Execute(SKILL_COMMANDS[s], true);
						CoopNet::SetSessionKey(goKey); // (the session takes this lobby's player only)
						goKey.clear();
						if (fromCheckpoint)
							Command::Execute(Utils::String::VA("coop_host %s %s %s %s", progress.map.c_str(), progress.LoadPath().c_str(), progress.tag.c_str(),
								key.c_str()), true);
						else
							Command::Execute(Utils::String::VA("coop_host %s - - %s", map.c_str(), key.c_str()), true);
					}
				}
			}
			else if (mode == Mode::Client)
			{
				if (!joined)
				{
					if (now - lastJoinSend > 500)
					{
						const int tries = !rejoining ? (CoopSteam::IsVirtual(hostAddr) ? STEAM_JOIN_TRIES : JOIN_TRIES) :
							CoopRejoin::Now() == CoopRejoin::CLIENT_JOIN ? BROKE_TRIES : REJOIN_TRIES;
						if (joinTries >= tries)
						{
							if (rejoining)
								Coop::Log("lobby: the host's lobby did not answer for %d s", tries / 2);
							CoopRejoin::End("no answer from the host's lobby");
							JoinFailed(rejoining ? T("T_REJOIN_FAILED") : Format("T_NOANSWER", Shown(hostAddr)));
						}
						else
						{
							lastJoinSend = now;
							joinTries++;
							SendTo(hostAddr, Utils::String::VA("coopJoin %d %u %s %s %s %s", LOBBY_PROTO, PassHash(hostNonce, joinPass),
								Hex(CoopNet::OwnNickUtf8()).c_str(), CoopLooks::Fingerprint().c_str(), CoopNet::Version().c_str(),
								CoopScripts::FilesHash().c_str()));
						}
					}
				}
				else
				{
					if (now - lastPingSend > 1000)
					{
						lastPingSend = now;
						SendPing();
					}
					ShareTick();
					if (now > lastLobbyRecv + 6000 && CoopRejoin::Now() == CoopRejoin::CLIENT_JOIN)
					{
						// (after a break, before the session goes on: the link broke again, or the host's game stopped; joined again)
						CloseMenu("coop_lobby");
						JoinAgain(hostAddr, hostNonce, joinPass, T("T_END_HOST_LOST"));
					}
					else if (now > lastLobbyRecv + 6000) // (not now - lastLobbyRecv: see partner.lastSeen above)
					{
						SetStatus("");
						Stop();
						CloseMenu("coop_lobby");
						ShowNotice(T("T_HOSTLEFT"));
					}
				}
			}
			else if (mode == Mode::Find)
			{
				// a Steam friend's game is asked through Steam, where a session takes seconds to begin: the friends are asked for
				// 12 s, and while a friend's game says it hosts and nothing is found yet, the list waits for it (8 s at most)
				const bool steamUp = CoopSteam::Up();
				if (queriesSent < (steamUp ? 24 : 4) && now - findStart >= static_cast<ULONGLONG>(queriesSent) * 500)
					SendQueries();
				if (now - findStart > (steamHosts > 0 && found.empty() ? STEAM_FIND_MS : FIND_MS) && !listShown)
				{
					// MW2: the list opens even when nothing answered; its rows below the games enter an address or search again
					listShown = true;
					SetStatus(found.empty() ? T("T_JOIN_NONE") : FormatInt("T_FOUND", static_cast<int>(found.size())));
					SetJoinLine(found.empty() ? "T_JOIN_NONE" : "T_JOIN_IDLE", found.empty() ? 4000 : 0);
					Coop::Log("lobby: %d game(s) answered", static_cast<int>(found.size()));
					OpenMenu("coop_lobbies");
				}
				// keep the socket a little longer for late answers; the list stays
				if (now - findStart > (steamUp ? 14000u : 6000u))
				{
					if (listShown && !found.empty())
						SetStatus(FormatInt("T_FOUND", static_cast<int>(found.size())));
					CloseSocket();
					mode = Mode::Off;
				}
			}
			if (joinLineUntil && now >= joinLineUntil)
			{
				joinLineUntil = 0;
				joinLine = "T_JOIN_IDLE";
			}

			// after a session: open the waiting menus once the level is gone and the game's main menu is up (UIMENU_MAIN; 3 s
			// without a level if the menu type says something else); given up after 30 s (another level was loaded instead)
			if (afterLevel)
			{
				const int menuType = *reinterpret_cast<int*>(UI_MENU_TYPE);
				if (LevelRunning())
					outOfLevelSince = 0;
				else if (!outOfLevelSince)
					outOfLevelSince = now;
				const bool ready = outOfLevelSince && now - outOfLevelSince >= (menuType == 1 ? 200u : 3000u);
				if (ready || now - afterLevelSince > 30000)
				{
					afterLevel = false;
					std::string names;
					for (const std::string& m : pendingMenus)
						names += " " + m;
					Coop::Log("lobby: %s (menu type %d):%s", ready ? "out of the level" : "still in a level after 30 s, dropped", menuType,
						names.empty() ? " no menus" : names.c_str());
					if (ready && !pendingMenus.empty())
					{
						UpdateUi(); // the texts before the menus draw
						// the game left the level to its title screen ("Press START"): the main menu goes under ours, so Back
						// and OK land in it
						OpenMenu("main_text");
						for (const std::string& m : pendingMenus)
							OpenMenu(m.c_str());
					}
					pendingMenus.clear();
				}
			}

			if (now - lastUi > 100)
			{
				lastUi = now;
				UpdateUi();
			}
		}

		bool StartHosting()
		{
			if (mode == Mode::Host)
				return true;
			Stop();
			if (!OpenSocket(CoopPort()))
			{
				SetStatus(FormatInt("T_PORTBUSY", CoopPort()));
				return false;
			}
			mode = Mode::Host;
			CoopSteam::Start(); // (Steam friends reach this lobby through Steam, when Steam is there)
			splitMenu = false;
			nonce = static_cast<std::uint32_t>(timeGetTime()) * 2654435761u | 1;
			const auto* gs = Dvars::Functions::Dvar_FindVar("g_gameskill");
			skill = gs ? (gs->current.integer & 3) : 1;
			hostReady = false;
			// a new lobby is on a new playthrough until a save is picked
			resume = false;
			onSave = false;
			savePicked = false;
			autoMoved = false;
			FindLobbySave();
			SetStatus(T(CoopSteam::Up() ? "T_HOSTWAIT_STEAM" : "T_HOSTWAIT"));
			return true;
		}

		int MissionIndex(const std::string& map)
		{
			for (int i = 0; i < MISSION_COUNT; i++)
			{
				if (!_stricmp(map.c_str(), MISSIONS[i]))
					return i;
			}
			return -1;
		}

		// a mission picked in the host popup or on a co-op act page: the lobby opens (or stays) on it
		void Pick(int index)
		{
			if (index < 0)
				return;
			const bool wasHosting = mode == Mode::Host;
			if (!StartHosting())
				return;
			mapIndex = index;
			resume = false; // (the "resume" action sets it again right after)
			if (wasHosting)
				hostReady = false; // MW2: a new operation needs everyone ready again
			for (const char* m : LEVEL_MENUS)
				CloseMenu(m);
			CloseMenu("coop_host");
			CloseMenu("coop_saves");
			if (!wasHosting)
				OpenMenu("coop_lobby");
		}

		void UseSave(const Coop::Progress& p, bool picked)
		{
			const int i = MissionIndex(p.map);
			if (i < 0)
				return;
			Pick(i);
			if (mode != Mode::Host)
				return;
			onSave = true;
			saveKey = p.key;
			savePicked = picked;
			progress = p;
			haveProgress = true;
			resume = true;
			skill = p.skill & 3;
			hostReady = false;
			const std::string where = p.key.empty() ? std::string("save\\coop") : "save\\coop\\" + p.key;
			if (p.current)
				Coop::Log("lobby: continuing the playthrough %s from the checkpoint %s (%s\\%s)", p.key.empty() ? "root" : p.key.c_str(), p.tag.c_str(),
					where.c_str(), p.save.c_str());
			else
				Coop::Log("lobby: the checkpoint %s of the playthrough %s is from other co-op script files (%s, here %s): %s from its start", p.tag.c_str(),
					p.key.empty() ? "root" : p.key.c_str(), p.scripts.empty() ? "unknown" : p.scripts.c_str(), CoopScripts::FilesHash().c_str(), p.map.c_str());
		}

		// the host's lobby again, on the last session's mission and playthrough, from its last checkpoint when it has one the game
		// can load (both PCs took it at the same tick); not moved to another playthrough when the partner comes back
		bool HostAgain(const std::string& map, const std::string& key)
		{
			Stop();
			if (!StartHosting())
				return false; // the port is busy
			const int i = MissionIndex(map);
			if (i >= 0)
				mapIndex = i;
			onSave = true;
			savePicked = true;
			saveKey = key;
			lastProgressRead = 0;
			RefreshProgress(GetTickCount64());
			const int at = haveProgress && progress.current ? MissionIndex(progress.map) : -1;
			if (at >= 0)
			{
				mapIndex = at;
				resume = true;
				skill = progress.skill & 3;
			}
			Coop::Log("lobby: the lobby is on the playthrough %s%s", saveKey.empty() ? "root" : saveKey.c_str(),
				resume ? Utils::String::VA(", from the checkpoint %s", progress.tag.c_str()) : "");
			return true;
		}

		// the host's lobby after a break: both back and ready on the same checkpoint: the session goes on in 5 s
		void GoOnTick(ULONGLONG now)
		{
			if (CoopRejoin::Now() != CoopRejoin::HOST_WAIT || going || launching || afterLevel)
			{
				goOnSince = 0;
				return;
			}
			const CoopRejoin::Info& session = CoopRejoin::Session();
			// the partner of that session: from the same address, or one who holds the playthrough (another address after a restart)
			const bool same = partner.joined && (partner.addr.sin_addr.s_addr == session.ip || (onSave && PartnerHoldsKey(saveKey)));
			// the checkpoint: the same one on both PCs, or none the game can load (the mission from its start)
			const bool match = !(resume && haveProgress && progress.current) || ResumeMatches();
			if (!partner.joined)
				SetStatus(T("T_BACK_WAIT"));
			else if (!same && partner.heard)
				SetStatus(T("T_BACK_OTHER"));
			if (!same || !partner.heard || !match || !hostReady || !partner.ready || goOnHold || Locked())
			{
				if (goOnSince)
				{
					Coop::Log("rejoin: the count stopped (partner %s, ready %d / %d)", partner.joined ? "here" : "gone", hostReady ? 1 : 0,
						partner.ready ? 1 : 0);
					if (partner.joined)
						SetStatus("");
				}
				goOnSince = 0;
				return;
			}
			if (!goOnSince)
			{
				goOnSince = now;
				Coop::Log("rejoin: the partner is back and ready (%s): the lobby starts in %d s", resume && haveProgress && progress.current ?
					progress.tag.c_str() : "no checkpoint", GO_ON_SECONDS);
			}
			const int left = GO_ON_SECONDS - static_cast<int>((now - goOnSince) / 1000);
			if (left > 0)
			{
				const std::string f = CoopTexts::GameFormat("T_BACK_GO", "sd");
				char buf[256];
				snprintf(buf, sizeof(buf), f.c_str(), ToGame(partner.nick).c_str(), left);
				SetStatus(buf);
				return;
			}
			goOnSince = 0;
			Coop::Log("rejoin: going on");
			StartSession(now);
			goOnStarted = true;
		}

		// after a crash (or a game closed in the lobby) in a session: the main menu asks once whether to go on (popup coop_rejoin)
		void OfferTick(ULONGLONG now)
		{
			static bool asked = false;
			static ULONGLONG since = 0;
			if (asked)
				return;
			if (!CoopLobby::AtMainMenu() || Coop::SaveDir().empty())
			{
				since = 0;
				return;
			}
			if (!since)
				since = now;
			if (now - since < 1500)
				return;
			asked = true;
			// (a QA run leaves such a record whenever the runner stops a game: asked only with coop_qa_rejoin 1)
			char qa[8];
			if (GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) && DvarInt("coop_qa_rejoin", 0) != 1)
				return;
			if (!CoopRejoin::TakeOffer())
				return;
			const CoopRejoin::Info& session = CoopRejoin::Session();
			SetDvar("ui_coop_rejoin_who", Format(session.host ? "T_REJOIN_WHO_PARTNER" : "T_REJOIN_WHO_HOST",
				session.nick.empty() ? "?" : ToGame(session.nick)));
			SetDvar("ui_coop_rejoin_ask", T(session.host ? "T_REJOIN_ASK_HOST" : "T_REJOIN_ASK_PARTNER"));
			OpenMenu("main_text"); // (under it: the game starts on its title screen)
			OpenMenu("coop_rejoin");
		}

		// the popup's Yes
		void GoOnAfterRestart()
		{
			const CoopRejoin::Info session = CoopRejoin::Session();
			CloseMenu("coop_rejoin");
			goOnHold = goOnStarted = false;
			if (session.host)
			{
				CoopRejoin::Set(CoopRejoin::HOST_WAIT, "the host opens the lobby again");
				if (!HostAgain(session.map, session.key))
				{
					ShowNotice(status); // the port is busy
					return;
				}
				rejoinIp = session.ip;
				hostReady = true;
				OpenMenu("coop_lobby");
				return;
			}
			CoopRejoin::Set(CoopRejoin::CLIENT_JOIN, "the partner joins the host again");
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_addr.s_addr = session.ip;
			a.sin_port = session.port;
			JoinAgain(a, 0, "", T("COOP_MENU_REJOIN_TITLE"));
		}

		// the session that runs, in CoopRejoin's record; the question after a crash
		void RejoinTick(ULONGLONG now)
		{
			if (!CoopNet::Active())
			{
				OfferTick(now);
				return;
			}
			if (CoopRejoin::Now() != CoopRejoin::LIVE)
				liveSince = now;
			static ULONGLONG last = 0;
			if (CoopRejoin::Now() == CoopRejoin::LIVE && now - last < 500)
				return;
			last = now;
			CoopRejoin::Info info;
			if (!CoopNet::PeerAddress(info.ip, info.port))
				return;
			const auto* mapname = Dvars::Functions::Dvar_FindVar("mapname");
			info.host = CoopNet::Role() == CoopNet::ROLE_HOST;
			info.nick = CoopNet::PeerNickUtf8();
			info.key = Coop::Playthrough();
			info.map = LevelRunning() && mapname && mapname->current.string ? mapname->current.string : CoopRejoin::Session().map;
			CoopRejoin::Live(info);
		}

		// a network session ended (see the top of the file and CoopLobby.hpp)
		bool SessionEnded(int role, const std::string& reason, bool remote, const std::string& map, std::uint32_t peerIp, std::uint16_t peerPort,
			const std::string& detail)
		{
			const bool host = role == CoopNet::ROLE_HOST;
			Coop::Log("lobby: session over: %s, %s by %s, map %s", host ? "host" : "partner", reason.c_str(), remote ? "the other PC" : "this PC",
				map.c_str());
			launching = false;
			const bool error = reason == "COOP_ERROR";
			const bool lost = reason == "COOP_TIMEOUT" || error; // it broke off: it goes on by itself (CoopRejoin)
			if (lost)
				CoopRejoin::Set(host ? CoopRejoin::HOST_WAIT : CoopRejoin::CLIENT_JOIN, reason.c_str());
			else
				CoopRejoin::End(reason.c_str());
			if (!remote && (reason == "COOP_QUIT" || reason == "COOP_STOPPED"))
				return false; // this game closes, or the console's coop_stop (the level goes on here alone)
			afterLevel = true;
			afterLevelSince = GetTickCount64();
			outOfLevelSince = 0;
			pendingMenus.clear();
			notice.clear();
			// The host refused this PC's connect (another version or other files, the looks add-on, not its lobby's player, a game
			// that is full): a note says why, and nothing is joined again. (It was "The host went back to the lobby" and a minute
			// of requests to a lobby that is not there.)
			if (!host && remote && (reason.rfind("COOP_WRONG", 0) == 0 || reason == "COOP_NOTINVITED" || reason == "COOP_FULL"))
			{
				std::string line, under;
				RefusalTexts(reason, detail, line, under);
				Stop();
				CloseMenu("coop_lobby");
				SetStatus(under);
				ShowNotice(line);
				return true;
			}
			if (host)
			{
				// the lobby again, on the mission of the session; the partner may come back (or another player join)
				if (!HostAgain(map, Coop::Playthrough()))
				{
					ShowNotice(status); // the port is busy
					return true;
				}
				rejoinIp = peerIp;
				if (lost)
				{
					goOnHold = goOnStarted && GetTickCount64() - liveSince < 60000;
					hostReady = !goOnHold;
					if (goOnHold)
						Coop::Log("rejoin: it broke off within a minute of the count's start: the host starts the next one");
				}
				goOnStarted = false;
				OpenMenu("coop_lobby");
				if (remote || reason != "COOP_LEFT") // (the host quit the mission himself: just the lobby)
					ShowNotice(T(error ? "T_END_ERROR" : lost ? "T_END_LOST" : reason == "COOP_QUIT" ? "T_END_PARTNER_QUIT" : "T_END_PARTNER_LEFT"));
				return true;
			}
			if (!remote && reason == "COOP_LEFT")
			{
				// the partner quit the mission himself: he left the pair (MW2: a partner who leaves goes to the main menu)
				Stop();
				afterLevel = false;
				return true;
			}
			if (remote && (reason == "COOP_QUIT" || reason == "COOP_STOPPED"))
			{
				Stop();
				SetStatus("");
				ShowNotice(T(reason == "COOP_QUIT" ? "T_END_HOST_QUIT" : "T_END_HOST_STOPPED"));
				return true;
			}
			// the host is back in his lobby (he quit the mission) or the link was lost: join his lobby again (its port is the one
			// the session used; he lets this IP in without the password)
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_addr.s_addr = peerIp;
			a.sin_port = peerPort;
			const bool sameHost = hostAddr.sin_addr.s_addr == peerIp;
			JoinAgain(a, sameHost ? hostNonce : 0, sameHost ? joinPass : "", T(error ? "T_END_ERROR" : lost ? "T_END_HOST_LOST" : "T_END_HOST_LEFT"));
			return true;
		}

		// ---- the split screen lobby (coop_split.menu; split screen phase F: MW2 Enhanced's split screen lobby) ----
		// The main menu's "Split screen" opens it: Start (once both players chose a device), Mission select, Difficulty, the
		// mission's panel, the two players on the right (player 1 plays in the top half, player 2 in the bottom one).
		// Devices, MW2's rules (mw2coop devices.c): polled every 30 ms while the lobby is open; the first device pressed plays
		// player 1, the next other one player 2; a gamepad's Back or the keyboard's Backspace gives that player's device back;
		// a key or button held when the lobby opened counts once it was let go; the keyboard counts only while the game's window
		// is in front, the mouse never (it works the menu). A press: a button, a trigger over 100, a stick past 20000.
		// Player 2 reads a gamepad only (CoopSplit's ReadPad2), so the keyboard and mouse are always player 1's: a keyboard
		// press after a gamepad took player 1 moves that gamepad to player 2.
		// Difficulty: each player's own (MW2 Enhanced's two rows, as the console game's two popups): the level plays the higher one
		// (g_gameskill), each player's own health, protection and the enemies' aim at him are his own (dvars coop_skill_p1 / p2,
		// maps\_coop.gsc skills_apply; damage: CoopSplit.cpp).
		// MW2 Enhanced's way in: the main menu's row opens the host's popup (From the checkpoint, Pick a save, Continue, New
		// campaign, Mission select), then this lobby. Each playthrough of the split screen has its own saves (save\coop\<key>, as
		// the online lobby's); From the checkpoint and Pick a save offer the split screen's only, and the online lobby its own.
		// Start: CoopSplit::Begin (coop_split 1, two players, player 1's and player 2's pads), the difficulty, then devmap <map>,
		// or loadgame of the playthrough's last checkpoint.
		// Back at the main menu after the levels: CoopSplit::End gives the dvars back.
		namespace Split
		{
			constexpr int KEYBOARD = -1, NONE = -2;
			constexpr int KBM2 = 5;        // player 2's keyboard and mouse (CoopInput: his own, or every one while player 1 is on a pad)
			bool open = false;
			int device[2] = { NONE, NONE }; // player 1: KEYBOARD or a gamepad's port; player 2: a gamepad's port or KBM2
			// with raw input (CoopInput): which keyboard pressed for player 1, and player 2's keyboard and mouse (nullptr: not
			// yet; CoopInput::All(): every one)
			HANDLE p1Keyboard = nullptr, p2Keyboard = nullptr, p2Mouse = nullptr;
			int map = 0;
			int skill[2] = { 1, 1 };  // each player's difficulty
			std::string eventKey;
			int eventArg = 0;
			bool starting = false;
			ULONGLONG lastPoll = 0, lastScan = 0;
			bool kbWas[256] = {}, kbHeld[256] = {};   // kbHeld: down when the lobby opened, not a press until let go
			DWORD padWas[4] = {}, padHeld[4] = {};
			bool padHere[4] = {};
			ULONGLONG menuSince = 0;   // the main menu without a level since (CoopSplit::End)
			ULONGLONG startedAt = 0;
			bool sawLevel = false;     // a level ran since Start
			bool onPlaythrough = false; // the lobby was opened on a save: Start goes on saving into its playthrough (else a new one)
			bool fromSave = false;     // Start loads its checkpoint (until another mission or difficulty is picked)
			Coop::Progress played;     // that save

			constexpr DWORD PAD_BACK = XINPUT_GAMEPAD_BACK;

			DWORD PadBits(const XINPUT_GAMEPAD& g)
			{
				const auto past = [](SHORT v) { return v > 20000 || v < -20000; };
				DWORD b = g.wButtons;
				if (g.bLeftTrigger > 100)
					b |= 0x10000;
				if (g.bRightTrigger > 100)
					b |= 0x20000;
				if (past(g.sThumbLX) || past(g.sThumbLY))
					b |= 0x40000;
				if (past(g.sThumbRX) || past(g.sThumbRY))
					b |= 0x80000;
				return b;
			}

			bool GameInFront()
			{
				DWORD pid = 0;
				const HWND w = GetForegroundWindow();
				return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId();
			}

			void Event(const char* key, int arg = 0)
			{
				eventKey = key;
				eventArg = arg;
				Coop::Log("split lobby: %s %d (player 1: %d, player 2: %d)", key, arg, device[0], device[1]);
			}

			std::string DeviceName(int d)
			{
				if (d == KBM2)
					return T(device[0] == KEYBOARD ? "T_SPLIT_KEYBOARD2" : "T_SPLIT_KEYBOARD");
				return d == KEYBOARD ? T("T_SPLIT_KEYBOARD") : FormatInt("T_SPLIT_PAD", d + 1);
			}

			// a key of a keyboard (raw input names it): the first device of all is player 1's; another keyboard than player 1's,
			// or any keyboard while player 1 is on a pad, is player 2's (MW2 Enhanced: "the next other device plays player 2")
			void KeyboardPress(HANDLE h)
			{
				if (starting)
					return;
				if (device[0] == NONE)
				{
					device[0] = KEYBOARD;
					p1Keyboard = h;
					Event("T_SPLIT_EV_KB");
					return;
				}
				if (device[0] == KEYBOARD && (h == p1Keyboard || !p1Keyboard))
					return;
				if (device[1] != NONE)
					return;
				device[1] = KBM2;
				if (device[0] == KEYBOARD)
				{
					p2Keyboard = h;
					p2Mouse = nullptr; // (his mouse: the next right click)
					Event("T_SPLIT_EV_KB2");
				}
				else
				{
					p2Keyboard = p2Mouse = CoopInput::All();
					Event("T_SPLIT_EV_KB2ALL");
				}
			}

			// a mouse's right button: player 2's mouse, once he took a keyboard of his own
			void MousePress(HANDLE m)
			{
				if (starting || device[1] != KBM2 || p2Mouse)
					return;
				p2Mouse = m;
				Event("T_SPLIT_EV_MOUSE2");
			}

			// Backspace on a keyboard: its player gives it back
			void KeyboardRelease(HANDLE h)
			{
				if (starting)
					return;
				if (device[1] == KBM2 && (p2Keyboard == CoopInput::All() || h == p2Keyboard))
				{
					device[1] = NONE;
					p2Keyboard = p2Mouse = nullptr;
					Event("T_SPLIT_EV_BACK2");
				}
				else if (device[0] == KEYBOARD && (h == p1Keyboard || !p1Keyboard))
				{
					device[0] = NONE;
					p1Keyboard = nullptr;
					Event("T_SPLIT_EV_BACK1");
				}
			}

			// a press of a device (KEYBOARD or a gamepad's port) that is not its Back / Backspace
			void Press(int d)
			{
				if (starting)
					return;
				if (d == KEYBOARD)
				{
					if (device[0] == KEYBOARD)
						return;
					if (device[0] == NONE)
					{
						device[0] = KEYBOARD;
						Event("T_SPLIT_EV_KB");
					}
					else if (device[1] == NONE)
					{
						device[1] = device[0]; // (player 2 reads only a gamepad)
						device[0] = KEYBOARD;
						Event("T_SPLIT_EV_MOVED", device[1] + 1);
					}
					return; // (both play on gamepads: the keyboard only works the menu)
				}
				if (device[0] == d || device[1] == d)
					return;
				if (device[0] == NONE)
				{
					device[0] = d;
					Event("T_SPLIT_EV_PAD1", d + 1);
				}
				else if (device[1] == NONE)
				{
					device[1] = d;
					Event("T_SPLIT_EV_PAD2", d + 1);
				}
			}

			// a device's Back (a gamepad) or Backspace (the keyboard): its player gives it back
			void Release(int d)
			{
				if (starting)
					return;
				for (int p = 0; p < 2; p++)
				{
					if (device[p] == d)
					{
						device[p] = NONE;
						Event(p ? "T_SPLIT_EV_BACK2" : "T_SPLIT_EV_BACK1");
					}
				}
			}

			void Poll(bool first)
			{
				const ULONGLONG now = GetTickCount64();
				// which ports have a gamepad: every 2 s (XInput stalls on empty ports)
				if (first || now - lastScan > 2000)
				{
					lastScan = now;
					for (int i = 0; i < 4; i++)
					{
						XINPUT_STATE s;
						padHere[i] = CoopPads::GetState(i, &s) == ERROR_SUCCESS;
						if (!padHere[i])
							padWas[i] = padHeld[i] = 0;
					}
				}
				for (int i = 0; i < 4; i++)
				{
					if (!padHere[i])
						continue;
					XINPUT_STATE s;
					if (CoopPads::GetState(i, &s) != ERROR_SUCCESS)
					{
						padHere[i] = false;
						padWas[i] = padHeld[i] = 0;
						continue;
					}
					const DWORD bits = PadBits(s.Gamepad);
					if (first)
						padHeld[i] = bits;
					padHeld[i] &= bits; // (let go: no longer held)
					const DWORD pressed = bits & ~padWas[i] & ~padHeld[i];
					padWas[i] = bits;
					if (pressed & PAD_BACK)
						Release(i);
					else if (pressed)
						Press(i);
				}
				if (CoopInput::Registered())
				{
					// each keyboard and mouse by itself (raw input: transitions only, no repeats)
					CoopInput::Press press;
					while (CoopInput::TakePress(press))
					{
						if (!press.down)
							continue;
						if (press.keyboard)
							press.code == VK_BACK ? KeyboardRelease(press.device) : KeyboardPress(press.device);
						else if (press.code == 2)
							MousePress(press.device);
					}
					return;
				}
				const bool front = GameInFront();
				for (int vk = 8; vk < 256; vk++) // (1..6: the mouse buttons and VK_CANCEL)
				{
					const bool down = front && (GetAsyncKeyState(vk) & 0x8000) != 0;
					if (first)
						kbHeld[vk] = down;
					if (!down)
						kbHeld[vk] = false;
					const bool pressed = down && !kbWas[vk] && !kbHeld[vk];
					kbWas[vk] = down;
					if (!pressed)
						continue;
					if (vk == VK_BACK)
						Release(KEYBOARD);
					else
						Press(KEYBOARD);
				}
			}

			bool Ready()
			{
				return device[0] != NONE && device[1] >= 0 && (device[1] != KBM2 || p2Mouse);
			}

			void UpdateUi()
			{
				SetDvar("ui_coop_split_start_line", starting ? Format("T_SPLIT_STARTING", Translate(MissionKey(map).c_str())) :
					T(Ready() ? "T_START_GO" : "T_START_NEED_DEVICES"));
				SetDvar("ui_coop_split_canstart", Ready() && !starting ? "1" : "0");
				const std::string level[2] = { Translate(SKILL_KEYS[skill[0] & 3]), Translate(SKILL_KEYS[skill[1] & 3]) };
				SetDvar("ui_coop_split_skill_line", Format("T_SKILL_P1", level[0]));
				SetDvar("ui_coop_split_skill2_line", Format("T_SKILL_P2", level[1]));
				SetDvar("ui_coop_split_skill_name", skill[0] == skill[1] ? level[0] : level[0] + " / " + level[1]);
				SetDvar("ui_coop_split_ff_line", T(!coop_friendlyfire || coop_friendlyfire->current.enabled ? "T_FF_ON" : "T_FF_OFF"));
				SetDvar("ui_coop_split_down_line", T(coop_respawn && coop_respawn->current.enabled ? "T_DOWN_BACK" : "T_DOWN_FAIL"));
				LooksRow("ui_coop_split_looks_line");
				SetDvar("ui_coop_split_map", MISSIONS[map]);
				SetDvar("ui_coop_split_mission_name", Translate(MissionKey(map).c_str()));
				SetDvar("ui_coop_split_mission_desc", fromSave ? T(played.current ? "T_MISSION_CHECKPOINT" : "T_MISSION_CHECKPOINT_OLD") :
					Translate(MissionKey(map, "_DESC").c_str()));
				const auto* boxes = Dvars::Functions::Dvar_FindVar("coop_split_boxes");
				const bool corners = boxes && boxes->current.enabled; // (CoopSplit: the views in opposite corners)
				for (int p = 0; p < 2; p++)
				{
					const int d = device[p];
					const std::string n = std::to_string(p + 1);
					SetDvar(("ui_coop_split_p" + n + "_half").c_str(), T(corners ? (p ? "COOP_SPLIT_BOTTOMRIGHT" : "COOP_SPLIT_TOPLEFT") :
						(p ? "COOP_SPLIT_BOTTOM" : "COOP_SPLIT_TOP")));
					SetDvar(("ui_coop_split_p" + n + "_set").c_str(), d != NONE ? "1" : "0");
					SetDvar(("ui_coop_split_p" + n + "_kind").c_str(), d == NONE ? "0" : d == KEYBOARD || d == KBM2 ? "1" : "2"); // his picture
					SetDvar(("ui_coop_split_p" + n + "_dev").c_str(), d != NONE ? DeviceName(d) : T(p ? "T_SPLIT_PRESS_PAD" : "T_SPLIT_PRESS"));
					SetDvar(("ui_coop_split_p" + n + "_hint").c_str(), d == NONE ? "" : T(d == KBM2 && !p2Mouse ? "T_SPLIT_CLICK_MOUSE" :
						d == KEYBOARD || d == KBM2 ? "T_SPLIT_CANCEL_KB" : "T_SPLIT_CANCEL_PAD"));
				}
				SetDvar("ui_coop_split_status", eventKey.empty() ? "" : eventArg ? FormatInt(eventKey.c_str(), eventArg) : T(eventKey.c_str()));
			}

			// on a mission (-1: the campaign's next one) of a new playthrough, or on a save
			void Open(int index, const Coop::Progress* save = nullptr)
			{
				if (mode == Mode::Find)
					Stop();
				onPlaythrough = fromSave = save != nullptr;
				played = save ? *save : Coop::Progress{};
				CloseMenu("coop_host");
				CloseMenu("coop_saves");
				for (const char* m : LEVEL_MENUS)
					CloseMenu(m);
				CoopSplit::End(); // (a split screen left over from levels that did not end at the main menu)
				open = true;
				starting = false;
				device[0] = device[1] = NONE;
				p1Keyboard = p2Keyboard = p2Mouse = nullptr;
				CoopInput::Register(); // (each keyboard and mouse by itself from now on)
				CoopInput::ClearPresses();
				eventKey.clear();
				const int cont = ContinueIndex();
				map = index >= 0 ? index : cont >= 0 ? cont : 0;
				const auto* gs = Dvars::Functions::Dvar_FindVar("g_gameskill");
				skill[0] = skill[1] = save ? save->skill & 3 : gs ? (gs->current.integer & 3) : 1;
				if (save && save->skill2 >= 0)
					skill[1] = save->skill2 & 3;
				std::memset(kbWas, 0, sizeof(kbWas));
				std::memset(padWas, 0, sizeof(padWas));
				Poll(true);
				UpdateUi();
				Coop::Log("split lobby: open on %s, difficulty %d / %d%s", MISSIONS[map], skill[0], skill[1], !save ? "" : Utils::String::VA(", playthrough %s, %s %s",
					save->key.c_str(), save->current ? "from the checkpoint" : "from its start, other co-op script files than the checkpoint", save->tag.c_str()));
				OpenMenu("coop_split");
			}

			void Leave()
			{
				if (open)
					Coop::Log("split lobby: left");
				open = false;
				starting = false;
			}

			void Pick(int index)
			{
				if (index < 0)
					return;
				map = index;
				fromSave = false;
				for (const char* m : LEVEL_MENUS)
					CloseMenu(m);
				Coop::Log("split lobby: mission %s", MISSIONS[map]);
			}

			void Start()
			{
				if (!open || starting || !Ready())
				{
					Coop::Log("split lobby: start refused (open %d, devices %d %d)", open ? 1 : 0, device[0], device[1]);
					return;
				}
				starting = true;
				UpdateUi();
				const bool ff = !coop_friendlyfire || coop_friendlyfire->current.enabled;
				// the checkpoint, if it is still the playthrough's last one
				Coop::Progress now;
				const bool load = fromSave && played.current && Coop::ReadProgress(played.key, now) && now.tag == played.tag;
				const std::string key = onPlaythrough ? played.key : Coop::NewPlaythroughKey();
				Coop::Log("split lobby: start: %s at difficulty %d / %d%s, playthrough %s%s, player 1 on %d, player 2 on %s %d, friendly fire %s",
					MISSIONS[map], skill[0], skill[1], load ? Utils::String::VA(", from the checkpoint %s", played.tag.c_str()) : "", key.c_str(),
					onPlaythrough ? "" : " (new)", device[0], device[1] == KBM2 ? "his keyboard and mouse" : "pad", device[1], ff ? "on" : "off");
				Coop::SetPlaythrough(key);
				Coop::SetSaveFolder(true); // (before a load puts the co-op save's name into sv_lastSaveGame: single player's is kept)
				Coop::SetFriendlyFire(ff);
				CoopLooks::SessionStart(CoopLooks::StartMode(), CoopLooks::StartChoice(false));
				CoopInput::SetPlayer2(device[1] == KBM2 ? p2Keyboard : nullptr, device[1] == KBM2 ? p2Mouse : nullptr);
				CoopSplit::Begin(device[0] == KEYBOARD ? -1 : device[0], device[1] == KBM2 ? -1 : device[1]);
				Command::Execute(SKILL_COMMANDS[(std::max)(skill[0], skill[1]) & 3], true);
				CoopSplit::SetSkills(skill[0] & 3, skill[1] & 3); // (after the command: a difficulty chosen in a level's menu is both players')
				open = false;
				menuSince = 0;
				startedAt = GetTickCount64();
				sawLevel = false;
				if (load)
					Command::Execute(Utils::String::VA("loadgame coop/%s", played.LoadPath().c_str()), false);
				else
					Command::Execute(Utils::String::VA("devmap %s", MISSIONS[map]), false);
			}

			void Tick(ULONGLONG now)
			{
				if (open && now - lastPoll >= 30)
				{
					lastPoll = now;
					Poll(false);
					UpdateUi();
				}
				// the split screen's levels are over once the game's main menu is up with no level for a second (after a level
				// ran: not while the first one loads; a minute if none ever did)
				if (LevelRunning())
					sawLevel = true;
				if (CoopSplit::Active() && !open && (sawLevel || now - startedAt > 60000))
				{
					const int menuType = *reinterpret_cast<int*>(UI_MENU_TYPE);
					if (LevelRunning() || menuType != 1 || CoopVideo::Restoring())
						menuSince = 0;
					else if (!menuSince)
						menuSince = now;
					else if (now - menuSince > 1000)
					{
						menuSince = 0;
						starting = false;
						CoopSplit::End();
						CoopLooks::SessionEnd();
					}
				}
			}

			void Action(const std::string& name, const std::string& arg)
			{
				Coop::Log("split lobby: action %s %s", name.c_str(), arg.c_str());
				if (name == "open")
					Open(-1);
				else if (name == "leave")
					Leave();
				else if (name == "pick")
					Pick(MissionIndex(arg.empty() ? DvarString(ui_coop_pick) : arg));
				else if (name == "mission")
				{
					const int d = arg.empty() ? 1 : std::atoi(arg.c_str());
					map = ((map + d) % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT;
					fromSave = false;
				}
				else if (name == "skill" || name == "skill2")
				{
					int& s = skill[name == "skill2" ? 1 : 0];
					s = arg.empty() ? (s + 1) & 3 : std::atoi(arg.c_str()) & 3;
					fromSave = false; // (the checkpoint keeps its own difficulty)
				}
				else if (name == "ff")
				{
					// MW2 Enhanced's split screen lobby has the Friendly fire row too; the same saved choice as the online lobby's
					const bool on = !coop_friendlyfire || coop_friendlyfire->current.enabled;
					Command::Execute(on ? "set coop_friendlyfire 0" : "set coop_friendlyfire 1", true);
				}
				else if (name == "down")
					Command::Execute(coop_respawn && coop_respawn->current.enabled ? "set coop_respawn 0" : "set coop_respawn 1", true);
				else if (name == "looks")
					CoopLooks::SetMode((CoopLooks::Mode() + 1) % 3); // (the online lobby's saved choice)
				else if (name == "start")
					Start();
				else if (name == "press" || name == "back")
				{
					// QA: a device's press or Back as the poll sees it ("kb" or a gamepad's port 0..3)
					const int d = arg == "kb" ? KEYBOARD : std::atoi(arg.c_str());
					if (d == KEYBOARD || (d >= 0 && d < 4))
						name == "press" ? Press(d) : Release(d);
				}
				UpdateUi();
			}
		}

		// ---- actions (uiScript coop_lobby_<name> and console coop_lobby <name> [arg]) ----
		void Action(const std::string& name, const std::string& arg)
		{
			Coop::Log("lobby: action %s %s", name.c_str(), arg.c_str());
			launching = false;
			// the player does something else than go on with the session that broke off
			static const char* const otherWay[] = { "hostmenu", "splitmenu", "host", "continue", "resume", "save", "new", "pick", "mission", "map", "leave",
				"find", "join", "address", "rejoinno" };
			if (std::any_of(std::begin(otherWay), std::end(otherWay), [&](const char* o) { return name == o; }))
				CoopRejoin::End(("the player's action " + name).c_str());
			if (name == "hostmenu" || name == "splitmenu")
			{
				// the main menu's "Two-player online" and "Split screen" (MW2 Enhanced: the same popup): the host's popup (From the
				// checkpoint / Pick a save / Continue / New campaign / Mission select)
				splitMenu = name == "splitmenu";
				lastProgressRead = 0;
				RefreshProgress(GetTickCount64());
				if (mode == Mode::Find)
					Stop();
				status.clear();
				UpdateUi();
				OpenMenu("coop_host");
			}
			else if (splitMenu && !Split::open && (name == "continue" || name == "resume" || name == "save" || name == "new" || name == "pick"))
			{
				// the same rows from the split screen's popup: its lobby
				lastProgressRead = 0;
				RefreshProgress(GetTickCount64());
				const size_t i = name == "save" ? static_cast<size_t>(std::atoi(arg.c_str())) : 0;
				if (name != "resume" && name != "save")
					Split::Open(name == "new" ? 0 : name == "continue" ? ContinueIndex() :
						MissionIndex(arg.empty() ? DvarString(ui_coop_pick) : arg));
				else if (i < splitSaves.size() && MissionIndex(splitSaves[i].map) >= 0)
				{
					const Coop::Progress save = splitSaves[i];
					Split::Open(MissionIndex(save.map), &save);
				}
				else
					Coop::Log("lobby: %s: no split screen checkpoint %d on this PC", name.c_str(), static_cast<int>(i));
			}
			else if (name == "host")
			{
				StartHosting();
			}
			else if (name == "continue")
			{
				Pick(ContinueIndex());
				onSave = savePicked = false; // (a new playthrough)
				FindLobbySave();
			}
			else if (name == "resume")
			{
				// continue the newest playthrough from its last co-op checkpoint: its mission and difficulty; Start loads it on both
				// PCs. When the partner joins, the lobby moves to the newest playthrough the partner holds (MoveToPartnersSave).
				lastProgressRead = 0;
				RefreshProgress(GetTickCount64());
				if (!saves.empty())
				{
					UseSave(saves[0], false);
					autoMoved = false; // (the partner's list decides again)
				}
				else
					Coop::Log("lobby: resume: no co-op checkpoint on this PC");
			}
			else if (name == "savesmenu")
			{
				// Pick a save: the newest playthroughs (rows ui_coop_save0..3)
				if (mode == Mode::Find)
					Stop();
				lastProgressRead = 0;
				RefreshProgress(GetTickCount64());
				UpdateUi();
				CloseMenu("coop_host"); // (the list replaces the host's popup: its frame showed under the list)
				OpenMenu("coop_saves");
			}
			else if (name == "save")
			{
				lastProgressRead = 0;
				RefreshProgress(GetTickCount64());
				const int i = std::atoi(arg.c_str());
				if (!arg.empty() && i >= 0 && i < static_cast<int>(saves.size()) && i < SAVE_ROWS)
					UseSave(saves[i], true);
				else
					Coop::Log("lobby: save: no playthrough %s on this PC", arg.c_str());
			}
			else if (name == "new")
			{
				Pick(0);
				onSave = savePicked = false; // (a new playthrough)
				FindLobbySave();
			}
			else if (name == "pick")
			{
				if (Split::open) // (the act pages are the split screen lobby's Mission select)
					Split::Action("pick", arg);
				else
					Pick(MissionIndex(arg.empty() ? DvarString(ui_coop_pick) : arg));
			}
			else if (name == "mission" && mode == Mode::Host)
			{
				const int d = arg.empty() ? 1 : std::atoi(arg.c_str());
				mapIndex = ((mapIndex + d) % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT;
				hostReady = false;
				resume = false;
			}
			else if (name == "map" && mode == Mode::Host)
			{
				const int i = MissionIndex(arg);
				if (i >= 0)
				{
					mapIndex = i;
					resume = false;
				}
			}
			else if (name == "skill" && mode == Mode::Host)
			{
				skill = (skill + 1) & 3;
				resume = false; // (the checkpoint keeps its own difficulty)
			}
			else if (name == "ff" && mode == Mode::Host)
			{
				// MW2's Friendly fire row: on (the default) / off; the session takes the value at launch
				const bool on = !coop_friendlyfire || coop_friendlyfire->current.enabled;
				// (the console's set: Dvar_SetStringByName leaves a bool dvar as it is)
				Command::Execute(on ? "set coop_friendlyfire 0" : "set coop_friendlyfire 1", true);
			}
			else if (name == "down" && mode == Mode::Host)
			{
				// a player not revived in time: the mission fails (the default, as MW2's Spec Ops) / he comes back beside his partner
				Command::Execute(coop_respawn && coop_respawn->current.enabled ? "set coop_respawn 0" : "set coop_respawn 1", true);
			}
			else if (name == "looks" && mode == Mode::Host)
			{
				// MW2 Enhanced's Change of looks row (the looks add-on only): before each mission (the default) -> off -> once a
				// session -> ...; the session takes it at launch (CoopNet's coopLaunch gives the partner the host's)
				CoopLooks::SetMode((CoopLooks::Mode() + 1) % 3);
			}
			else if (name == "access" && mode == Mode::Host)
			{
				// open -> password -> open (MW2's Access row without its Steam friends step: IW3SP-MOD runs without Steam)
				accessPassword = !accessPassword;
			}
			else if (name == "pwedit")
			{
				Dvars::Functions::Dvar_SetStringByName("ui_coop_pwedit", HostPassword().c_str()); // (not cached: the field may hold an unsaved edit)
			}
			else if (name == "pwsave")
			{
				Dvars::Functions::Dvar_SetStringByName("ui_coop_password", (arg.empty() ? DvarString(ui_coop_pwedit) : arg).c_str());
				CloseMenu("coop_setpass");
			}
			else if (name == "nickedit")
			{
				const auto* n = Dvars::Functions::Dvar_FindVar("coop_name");
				Dvars::Functions::Dvar_SetStringByName("ui_coop_nick", ToGame(DvarString(n)).c_str());
			}
			else if (name == "nicksave")
			{
				const std::string typed = arg.empty() ? DvarString(ui_coop_nick) : arg;
				Dvars::Functions::Dvar_SetStringByName("coop_name", CoopNet::CleanNick(FromGame(typed)).c_str());
				CloseMenu("coop_nick");
				if (mode == Mode::Host)
					SendLobby();
				else if (mode == Mode::Client && joined)
					SendPing();
			}
			else if (name == "ready")
			{
				if (mode == Mode::Host)
					hostReady = !hostReady;
				else if (mode == Mode::Client && joined)
				{
					myReady = !myReady;
					SendReady();
				}
			}
			else if (name == "start" && mode == Mode::Host)
			{
				if (partner.joined && partner.ready && hostReady && !going && !Locked())
					StartSession(GetTickCount64());
			}
			else if (name == "leave")
			{
				if (mode == Mode::Host && partner.joined)
					SendTo(partner.addr, "coopLeave");
				else if (mode == Mode::Client && joined)
					SendTo(hostAddr, "coopLeave");
				Stop();
				status.clear();
			}
			else if (name == "find")
			{
				Stop();
				if (!OpenSocket(0))
					return;
				mode = Mode::Find;
				CoopSteam::Start(); // (Steam friends' games are asked too, when Steam is there)
				found.clear();
				steamHosts = 0;
				findStart = GetTickCount64();
				queriesSent = 0;
				listShown = false;
				pendingJoin = -1;
				SetJoinLine("T_JOIN_SEARCHING");
				SetStatus(T("T_JOIN_SEARCHING"));
				CloseMenu("coop_lobbies");
			}
			else if (name == "noticeclose")
			{
				// the note's OK, or Cancel while the partner is still on his way back (then he stays on the main menu)
				if (rejoining && mode == Mode::Client && !joined)
				{
					Coop::Log("lobby: way back to the host's lobby cancelled");
					CoopRejoin::End("the way back was cancelled");
					Stop();
					SetJoinLine("T_JOIN_IDLE");
					status.clear();
				}
				notice.clear();
				CloseMenu("coop_notice");
			}
			else if (name == "getsave")
			{
				// the host's checkpoint to this PC (the popup's Yes, the lobby's row)
				CloseMenu("coop_getsave");
				if (mode == Mode::Client && joined)
				{
					SetStatus("");
					CoopSaveShare::Start();
				}
			}
			else if (name == "rejoinyes")
			{
				GoOnAfterRestart();
			}
			else if (name == "rejoinno")
			{
				CloseMenu("coop_rejoin");
			}
			else if (name == "findstop")
			{
				if (mode == Mode::Find || (mode == Mode::Client && !joined))
					Stop();
				SetJoinLine("T_JOIN_IDLE");
				if (mode == Mode::Off)
					status.clear(); // the next popup (address, password) starts without the search's line
			}
			else if (name == "join")
			{
				const int k = std::atoi(arg.c_str());
				if (k < 0 || k >= static_cast<int>(found.size()))
					return;
				pendingJoin = k;
				joinFromList = false;
				CloseMenu("coop_lobbies"); // (the row closes it too; the console command must look the same)
				if (found[k].pass)
				{
					hostAddr = found[k].addr;
					hostNonce = found[k].nonce;
					SetStatus(T("T_NEEDPASS"));
					OpenMenu("coop_password");
					return;
				}
				Join(found[k].addr, found[k].nonce, "");
				joinFromList = true;
			}
			else if (name == "joinpass")
			{
				const std::string pass = arg.empty() ? DvarString(ui_coop_joinpass) : arg;
				if (pendingJoin >= 0 && pendingJoin < static_cast<int>(found.size()))
					Join(found[pendingJoin].addr, found[pendingJoin].nonce, pass);
				else
					Join(hostAddr, hostNonce, pass);
			}
			else if (name == "address")
			{
				const std::string text = arg.empty() ? DvarString(ui_coop_address) : arg;
				sockaddr_in a{};
				std::string lookupName;
				const int parsed = ParseAddrNow(text, a, lookupName);
				if (parsed == 0)
				{
					SetStatus(Format("T_BADADDR", text));
					return;
				}
				pendingJoin = -1;
				if (parsed < 0)
				{
					StartLookup(text, lookupName, a);
					SetStatus(Format("T_CONNECTING", text));
				}
				else
					Join(a, 0, "");
			}
			UpdateUi();
		}
	}

	bool CoopLobby::OnSessionEnd(int role, const std::string& reason, bool remote, const std::string& map, std::uint32_t peerIp,
		std::uint16_t peerPort, const std::string& detail)
	{
		return SessionEnded(role, reason, remote, map, peerIp, peerPort, detail);
	}

	void CoopLobby::OnSessionSetup()
	{
		afterLevel = false;
		pendingMenus.clear();
		if (mode == Mode::Off)
			return;
		Coop::Log("lobby: closed for a session set up from the console");
		if (mode == Mode::Host && partner.joined)
			SendTo(partner.addr, "coopLeave");
		else if (mode == Mode::Client && joined)
			SendTo(hostAddr, "coopLeave");
		Stop();
	}

	std::string CoopLobby::Tr(const char* key)
	{
		return T(key);
	}

	bool CoopLobby::AtMainMenu()
	{
		return !LevelRunning() && mode == Mode::Off && !Split::open && !launching && CoopNet::Role() == CoopNet::ROLE_OFF &&
			*reinterpret_cast<int*>(UI_MENU_TYPE) == 1 && *reinterpret_cast<int*>(CLIENT_STATE) == 0;
	}

	bool CoopLobby::Hosting()
	{
		return mode == Mode::Host;
	}

	void CoopLobby::RegisterStrings()
	{
		CoopTexts::RegisterAll();
	}

	void CoopLobby::Install()
	{
		CoopTexts::Load();
		Scheduler::Once([]
		{
			coop_friendlyfire = Dvars::Register::Dvar_RegisterBool("coop_friendlyfire", "Co-op: the players can hurt each other (the host's lobby "
				"choice, for both PCs; taken when the session starts)", true, Game::saved);
			coop_respawn = Dvars::Register::Dvar_RegisterBool("coop_respawn", "Co-op: a player who is not revived in time comes back beside his "
				"partner, 0 = the mission fails (the host's lobby choice, for both PCs; taken when the session starts)", false, Game::saved);
			ui_coop_password = Dvars::Register::Dvar_RegisterString("ui_coop_password", "Co-op lobby: the host's session password", "", Game::none);
			ui_coop_pwedit = Dvars::Register::Dvar_RegisterString("ui_coop_pwedit", "Co-op lobby: the password popup's field", "", Game::none);
			ui_coop_joinpass = Dvars::Register::Dvar_RegisterString("ui_coop_joinpass", "Co-op lobby: the password typed to join", "", Game::none);
			ui_coop_address = Dvars::Register::Dvar_RegisterString("ui_coop_address", "Co-op lobby: the address typed to join (ip[:port])", "", Game::none);
			ui_coop_nick = Dvars::Register::Dvar_RegisterString("ui_coop_nick", "Co-op lobby: the nickname popup's field", "", Game::none);
			ui_coop_pick = Dvars::Register::Dvar_RegisterString("ui_coop_pick", "Co-op lobby: the mission an act page picked", "", Game::none);
			Dvars::Register::Dvar_RegisterBool("coop_qa_nokey", "Test: this PC connects to the host's session without the lobby's key", false, Game::none);
		}, Scheduler::Pipeline::MAIN);

		static const char* const actions[] = { "hostmenu", "splitmenu", "host", "continue", "resume", "savesmenu", "save", "new", "pick", "mission", "map", "skill", "ff", "down", "looks", "access", "pwedit",
			"pwsave", "nickedit", "nicksave", "ready", "start", "leave", "find", "findstop", "join", "joinpass", "address", "noticeclose",
			"getsave", "rejoinyes", "rejoinno" };
		for (const char* a : actions)
		{
			const std::string name = a;
			UIScript::Add(std::string("coop_lobby_") + a, [name](const UIScript::Token& token, const Game::uiInfo_s*)
			{
				std::string arg;
				if (token.isValid())
					arg = token.get<const char*>();
				Action(name, arg);
			});
		}
		static const char* const splitActions[] = { "open", "leave", "pick", "mission", "skill", "skill2", "ff", "down", "looks", "start", "press", "back" };
		for (const char* a : splitActions)
		{
			const std::string name = a;
			UIScript::Add(std::string("coop_split_") + a, [name](const UIScript::Token& token, const Game::uiInfo_s*)
			{
				std::string arg;
				if (token.isValid())
					arg = token.get<const char*>();
				Split::Action(name, arg);
			});
		}
		Command::Add("coop_split", [](Command::Params* params)
		{
			if (params->size() < 2)
			{
				Coop::Log("usage: coop_split <open|leave|pick|mission|skill|skill2|ff|down|looks|start|press|back> [arg]");
				return;
			}
			Split::Action(params->get(1), params->size() > 2 ? params->get(2) : "");
		});
		Command::Add("coop_lobby", [](Command::Params* params)
		{
			if (params->size() < 2)
			{
				Coop::Log("usage: coop_lobby <hostmenu|host|continue|resume|savesmenu|save|new|pick|mission|map|skill|ff|down|looks|access|pwedit|pwsave|nickedit|nicksave|ready|start|"
					"leave|find|findstop|join|joinpass|address|noticeclose> [arg]");
				return;
			}
			Action(params->get(1), params->size() > 2 ? params->get(2) : "");
		});
		// QA: a menu item's own action, as a click runs it (Item_RunScript, 0x56a990; KisakCOD ui_shared.cpp): the first item of
		// <menu> whose action holds <text>. The other QA scripts call coop_lobby from the console, which missed that every
		// menu click handed the co-op actions ";" as their argument (6 December).
		Command::Add("coop_qa_menuitem", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || params->size() < 3)
				return;
			const std::string menuName = params->get(1);
			std::string text = params->join(2);
			if (text.rfind("open:", 0) == 0) // "open:<menu>": the item whose action opens that menu (not one that only closes it)
				text = "\"open\" \"" + text.substr(5) + "\"";
			Game::UiContext& dc = Game::uiInfo->uiDC;
			for (int m = 0; m < dc.menuCount && m < 640; m++)
			{
				Game::menuDef_t* menu = dc.Menus[m];
				if (!menu || !menu->window.name || _stricmp(menu->window.name, menuName.c_str()) != 0)
					continue;
				for (int i = 0; i < menu->itemCount; i++)
				{
					Game::itemDef_s* item = menu->items[i];
					if (!item || !item->action || !std::strstr(item->action, text.c_str()))
						continue;
					Coop::Log("qa: menu %s item %d: %s", menu->window.name, i, item->action);
					reinterpret_cast<void(__cdecl*)(Game::UiContext*, Game::itemDef_s*, const char*)>(0x56A990)(&dc, item, item->action);
					return;
				}
				Coop::Log("qa: menu %s has no item with \"%s\" in its action", menu->window.name, text.c_str());
				return;
			}
			Coop::Log("qa: no menu %s", menuName.c_str());
		});
		Scheduler::Loop(Tick, Scheduler::Pipeline::MAIN);
		Scheduler::OnGameShutdown([]
		{
			if (mode == Mode::Host && partner.joined)
				SendTo(partner.addr, "coopLeave");
			else if (mode == Mode::Client && joined)
				SendTo(hostAddr, "coopLeave");
			CloseSocket();
		});
	}
}
