#pragma once

namespace Components
{
	// The game's window (from MW2 Enhanced's d3dcap.c and its window_fit): full screen as a borderless window (Alt+Tab loses no
	// graphics device), and a window that fits in the monitor's work area.
	struct CoopDisplay
	{
		static void Install();
	};
}
