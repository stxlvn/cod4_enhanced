#pragma once

namespace Components
{
	// The game's window (from MW2 Enhanced's d3dcap.c and its window_fit): full screen as a borderless window (Alt+Tab loses no
	// graphics device), and a window that fits in the monitor's work area.
	struct CoopDisplay
	{
		static void Install();
		// how many times wider than 16:9 a picture of this size is on this screen's pixels (1 where it is not wider)
		static float WiderThan16x9(float width, float height);
	};
}
