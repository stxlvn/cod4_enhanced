#pragma once

namespace Components
{
	// Windows Firewall check and the in-game fix popup for the host (MW2 Enhanced's src/firewall.c).
	struct CoopFirewall
	{
		static void Install();
	};
}
