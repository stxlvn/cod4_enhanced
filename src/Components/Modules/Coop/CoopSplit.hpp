#pragma once

namespace Components
{
	// Split screen (the MW2 Enhanced way: one process, two local players, both views in one present). See CoopSplit.cpp.
	struct CoopSplit
	{
		static void Install();
		// whose client state is live while the split screen draws: 0 player 1 (always outside it), 1 player 2
		static int Context();
	};
}
