#pragma once

namespace Components
{
	// Co-op packets through Steam, for two players who cannot reach each other's address (no port forward, the provider's NAT):
	// see CoopSteam.cpp. A Steam friend has an address of its own here (240.x.x.x, never on a real network); the lobby and the
	// session send to it and hear from it as from any other address.
	struct CoopSteam
	{
		enum Channel { LOBBY = 0, SESSION = 1 };
		struct Friend
		{
			std::uint64_t id = 0;
			std::string name; // (UTF-8, as Steam gives it)
			bool hosting = false; // the friend's game says it hosts a co-op lobby of this mod
		};

		static void Install();
		// Steam (or the QA stand-in) is there for this game; tried again when the co-op menus are used
		static bool Start();
		static bool Up();
		static bool IsVirtual(const sockaddr_in& a);
		static sockaddr_in AddrOf(std::uint64_t id);
		static std::uint64_t IdOf(const sockaddr_in& a);
		// "Steam: <friend's name>" for the texts a player reads (UTF-8)
		static std::string Label(const sockaddr_in& a);
		static bool Send(int channel, const sockaddr_in& to, const void* data, int len);
		// one packet of the channel: its size (0: none) and the sender's address
		static int Receive(int channel, void* buf, int cap, sockaddr_in& from);
		// this PC hosts a lobby: Steam friends' games find it (and "Join Game" in Steam's friends list)
		static void SetHosting(bool hosting);
		// the Steam friends who play with this mod's Steam app now (the hosting ones first)
		static std::vector<Friend> PlayingFriends();
		// "Join Game" on a friend in Steam: that friend's address, once
		static bool TakeJoinRequest(sockaddr_in& host);
		// QA (COD4COOP_QA_UNREACHABLE=1): nothing reaches this PC by its address and nothing leaves it that way
		static bool NoDirect();
	};
}
