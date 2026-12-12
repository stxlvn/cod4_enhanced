#pragma once

namespace Components
{
	// Co-op core (Phase 1: a second player in one SP process, driven by a test bot).
	// IW3 SP is built for one client; this module gives it the two-client storage IW4 SP (Spec Ops) has natively:
	// svs.clients and level.clients point at 2-entry arrays of our own, level.maxclients = 2 when co-op is on,
	// entity 1 is the second player, and the second client is connected and spawned next to the first.
	class Coop : public Component
	{
	public:
		Coop();

		static void Log(_Printf_format_string_ const char* fmt, ...);
		static void LogFileOnly(const char* text); // coop.log only (any thread; Log also prints to the game's console)
		static void LogQuiet(_Printf_format_string_ const char* fmt, ...); // the same, formatted: for lines written all the time
		static std::wstring LogPath(); // the file it writes to, empty while there is none
		// Number of players in the current level (1 = plain single player).
		static int Players();
		// Will the level that is loading have two players (a session, or the coop_players 2 test bot)? Known before G_InitGame
		// decides Players(): the level's scripts load first.
		static bool LoadingTwoPlayers();
		// Co-op saves live apart from the player's own: save/coop of the profile. Each playthrough has a folder of its own there,
		// save/coop/<key> (its saves, autosaves in <key>/autosave, and its progress.txt), so a session with another partner never
		// overwrites one; the key is 8 hex digits the host makes for a new playthrough and sends to the partner (coopLaunch), so
		// both PCs keep their copies under the same name. The key "" is save/coop itself: console sessions without a key and
		// checkpoints from before playthroughs (2026-11-30). Set at each level's script load (two players or one); the game's
		// loader reads the name stored with the save, so only the writer (G_WriteGame's filename) is redirected.
		static void SetSaveFolder(bool coop);
		// the playthrough the session saves into (set by coop_host and by the host's coopLaunch, before the level loads)
		static void SetPlaythrough(const std::string& key);
		static std::string Playthrough();
		// a key no playthrough folder of this PC has yet
		static std::string NewPlaythroughKey();
		// the profile's save/coop, with backslashes ("" without a profile)
		static std::string SaveDir();
		// 8 hex digits, or "" (save/coop itself)
		static bool ValidPlaythroughKey(const std::string& key);
		// the playthrough of a save path relative to save/coop ("<key>/autosave/x" -> "<key>", "autosave/x" -> "")
		static std::string PlaythroughOfPath(const std::string& path);
		// outside a session: sv_lastSaveGame back to single player's own last save if a co-op commit left a co-op one in it
		static void KeepSoloLastSave();
		static void ApplyHiddenStaticModels(); // static models hidden by coophidesmodel, again after a world or level life change
		// a playthrough's last co-op checkpoint (save\coop\<key>\progress.txt, written by the GSC builtin coopcheckpoint)
		struct Progress
		{
			std::string key;  // the playthrough ("" = save\coop itself)
			std::string map;
			std::string save; // relative to the playthrough's folder, '/' separators, no .svg
			std::string tag;  // <map>_<level time>, the same on both PCs of the session
			int skill = 1;
			int skill2 = -1;  // split screen: player 2's own difficulty (-1: player 1's)
			std::string peer;
			std::string scripts; // CoopScripts::FilesHash() when it was taken ("" in checkpoints from before 2026-11-30)
			// the game loads a save only with the script files it was taken with ("Save game saved with different script files"):
			// a checkpoint from another version of the mod's scripts starts its mission from the beginning instead
			bool current = false;
			bool split = false; // played in split screen (role "split"): only a split screen loads it, as in MW2 Enhanced
			std::vector<std::string> members; // the partners who played it, UTF-8 nicknames, the first first
			FILETIME time{};                  // progress.txt's last write
			// the save relative to save\coop, as loadgame coop/<it> takes it
			std::string LoadPath() const { return key.empty() ? save : key + "/" + save; }
		};
		// the session's playthrough (Playthrough()), or the one named
		static bool ReadProgress(Progress& out);
		static bool ReadProgress(const std::string& key, Progress& out);
		// the checkpoint's save file ("" without a profile)
		static std::string CheckpointFile(const Progress& p);
		// a checkpoint from the other PC (CoopSaveShare) into save\coop\<p.key>, as if it was played here: the save's bytes and a
		// progress.txt (p: key, map, save, tag, skill, scripts, members)
		static bool StoreCheckpoint(const Progress& p, const std::string& save);
		// every playthrough of two PCs, or of a split screen, with a checkpoint that is still there, the newest first, at most max
		static std::vector<Progress> ListProgress(size_t max, bool split = false);
		// Entity / client pointers (raw: the mod's structs are not checked against the exe for every field).
		static std::uint8_t* Entity(int num);
		static std::uint8_t* GameClient(int num);
		static std::uint8_t* ServerClient(int num);
		static int LevelTimeNow();
		// player n is down (waiting for a revive, Phase 4)
		static bool Downed(int n);
		// QA: damage player n through G_Damage
		static void Hurt(int n, int damage);
		static void Hurt(int n, int damage, int mod, float fromYaw, int attacker = -1); // attacker: a player's index, -1 = the world
		// friendly fire between the players in this session (the host's lobby choice, both PCs: CoopNet's coopLaunch)
		static void SetFriendlyFire(bool on);
		// one-process test bot: the weapon the server selected for player 2
		static void SetBotWeaponSelect(int weapon);
		static int BotWeaponSelect(); // the last weapon the server selected for player 2 in one process (0: none this level)
		// a key command notification of player n, run by the frames on both PCs
		static void CommandNotify(int n, const char* name);
		// lastUsercmd of client n = cmd (0x38 bytes), then ClientThink(n)
		static void Think(int n, const std::uint8_t* cmd);
		// the test bot's usercmd for player 2 (coop_bot mode, kit, god), serverTime left as it is (CoopSplit: built in his own
		// client context, run by the server from his usercmd ring)
		static void BotCmd(std::uint8_t* cmd);
		static void LogBot(); // player 2's state in the log once a second (QA)
		// test bot: moves/angles/buttons/weapon for player self, relative to player other
		static void FillBotCmd(int self, int other, std::uint8_t* cmd, const char* mode, bool fire);

	private:
		static char saveFormat[64];
		static int __cdecl ClientConnect_Hook();
		static void ConnectSecondClient();
		static void __cdecl ClientSpawn_Hook(std::uint8_t* ent);
		static int __cdecl SelectSpawnPoint_Hook(float* origin, float* angles);
		static void __cdecl PlayerTrail_Hook(std::uint8_t* ent);
		static void BotThink();
		static bool FindSpotNear(const float* center, float yawDeg, float* out, bool overSpawners = false);
		static void GScr_SpotNear();
		static void GScr_CloneBrushModel(Game::scr_entref_t entref);
		static void GScr_HideStaticModel();
	};
}
