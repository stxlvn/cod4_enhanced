#pragma once

namespace Components
{
	// The other player's muzzle flash and spent cases (at the gun in his body's hands), and in the split screen each half's own
	// first-person flash in that half only. See CoopFlash.cpp.
	struct CoopFlash
	{
		static void Install();
		// the effect being started is one player's (CoopSplit mutes player 2's world effects, not these)
		static bool Starting();
		// the flash at player 1's gun in player 2's half: its handle in the effects system, and the body it is on
		static constexpr int BODY_HANDLE = 0x980;
		static int BodyOf(int player);
	};
}
