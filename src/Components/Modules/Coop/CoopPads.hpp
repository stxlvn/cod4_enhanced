#pragma once

namespace Components
{
	// The gamepads (MW2 Enhanced's pads.c): Xbox pads through XInput, as before, and every other pad SDL 3 knows (PlayStation
	// DualShock 4 / DualSense, Nintendo Switch pads, 8BitDo and others in their own modes; USB or Bluetooth), shown as XInput pads
	// in the ports the Xbox pads leave free: player 1's pad, player 2's, the split lobby's device pick and the rumble work with
	// them without Steam Input or DS4Windows. SDL3.dll (zlib license, cod4coop\SDL3.dll) is loaded at run time; without it the
	// game has the Xbox pads only. coop_sdl_pads 0: Xbox pads only.
	struct CoopPads
	{
		static void Install();
		// XInputGetState / XInputSetState for the mod: the same arguments and return codes
		static DWORD GetState(DWORD port, XINPUT_STATE* state);
		static DWORD SetState(DWORD port, XINPUT_VIBRATION* vibration);
		static bool Connected(DWORD port);
	};
}
