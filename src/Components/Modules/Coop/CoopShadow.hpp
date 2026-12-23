#pragma once

namespace Components
{
	// The Enhanced page's "Sun shadow detail" (coop_sunshadow: 0 = the game's 1024 texels a side, 1 = 2048, 2 = 4096; from the next
	// start): MW2 Enhanced's shadowq.c.
	struct CoopShadow
	{
		static void Install();
		// the choice the next start would use when it is another than this run's, else ""
		static std::string WaitForRestart();
	};
}
