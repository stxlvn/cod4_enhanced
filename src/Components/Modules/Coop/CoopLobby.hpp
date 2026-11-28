#pragma once

namespace Components
{
	// The co-op lobby behind the Co-op menus (see CoopLobby.cpp).
	struct CoopLobby
	{
		static void Install();
		// the menus' localized texts (COOP_MENU_*), set before the menus load
		static void RegisterStrings();
	};
}
