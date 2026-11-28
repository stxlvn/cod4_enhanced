#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include <ws2tcpip.h>
#include <iphlpapi.h>

#pragma comment(lib, "iphlpapi.lib")

// The co-op lobby (design: local/cod4/LOBBY-PLAN.md, after MW2's in-game co-op UI).
//
// Screens (cod4coop/ui_raw/ui/coop_*.menu, loaded by CoopMenus.cpp): main menu -> Co-op (host, find, address, name) -> lobby
// (mission, difficulty, password for the host; both players' rows; Ready; Start for the host; Leave) / find list / address /
// password popup. Buttons run "uiScript coop_lobby_<action>"; the console command "coop_lobby <action> [arg]" runs the same
// (QA). Texts come from dvars ui_coop_* that the tick fills.
//
// The lobby has its own UDP socket: the host's on coop_port, a joining or searching player's on any free port, with
// SO_BROADCAST. Messages (text after 0xFFFFFFFF, like CoopNet's):
//   coopQuery <proto>                               searcher -> broadcast (every adapter) and 127.0.0.1, ports 28960 / coop_port
//   coopInfo <proto> <nonce> <map> <skill> <players> <pass> <nickhex>       host -> searcher
//   coopJoin <proto> <hash> <nickhex>               joiner -> host (hash = FNV-1a of "<nonce>:<password>", 0 without password)
//   coopJoinReply ok|full|proto|badpass <nonce>      host -> joiner
//   coopLobby <map> <skill> <hostready> <ready> <hostnickhex> <nickhex>     host -> joined player every 500 ms
//   coopPing <ready>                                 joined player -> host every second (ready flag)
//   coopLeave                                       either way
//   coopGo <map> <skill>                            host -> joined player for 1.5 s after Start
// Start: the host sets the chosen difficulty, closes the lobby socket and runs coop_host <map>; the joined player closes his and
// runs coop_connect <host>; CoopNet's handshake does the rest (coopConnect / coopAccept / coopLaunch). The owner's MW2 rule: no
// auto-join, the searcher picks a game from the list.

namespace Components
{
	namespace
	{
		constexpr int LOBBY_PROTO = 1;
		constexpr int DEFAULT_PORT = 28960;
		constexpr int MAX_FOUND = 6;

		const char* const MISSIONS[] = { "killhouse", "cargoship", "coup", "blackout", "armada", "bog_a", "hunted", "ac130", "bog_b",
			"airlift", "aftermath", "village_assault", "scoutsniper", "sniperescape", "village_defend", "ambush", "icbm",
			"launchfacility_a", "launchfacility_b", "jeepride", "airplane" };
		constexpr int MISSION_COUNT = static_cast<int>(std::size(MISSIONS));
		const char* const SKILL_KEYS[] = { "MENU_RECRUIT", "MENU_REGULAR", "MENU_HARDENED", "MENU_VETERAN" };
		const char* const SKILL_COMMANDS[] = { "difficultyEasy", "difficultyMedium", "difficultyHard", "difficultyFu" };

