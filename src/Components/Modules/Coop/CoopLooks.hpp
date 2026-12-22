#pragma once

namespace Components
{
	// The character looks add-on (MW2 Enhanced's looks.c, asked in chat 2026-12-21: "Аддон внешности например тот же самый"):
	// heads, bodies and first-person hands of every character of the game for the two players. Each chosen model is written once
	// from the level
	// zone that has it ("a source zone", loaded in a running level with nothing of it registered) into a small zone of its own
	// (CoopLooksZone), which then loads with each level. The fitting room (CoopLooksRoom) lets them choose at a mission's start.
	struct CoopLooks
	{
		static void Install();
		// Maps::DB_LoadLevelXAssets: the own zones of the models the players wear, after the level's zones (at most `max`);
		// `level`: the level's zone (F.N.G. has no fitting room in a session)
		static int LevelZones(Game::XZoneInfo* info, int max, const char* level);
		// G_InitGame, before the level's entities and scripts (its zones are in by then: the level's load does not wait for them,
		// as the game's own did not): which of the models came (dvars coop_looks_wear_<kind><player> for the scripts)
		static void LevelStart();
		// the catalog (cod4coop\looks\catalog.txt): its models of a kind, in its order
		enum { BODY = 0, HEAD = 1, HANDS = 2, KIND_COUNT = 3 };
		static int Count(int kind);
		static const char* Model(int kind, int i);		       // nullptr out of range
		static std::string Title(int kind, int i, bool russian); // UTF-8
		static int IndexOf(int kind, const char* model);	       // -1 when it is not one of them
		// the head that goes with a body of the catalog that has no head in it (by their names: the same man's, else the same
		// army's, of the body's own source zone first); nullptr for a body with its head in it or a name not in the catalog.
		// Worn where no head is chosen and the mission's own men have none to keep (they are one model): nobody walks headless.
		static const char* HeadFor(const char* body);

		// ---- sessions (MW2 Enhanced's lobby row "Change of looks" and its kept choice: choice.txt / choice_net.txt)
		static bool Active();		  // the catalog has models
		static std::string Fingerprint(); // the join check's: "-" without the add-on, else a hash of the catalog's list
		static int Mode();		  // the host's lobby row (coop_looks_mode): 0 off, 1 once a session, 2 before each mission
		static void SetMode(int mode);
		// the mode a session this PC starts (host, split screen) takes: the row, or a test's coop_looks_room ("1": the room before
		// each mission, "0": the choice worn without a room, SessionStart's 3)
		static int StartMode();
		// the choice a session starts with, "<body 1> <head 1> <hands 1> <body 2> <head 2> <hands 2>" ("-": the mission's own): the
		// dvars, or where all are empty the kept file of this PC's last game of that kind (a network game it hosted, or the split
		// screen)
		static std::string StartChoice(bool network);
		// a session begins on this PC, before its first level: the host's mode and choice (the same on both PCs of a network game)
		static void SessionStart(int mode, const std::string& choice);
		static void SessionEnd();
		// the fitting room closed (CoopLooksRoom, the choice dvars set): kept for this PC's next game of that kind (a network
		// game's only where this PC hosts)
		static void KeepChoice(bool network, bool host);
	};
}
