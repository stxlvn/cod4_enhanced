#pragma once

namespace Components
{
	// The game's restarts of the picture and the sound (new settings in the pause menu) in a mission for two.
	struct CoopVideo
	{
		static void Install();
		// the mission is on its way back after a restart (its save written, the level not running again yet): the split screen and
		// the co-op save folder stay as they are
		static bool Restoring();
		static void LevelStarts(); // (G_InitGame)
		static void BeforeRecover(); // (the main thread, before a reset of the screen: DB_BeginRecoverLostDevice)
	};
}
