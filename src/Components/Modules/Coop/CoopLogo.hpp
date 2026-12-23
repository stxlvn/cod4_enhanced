#pragma once

namespace Components
{
	// ENHANCED as the third line of the main menu's logo (see CoopLogo.cpp).
	struct CoopLogo
	{
		static void Install();
		// after the UI's menus were loaded (CoopMenus): give our main menu's item its picture
		static void Apply();
	};
}
