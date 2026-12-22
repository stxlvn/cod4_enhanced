// Co-op through Steam (MW2 Enhanced's src/steamnet.c, and the hub's playbook/networking-steam-spacewar.md): two players who
// cannot reach each other's address (no port forward, a router that lets nothing in, the provider's NAT) play through Steam's
// own network, which crosses NATs and falls back to Valve's relays. coop_steam 0 (saved) turns it off.
//
// Call of Duty 4 of 2007 has no Steam code of its own (MW2 has: its mod uses the game's). So the mod loads Valve's
// steam_api.dll itself when the file is there (<game dir>\cod4coop\steam_api.dll; without it nothing here runs) and uses its
// flat C exports: no SDK header is in this source. The app is Spacewar (480), Valve's sample that every account owns, as other
// co-op mods do (coop_steam_appid; both players need the same). Steam is asked only when a player opens the co-op menus
// (Start): a game played alone never talks to it.
//
// The lobby (CoopLobby) and the session (CoopNet) know addresses only. A Steam friend gets one made from the account's number:
// 240.0.0.0/5 (class E, never on a real network) with a port of 0x7000..0x701f. A packet sent there goes to that friend
// through ISteamNetworkingMessages (channel 0 the lobby's, 1 the session's; unreliable: both protocols repeat what matters),
// and a packet from Steam comes back as from that address. The address of an account is always the same, so what the mod
// keeps (the way back into a lobby after a break) works over Steam too.
//
// Who is let in: Steam holds a stranger's first message until the session is accepted (callback 1251). Sessions are accepted
// from this account's Steam friends only (MW2: "P2P sessions are accepted from the host's Steam friends only").
// Who is found: the Join search asks the friends who play this Steam app now (CoopLobby::SendQueries), the same question it
// broadcasts on the LAN; a host that answers both ways is one row, the direct address kept.
// A hosting PC sets Steam rich presence (cod4coop 1, connect): "Join Game" in Steam's friends list gives callback 337 on the
// friend's PC, whose game then joins this lobby (TakeJoinRequest).
//
// coop_steam_status says in the log what the mod sees of Steam (also for a player's report): no names, no account numbers.
//
// QA: a test run (COD4COOP_QA) never loads steam_api.dll, so it never touches the Steam account of the PC (unless the run is
// started with COD4COOP_QA_REALSTEAM=1: a check with the real Steam client, only with the word of the PC's owner). With
// COD4COOP_FAKESTEAM=<port>,<port> two test copies swap their "Steam" packets over 127.0.0.1 instead (MW2's
// MW2COOP_FAKESTEAM): the copy that binds the first port has the made-up account <first port> and the other copy as its only
// friend. As with Steam, a packet from an account this copy has not written to is held back unless that account is a friend
// (COD4COOP_QA_STEAMSTRANGER=1: it is not, the mutant of the friends-only rule). COD4COOP_QA_STEAMDELAY=<ms>: a session takes
// that long from the first packet of the copy that writes first (what it sends until then is lost), as a real one does. COD4COOP_QA_UNREACHABLE=1: packets to
// and from real addresses are dropped (NoDirect), as with a router that lets nothing in. What the stand-in cannot show: the
// calls into the real steam_api.dll (their names are checked against the DLL's export table by tools/qa/check_steam.py).
#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopSteam.hpp"
#include <deque>
#include <mutex>
#include <set>

namespace Components
{
	namespace
	{
		constexpr std::uint64_t ID_BASE = 0x0110000100000000ull; // a person's account in the public universe: | the account's number
		constexpr std::uint32_t VIRTUAL_NET = 0xF0000000u;       // 240.0.0.0/5
		constexpr std::uint16_t VIRTUAL_PORT = 0x7000;           // | the account number's 5 high bits
		constexpr int IDENTITY_BYTES = 160;  // (SteamNetworkingIdentity is 136 bytes)
		constexpr int SEND_FLAGS = 1 | 32;   // k_nSteamNetworkingSend_UnreliableNoNagle | AutoRestartBrokenSession
		constexpr int RESULT_OK = 1;         // k_EResultOK
		constexpr int FRIENDS_IMMEDIATE = 4; // k_EFriendFlagImmediate
		constexpr int CB_JOIN_REQUESTED = 337, CB_SESSION_REQUEST = 1251, CB_SESSION_FAILED = 1252;
		constexpr size_t QUEUE_MAX = 512;
		constexpr ULONGLONG STALE_MS = 3000; // a packet nobody read for this long is dropped (the lobby or the session is closed)
		constexpr int MAX_ASKED = 8;         // friends asked by one search

#pragma pack(push, 8)
		struct CallbackMsg
		{
			int user;
			int callback;
			std::uint8_t* param;
			int size;
		};
		struct FriendGameInfo
		{
			std::uint64_t gameId; // (the app in its low 24 bits)
			std::uint32_t ip;
			std::uint16_t port, queryPort;
			std::uint64_t lobby;
		};
#pragma pack(pop)

