#pragma once

namespace Components
{
	// The mod's updates from the game itself (see CoopUpdate.cpp).
	struct CoopUpdate
	{
		static void Install();
		// first thing in the process: a game the updater started again waits here until the previous one has ended
		static void WaitForPrevious();
	};
}
