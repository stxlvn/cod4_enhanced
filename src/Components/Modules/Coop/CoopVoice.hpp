#pragma once

namespace Components
{
	// Push-to-talk voice between the two PCs of a co-op session (from MW2 Enhanced's src/voice.c): CapsLock held talks.
	struct CoopVoice
	{
		static void Install();
		static bool IsPacket(const std::uint8_t* buf, int len); // CoopNet's receive loop: a voice frame (taken off before the link watch)
		static void OnPacket(const std::uint8_t* buf, int len); // CoopNet (main thread): the other PC's frame
	};
}
