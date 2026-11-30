#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include "CoopScripts.hpp"
#include <ws2tcpip.h>
#include <iphlpapi.h>

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12) // (mstcpip.h)
#endif

#pragma comment(lib, "iphlpapi.lib")

// The co-op lobby (design: local/cod4/LOBBY-PLAN.md), laid out like MW2 Enhanced's campaign lobby (owner 2026-11-28: "Сделай меню
// также, как на MW2"; MW2's src/menus.c, src/access.c and content/release/menus.menu):
//
// - Main menu: "Two-player online" and "Join a game" in a group of their own (MW2's Campaign page has them under Mission Select).
// - Two-player online -> the host's popup coop_host: From the checkpoint: <mission> (the last co-op checkpoint of this PC,
//   save\coop\progress.txt; MW2 Enhanced's Continue of a playthrough), Continue: <mission> (the host's own campaign progress,
//   mis_01), New campaign, Mission select (coop_levels: the game's act pages, co-op copies), Cancel -> the lobby.
//   From the checkpoint: the partner's coopPing carries the tag of his last checkpoint; Start needs the same tag on both PCs
//   ("Start: your partner has another checkpoint" otherwise), then coop_host <map> <save> <tag> and both PCs load their own copy.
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
//   coopJoin <proto> <hash> <nickhex>               joiner -> host (hash = FNV-1a of "<nonce>:<password>", 0 without password)
//   coopJoinReply ok|full|proto|locked|badpass <nonce>   host -> joiner
//   coopLobby <map> <skill> <hostready> <ready> <hostnickhex> <nickhex> <tag>|-   host -> joined player every 500 ms (tag: from that checkpoint)
//   coopPing <ready> <nickhex> <tag>|-                joined player -> host every second (ready flag, nickname, last checkpoint)
//   coopLeave                                       either way
//   coopGo <map> <skill>                            host -> joined player for 1.5 s after Start
// Start: the host sets the chosen difficulty, closes the lobby socket and runs coop_host <map>; the joined player closes his and
// runs coop_connect <host>; CoopNet's handshake does the rest (coopConnect / coopAccept / coopLaunch).
//
// Back to the lobby (LOBBY-PLAN "Back to the lobby"; MW2 Spec Ops: a mission that ends puts the party back in the lobby): when a
// session ends, CoopNet calls OnSessionEnd. The host's PC hosts the lobby again on the mission of the session (a note says why,
// unless the host quit the mission himself); the partner's PC joins the host's lobby again by itself (for 60 s, the note shows how
// it goes), except when the partner quit the mission himself (main menu: he left the pair) or the host closed the game (a note on
// the main menu). The host lets the last session's partner (his IP) back in without the password until a player joins. Menus wait
// until this PC is out of the level and the game's main menu is up.

namespace Components
{
	namespace
	{
		constexpr int LOBBY_PROTO = 2; // 2: coopPing / coopLobby carry the co-op checkpoint tags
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
		constexpr int REJOIN_TRIES = 120;  // 60 s: the partner's way back into the host's lobby after a session
		constexpr DWORD UI_MENU_TYPE = 0x1E209B4; // g_currentMenuType: 1 = UIMENU_MAIN
		const char* const LEVEL_MENUS[] = { "coop_act_pre", "coop_act_one", "coop_act_two", "coop_act_three", "coop_act_ep", "coop_levels" };

		struct Text
		{
			const char* key;
			const char* en;
			const char* ru;
		};
		const Text TEXTS[] = {
#include "CoopLobbyStrings.inc"
		};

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

		// a text of the table in this game's language and code page
		std::string T(const char* key)
		{
			for (const Text& t : TEXTS)
			{
				if (!std::strcmp(t.key, key))
					return ToGame(CoopNet::GameRussian() ? t.ru : t.en);
			}
			return key;
		}

		std::string Format(const char* key, const std::string& arg)
		{
			const std::string f = T(key);
			char buf[512];
			snprintf(buf, sizeof(buf), f.c_str(), arg.c_str());
			return buf;
		}

