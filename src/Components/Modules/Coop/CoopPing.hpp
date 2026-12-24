#pragma once

namespace Components
{
	// Markers for the partner (see CoopPing.cpp).
	struct CoopPing
	{
		static void Install();
		static void Draw();                       // CoopNet::DrawOverlay: the markers, their lines and the wheel of this PC's view
		static void DrawView(int player, Game::ScreenPlacement* placement); // the same for one view of the split screen
		// (local: 0 this PC's player, 1 the split screen's player 2)
		static void Key(int local, bool down);    // +coop_ping / -coop_ping on a keyboard
		static bool WheelMouse(int dx, int dy, int local = 0); // RawMouse: true = the open wheel took this mouse move (the view stays)
		static bool PadButton(int local, bool down);           // a pad's Back: true = it is the markers' now
		static bool PadStick(int local, float x, float y);     // the look stick (x right, y up): true = the open wheel took it
		static void OnLevelStart();               // a new level life: the last one's markers are gone
	};
}
