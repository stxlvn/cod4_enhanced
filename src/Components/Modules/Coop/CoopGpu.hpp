#pragma once

namespace Components
{
	// A PC with two video cards (a laptop) that runs the game on the slower one: asked once in the main menu. See CoopGpu.cpp.
	struct CoopGpu
	{
		static void Install();
	};
}