		std::string FormatInt(const char* key, int arg)
		{
			const std::string f = T(key);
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
		struct Partner
		{
			bool joined = false;
			sockaddr_in addr{};
			std::string nick;
			bool ready = false;
			ULONGLONG lastSeen = 0;
			std::string checkpoint; // the tag of his last co-op checkpoint (coopPing), "" = none
		} partner;
		// continue from the last co-op checkpoint (MW2 Enhanced's Continue of a playthrough): this PC's save\coop\progress.txt
		// (re-read every second), the host's choice, and on the partner's PC the tag the host's lobby continues from
		Coop::Progress progress;
		bool haveProgress = false;
		ULONGLONG lastProgressRead = 0;
		bool resume = false;
		std::string hostResumeTag;
		ULONGLONG lastLobbySend = 0;
		bool going = false;
		ULONGLONG goUntil = 0;
		ULONGLONG lastGoSend = 0;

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

		bool ParseAddr(const std::string& text, sockaddr_in& out)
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
				return false;
			out = {};
			out.sin_family = AF_INET;
			out.sin_port = htons(static_cast<u_short>(port));
			if (inet_pton(AF_INET, host.c_str(), &out.sin_addr) == 1)
				return true;
			addrinfo hints{};
			hints.ai_family = AF_INET;
			addrinfo* res = nullptr;
			if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res)
				return false;
			out.sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
			freeaddrinfo(res);
			return true;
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
			const int resumeMap = haveProgress ? MissionIndex(progress.map) : -1;
			SetDvar("ui_coop_canresume", resumeMap >= 0 ? "1" : "0");
			// (a checkpoint from other script files cannot be loaded: the row offers its mission from the start)
			SetDvar("ui_coop_resume_line", resumeMap >= 0 ? Format(progress.current ? "T_RESUME" : "T_RESUME_OLD",
				Translate(MissionKey(resumeMap).c_str())) : "");
			// the lobby continues from a checkpoint: the host's choice; on the partner's PC the host says so in coopLobby
			const bool fromCheckpoint = isHost ? resume && haveProgress : mode == Mode::Client && joined && !hostResumeTag.empty();
			SetDvar("ui_coop_resume_on", fromCheckpoint ? "1" : "0");

			// the mission panel
			SetDvar("ui_coop_map", MISSIONS[map]);
			SetDvar("ui_coop_mission_name", Translate(MissionKey(map).c_str()));
			SetDvar("ui_coop_mission_desc", fromCheckpoint ? T(!isHost || progress.current ? "T_MISSION_CHECKPOINT" : "T_MISSION_CHECKPOINT_OLD") :
				Translate(MissionKey(map, "_DESC").c_str()));
			SetDvar("ui_coop_skill_line", Format("T_SKILL", Translate(SKILL_KEYS[skill & 3])));
			SetDvar("ui_coop_skill_name", Translate(SKILL_KEYS[skill & 3]));
			SetDvar("ui_coop_ishost", isHost ? "1" : "0");

			// the left column
			const bool myR = isHost ? hostReady : myReady;
			const bool otherHere = isHost ? partner.joined : inLobby;
			const bool otherR = isHost ? partner.ready : remoteHostReady;
			// (continuing from a checkpoint needs the same one on both PCs: MW2 Enhanced blocked the start the same way)
			const bool checkpointDiffers = fromCheckpoint && (isHost ? progress.current && !ResumeMatches() : !haveProgress || progress.tag != hostResumeTag);
			const char* start;
			if (!otherHere)
				start = "T_START_NEED_PARTNER";
			else if (checkpointDiffers)
				start = "T_START_NO_CHECKPOINT";
			else if (myR && otherR)
				start = isHost ? (Locked() ? "T_START_NEED_PW" : "T_START_GO") : "T_START_HOST";
			else if (myR)
				start = "T_START_WAIT_PARTNER";
			else if (otherR)
				start = "T_START_WAIT_YOU";
			else
				start = "T_START_WAIT_BOTH";
			SetDvar("ui_coop_start_line", going ? T("T_STARTING") : T(start));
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
					line = ToGame(f.nick) + " - " + Translate(MissionKey(f.map).c_str()) + (f.pass ? T("T_LOCK") : "");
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