		// steam_api.dll's flat exports (cdecl; an interface is a pointer the getter gives)
		struct Api
		{
			int(__cdecl* InitFlat)(char* error) = nullptr;
			void(__cdecl* ManualDispatch_Init)() = nullptr;
			void(__cdecl* ManualDispatch_RunFrame)(int pipe) = nullptr;
			bool(__cdecl* ManualDispatch_GetNextCallback)(int pipe, CallbackMsg* msg) = nullptr;
			void(__cdecl* ManualDispatch_FreeLastCallback)(int pipe) = nullptr;
			int(__cdecl* GetHSteamPipe)() = nullptr;
			void* (__cdecl* SteamUser)() = nullptr;
			void* (__cdecl* SteamFriends)() = nullptr;
			void* (__cdecl* SteamNetworkingMessages)() = nullptr;
			void* (__cdecl* SteamNetworkingUtils)() = nullptr;
			void(__cdecl* InitRelayNetworkAccess)(void* utils) = nullptr;
			int(__cdecl* GetRelayNetworkStatus)(void* utils, void* details) = nullptr;
			std::uint64_t(__cdecl* GetSteamID)(void* user) = nullptr;
			const char* (__cdecl* GetFriendPersonaName)(void* friends, std::uint64_t id) = nullptr;
			int(__cdecl* GetFriendCount)(void* friends, int flags) = nullptr;
			std::uint64_t(__cdecl* GetFriendByIndex)(void* friends, int index, int flags) = nullptr;
			bool(__cdecl* GetFriendGamePlayed)(void* friends, std::uint64_t id, FriendGameInfo* out) = nullptr;
			const char* (__cdecl* GetFriendRichPresence)(void* friends, std::uint64_t id, const char* key) = nullptr;
			bool(__cdecl* HasFriend)(void* friends, std::uint64_t id, int flags) = nullptr;
			bool(__cdecl* SetRichPresence)(void* friends, const char* key, const char* value) = nullptr;
			void(__cdecl* ClearRichPresence)(void* friends) = nullptr;
			int(__cdecl* SendMessageToUser)(void* messages, const void* identity, const void* data, std::uint32_t size, int flags, int channel) = nullptr;
			int(__cdecl* ReceiveMessagesOnChannel)(void* messages, int channel, void** out, int max) = nullptr;
			bool(__cdecl* AcceptSessionWithUser)(void* messages, const void* identity) = nullptr;
			void(__cdecl* Identity_Clear)(void* identity) = nullptr;
			void(__cdecl* Identity_SetSteamID64)(void* identity, std::uint64_t id) = nullptr;
			std::uint64_t(__cdecl* Identity_GetSteamID64)(void* identity) = nullptr;
			void(__cdecl* Message_Release)(void* message) = nullptr;
		};
		// (the names tools/qa/check_steam.py looks up in the DLL: keep the two lists the same)
		struct Export
		{
			void* Api::* slot;
			const char* name;
			const char* older; // the same call under the interface version before, or nullptr
		};

		Api api;
		HMODULE dll = nullptr;
		int pipe = 0;
		void* user = nullptr;
		void* friends = nullptr;
		void* messages = nullptr;

		Game::dvar_s* coop_steam = nullptr;
		Game::dvar_s* coop_steam_appid = nullptr;
		bool qaRun = false;
		bool qaReal = false; // COD4COOP_QA_REALSTEAM=1: this test run may use the real Steam client
		bool up = false;
		bool fake = false;
		bool noDirect = false;
		bool hostingSet = false;
		ULONGLONG lastTry = 0;
		std::string lastWhy;
		std::uint64_t ownId = 0;
		std::uint64_t joinRequest = 0;
		int sendFailures = 0;

