#pragma once

namespace Components
{
	// Our own menus from text .menu files (see CoopMenus.cpp).
	struct CoopMenus
	{
		static void Install();
		// the game's error popup (a lost connection, a failed load) is up: the mod's own popups wait until it is closed (MW2 Enhanced:
		// the firewall question once covered the error's text)
		static bool ErrorShown();
	};
}
