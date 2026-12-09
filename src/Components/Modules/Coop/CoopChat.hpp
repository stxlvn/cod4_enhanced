#pragma once

namespace Components
{
	// The text chat of a network co-op level (MW2 Enhanced's src/chat.c): T opens a line, Enter sends it to the other PC.
	struct CoopChat
	{
		static void Install();
		static void Draw();                                              // CoopNet::DrawOverlay
		static bool WindowMessage(HWND h, UINT msg, WPARAM w, LPARAM l); // Window::MessageHandler: true = the open line took it
		static void OnPacket(const std::string& rest);                   // CoopNet: the other PC's "coopChat ..." (after the word)
		static void LocalLine(const std::string& gameText);              // a line of the mod's own (this PC only, in the game's code page)
	};
}
