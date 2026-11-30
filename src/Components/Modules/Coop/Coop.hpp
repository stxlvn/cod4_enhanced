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

		static void Log(const char* fmt, ...);
		// Number of players in the current level (1 = plain single player).
		static int Players();
		// Will the level that is loading have two players (a session, or the coop_players 2 test bot)? Known before G_InitGame
		// decides Players(): the level's scripts load first.
		static bool LoadingTwoPlayers();
		// Co-op saves live apart from the player's own: save/coop of his profile (autosaves in save/coop/autosave). Set at each
		// level's script load (two players or one); the game's loader reads the name stored with the save, so only the writer
		// (G_WriteGame's filename) is redirected.
		static void SetSaveFolder(bool coop);
		// outside a session: sv_lastSaveGame back to single player's own last save if a co-op commit left a co-op one in it
		static void KeepSoloLastSave();
		// this PC's last co-op checkpoint (save\coop\progress.txt, written by the GSC builtin coopcheckpoint)
		struct Progress
		{
			std::string map;
			std::string save; // relative to save\coop, '/' separators, no .svg
			std::string tag;  // <map>_<level time>, the same on both PCs of the session
			int skill = 1;
			std::string peer;
			std::string scripts; // CoopScripts::FilesHash() when it was taken ("" in checkpoints from before 2026-11-30)
			// the game loads a save only with the script files it was taken with ("Save game saved with different script files"):
			// a checkpoint from another version of the mod's scripts starts its mission from the beginning instead
			bool current = false;
		};
		static bool ReadProgress(Progress& out);
		// Entity / client pointers (raw: the mod's structs are not checked against the exe for every field).
		static std::uint8_t* Entity(int num);
		static std::uint8_t* GameClient(int num);
		static std::uint8_t* ServerClient(int num);
		static int LevelTimeNow();
		// player n is down (waiting for a revive, Phase 4)
		static bool Downed(int n);
		// QA: damage player n through G_Damage
		static void Hurt(int n, int damage);
		static void Hurt(int n, int damage, int mod, float fromYaw);
		// one-process test bot: the weapon the server selected for player 2
		static void SetBotWeaponSelect(int weapon);
		// a key command notification of player n, run by the frames on both PCs
		static void CommandNotify(int n, const char* name);
		// lastUsercmd of client n = cmd (0x38 bytes), then ClientThink(n)
		static void Think(int n, const std::uint8_t* cmd);
		// test bot: moves/angles/buttons/weapon for player self, relative to player other
		static void FillBotCmd(int self, int other, std::uint8_t* cmd, const char* mode, bool fire);

	private:
		static char saveFormat[32];
		static int __cdecl ClientConnect_Hook();
		static void ConnectSecondClient();
		static void __cdecl ClientSpawn_Hook(std::uint8_t* ent);
		static int __cdecl SelectSpawnPoint_Hook(float* origin, float* angles);
		static void __cdecl PlayerTrail_Hook(std::uint8_t* ent);
		static void BotThink();
		static bool FindSpotNear(const float* center, float yawDeg, float* out, bool overSpawners = false);
		static void GScr_SpotNear();
	};
}
