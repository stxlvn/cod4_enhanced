#pragma once

namespace Components
{
	// Are the two PCs' files of the running mission the same (MW2 Enhanced's mapcheck.c, 2026-12-21)? A copy of a mission with an
	// object more or less (another build of the game, a mod left in the game's folder) gives every later object another entity
	// number: the two simulations differ from the first frame, and loading a checkpoint cannot help. Each PC hashes the map's
	// list of objects (the text the game spawns the level from) and the mission's own scripts as the game's files hold them
	// (before the co-op patches); CoopNet sends that to the other PC while the level runs and, when the games go apart early in
	// the level and the files differ, tells both players instead of loading a checkpoint.
	struct CoopMapCheck
	{
		static void Install();
		// CoopScripts: the game's text of a script, before the co-op patches
		static void Script(const char* name, const char* text, int len);
		// "coopMapFiles <map> <objects hash> <objects> <bytes> <scripts hash> <scripts>" for the running map, "" when unknown
		static std::string Packet();
		// the other PC's "coopMapFiles ..." (after the word)
		static void OnPacket(const std::string& rest);
		// for the map both PCs run: -1 not known yet, 0 the same, 1 the objects differ, 2 the scripts, 3 both
		static int Differs();
		// the running map's name ("bog_a"), "" when none
		static std::string Map();
		// forget the other PC's files (a new session)
		static void Reset();
	};
}
