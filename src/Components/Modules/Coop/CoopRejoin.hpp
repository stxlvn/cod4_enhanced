#pragma once

namespace Components
{
	// A network session that broke off goes on (see CoopRejoin.cpp; the lobby's side is in CoopLobby.cpp).
	struct CoopRejoin
	{
		enum State
		{
			NONE,
			LIVE,        // a session runs
			HOST_WAIT,   // it broke off: the host's lobby waits for the partner
			CLIENT_JOIN, // it broke off: the partner's game joins the host's lobby again
		};
		struct Info
		{
			bool host = false;
			std::string nick;       // the other player's, UTF-8
			std::uint32_t ip = 0;   // the other PC's session address (network order)
			std::uint16_t port = 0;
			std::string key;        // the playthrough
			std::string map;
		};
		static void Live(const Info& info); // every tick of a session
		static void Set(State state, const char* why);
		static void End(const char* why);   // a planned end (or the player gave up): nothing to go on with
		static State Now();
		static const Info& Session();
		// once per run of the game, at the main menu: a session of an earlier run ended without a planned end, not long ago. The
		// record stays until Set / End / Live.
		static bool TakeOffer();
	};
}
