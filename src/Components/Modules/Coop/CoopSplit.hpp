#pragma once

namespace Components
{
	// Split screen (the MW2 Enhanced way: one process, two local players, both views in one present). See CoopSplit.cpp.
	struct CoopSplit
	{
		static void Install();
	};
}