		struct Packet
		{
			std::uint64_t from = 0;
			ULONGLONG at = 0;
			std::string data;
		};
		std::deque<Packet> queues[2];
		std::set<std::uint64_t> writtenTo; // accounts this PC wrote to: their answers are let in (Steam does the same)
		std::set<std::uint64_t> accepted;
		std::set<std::uint64_t> refusedSaid;
		std::recursive_mutex lock;

		// the QA stand-in
		SOCKET fakeSock = INVALID_SOCKET;
		std::uint16_t fakeMe = 0, fakePeer = 0;
		bool fakeStranger = false;
		int fakeDelay = 0;
		ULONGLONG fakeFirstSend = 0;
		bool fakeHeard = false; // a packet of the other copy came: the "session" is there

		void Say(const std::string& why)
		{
			if (why == lastWhy)
				return;
			lastWhy = why;
			Coop::Log("steam: %s", why.c_str());
		}

		// The last 4 digits of an account's number: enough to tell two friends apart in a log, not the account
		const char* Tag(std::uint64_t id)
		{
			static char buf[4][16];
			static int next = 0;
			char* out = buf[next++ & 3];
			snprintf(out, sizeof(buf[0]), "#%04u", static_cast<unsigned>((id & 0xFFFFFFFFu) % 10000));
			return out;
		}

		bool IsFriend(std::uint64_t id)
		{
			if (fake)
				return !fakeStranger && id == (ID_BASE | fakePeer);
			return friends && api.HasFriend(friends, id, FRIENDS_IMMEDIATE);
		}

		void Identity(std::uint8_t* out, std::uint64_t id)
		{
			std::memset(out, 0, IDENTITY_BYTES);
			api.Identity_Clear(out);
			api.Identity_SetSteamID64(out, id);
		}

		// A session asked for by an account this PC has not written to: a friend's is taken, another's is left unanswered
		bool LetIn(std::uint64_t id)
		{
			if (writtenTo.count(id) || accepted.count(id))
				return true;
			if (!IsFriend(id))
			{
				if (refusedSaid.insert(id).second)
					Coop::Log("steam: a session from %s ignored: not a Steam friend of this account", Tag(id));
				return false;
			}
			accepted.insert(id);
			if (!fake)
			{
				std::uint8_t identity[IDENTITY_BYTES];
				Identity(identity, id);
				api.AcceptSessionWithUser(messages, identity);
			}
			Coop::Log("steam: a session from %s accepted (Steam friend)", Tag(id));
			return true;
		}

		void Queue(int channel, std::uint64_t from, const void* data, int len)
		{
			if (channel < 0 || channel > 1 || len <= 0 || !from)
				return;
			auto& q = queues[channel];
			if (q.size() >= QUEUE_MAX)
				q.pop_front();
			Packet p;
			p.from = from;
			p.at = GetTickCount64();
			p.data.assign(static_cast<const char*>(data), static_cast<size_t>(len));
			q.push_back(std::move(p));
		}

		void Pump(int channel)
		{
			if (!up)
				return;
			if (fake)
			{
				// (one socket for both channels: the channel is the packet's 9th byte)
				static char pkt[65536 + 16];
				for (;;)
				{
					const int r = recv(fakeSock, pkt, sizeof(pkt), 0);
					if (r < 9)
						break;
					std::uint64_t from = 0;
					std::memcpy(&from, pkt, 8);
					if (!LetIn(from))
						continue;
					fakeHeard = true;
					Queue(static_cast<std::uint8_t>(pkt[8]), from, pkt + 9, r - 9);
				}
				return;
			}
			void* got[32];
			for (;;)
			{
				const int n = api.ReceiveMessagesOnChannel(messages, channel, got, 32);
				for (int i = 0; i < n; i++)
				{
					// SteamNetworkingMessage_t of the 32-bit DLL: the data at +0, its size at +4, the sender's identity at +12 (found
					// by two real accounts, the hub's playbook; +16 where an SDK lays it out the other way: the one that names an
					// account is taken)
					auto* m = static_cast<std::uint8_t*>(got[i]);
					const void* data = *reinterpret_cast<void**>(m);
					const int size = *reinterpret_cast<int*>(m + 4);
					std::uint64_t from = api.Identity_GetSteamID64(m + 12);
					if (!from)
						from = api.Identity_GetSteamID64(m + 16);
					if (from == ownId && qaRun)
						Coop::Log("steam: QA: this PC's own packet came back through Steam (%d bytes, channel %d)", size, channel);
					else if (data && size > 0 && size <= 65536)
						Queue(channel, from, data, size);
					api.Message_Release(got[i]);
				}
				if (n < 32)
					break;
			}
		}