		void Stop()
		{
			CloseSocket();
			mode = Mode::Off;
			partner = {};
			joined = false;
			going = false;
			hostReady = myReady = remoteHostReady = false;
			rejoinIp = 0;
			rejoining = false;
		}

		void SendLobby()
		{
			if (!partner.joined)
				return;
			SendTo(partner.addr, Utils::String::VA("coopLobby %d %d %d %d %s %s %s", mapIndex, skill, hostReady ? 1 : 0, partner.ready ? 1 : 0,
				Hex(CoopNet::OwnNickUtf8()).c_str(), Hex(partner.nick).c_str(), resume && haveProgress && progress.current ? progress.tag.c_str() : "-"));
		}

		void SendPing()
		{
			// (a checkpoint from other script files is no checkpoint for the lobby: the game would refuse to load it)
			SendTo(hostAddr, Utils::String::VA("coopPing %d %s %s", myReady ? 1 : 0, Hex(CoopNet::OwnNickUtf8()).c_str(),
				haveProgress && progress.current ? progress.tag.c_str() : "-"));
		}

		// this PC's last co-op checkpoint, read again every second (a session in between writes a new one)
		void RefreshProgress(ULONGLONG now)
		{
			if (now - lastProgressRead < 1000)
				return;
			lastProgressRead = now;
			haveProgress = Coop::ReadProgress(progress);
			if (!haveProgress)
				resume = false;
		}

		// the host continues from the checkpoint and the partner has the same one (the tags match): both PCs can load it
		bool ResumeMatches()
		{
			return resume && haveProgress && progress.current && partner.joined && partner.checkpoint == progress.tag;
		}

