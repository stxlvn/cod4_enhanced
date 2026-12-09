#pragma once

namespace Components
{
	// UPnP port forward of the co-op UDP port while this PC hosts (MW2 Enhanced's src/upnp.c; see CoopUpnp.cpp).
	struct CoopUpnp
	{
		static void Install();
	};
}
