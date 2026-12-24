#pragma once

namespace Components
{
	// Several keyboards and mice on one PC (the split screen's player 2 on his own keyboard and mouse). Windows merges every
	// keyboard into one stream of key messages and every mouse into one cursor, so the game cannot tell them apart; raw input
	// (WM_INPUT) names the device of each event. See CoopInput.cpp.
	struct CoopInput
	{
		static void Install();
		// Window::WndProc, before the game's own handling: true = the message is dropped (in a level, the merged key and mouse
		// button messages: player 1's keys come from his own devices' raw input instead, player 2's go to his command)
		static bool WindowMessage(HWND h, UINT msg, WPARAM w, LPARAM l);
		// raw input for the keyboards and mice (from the split screen lobby on); false if Windows refused it
		static bool Register();
		static bool Registered();

		// "every device of the kind" for SetPlayer2 (player 1 plays on a gamepad: all keyboards and mice are player 2's)
		static HANDLE All();
		// player 2's keyboard and mouse (nullptr: none; All(): every one); both nullptr: player 2 is not on a keyboard
		static void SetPlayer2(HANDLE keyboard, HANDLE mouse);
		static bool Player2Kbm();
		// this mouse moves player 2's view, not player 1's (RawMouse leaves its movement out)
		static bool Player2Mouse(HANDLE device);
		// A mouse that gives places instead of movement (MOUSE_MOVE_ABSOLUTE: Remote Desktop, a virtual machine, a drawing tablet):
		// how far it went in pixels since its last event
		static void AbsoluteMove(HANDLE device, USHORT flags, LONG x, LONG y, int& dx, int& dy);
		// false while such a mouse moves and the cursor (in the window) is not near the window's edge: it stays where it is then
		static bool MayRecenter(int x, int y);
		// every mouse is player 2's (player 1's mouse movement must not take his pad's place: Gamepad)
		static bool Player2HasAllMice();

		// the split screen lobby: a key or button going down or up on a device (no repeats)
		struct Press
		{
			HANDLE device;
			bool keyboard;  // else a mouse
			int code;       // a keyboard's virtual key, a mouse's button 1..5
			bool down;
		};
		static bool TakePress(Press& out);
		static void ClearPresses();

		// player 2's keys since the last call (the game's key numbers: keyboard keys, K_MOUSE1.., the wheel as a press) and his
		// mouse's movement in counts
		struct Player2Input
		{
			bool down[256];
			int pressed[32];
			int pressedCount;
			int released[32];
			int releasedCount;
			int dx, dy;
		};
		static void TakePlayer2(Player2Input& out);
	};
}
