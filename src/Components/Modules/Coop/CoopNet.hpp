#pragma once

namespace Components
{
	// Phase 2: IW4-style lockstep between two PCs (see local/cod4/IW4-NETCODE-SPEC.md).
	// Both PCs run the whole level; only player input crosses the wire. Every 50 ms tick the host builds a co-op frame
	// (tick time, state hash, per player his new usercmds), sends it and executes it; the partner executes the same frame
	// and may only step a tick it holds the frame for. Host = player 1 (client 0), partner = player 2 (client 1).
	class CoopNet
	{
	public:
		enum Role { ROLE_OFF = 0, ROLE_HOST = 1, ROLE_PARTNER = 2 };

		static void Install();
		static int Role();
		static int LevelLife(); // level lives of this session so far (each G_InitGame in a session)
		static int LocalClient();
		// an entity shown only on that player's PC (-1: on both again); cleared at each level start
		static void ShowOnlyTo(int ent, int player);
		static void ClearShowOnly();
		// player's PC shows target's camera (-1: his own again); cleared at each level start (ClearShowOnly)
		static void Spectate(int player, int target);
		static bool Respawn();            // a player not revived in time comes back beside the other (the lobby's row); else the mission fails
		static bool Watching(int player); // does his PC show the other player's camera now
		// nicknames: this PC's (dvar coop_name; empty = the Steam name, else "Player 1" / "Player 2") and the other PC's (coopNick)
		static std::string OwnNickUtf8();
		static void SetPeerNick(const std::string& utf8);
		// the other PC's nickname as it sent it (UTF-8), "" before its coopNick
		static std::string PeerNickUtf8();
		// player n's nickname in the game's code page (1251 in the Russian game, else 1252), for drawing
		static std::string NickForDraw(int player);
		// this build's version as a join compares it (a word of [A-Za-z0-9._-]: git describe's, "dev" without one), and the host's
		// check of a joining player's: the same version, or the host's coop_version_check is 0
		static std::string Version();
		static bool VersionAllowed(const std::string& theirs);
		// the lobby's Start, on both PCs: the key of the session about to be set up here (hex digits; "" = none). The next coop_host
		// within 10 s takes only a partner who sends it; the next coop_connect sends it.
		static void SetSessionKey(const std::string& key);
		// the other PC's session address (network order); false without one
		static bool PeerAddress(std::uint32_t& ip, std::uint16_t& port);
		// any UTF-8 text in the game's code page (for menus and HUD text); whether the game runs in Russian
		static std::string TextForGame(const std::string& utf8);
		static bool GameRussian();
		static void SendChat(const std::string& payload); // "coopChat <payload>" to the other PC (CoopChat)
		static void SendText(const std::string& text);    // any co-op message to the other PC (main thread; CoopReport)
		static void SendPacket(const void* data, int len); // a packet of the mod's own to the other PC (main thread; CoopVoice)
		// a nickname as the session accepts it (printable, length limited); empty if nothing is left
		static std::string CleanNick(const std::string& utf8);
		// a lockstep session drives the running level
		static bool Active();
		// a session where the level's prepared server frame may not run now (the partner does not hold the host's frame for it)
		static bool HoldPendingFrame();
		// this PC's client has made a usercmd (CL_CreateNewCommands, player 1's)
		static void NewCommand();
		// QA (console coop_qa_cut <ms>): this PC's co-op traffic, session and lobby, is lost both ways for now (a pulled cable)
		static bool LinkCut();
		// session seed for G_InitGame's holdrand (valid when Active)
		static int Seed();
		// overlay text while this PC waits for the other one (called from the HUD draw hook)
		static void DrawOverlay();
		// the overlay texts of one player's view in the split screen (his partner's nickname, the downed texts), in that view's
		// own 2D list and placement
		static void DrawViewOverlay(int player, Game::ScreenPlacement* placement, Game::ScreenPlacement* textPlacement = nullptr);
		// a client command (ClientCommand 0x4AD860) of player n
		static void RunClientCommand(int player, const std::string& text);
		// G_InitGame in a session: a new level life, the lockstep restarts with a new load barrier
		static void OnLevelStart();
		// SV_BuildAndSendClientSnapshot for svs.clients[local], that player's own body hidden (CoopSplit, player 2's view)
		static void BuildSnapshotFor(int local);
		// player 1 died, the SP death reload was armed (ClientThink_real); a session reloads by simulation time
		static void __cdecl OnDeathReloadArmed();
	};
}
