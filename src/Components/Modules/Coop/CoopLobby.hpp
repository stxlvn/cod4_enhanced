#pragma once

namespace Components
{
	// The co-op lobby behind the Co-op menus (see CoopLobby.cpp).
	struct CoopLobby
	{
		static void Install();
		// the mod's texts (cod4coop\localizedstrings, CoopTexts) as the game's localized strings, set before the menus load
		static void RegisterStrings();
		// a network session ended (CoopNet's EndSession): reason COOP_LEFT (left the level) / COOP_QUIT (game closed) / COOP_STOPPED
		// (console coop_stop) / COOP_TIMEOUT (other PC silent) / COOP_ERROR (a game error stopped the level), of this PC or of the
		// other one (remote); map = the level it was in;
		// peerIp / peerPort = the other PC's session address (network order). true: the lobby takes over (back to the lobby, or a
		// note on the main menu) and this PC leaves a running level quietly; false: as before (no lobby).
		// The host refused this PC's connect (remote): COOP_WRONGVERSION / COOP_WRONGPROTOCOL / COOP_WRONGFILES (detail: the host's
		// version when it named it), COOP_WRONGLOOKS (detail: the host's fingerprint), COOP_NOTINVITED, COOP_FULL: a note says why.
		static bool OnSessionEnd(int role, const std::string& reason, bool remote, const std::string& map, std::uint32_t peerIp,
			std::uint16_t peerPort, const std::string& detail = "");
		// a session is set up from the console (coop_host / coop_connect): the lobby lets go of its socket and its waiting menus
		static void OnSessionSetup();
		// a text of cod4coop\localizedstrings (CoopTexts::Game) in this game's language and code page; the key itself when unknown
		static std::string Tr(const char* key);
		static bool AtMainMenu(); // the main menu is up: no level, no lobby, no session (CoopUpdate)
		static bool Hosting(); // this PC holds a lobby as host (CoopFirewall)
	};
}
