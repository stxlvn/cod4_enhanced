#pragma once

namespace Components
{
	// The places where the game's engine looks at "the player" (level.gentities, or the first entity of class player) and IW4
	// (Modern Warfare 2) looks at both: friendly turrets that hold their fire around a player, bodies removed out of sight,
	// actors that spawn, teleport or are deleted only where no player sees them, friendlies that step out of a player's way.
	// On both PCs of a session (it is the simulation) and on the split screen.
	struct CoopWorld
	{
		static void Install();
	};
}
