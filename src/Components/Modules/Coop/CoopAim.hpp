#pragma once

namespace Components
{
	// The pad's aim assist for both players. Its targets come from the server: AimTarget_ProcessEntity 0x403710 keeps the
	// enemies in front of and visible to "the player" (level.gentities, player 1) in one list every client view projects onto
	// its screen. Player 2 (his half of the split screen, or the partner's PC) then had help only on enemies player 1 saw, at
	// player 1's distance. Here an enemy player 1 does not see is tested again for player 2, and each view's screen targets get
	// the distance from that view's eye.
	struct CoopAim
	{
		static void Install();
	};
}