		void Join(const sockaddr_in& addr, std::uint32_t n, const std::string& pass)
		{
			if (!OpenSocket(0))
				return;
			mode = Mode::Client;
			hostAddr = addr;
			hostNonce = n;
			joinPass = pass;
			joined = false;
			joinTries = 0;
			lastJoinSend = 0;
			myReady = false;
			SetJoinLine("T_JOIN_CONNECTING");
			SetStatus(Format("T_CONNECTING", Addr(addr)));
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
				std::string nickHex;
				in >> proto >> hash >> nickHex;
				if (proto != LOBBY_PROTO)
				{
					SendTo(from, "coopJoinReply proto");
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
				if (accessPassword && !back && hash != PassHash(nonce, HostPassword()))
				{
					SendTo(from, Utils::String::VA("coopJoinReply badpass %u", nonce));
					return;
				}
				const bool fresh = !partner.joined;
				partner.joined = true;
				partner.addr = from;
				partner.nick = CoopNet::CleanNick(Unhex(nickHex));
				partner.lastSeen = GetTickCount64();
				if (fresh)
				{
					partner.ready = false;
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
				std::string tag;
				in >> r >> nickHex >> tag;
				partner.ready = r != 0;
				partner.checkpoint = tag == "-" ? "" : tag;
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
						joined = true;
						rejoining = false;
						notice.clear();
						joinFromList = false;
						lastLobbyRecv = GetTickCount64();
						SetJoinLine("T_JOIN_IDLE");
						SetStatus("");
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
				else
				{
					JoinFailed(T(what == "full" ? "T_FULL" : what == "locked" ? "T_LOCKED" : "T_PROTO"));
				}
				return;
			}
			if (!joined)
				return;
			lastLobbyRecv = GetTickCount64();
			if (cmd == "coopLobby")
			{
				int r1 = 0, r2 = 0;
				std::string h1, h2, tag;
				in >> mapIndex >> skill >> r1 >> r2 >> h1 >> h2 >> tag;
				remoteHostReady = r1 != 0;
				hostResumeTag = tag == "-" ? "" : tag;
				hostNick = CoopNet::CleanNick(Unhex(h1));
			}
			else if (cmd == "coopLeave")
			{
				SetStatus("");
				Stop();
				CloseMenu("coop_lobby");
				ShowNotice(T("T_HOSTLEFT"));
			}
			else if (cmd == "coopGo")
			{
				int m = 0, s = 1;
				in >> m >> s;
				SetStatus(T("T_STARTING"));
				SetDvar("ui_coop_start_line", T("T_STARTING"));
				launching = true;
				const std::string target = Addr(hostAddr);
				Stop();
				Coop::Log("lobby: start: connecting to %s for %s", target.c_str(), MISSIONS[(m % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT]);
				Command::Execute(Utils::String::VA("coop_connect %s", target.c_str()), false);
			}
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
				// the same host through two adapters (or broadcast and loopback): keep one row
				if (g.nonce == f.nonce)
					return;
			}
			if (static_cast<int>(found.size()) < MAX_FOUND)
				found.push_back(f);
		}

		void Tick()
		{
			const ULONGLONG now = GetTickCount64();
			RefreshProgress(now);
			// single player's last save back in sv_lastSaveGame once no session and no level runs (Coop::KeepSoloLastSave)
			static ULONGLONG lastKeep = 0;
			if (now - lastKeep > 1000)
			{
				lastKeep = now;
				const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
				if (!CoopNet::Active() && (!running || !running->current.enabled))
					Coop::KeepSoloLastSave();
			}
			if (sock != INVALID_SOCKET)
			{
				char buf[2048];
				for (;;)
				{
					sockaddr_in from{};
					int fl = sizeof(from);
					const int len = recvfrom(sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fl);
					if (len <= 0)
						break;
					if (len < 5 || *reinterpret_cast<std::uint32_t*>(buf) != 0xFFFFFFFF || CoopNet::LinkCut())
						continue;
					buf[len] = 0;
					std::istringstream in(std::string(buf + 4, len - 4));
					std::string cmd;
					in >> cmd;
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
				if (partner.joined && now - partner.lastSeen > 6000)
				{
					partner = {};
					SetStatus(T("T_PLAYERLEFT"));
				}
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
						SendTo(partner.addr, Utils::String::VA("coopGo %d %d", mapIndex, skill));
					}
					if (now >= goUntil)
					{
						const std::string map = MISSIONS[(mapIndex % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT];
						const int s = skill & 3;
						UpdateUi(); // the last look of the lobby ("Starting...") stays until the level loads
						// (decided before Stop: it forgets the partner, run bog4 lobby_resume started the mission from its start)
						const bool fromCheckpoint = ResumeMatches();
						launching = true;
						Stop();
						Coop::Log("lobby: start: hosting %s at difficulty %d%s", map.c_str(), s, fromCheckpoint ? ", from the checkpoint" : "");
						Command::Execute(SKILL_COMMANDS[s], true);
						if (fromCheckpoint)
							Command::Execute(Utils::String::VA("coop_host %s %s %s", progress.map.c_str(), progress.save.c_str(), progress.tag.c_str()), true);
						else
							Command::Execute(Utils::String::VA("coop_host %s", map.c_str()), true);
					}
				}
			}
			else if (mode == Mode::Client)
			{
				if (!joined)
				{
					if (now - lastJoinSend > 500)
					{
						if (joinTries >= (rejoining ? REJOIN_TRIES : JOIN_TRIES))
						{
							if (rejoining)
								Coop::Log("lobby: the host's lobby did not answer for %d s", REJOIN_TRIES / 2);
							JoinFailed(rejoining ? T("T_REJOIN_FAILED") : Format("T_NOANSWER", Addr(hostAddr)));
						}
						else
						{
							lastJoinSend = now;
							joinTries++;
							SendTo(hostAddr, Utils::String::VA("coopJoin %d %u %s", LOBBY_PROTO, PassHash(hostNonce, joinPass),
								Hex(CoopNet::OwnNickUtf8()).c_str()));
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
					if (now - lastLobbyRecv > 6000)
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
				if (queriesSent < 4 && now - findStart >= static_cast<ULONGLONG>(queriesSent) * 500)
					SendQueries();
				if (now - findStart > FIND_MS && !listShown)
				{
					// MW2: the list opens even when nothing answered; its rows below the games enter an address or search again
					listShown = true;
					SetStatus(found.empty() ? T("T_JOIN_NONE") : FormatInt("T_FOUND", static_cast<int>(found.size())));
					SetJoinLine(found.empty() ? "T_JOIN_NONE" : "T_JOIN_IDLE", found.empty() ? 4000 : 0);
					Coop::Log("lobby: %d game(s) answered", static_cast<int>(found.size()));
					OpenMenu("coop_lobbies");
				}
				// keep the socket a little longer for late answers; the list stays
				if (now - findStart > 6000)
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
			nonce = static_cast<std::uint32_t>(timeGetTime()) * 2654435761u | 1;
			const auto* gs = Dvars::Functions::Dvar_FindVar("g_gameskill");
			skill = gs ? (gs->current.integer & 3) : 1;
			hostReady = false;
			SetStatus(T("T_HOSTWAIT"));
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
			if (!wasHosting)
				OpenMenu("coop_lobby");
		}

		// a network session ended (see the top of the file and CoopLobby.hpp)
		bool SessionEnded(int role, const std::string& reason, bool remote, const std::string& map, std::uint32_t peerIp, std::uint16_t peerPort)
		{
			const bool host = role == CoopNet::ROLE_HOST;
			Coop::Log("lobby: session over: %s, %s by %s, map %s", host ? "host" : "partner", reason.c_str(), remote ? "the other PC" : "this PC",
				map.c_str());
			launching = false;
			if (!remote && (reason == "COOP_QUIT" || reason == "COOP_STOPPED"))
				return false; // this game closes, or the console's coop_stop (the level goes on here alone)
			const bool lost = reason == "COOP_TIMEOUT";
			afterLevel = true;
			afterLevelSince = GetTickCount64();
			outOfLevelSince = 0;
			pendingMenus.clear();
			notice.clear();
			if (host)
			{
				// the lobby again, on the mission of the session; the partner may come back (or another player join)
				Stop();
				if (!StartHosting())
				{
					ShowNotice(status); // the port is busy
					return true;
				}
				const int i = MissionIndex(map);
				if (i >= 0)
					mapIndex = i;
				rejoinIp = peerIp;
				OpenMenu("coop_lobby");
				if (remote || reason != "COOP_LEFT") // (the host quit the mission himself: just the lobby)
					ShowNotice(T(lost ? "T_END_LOST" : reason == "COOP_QUIT" ? "T_END_PARTNER_QUIT" : "T_END_PARTNER_LEFT"));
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
			Stop();
			Join(a, sameHost ? hostNonce : 0, sameHost ? joinPass : "");
			rejoining = true;
			SetStatus(T("T_REJOINING"));
			ShowNotice(T(lost ? "T_END_HOST_LOST" : "T_END_HOST_LEFT"));
			return true;
		}

		// ---- actions (uiScript coop_lobby_<name> and console coop_lobby <name> [arg]) ----
		void Action(const std::string& name, const std::string& arg)
		{
			Coop::Log("lobby: action %s %s", name.c_str(), arg.c_str());
			launching = false;
			if (name == "hostmenu")
			{
				// the main menu's "Two-player online": the host's popup (Continue / New campaign / Mission select)
				if (mode == Mode::Find)
					Stop();
				status.clear();
				UpdateUi();
				OpenMenu("coop_host");
			}
			else if (name == "host")
			{
				StartHosting();
			}
			else if (name == "continue")
			{
				Pick(ContinueIndex());
			}
			else if (name == "resume")
			{
				// continue from the last co-op checkpoint: its mission and difficulty; Start loads it on both PCs
				lastProgressRead = 0;
				RefreshProgress(GetTickCount64());
				const int i = haveProgress ? MissionIndex(progress.map) : -1;
				if (i >= 0)
				{
					Pick(i);
					resume = true;
					skill = progress.skill & 3;
					hostReady = false;
					if (progress.current)
						Coop::Log("lobby: continuing from the checkpoint %s (save\\coop\\%s)", progress.tag.c_str(), progress.save.c_str());
					else
						Coop::Log("lobby: the checkpoint %s is from other co-op script files (%s, here %s): %s from its start", progress.tag.c_str(),
							progress.scripts.empty() ? "unknown" : progress.scripts.c_str(), CoopScripts::FilesHash().c_str(), progress.map.c_str());
				}
				else
					Coop::Log("lobby: resume: no co-op checkpoint on this PC");
			}
			else if (name == "new")
			{
				Pick(0);
			}
			else if (name == "pick")
			{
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
					SendTo(hostAddr, Utils::String::VA("coopReady %d %s", myReady ? 1 : 0, Hex(CoopNet::OwnNickUtf8()).c_str()));
				}
			}
			else if (name == "start" && mode == Mode::Host)
			{
				if (partner.joined && partner.ready && hostReady && !going && !Locked())
				{
					going = true;
					goUntil = GetTickCount64() + 1500;
					lastGoSend = 0;
					SetStatus(T("T_STARTING"));
				}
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
				found.clear();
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
					Stop();
					SetJoinLine("T_JOIN_IDLE");
					status.clear();
				}
				notice.clear();
				CloseMenu("coop_notice");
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
				if (!ParseAddr(text, a))
				{
					SetStatus(Format("T_BADADDR", text));
					return;
				}
				pendingJoin = -1;
				Join(a, 0, "");
			}
			UpdateUi();
		}
	}

	bool CoopLobby::OnSessionEnd(int role, const std::string& reason, bool remote, const std::string& map, std::uint32_t peerIp,
		std::uint16_t peerPort)
	{
		return SessionEnded(role, reason, remote, map, peerIp, peerPort);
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

	void CoopLobby::RegisterStrings()
	{
		for (const Text& t : TEXTS)
		{
			if (!std::strncmp(t.key, "COOP_", 5))
				LocalizedStrings::Set(t.key, ToGame(CoopNet::GameRussian() ? t.ru : t.en));
		}
	}

	void CoopLobby::Install()
	{
		Scheduler::Once([]
		{
			ui_coop_password = Dvars::Register::Dvar_RegisterString("ui_coop_password", "Co-op lobby: the host's session password", "", Game::none);
			ui_coop_pwedit = Dvars::Register::Dvar_RegisterString("ui_coop_pwedit", "Co-op lobby: the password popup's field", "", Game::none);
			ui_coop_joinpass = Dvars::Register::Dvar_RegisterString("ui_coop_joinpass", "Co-op lobby: the password typed to join", "", Game::none);
			ui_coop_address = Dvars::Register::Dvar_RegisterString("ui_coop_address", "Co-op lobby: the address typed to join (ip[:port])", "", Game::none);
			ui_coop_nick = Dvars::Register::Dvar_RegisterString("ui_coop_nick", "Co-op lobby: the nickname popup's field", "", Game::none);
			ui_coop_pick = Dvars::Register::Dvar_RegisterString("ui_coop_pick", "Co-op lobby: the mission an act page picked", "", Game::none);
		}, Scheduler::Pipeline::MAIN);

		static const char* const actions[] = { "hostmenu", "host", "continue", "resume", "new", "pick", "mission", "map", "skill", "access", "pwedit",
			"pwsave", "nickedit", "nicksave", "ready", "start", "leave", "find", "findstop", "join", "joinpass", "address", "noticeclose" };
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
		Command::Add("coop_lobby", [](Command::Params* params)
		{
			if (params->size() < 2)
			{
				Coop::Log("usage: coop_lobby <hostmenu|host|continue|resume|new|pick|mission|map|skill|access|pwedit|pwsave|nickedit|nicksave|ready|start|"
					"leave|find|findstop|join|joinpass|address|noticeclose> [arg]");
				return;
			}
			Action(params->get(1), params->size() > 2 ? params->get(2) : "");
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
