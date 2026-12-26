#pragma once

namespace Components
{
	// Split screen (the MW2 Enhanced way: one process, two local players, both views in one present). See CoopSplit.cpp.
	struct CoopSplit
	{
		static void Install();
		// whose client state is live while the split screen draws: 0 player 1 (always outside it), 1 player 2
		static int Context();
		// the game's Com_Error (CoopWatchdog, before it leaves the frame): a split draw it breaks off is set back (player 1's
		// client state live, the full screen's view)
		static void OnComError();
		// both halves are being drawn, each from its own player's client state
		static bool Drawing();
		// the size in pixels of the half (or box) being drawn; false outside the halves' draw
		static bool HalfSize(float& width, float& height);
		// where a variable of player 2's client state is kept while player 1's is live; null when player 2 has none
		static void* Player2Address(std::uintptr_t addr);
		// the server's think for player 2 (G_RunFrame, after player 1's usercmds): runs the usercmds his own client context made
		// since the last server frame and returns true; false when the split screen does not feed him (the test bot then)
		static bool RunPlayer2();
		// a level begins on the server (G_InitGame): player 2's usercmds of the level before are not for it
		static void OnLevelStart();
		// the field of view scale while the split screen draws (coop_split_fovscale), else 1
		static float FovScale();
		// the first of the two views is being drawn: the scene's sound frame is left to the second's
		static bool SoundFrameWaits();
		// this frame drew player 2's own view in the split screen (each view drew its own overlay texts)
		static bool TwoViews();
		// a client command of player 2's ("mr -1 ...": the markers), run on the server in his next think
		static void Player2Command(const char* text);
		// a server command as the server sends it (player: the one a targeted command is for, -1 the level's): player 2's
		// cgame in the split screen takes copies of those his own view needs
		static void ServerCommand(int player, const char* text);
		// the key a hint shows for a command ("Press [{+activate}] to ...") while player 2's client state is live: his pad's
		// button (its picture), as his pad's fixed layout does it; 0 when the usual lookup applies
		static int Player2PadKey(const char* command);
		// player 2's pad while the split screen draws his view: its XInput port 0..3, 4 the QA pad (coop_qa_pad2), -1 none
		static int Player2Device();
		// player 1's own shots shown on this PC since the game started
		static int ShotsShown();
		// the split screen lobby's mode (coop_split): Begin at its Start (player 1's device: -1 the keyboard and mouse, else
		// his pad's port; player 2's pad port), End back at the main menu (the dvars it changed are restored)
		static bool Active();
		static void Begin(int player1Device, int player2Pad);
		static void End();
		// each player's own difficulty (0..3), as the lobby set them; Skills: false when they are the same or not set
		static void SetSkills(int player1, int player2);
		static bool Skills(int (&out)[2]);
	};
}
