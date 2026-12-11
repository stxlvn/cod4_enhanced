#pragma once

namespace Components
{
	// The developer console (` / ~): MW2 Enhanced's (DevConsole.c), in this game (see CoopConsole.cpp).
	struct CoopConsole
	{
		static void Install();
		// the panel is open: it has the keyboard and the mouse
		static bool Open();
		// a message of the game's window, before the game: true = the console's own
		static bool WindowMessage(HWND h, UINT msg, WPARAM w, LPARAM l, LRESULT& result);
		// the mouse while the panel is open (RawMouse): its pointer, free
		static void FreeMouse();
		static void Present(IDirect3DSwapChain9* swapChain); // the render thread, before the frame is presented
		static bool Drawing();                                // now, in Present
		static void DeviceGone();                             // before the device's Reset
		// sv_cheats as the console set it: kept for the levels started later (the game sets the dvar anew at each)
		static bool CheatsWanted();
		static void SetCheats(bool on);
	};
}
