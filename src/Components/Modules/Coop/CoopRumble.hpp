#pragma once

namespace Components
{
	// The pads' vibration (MW2 Enhanced's rumble.c, the same rules). This PC build has none: the script builtins
	// PlayRumbleOnEntity, PlayRumbleLoopOnEntity, StopRumble, PlayRumbleOnPosition, PlayRumbleLoopOnPosition, StopAllRumbles and
	// PrecacheRumble all point at one empty function (0x445640), and the console's rumble assets are not in the PC zones. The levels
	// still call them (damage, grenades, artillery, tanks, the Stinger's lock...), so the builtins come here: a rumble on player 1
	// or 2 (entities 0 / 1) shakes that player's pad; one on another entity or at a position shakes the players near it, less with
	// the distance. Each rumble name the levels use has an approximation of the console's (the two motors' strength and length).
	struct CoopRumble
	{
		static void Install();
	};
}
