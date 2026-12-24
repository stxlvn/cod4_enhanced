#pragma once

// The game under Wine or Steam's Proton (Linux, Steam Deck).
namespace Components
{
	class CoopWine
	{
	public:
		// "Wine 11.0 on Linux 6.18.2"; empty on Windows
		static std::string Describe();
		// the player's Linux home folder with back slashes ("\home\name") and the name alone; both empty on Windows, or when Wine
		// does not say
		static void Home(std::string& home, std::string& name);
	};
}