		void Callbacks()
		{
			api.ManualDispatch_RunFrame(pipe);
			CallbackMsg msg{};
			while (api.ManualDispatch_GetNextCallback(pipe, &msg))
			{
				if (msg.callback == CB_SESSION_REQUEST && msg.param && msg.size >= 136)
					LetIn(api.Identity_GetSteamID64(msg.param)); // SteamNetworkingMessagesSessionRequest_t: the asker's identity
				else if (msg.callback == CB_SESSION_FAILED && msg.param && msg.size >= 136)
					// SteamNetworkingMessagesSessionFailed_t: a SteamNetConnectionInfo_t, the other side's identity first. There is no
					// "disconnected" beyond this: the lobby's and the session's own timeouts end what does not answer.
					Coop::Log("steam: the session with %s failed (Steam found no way to that PC, or it went away)",
						Tag(api.Identity_GetSteamID64(msg.param)));
				else if (msg.callback == CB_JOIN_REQUESTED && msg.param && msg.size >= 8)
				{
					// GameRichPresenceJoinRequested_t: the friend whose "Join Game" was pressed in Steam, then the connect string
					std::memcpy(&joinRequest, msg.param, 8);
					Coop::Log("steam: \"Join Game\" on the friend %s", Tag(joinRequest));
				}
				api.ManualDispatch_FreeLastCallback(pipe);
			}
		}