		struct Text
		{
			const char* key;
			const char* en;
			const char* ru;
		};
		const Text TEXTS[] = {
#include "CoopLobbyStrings.inc"
		};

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
			const UINT cp = CoopNet::GameRussian() ? 1251 : 1252;
			const int n = WideCharToMultiByte(cp, 0, w.c_str(), -1, nullptr, 0, "?", nullptr);
			if (n <= 0)
				return u8;
			std::string out(static_cast<size_t>(n), '\0');
			WideCharToMultiByte(cp, 0, w.c_str(), -1, out.data(), n, "?", nullptr);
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
				out += static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16));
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

		enum class Mode { Off, Host, Client, Find };
		Mode mode = Mode::Off;
		SOCKET sock = INVALID_SOCKET;

		Game::dvar_s* ui_coop_password = nullptr;
		Game::dvar_s* ui_coop_joinpass = nullptr;
		Game::dvar_s* ui_coop_address = nullptr;

		// host
		int mapIndex = 0;
		int skill = 1;
		std::uint32_t nonce = 0;
		bool hostReady = false;
		struct Partner
		{
			bool joined = false;
			sockaddr_in addr{};
			std::string nick;
			bool ready = false;
			ULONGLONG lastSeen = 0;
		} partner;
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
		int pendingJoin = -1;

		std::string status;
		ULONGLONG lastUi = 0;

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
			if (sock == INVALID_SOCKET)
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

		void SetDvar(const char* name, const std::string& value)
		{
			Dvars::Functions::Dvar_SetStringByName(name, value.c_str());
		}

		void UpdateUi()
		{
			const bool isHost = mode == Mode::Host;
			const int map = isHost ? mapIndex : mapIndex;
			const std::string mission = Translate((std::string("MENU_SP_") + Utils::String::ToUpper(MISSIONS[map % MISSION_COUNT])).c_str());
			SetDvar("ui_coop_mission_line", Format("T_MISSION", mission));
			SetDvar("ui_coop_skill_line", Format("T_SKILL", Translate(SKILL_KEYS[skill & 3])));
			SetDvar("ui_coop_ishost", isHost ? "1" : "0");

			const std::string me = ToGame(CoopNet::OwnNickUtf8());
			const std::string readyMark = T("T_READYMARK");
			if (isHost)
			{
				SetDvar("ui_coop_p1_line", "1. " + me + T("T_HOSTMARK") + (hostReady ? readyMark : ""));
				SetDvar("ui_coop_p2_line", partner.joined ? "2. " + ToGame(partner.nick) + (partner.ready ? readyMark : "") : T("T_WAITING"));
				SetDvar("ui_coop_ready_line", T(hostReady ? "T_NOTREADY" : "T_READY"));
				SetDvar("ui_coop_canstart", partner.joined && partner.ready && hostReady && !going ? "1" : "0");
			}
			else
			{
				SetDvar("ui_coop_p1_line", "1. " + ToGame(hostNick) + T("T_HOSTMARK") + (remoteHostReady ? readyMark : ""));
				SetDvar("ui_coop_p2_line", "2. " + me + (myReady ? readyMark : ""));
				SetDvar("ui_coop_ready_line", T(myReady ? "T_NOTREADY" : "T_READY"));
				SetDvar("ui_coop_canstart", "0");
			}
			SetDvar("ui_coop_status", status);
			for (int i = 0; i < MAX_FOUND; i++)
			{
				std::string line;
				if (i < static_cast<int>(found.size()))
				{
					const Found& f = found[i];
					line = ToGame(f.nick) + " - " + Translate((std::string("MENU_SP_") + Utils::String::ToUpper(MISSIONS[f.map % MISSION_COUNT])).c_str()) +
						(f.pass ? T("T_LOCK") : "");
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
		}

		void SendLobby()
		{
			if (!partner.joined)
				return;
			SendTo(partner.addr, Utils::String::VA("coopLobby %d %d %d %d %s %s", mapIndex, skill, hostReady ? 1 : 0, partner.ready ? 1 : 0,
				Hex(CoopNet::OwnNickUtf8()).c_str(), Hex(partner.nick).c_str()));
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
			SetStatus(Format("T_CONNECTING", Addr(addr)));
		}

		void OpenMenu(const char* name)
		{
			Command::Execute(Utils::String::VA("openmenu %s", name), false);
		}

		void CloseMenu(const char* name)
		{
			Command::Execute(Utils::String::VA("closemenu %s", name), false);
		}

		void HandleHost(const sockaddr_in& from, const std::string& cmd, std::istringstream& in)
		{
			if (cmd == "coopQuery")
			{
				const bool pass = ui_coop_password && ui_coop_password->current.string && *ui_coop_password->current.string;
				SendTo(from, Utils::String::VA("coopInfo %d %u %d %d %d %d %s", LOBBY_PROTO, nonce, mapIndex, skill, partner.joined ? 2 : 1,
					pass ? 1 : 0, Hex(CoopNet::OwnNickUtf8()).c_str()));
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
				const std::string pass = ui_coop_password && ui_coop_password->current.string ? ui_coop_password->current.string : "";
				if (hash != PassHash(nonce, pass))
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
					SetStatus(Format("T_JOINED", ToGame(partner.nick)));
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
				in >> r;
				partner.ready = r != 0;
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
						joined = true;
						lastLobbyRecv = GetTickCount64();
						SetStatus(T("T_BOTHREADY"));
						CloseMenu("coop_find");
						CloseMenu("coop_address");
						CloseMenu("coop_password");
						OpenMenu("coop_lobby");
					}
				}
				else if (what == "badpass")
				{
					std::uint32_t n = 0;
					in >> n;
					hostNonce = n;
					if (joinPass.empty())
						OpenMenu("coop_password");
					SetStatus(T("T_BADPASS"));
					Stop();
					mode = Mode::Off;
					// keep where to join with a password
					pendingJoin = -2;
				}
				else
				{
					SetStatus(T(what == "full" ? "T_FULL" : "T_PROTO"));
					Stop();
				}
				return;
			}
			if (!joined)
				return;
			lastLobbyRecv = GetTickCount64();
			if (cmd == "coopLobby")
			{
				int r1 = 0, r2 = 0;
				std::string h1, h2;
				in >> mapIndex >> skill >> r1 >> r2 >> h1 >> h2;
				remoteHostReady = r1 != 0;
				hostNick = CoopNet::CleanNick(Unhex(h1));
			}
			else if (cmd == "coopLeave")
			{
				SetStatus(T("T_HOSTLEFT"));
				Stop();
				CloseMenu("coop_lobby");
			}
			else if (cmd == "coopGo")
			{
				int m = 0, s = 1;
				in >> m >> s;
				SetStatus(T("T_STARTING"));
				const std::string target = Addr(hostAddr);
				Stop();
				Coop::Log("lobby: start: connecting to %s for %s", target.c_str(), MISSIONS[m % MISSION_COUNT]);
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
					if (len < 5 || *reinterpret_cast<std::uint32_t*>(buf) != 0xFFFFFFFF)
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
						const std::string map = MISSIONS[mapIndex % MISSION_COUNT];
						const int s = skill & 3;
						Stop();
						Coop::Log("lobby: start: hosting %s at difficulty %d", map.c_str(), s);
						Command::Execute(SKILL_COMMANDS[s], true);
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
						if (joinTries >= 10)
						{
							SetStatus(Format("T_NOANSWER", Addr(hostAddr)));
							Stop();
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
						SendTo(hostAddr, Utils::String::VA("coopPing %d", myReady ? 1 : 0));
					}
					if (now - lastLobbyRecv > 6000)
					{
						SetStatus(T("T_HOSTLEFT"));
						Stop();
						CloseMenu("coop_lobby");
					}
				}
			}
			else if (mode == Mode::Find)
			{
				if (queriesSent < 4 && now - findStart >= static_cast<ULONGLONG>(queriesSent) * 500)
					SendQueries();
				if (now - findStart > 2500)
				{
					SetStatus(found.empty() ? T("T_NONE") : FormatInt("T_FOUND", static_cast<int>(found.size())));
					// keep the socket a little longer for late answers; the list stays
					if (now - findStart > 6000)
					{
						CloseSocket();
						mode = Mode::Off;
					}
				}
			}

			if (now - lastUi > 100)
			{
				lastUi = now;
				UpdateUi();
			}
		}

		// ---- actions (uiScript coop_lobby_<name> and console coop_lobby <name> [arg]) ----
		void Action(const std::string& name, const std::string& arg)
		{
			Coop::Log("lobby: action %s %s", name.c_str(), arg.c_str());
			if (name == "menu")
			{
				if (mode == Mode::Off)
					status.clear();
			}
			else if (name == "host")
			{
				if (mode == Mode::Host)
					return;
				Stop();
				if (!OpenSocket(CoopPort()))
				{
					SetStatus(FormatInt("T_PORTBUSY", CoopPort()));
					return;
				}
				mode = Mode::Host;
				nonce = static_cast<std::uint32_t>(timeGetTime()) * 2654435761u | 1;
				const auto* gs = Dvars::Functions::Dvar_FindVar("g_gameskill");
				skill = gs ? (gs->current.integer & 3) : 1;
				hostReady = false;
				SetStatus(T("T_HOSTWAIT"));
			}
			else if (name == "mission" && mode == Mode::Host)
			{
				const int d = arg.empty() ? 1 : std::atoi(arg.c_str());
				mapIndex = ((mapIndex + d) % MISSION_COUNT + MISSION_COUNT) % MISSION_COUNT;
			}
			else if (name == "map" && mode == Mode::Host)
			{
				for (int i = 0; i < MISSION_COUNT; i++)
				{
					if (arg == MISSIONS[i])
						mapIndex = i;
				}
			}
			else if (name == "skill" && mode == Mode::Host)
			{
				skill = (skill + 1) & 3;
			}
			else if (name == "ready")
			{
				if (mode == Mode::Host)
					hostReady = !hostReady;
				else if (mode == Mode::Client && joined)
				{
					myReady = !myReady;
					SendTo(hostAddr, Utils::String::VA("coopReady %d", myReady ? 1 : 0));
				}
			}
			else if (name == "start" && mode == Mode::Host)
			{
				if (partner.joined && partner.ready && hostReady && !going)
				{
					going = true;
					goUntil = GetTickCount64() + 1500;
					lastGoSend = 0;
					SetStatus(T("T_STARTING"));
				}
				else
				{
					SetStatus(T(partner.joined ? "T_BOTHREADY" : "T_HOSTWAIT"));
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
				SetStatus(T("T_SEARCHING"));
			}
			else if (name == "findstop")
			{
				if (mode == Mode::Find)
					Stop();
			}
			else if (name == "join")
			{
				const int k = std::atoi(arg.c_str());
				if (k < 0 || k >= static_cast<int>(found.size()))
					return;
				pendingJoin = k;
				if (found[k].pass)
				{
					hostAddr = found[k].addr;
					hostNonce = found[k].nonce;
					OpenMenu("coop_password");
					return;
				}
				Join(found[k].addr, found[k].nonce, "");
			}
			else if (name == "joinpass")
			{
				const std::string pass = ui_coop_joinpass && ui_coop_joinpass->current.string ? ui_coop_joinpass->current.string : "";
				if (pendingJoin >= 0 && pendingJoin < static_cast<int>(found.size()))
					Join(found[pendingJoin].addr, found[pendingJoin].nonce, pass);
				else
					Join(hostAddr, hostNonce, pass);
			}
			else if (name == "address")
			{
				const std::string text = arg.empty() ? (ui_coop_address && ui_coop_address->current.string ? ui_coop_address->current.string : "") : arg;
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
			ui_coop_password = Dvars::Register::Dvar_RegisterString("ui_coop_password", "Co-op lobby: the host's password (empty: open)", "", Game::none);
			ui_coop_joinpass = Dvars::Register::Dvar_RegisterString("ui_coop_joinpass", "Co-op lobby: the password typed to join", "", Game::none);
			ui_coop_address = Dvars::Register::Dvar_RegisterString("ui_coop_address", "Co-op lobby: the address typed to join (ip[:port])", "", Game::none);
		}, Scheduler::Pipeline::MAIN);

		static const char* const actions[] = { "menu", "host", "mission", "map", "skill", "ready", "start", "leave", "find", "findstop",
			"join", "joinpass", "address" };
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
				Coop::Log("usage: coop_lobby <menu|host|mission|map|skill|ready|start|leave|find|findstop|join|joinpass|address> [arg]");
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
