#pragma once

namespace Components
{
	// The looks add-on's fitting room (MW2 Enhanced's looks.c "the level held while the room is open" and looks_menu.c, asked in
	// chat 2026-12-22: "Продолжай работу над аддоном", the choice menu as in MW2): at a mission's start each player stands before
	// his own character with a menu at the left; the level is held until both are ready (maps\_coop_looks.gsc room).
	struct CoopLooksRoom
	{
		static void Install();
		// while the room is open (the level held)
		static bool Open();
		// the menu over player n's view (CoopNet's overlay: once for this PC's player, or for each view of the split screen)
		static void Draw(int player, Game::ScreenPlacement* place);
	};
}
