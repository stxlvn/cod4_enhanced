#pragma once

namespace Components
{
	// The options page with the mod's rows (IW3SP-MOD's own page, ui/coop_options.menu): it scrolls, and a change that takes
	// effect at the next start asks to restart the game when the page is left (MW2 Enhanced's enhopts.c).
	struct CoopOptions
	{
		static void Install();
		// a key of the keyboard or the mouse wheel before the game's menus get it: true = the page has used it
		static bool Key(int key, bool down);
		// the cursor's place, every frame: true = it has not moved since the page's focus was moved by the arrow keys, and the menus
		// do not get it (the game gives the row under a still cursor the focus in every frame: no key could move it away)
		static bool KeepsFocus(int x, int y);
	};
}
