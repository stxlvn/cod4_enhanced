#pragma once

namespace Components
{
	// Markers for the partner (see CoopPing.cpp).
	struct CoopPing
	{
		static void Install();
		static void Draw();                       // CoopNet::DrawOverlay: the markers, their lines and the wheel of this PC's view
		static bool WheelMouse(int dx, int dy);   // RawMouse: true = the open wheel took this mouse move (the view stays)
		static void OnLevelStart();               // a new level life: the last one's markers are gone
	};
}
