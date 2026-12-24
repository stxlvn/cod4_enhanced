#pragma once

namespace Components
{
	// A start of the game that never got to its first pictures (a crash, a hang, the process was ended): the next one turns off the
	// options that can do it. See CoopStartGuard.cpp.
	struct CoopStartGuard
	{
		static void Install();
		// the renderer is about to start (D3D9Ex.cpp, before its options are read)
		static void Begin();
		// the process ends; quit: by the game's own quit
		static void Exit(bool quit);
		// the first pictures were shown
		static bool Started();
	};
}
