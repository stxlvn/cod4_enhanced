#pragma once

namespace Components
{
	// Load-time text patches of the game's scripts (see CoopScripts.cpp).
	struct CoopScripts
	{
		static void Install();
		// FNV-1a 64 of the mod's script files (cod4coop/scripts) and patch files (cod4coop/patches/*.patch), paths included, as
		// 16 hex digits: both PCs of a session must run the same ones (CoopNet's coopConnect carries it)
		static const std::string& FilesHash();
		// every script text the running level's scripts can have been compiled from (own, patched, the game's): for a savegame,
		// which brings its compiled scripts along (CoopScriptStack)
		static void EachSource(void(*tell)(const char* name, const char* text, int len));
	};
}