		bool FakeInstall()
		{
			char v[64] = "";
			unsigned a = 0, b = 0;
			if (!GetEnvironmentVariableA("COD4COOP_FAKESTEAM", v, sizeof(v)) || sscanf_s(v, "%u,%u", &a, &b) != 2 || !a || !b || a > 65535 ||
				b > 65535 || a == b)
				return false;
			WSADATA wsa;
			WSAStartup(MAKEWORD(2, 2), &wsa);
			const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			if (s == INVALID_SOCKET)
				return false;
			sockaddr_in at{};
			at.sin_family = AF_INET;
			at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			at.sin_port = htons(static_cast<u_short>(a));
			if (bind(s, reinterpret_cast<const sockaddr*>(&at), sizeof(at)) == 0)
			{
				fakeMe = static_cast<std::uint16_t>(a);
				fakePeer = static_cast<std::uint16_t>(b);
			}
			else
			{
				at.sin_port = htons(static_cast<u_short>(b));
				if (bind(s, reinterpret_cast<const sockaddr*>(&at), sizeof(at)) != 0)
				{
					closesocket(s);
					return false;
				}
				fakeMe = static_cast<std::uint16_t>(b);
				fakePeer = static_cast<std::uint16_t>(a);
			}
			u_long nonBlocking = 1;
			ioctlsocket(s, FIONBIO, &nonBlocking);
			int size = 1 << 20;
			setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&size), sizeof(size));
			fakeSock = s;
			char e[16] = "";
			fakeStranger = GetEnvironmentVariableA("COD4COOP_QA_STEAMSTRANGER", e, sizeof(e)) && e[0] == '1';
			e[0] = 0;
			fakeDelay = GetEnvironmentVariableA("COD4COOP_QA_STEAMDELAY", e, sizeof(e)) ? std::atoi(e) : 0;
			ownId = ID_BASE | fakeMe;
			fake = true;
			Coop::Log("steam: QA stand-in on 127.0.0.1:%d: this copy is the account %s, its friend %s%s%s", fakeMe, Tag(ownId),
				Tag(ID_BASE | fakePeer), fakeStranger ? " (who is no friend here: QA)" : "",
				fakeDelay ? Utils::String::VA(", a session takes %d ms", fakeDelay) : "");
			return true;
		}

		const Export EXPORTS[] =
		{
			{ reinterpret_cast<void* Api::*>(&Api::InitFlat), "SteamAPI_InitFlat", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::ManualDispatch_Init), "SteamAPI_ManualDispatch_Init", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::ManualDispatch_RunFrame), "SteamAPI_ManualDispatch_RunFrame", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::ManualDispatch_GetNextCallback), "SteamAPI_ManualDispatch_GetNextCallback", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::ManualDispatch_FreeLastCallback), "SteamAPI_ManualDispatch_FreeLastCallback", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetHSteamPipe), "SteamAPI_GetHSteamPipe", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::SteamUser), "SteamAPI_SteamUser_v023", "SteamAPI_SteamUser_v021" },
			{ reinterpret_cast<void* Api::*>(&Api::SteamFriends), "SteamAPI_SteamFriends_v018", "SteamAPI_SteamFriends_v017" },
			{ reinterpret_cast<void* Api::*>(&Api::SteamNetworkingMessages), "SteamAPI_SteamNetworkingMessages_SteamAPI_v002", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::SteamNetworkingUtils), "SteamAPI_SteamNetworkingUtils_SteamAPI_v004", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::InitRelayNetworkAccess), "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetRelayNetworkStatus), "SteamAPI_ISteamNetworkingUtils_GetRelayNetworkStatus", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetSteamID), "SteamAPI_ISteamUser_GetSteamID", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetFriendPersonaName), "SteamAPI_ISteamFriends_GetFriendPersonaName", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetFriendCount), "SteamAPI_ISteamFriends_GetFriendCount", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetFriendByIndex), "SteamAPI_ISteamFriends_GetFriendByIndex", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetFriendGamePlayed), "SteamAPI_ISteamFriends_GetFriendGamePlayed", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::GetFriendRichPresence), "SteamAPI_ISteamFriends_GetFriendRichPresence", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::HasFriend), "SteamAPI_ISteamFriends_HasFriend", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::SetRichPresence), "SteamAPI_ISteamFriends_SetRichPresence", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::ClearRichPresence), "SteamAPI_ISteamFriends_ClearRichPresence", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::SendMessageToUser), "SteamAPI_ISteamNetworkingMessages_SendMessageToUser", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::ReceiveMessagesOnChannel), "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::AcceptSessionWithUser), "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::Identity_Clear), "SteamAPI_SteamNetworkingIdentity_Clear", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::Identity_SetSteamID64), "SteamAPI_SteamNetworkingIdentity_SetSteamID64", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::Identity_GetSteamID64), "SteamAPI_SteamNetworkingIdentity_GetSteamID64", nullptr },
			{ reinterpret_cast<void* Api::*>(&Api::Message_Release), "SteamAPI_SteamNetworkingMessage_t_Release", nullptr },
		};

		bool RealStart()
		{
			if (!coop_steam || !coop_steam->current.enabled)
			{
				Say("coop_steam is 0: co-op by address only");
				return false;
			}
			if (!dll)
			{
				char path[MAX_PATH];
				GetModuleFileNameA(nullptr, path, sizeof(path));
				std::string file = path;
				file = file.substr(0, file.find_last_of("\\/") + 1) + "cod4coop\\steam_api.dll";
				if (GetFileAttributesA(file.c_str()) == INVALID_FILE_ATTRIBUTES)
				{
					Say("no cod4coop\\steam_api.dll: co-op by address only");
					return false;
				}
				// the app this process is for Steam: before the DLL reads it
				const int app = coop_steam_appid ? coop_steam_appid->current.integer : 480;
				SetEnvironmentVariableA("SteamAppId", std::to_string(app).c_str());
				SetEnvironmentVariableA("SteamGameId", std::to_string(app).c_str());
				const HMODULE h = LoadLibraryA(file.c_str());
				if (!h)
				{
					Say(Utils::String::VA("cod4coop\\steam_api.dll did not load (error %lu)", GetLastError()));
					return false;
				}
				for (const Export& e : EXPORTS)
				{
					void* f = GetProcAddress(h, e.name);
					if (!f && e.older)
						f = GetProcAddress(h, e.older);
					if (!f)
					{
						Say(Utils::String::VA("cod4coop\\steam_api.dll has no %s (another version of the file): co-op by address only", e.name));
						FreeLibrary(h);
						return false;
					}
					api.*(e.slot) = f;
				}
				dll = h;
			}
			char error[1024] = "";
			const int r = api.InitFlat(error);
			if (r != 0)
			{
				// (2: the Steam client is not running; tried again when the co-op menus are opened next)
				error[sizeof(error) - 1] = 0;
				Say(Utils::String::VA("Steam is not there for this game (%d%s%s): co-op by address only", r, error[0] ? ", " : "", error));
				return false;
			}
			api.ManualDispatch_Init();
			pipe = api.GetHSteamPipe();
			user = api.SteamUser();
			friends = api.SteamFriends();
			messages = api.SteamNetworkingMessages();
			if (!user || !friends || !messages)
			{
				Say("Steam gave no user, friends or messages interface: co-op by address only");
				return false;
			}
			ownId = api.GetSteamID(user);
			if ((ownId >> 32) != (ID_BASE >> 32)) // (the addresses are made for a person's account of the public universe)
				Coop::Log("steam: this account's id is of another kind (%08x): a friend's game may not find this PC",
					static_cast<unsigned>(ownId >> 32));
			// Steam's relay network is asked for now, not with the first packet: a session to a friend begins sooner
			if (void* utils = api.SteamNetworkingUtils())
				api.InitRelayNetworkAccess(utils);
			Coop::Log("steam: up as app %d: packets for a Steam friend go through Steam, friends' sessions are accepted",
				coop_steam_appid ? coop_steam_appid->current.integer : 480);
			return true;
		}
	}

	bool CoopSteam::Up()
	{
		return up;
	}

	bool CoopSteam::NoDirect()
	{
		return noDirect;
	}

	bool CoopSteam::Start()
	{
		std::lock_guard<std::recursive_mutex> hold(lock);
		if (up)
			return true;
		const ULONGLONG now = GetTickCount64();
		if (lastTry && now - lastTry < 5000)
			return false;
		lastTry = now;
		// a test run never loads the real DLL: the stand-in, or nothing (COD4COOP_QA_REALSTEAM=1: see the top of the file)
		up = qaRun && !qaReal ? FakeInstall() : RealStart();
		return up;
	}

	bool CoopSteam::IsVirtual(const sockaddr_in& a)
	{
		return (ntohl(a.sin_addr.s_addr) & 0xF8000000u) == VIRTUAL_NET && (ntohs(a.sin_port) & 0xFFE0) == VIRTUAL_PORT;
	}

	sockaddr_in CoopSteam::AddrOf(std::uint64_t id)
	{
		const std::uint32_t account = static_cast<std::uint32_t>(id & 0xFFFFFFFFu);
		sockaddr_in a{};
		a.sin_family = AF_INET;
		a.sin_addr.s_addr = htonl(VIRTUAL_NET | (account & 0x07FFFFFFu));
		a.sin_port = htons(static_cast<u_short>(VIRTUAL_PORT | (account >> 27)));
		return a;
	}

	std::uint64_t CoopSteam::IdOf(const sockaddr_in& a)
	{
		if (!IsVirtual(a))
			return 0;
		return ID_BASE | (ntohl(a.sin_addr.s_addr) & 0x07FFFFFFu) | (static_cast<std::uint32_t>(ntohs(a.sin_port) & 0x1F) << 27);
	}

	std::string CoopSteam::Label(const sockaddr_in& a)
	{
		std::lock_guard<std::recursive_mutex> hold(lock);
		const std::uint64_t id = IdOf(a);
		std::string name;
		if (fake)
			name = "QA friend";
		else if (up && id)
		{
			const char* n = api.GetFriendPersonaName(friends, id);
			name = n ? n : "";
		}
		name = CoopNet::CleanNick(name);
		return name.empty() ? "Steam" : "Steam: " + name;
	}

	bool CoopSteam::Send(int channel, const sockaddr_in& to, const void* data, int len)
	{
		std::lock_guard<std::recursive_mutex> hold(lock);
		const std::uint64_t id = IdOf(to);
		if (!up || !id || len <= 0 || len > 65536)
			return false;
		writtenTo.insert(id);
		if (fake)
		{
			const ULONGLONG now = GetTickCount64();
			if (!fakeFirstSend)
				fakeFirstSend = now;
			// (the copy that writes first waits for the session; what it sends until then is lost, as with Steam. The copy that
			// was written to has the session with its first answer.)
			if (fakeDelay > 0 && !fakeHeard && now - fakeFirstSend < static_cast<ULONGLONG>(fakeDelay))
				return true;
			static char pkt[65536 + 16];
			std::memcpy(pkt, &ownId, 8);
			pkt[8] = static_cast<char>(channel);
			std::memcpy(pkt + 9, data, static_cast<size_t>(len));
			sockaddr_in at{};
			at.sin_family = AF_INET;
			at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			at.sin_port = htons(static_cast<u_short>(id & 0xFFFF));
			sendto(fakeSock, pkt, len + 9, 0, reinterpret_cast<const sockaddr*>(&at), sizeof(at));
			return true;
		}
		std::uint8_t identity[IDENTITY_BYTES];
		Identity(identity, id);
		const int r = api.SendMessageToUser(messages, identity, data, static_cast<std::uint32_t>(len), SEND_FLAGS, channel);
		if (r != RESULT_OK && sendFailures++ < 5)
			Coop::Log("steam: a packet for %s was not taken (result %d)", Tag(id), r);
		return r == RESULT_OK;
	}

	int CoopSteam::Receive(int channel, void* buf, int cap, sockaddr_in& from)
	{
		std::lock_guard<std::recursive_mutex> hold(lock);
		if (!up || channel < 0 || channel > 1)
			return 0;
		auto& q = queues[channel];
		if (q.empty())
			Pump(channel);
		while (!q.empty())
		{
			const Packet p = std::move(q.front());
			q.pop_front();
			if (static_cast<int>(p.data.size()) > cap)
				continue;
			std::memcpy(buf, p.data.data(), p.data.size());
			from = AddrOf(p.from);
			return static_cast<int>(p.data.size());
		}
		return 0;
	}

	void CoopSteam::SetHosting(bool hosting)
	{
		std::lock_guard<std::recursive_mutex> hold(lock);
		if (!up || hosting == hostingSet)
			return;
		hostingSet = hosting;
		if (fake)
		{
			Coop::Log("steam: QA stand-in: rich presence %s", hosting ? "set (hosting)" : "cleared");
			return;
		}
		if (hosting)
		{
			api.SetRichPresence(friends, "cod4coop", "1");
			api.SetRichPresence(friends, "status", "Call of Duty 4 co-op: hosting");
			api.SetRichPresence(friends, "connect", "+coop_steam_join"); // ("Join Game" in Steam's friends list: callback 337 there)
		}
		else
			api.ClearRichPresence(friends);
		Coop::Log("steam: rich presence %s", hosting ? "set: Steam friends' games find this lobby" : "cleared");
	}

	std::vector<CoopSteam::Friend> CoopSteam::PlayingFriends()
	{
		std::lock_guard<std::recursive_mutex> hold(lock);
		std::vector<Friend> out;
		if (!up)
			return out;
		if (fake)
		{
			Friend f;
			f.id = ID_BASE | fakePeer;
			f.name = "QA friend";
			f.hosting = true;
			out.push_back(f);
			return out;
		}
		const std::uint32_t app = static_cast<std::uint32_t>(coop_steam_appid ? coop_steam_appid->current.integer : 480);
		const int count = api.GetFriendCount(friends, FRIENDS_IMMEDIATE);
		std::vector<Friend> others;
		for (int i = 0; i < count; i++)
		{
			Friend f;
			f.id = api.GetFriendByIndex(friends, i, FRIENDS_IMMEDIATE);
			FriendGameInfo info{};
			if (!f.id || !api.GetFriendGamePlayed(friends, f.id, &info) || (info.gameId & 0xFFFFFF) != app)
				continue;
			const char* n = api.GetFriendPersonaName(friends, f.id);
			f.name = n ? n : "";
			// (rich presence reaches friends in the same app; a friend whose game shows none is asked too, after the ones that
			// do: an answer needs this mod on the other side, anything else throws the question away)
			const char* flag = api.GetFriendRichPresence(friends, f.id, "cod4coop");
			f.hosting = flag && flag[0] == '1';
			(f.hosting ? out : others).push_back(f);
		}
		out.insert(out.end(), others.begin(), others.end());
		if (out.size() > MAX_ASKED)
			out.resize(MAX_ASKED);
		return out;
	}

	bool CoopSteam::TakeJoinRequest(sockaddr_in& host)
	{
		std::lock_guard<std::recursive_mutex> hold(lock);
		if (!joinRequest)
			return false;
		host = AddrOf(joinRequest);
		joinRequest = 0;
		return true;
	}

	void CoopSteam::Install()
	{
		char qa[8];
		qaRun = GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) != 0;
		char e[8] = "";
		noDirect = qaRun && GetEnvironmentVariableA("COD4COOP_QA_UNREACHABLE", e, sizeof(e)) && e[0] == '1';
		if (noDirect)
			Coop::Log("steam: QA: this copy is unreachable by address (packets to and from real addresses are dropped)");
		e[0] = 0;
		qaReal = qaRun && GetEnvironmentVariableA("COD4COOP_QA_REALSTEAM", e, sizeof(e)) && e[0] == '1';
		if (qaReal)
			Coop::Log("steam: QA: this run may use the real Steam client (COD4COOP_QA_REALSTEAM)");

		Scheduler::Once([]
		{
			coop_steam = Dvars::Register::Dvar_RegisterBool("coop_steam", "Co-op: play through Steam with a Steam friend who cannot be reached "
				"by address (needs cod4coop\\steam_api.dll and the Steam client running)", true, Game::saved);
			coop_steam_appid = Dvars::Register::Dvar_RegisterInt("coop_steam_appid", "Co-op: the Steam app the mod's Steam link runs as "
				"(480: Spacewar, which every account owns); both players need the same", 480, 1, 0x7FFFFFFF, Game::none);
		}, Scheduler::Pipeline::MAIN);

		Scheduler::Loop([]
		{
			std::lock_guard<std::recursive_mutex> hold(lock);
			if (!up)
				return;
			if (!fake)
				Callbacks();
			// what nobody reads (no lobby and no session open) does not pile up
			const ULONGLONG now = GetTickCount64();
			for (int c = 0; c < 2; c++)
			{
				Pump(c);
				while (!queues[c].empty() && now - queues[c].front().at > STALE_MS)
					queues[c].pop_front();
			}
		}, Scheduler::Pipeline::MAIN);

		// What the mod sees of Steam, into the log (a diagnostic for players, and the check with the real client)
		Command::Add("coop_steam_status", [](Command::Params*)
		{
			std::lock_guard<std::recursive_mutex> hold(lock);
			if (!CoopSteam::Start())
			{
				Coop::Log("steam: status: not there (%s)", lastWhy.empty() ? (qaRun ? "a test run without the stand-in" : "tried a moment ago") :
					lastWhy.c_str());
				return;
			}
			if (fake)
			{
				Coop::Log("steam: status: QA stand-in, this copy %s, its friend %s", Tag(ownId), Tag(ID_BASE | fakePeer));
				return;
			}
			const std::vector<Friend> playing = CoopSteam::PlayingFriends();
			int hosting = 0;
			for (const Friend& f : playing)
				hosting += f.hosting ? 1 : 0;
			// (SteamRelayNetworkStatus_t begins with the availability of the whole relay network: 100 = ready)
			std::uint8_t details[512] = {};
			void* utils = api.SteamNetworkingUtils();
			const int relay = utils ? api.GetRelayNetworkStatus(utils, details) : 0;
			const sockaddr_in own = CoopSteam::AddrOf(ownId);
			Coop::Log("steam: status: up as app %d, account %s, %d friend(s), %d of them in this app now (%d hosting), Steam's relay "
				"network %d (100: ready), rich presence %s, own address round trip %s", coop_steam_appid ? coop_steam_appid->current.integer : 480,
				Tag(ownId), api.GetFriendCount(friends, FRIENDS_IMMEDIATE), static_cast<int>(playing.size()), hosting, relay,
				hostingSet ? "set (hosting)" : "not set", CoopSteam::IdOf(own) == ownId ? "ok" : "WRONG");
		});

		if (qaRun)
		{
			// QA, the real client only: one packet to this PC's own account (no other PC gets anything). Steam takes it or
			// refuses it with a result code: either way the call with its arguments went through.
			Command::Add("coop_qa_steamself", [](Command::Params*)
			{
				std::lock_guard<std::recursive_mutex> hold(lock);
				if (!CoopSteam::Start() || fake)
				{
					Coop::Log("steam: QA: no real Steam here");
					return;
				}
				static const char text[] = "\xff\xff\xff\xff" "coopNop";
				std::uint8_t identity[IDENTITY_BYTES];
				Identity(identity, ownId);
				const std::uint64_t back = api.Identity_GetSteamID64(identity);
				const int r = api.SendMessageToUser(messages, identity, text, sizeof(text) - 1, SEND_FLAGS, CoopSteam::LOBBY);
				Coop::Log("steam: QA: a packet to this PC's own account: result %d (1: taken); the identity reads back %s", r,
					back == ownId ? "the same account" : "ANOTHER ACCOUNT");
			});

			// QA: as "Join Game" on the stand-in's friend in Steam's friends list
			Command::Add("coop_qa_steamjoin", [](Command::Params*)
			{
				std::lock_guard<std::recursive_mutex> hold(lock);
				if (!CoopSteam::Start() || !fake)
				{
					Coop::Log("steam: QA: no stand-in (COD4COOP_FAKESTEAM)");
					return;
				}
				joinRequest = ID_BASE | fakePeer;
				Coop::Log("steam: QA: \"Join Game\" on the friend %s", Tag(joinRequest));
			});
		}
	}
}
