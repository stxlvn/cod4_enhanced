#include "STDInc.hpp"
#include "CoopScripts.hpp"
#include "CoopQA.hpp"
#include "CoopNet.hpp"
#include "CoopMenus.hpp"
#include "CoopLogo.hpp"
#include "CoopLobby.hpp"
#include "CoopWatchdog.hpp"
#include "CoopPing.hpp"
#include "CoopChat.hpp"
#include "CoopFirewall.hpp"
#include "CoopConsole.hpp"
#include "CoopFlash.hpp"
#include "CoopPads.hpp"
#include "CoopRumble.hpp"
#include "CoopInput.hpp"
#include "CoopAim.hpp"
#include "CoopWorld.hpp"
#include "CoopMapCheck.hpp"
#include "CoopCinema.hpp"
#include "CoopShadow.hpp"
#include "CoopOptions.hpp"
#include "CoopScriptStack.hpp"
#include "CoopLooks.hpp"
#include "CoopLooksRoom.hpp"
#include "CoopModelLight.hpp"
#include "CoopFxMesh.hpp"
#include "CoopFxPool.hpp"
#include <io.h>
#include "CoopVideo.hpp"
#include "CoopReport.hpp"
#include "CoopUpdate.hpp"
#include "CoopVoice.hpp"
#include "CoopDisplay.hpp"
#include "CoopDxWrapper.hpp"
#include "CoopStartGuard.hpp"
#include "CoopGpu.hpp"
#include "CoopHud.hpp"
#include "CoopUpnp.hpp"
#include "CoopSteam.hpp"
#include "CoopWine.hpp"
#include "CoopShaderStats.hpp"
#include "CoopSplit.hpp"

// Co-op Phase 1: a second player in one SP process.
// Addresses are for iw3sp_mod.exe of IW3SP-MOD v4.1.5 (image base 0x400000). Reverse engineering notes: local/cod4/PORT-PLAN.md,
// local/cod4/re/iw3-counterparts.md (not in the repo). Offsets are raw on purpose: they were read from the exe, the mod's
// Structs.hpp is not checked field by field.

namespace Components
{
	namespace
	{
		// g_entities
		constexpr DWORD G_ENTITIES = 0xC81418;
		constexpr int ENT_SIZE = 0x274;
		constexpr int ENT_ORIGIN = 0xE0;     // r.currentOrigin
		constexpr int ENT_INUSE = 0xA8;      // r.inuse
		constexpr int ENT_CLIENT = 0x100;
		constexpr int ENT_SENTIENT = 0x108;
		constexpr int ENT_HANDLER = 0x11A;

		// level_locals_t
		constexpr DWORD LEVEL_CLIENTS = 0xE18E18;
		constexpr DWORD LEVEL_NUM_ENTITIES = 0xE18E24;
		constexpr DWORD LEVEL_MAXCLIENTS = 0xE18E48;
		constexpr DWORD LEVEL_TIME = 0xE18E50;
		constexpr DWORD SV_NUM_ENTITIES = 0x14BFB20;

		// gclient_s (0xB418)
		constexpr int GCLIENT_SIZE = 0xB418;
		constexpr int GC_PMTYPE = 0x4;
		constexpr int GC_ORIGIN = 0x1C;
		constexpr int GC_DELTA_ANGLES = 0x64;
		constexpr int GC_CLIENTNUM = 0xB8;
		constexpr int GC_OFFHAND = 0xBC;
		constexpr int GC_WEAPON = 0xC4;
		constexpr int GC_VIEWANGLES = 0xE4;
		constexpr int GC_CONNECTED = 0xB2D8;  // pers.connected: 1 connecting, 2 connected

		// client_t (0xD728)
		constexpr DWORD SVS_CLIENTS = 0x14C2BA0;
		constexpr int SVCL_SIZE = 0xD728;
		constexpr int SVCL_LASTCMD = 0x2410;
		constexpr int SVCL_GENTITY = 0x2448;

		constexpr int USERCMD_SIZE = 0x38;

		// functions
		constexpr DWORD ClientConnect_f = 0x4A61F0;       // client 0 only
		constexpr DWORD ClientSpawn_f = 0x4A62A0;         // cdecl(gentity_s*), any client
		constexpr DWORD ClientThink_f = 0x4A3D30;         // clientNum in EAX
		constexpr DWORD SelectSpawnPoint_f = 0x4A5930;    // cdecl(origin, angles)
		constexpr DWORD PlayerTrail_f = 0x4FD3F0;         // Sentient_UpdatePlayerTrail, cdecl(ent); global trail, player 1 only
		constexpr DWORD G_InitGentity_f = 0x4EFAF0;       // ent in ESI
		constexpr DWORD Sentient_Alloc_f = 0x4FCC30;
		constexpr DWORD G_InitActors_f = 0x4778C0;
		constexpr DWORD G_InitGame_after_f = 0x4ADCF0;
		constexpr DWORD ClientSpawn_init_f = 0x4A5AB0;    // called in ClientSpawn after the gclient memset, arg in EAX
		constexpr DWORD SV_Trace_f = 0x5C9AC0;            // results EDI, mins EAX; stack: start, maxs, end, ignore, mask, 0, 0, 0
		constexpr DWORD PLAYER_MINS = 0x67AF40;
		constexpr DWORD PLAYER_MAXS = 0x67AF34;
		constexpr int MASK_PLAYER = 0x281C011;             // the player's clipmask (ClientSpawn)

		alignas(16) std::uint8_t sv_clients[2 * SVCL_SIZE];
		alignas(16) std::uint8_t g_clients[2 * GCLIENT_SIZE];

		int players = 1;          // players in the running level
		int spawning = -1;        // client being spawned by us
		int lastLog = -1000000;
		FILE* logFile = nullptr;
		std::wstring logPath; // where it really is (LogPath)

		Game::dvar_s* coop_players = nullptr;
		Game::dvar_s* coop_bot = nullptr;
		Game::dvar_s* coop_botfire = nullptr;
		Game::dvar_s* coop_botgod = nullptr;
		Game::dvar_s* coop_botpose = nullptr;
		Game::dvar_s* coop_qa_nodown = nullptr;
		Game::dvar_s* coop_botkit = nullptr;

		// playerState_s fields used here are taken from the mod's Structs.hpp; its layout is checked at load against offsets read from the exe.
		bool psLayoutOk = false;

		// Test kit: player 2 gets player 1's weapons and ammo (the level scripts give weapons to level.player only).
		void MirrorKit()
		{
			auto* src = reinterpret_cast<Game::playerState_s*>(Coop::GameClient(0));
			auto* dst = reinterpret_cast<Game::playerState_s*>(Coop::GameClient(1));
			std::memcpy(dst->weapons, src->weapons, sizeof(dst->weapons));
			std::memcpy(dst->ammo, src->ammo, sizeof(dst->ammo));
			std::memcpy(dst->ammoclip, src->ammoclip, sizeof(dst->ammoclip));
			std::memcpy(dst->weaponmodels, src->weaponmodels, sizeof(dst->weaponmodels));
			dst->weapon = src->weapon;
			Coop::Log("kit: player 2 got player 1's weapons, current %u (clip %d, ammo %d)", src->weapon, src->ammoclip[src->weapon & 127],
				src->ammo[src->weapon & 127]);
		}

		struct Trace
		{
			float fraction;
			float normal[3];
			int surfaceFlags;
			int contents;
			const char* material;
			int hitType;
			std::uint16_t hitId, modelIndex, partName, partGroup;
			bool allsolid, startsolid, walkable;
			char pad;
		};
		static_assert(sizeof(Trace) == 0x2C);

		struct IgnoreEnt
		{
			int baseEntity;
			int parentEntity;
			bool ignoreSelf, ignoreParent, ignoreSiblings, ignoreChildren;
		};

		void SV_Trace(Trace* results, const float* start, const float* mins, const float* maxs, const float* end, IgnoreEnt* ignore, int mask)
		{
			__asm
			{
				push 0
				push 0
				push 0
				push mask
				push ignore
				push end
				push maxs
				push start
				mov eax, mins
				mov edi, results
				mov ecx, SV_Trace_f
				call ecx
				add esp, 0x20
			}
		}

		void ClientThink(int clientNum)
		{
			__asm
			{
				mov eax, clientNum
				mov ecx, ClientThink_f
				call ecx
			}
		}

		void G_InitGentity(std::uint8_t* ent)
		{
			__asm
			{
				mov esi, ent
				mov ecx, G_InitGentity_f
				call ecx
			}
		}

		short Angle2Short(float a)
		{
			return static_cast<short>(static_cast<int>(a * 65536.0f / 360.0f) & 0xFFFF);
		}

		int LevelTime()
		{
			return *reinterpret_cast<int*>(LEVEL_TIME);
		}

		bool consoleReady = false;
		DWORD consoleThread = 0; // the thread that may print to the game's console (the main one, which marked it ready)

		// Downed players = IW4 Spec Ops last stand (maps\_coop.gsc does the rest). The mark lives in the player state: pm_flags bit 27,
		// so it is saved and loaded with the player. Not bit 24 (the first choice): the game's PlayerLinkToAbsolute 0x4CAD10 sets
		// 0x1000000 (OR at 0x4CAE1B), so every first-person scene looked like both players down; bit 25 is the game's too (an OR /
		// TEST / AND on +0xC in the exe); 26-31 have none. The snapshot does not carry it (measured 13 December: the server's
		// 0x85c0002 reached the client as 0x5c0002; KisakCOD's netfield table sends pm_flags in 26 bits), so the player's own client knows a downed player by
		// his eye height target 22 (DOWN_EYE), as IW4 does (see the last stand movement below).
		constexpr std::uint32_t PMF_COOP_DOWNED = 0x08000000;
		constexpr int DOWN_EYE = 22;
		// Up again: the stance is the client's (usercmd BUTTON_PRONE 0x100 / BUTTON_CROUCH 0x200, set from his stance events), so after
		// get_up's setstance "stand" his commands still say prone until his PC has that event: a frame or two alone, over the network
		// every command made before (the partner's run ahead of the level by the round trip and the cushion), and with them the eye
		// went down towards prone's 11 and he lay down again (14 December: on a slope 22 -> 13.9; the partner 43 -> 27 -> 60). So the
		// stance buttons of a revived player's commands are left out for RISE_MS of command time from his revive. riseUntil is set by
		// the level on both PCs at the same tick from his player state, and this PC's prediction reads the same value (one process).
		constexpr int RISE_MS = 1000;
		int riseUntil[2] = { 0, 0 };
		int reviveUse[2] = { 0, 0 };
		int botWeaponSelect = 0; // one-process bot: the last "sw" the server sent to player 2

		bool IsDown(int n)
		{
			if (n < 0 || n >= 2 || n >= players || !*reinterpret_cast<void**>(LEVEL_CLIENTS))
				return false;
			return (*reinterpret_cast<std::uint32_t*>(Coop::GameClient(n) + 0xC) & PMF_COOP_DOWNED) != 0;
		}

		void SetDown(int n, bool down)
		{
			if (n < 0 || n >= 2 || n >= players || !*reinterpret_cast<void**>(LEVEL_CLIENTS))
				return;
			auto& flags = *reinterpret_cast<std::uint32_t*>(Coop::GameClient(n) + 0xC);
			flags = down ? (flags | PMF_COOP_DOWNED) : (flags & ~PMF_COOP_DOWNED);
			// up again: the eye height target 22 marks a downed player for the movement code too, so it goes now (stand: get_up's
			// setstance "stand"); his commands' stance is left out for RISE_MS
			auto* ps = reinterpret_cast<Game::playerState_s*>(Coop::GameClient(n));
			if (!down && ps->viewHeightTarget == DOWN_EYE)
			{
				ps->viewHeightTarget = 60;
				ps->viewHeightLerpTime = 0;
				riseUntil[n] = ps->commandTime + RISE_MS;
			}
			if (down)
				riseUntil[n] = 0;
		}

		// The player's die handler (entityHandlers[0x11].die = player_die 0x4ADF60, pointer at 0x6DEBF4, called by G_Damage 0x4AE5E0):
		// - a player whose partner is up does not die: 1 health, marked down (IW4: EnableDeathShield + the "deathshield" notify);
		// - a downed player does not die either (death shield): the script ends the last stand (bleed-out / both down -> mission failed).
		// Both PCs run this at the same tick (same damage, same simulation).
		// Levels without the last stand: Aftermath (no enemies, its own scripted death; the plan: a player who dies there dies as
		// in the game)
		bool NoDownsLevel()
		{
			const auto* map = Dvars::Functions::Dvar_FindVar("mapname");
			return map && map->current.string && !std::strcmp(map->current.string, "aftermath");
		}

		void __cdecl PlayerDie_Hook(std::uint8_t* self, std::uint8_t* inflictor, std::uint8_t* attacker, int damage, int mod, int weapon,
			const float* dir, int hitLoc)
		{
			const int me = static_cast<int>((self - reinterpret_cast<std::uint8_t*>(G_ENTITIES)) / ENT_SIZE);
			if (players > 1 && me >= 0 && me < 2 && !(coop_qa_nodown && coop_qa_nodown->current.enabled) && !NoDownsLevel())
			{
				bool keep = IsDown(me);
				if (!keep)
				{
					const int other = 1 - me;
					std::uint8_t* oe = Coop::Entity(other);
					std::uint8_t* oc = Coop::GameClient(other);
					keep = oe[ENT_INUSE] && *reinterpret_cast<int*>(oe + 0x144) > 0 && !IsDown(other) &&
						*reinterpret_cast<int*>(oc + GC_CONNECTED) == 2 && *reinterpret_cast<int*>(oc + GC_PMTYPE) < 4;
					if (keep)
					{
						SetDown(me, true);
						// what hit him: the inflictor (a rocket, a grenade, an actor) and the attacker, as entity numbers and classnames
						const auto describe = [](std::uint8_t* e, char* out, size_t n)
						{
							if (!e)
							{
								std::snprintf(out, n, "none");
								return;
							}
							const auto* g = reinterpret_cast<const Game::gentity_s*>(e);
							const char* cn = g->classname ? Game::SL_ConvertToString(g->classname) : nullptr;
							std::snprintf(out, n, "%d %s", static_cast<int>((e - reinterpret_cast<std::uint8_t*>(G_ENTITIES)) / ENT_SIZE),
								cn ? cn : "?");
						};
						char by[96], from[96];
						describe(inflictor, by, sizeof(by));
						describe(attacker, from, sizeof(from));
						Coop::Log("player %d down at tick %d (damage %d, means %d, weapon %d, by %s, from %s)", me + 1, LevelTime(), damage,
							mod, weapon, by, from);
					}
				}
				if (keep)
				{
					*reinterpret_cast<int*>(self + 0x144) = 1;
					*reinterpret_cast<std::uint32_t*>(self + 0x130) &= ~0x20u; // G_Damage's "client died" flag
					*reinterpret_cast<int*>(Coop::GameClient(me) + 0x124) = 1;  // ps.stats[STAT_HEALTH]
					return;
				}
			}
			Utils::Hook::Call<void(std::uint8_t*, std::uint8_t*, std::uint8_t*, int, int, int, const float*, int)>(0x4ADF60)(
				self, inflictor, attacker, damage, mod, weapon, dir, hitLoc);
		}

		// Friendly fire between the players (MW2 Enhanced's lobby switch: the host's choice, for both PCs; CoopNet sends it in
		// coopLaunch). G_Damage 0x4AE5E0 is every damage's way (bullets, melee, grenades, explosions); its first 5 bytes
		// (sub esp,14h; push ebx; push ebp) are moved into the stub. Off: one player's damage to the other is dropped; his own
		// grenade still hurts him, and so does anything the world or the AI does.
		bool friendlyFire = true;
		ULONGLONG ffLastLog = 0;

		bool __cdecl FriendlyFireBlocks(std::uint8_t* targ, std::uint8_t* attacker, int damage)
		{
			if (friendlyFire || players < 2 || !targ || !attacker || targ == attacker)
				return false;
			int t = -1;
			int a = -1;
			for (int i = 0; i < players && i < 2; i++)
			{
				if (Coop::Entity(i) == targ)
					t = i;
				if (Coop::Entity(i) == attacker)
					a = i;
			}
			if (t < 0 || a < 0)
				return false;
			const ULONGLONG now = GetTickCount64();
			if (now - ffLastLog > 2000)
			{
				ffLastLog = now;
				Coop::Log("friendly fire is off: player %d's damage %d to player %d dropped at tick %d", a + 1, damage, t + 1, LevelTime());
			}
			return true;
		}

		void __declspec(naked) G_Damage_Stub()
		{
			__asm
			{
				pushad
				push dword ptr [esp + 0x38] // damage (6th argument; 0x20 pushad)
				push dword ptr [esp + 0x30] // attacker (3rd)
				push dword ptr [esp + 0x2C] // targ (1st)
				call FriendlyFireBlocks
				add esp, 0xC
				mov [esp + 0x1C], eax       // into the saved EAX (G_Damage does not read EAX)
				popad
				test al, al
				jnz dropped
				sub esp, 0x14
				push ebx
				push ebp
				push 0x4AE5E5
				ret
			dropped:
				ret
			}
		}

		// Last stand movement as IW4 (pm_type 5, PM_LASTSTAND, in IW4 SP ClientThink 0x14015be30): IW4's PM_CheckDuck (x64 rva 0x775b0)
		// keeps the eye height target 22 in the player state (between crouch 40 and prone 11), moves the eye there at 180/s and gives
		// the player prone's flags (he lies); its PM_CmdScaleForStance (rva 0x785d0) scales a target of 22 by
		// player_lastStandCrawlSpeedScale (default 0.2). IW3 SP has no last stand pm_type; its pmove code, shared by the server and the
		// client's prediction, gets it here. Downed = pm_flags bit 27 (the server's mark) or the target 22 (all the client gets of
		// it). Before 13 December the target was 22 only inside the eye height call and the crouch target was put back, so the
		// client, which never saw bit 27, moved the eye back up each frame from the 22 each snapshot brought: the view shook
		// (owner: "the screen shakes up and down very fast"; measured: the eye between 13 and 22).
		// - PM_CheckDuck 0x5B9E50 (EDI = pm, [esp+4] = pml, caller pops), called by PmoveSingle at 0x5BD09B, 0x5BD13A, 0x5BD1C5,
		//   0x5BD231: CheckDuck_Stub. For a downed player the target is 11 going in (prone's: the stance code's choice of the eye height
		//   keeps it and does not start a prone slowdown each frame) and 22 coming out (so the snapshot carries it);
		// - its call of PM_ViewHeightAdjust 0x5B99C0 at 0x5BA547 (ECX = pml, [esp+4] = pm, caller pops): the target 22 for the call
		//   (the adjust moves the eye there at 180/s, the path IW3 MP last stand uses), then 11, so the code after it gives the player
		//   prone's bounds and flags;
		// - PM_CmdScaleForStance 0x5B82A0 (EAX = pm, result in ST0), called at 0x5B8539 and 0x5BAB5E: the crawl scale instead.
		Game::dvar_s* coop_crawlscale = nullptr;
		int duckDowned = 0;  // the PM_CheckDuck that runs now is a downed player's (pmove does not nest)
		int duckEyeDone = 0; // and it reached the eye height call (not the dead, vehicle or sprint paths)

		float __cdecl CrawlScale()
		{
			return coop_crawlscale ? coop_crawlscale->current.value : 0.2f;
		}

		bool PlayerStateDown(const Game::playerState_s* ps)
		{
			return (static_cast<std::uint32_t>(ps->pm_flags) & PMF_COOP_DOWNED) != 0 || ps->viewHeightTarget == DOWN_EYE;
		}

		int __cdecl CheckDuckEnter(std::uint8_t* pm)
		{
			auto* ps = *reinterpret_cast<Game::playerState_s**>(pm);
			duckDowned = PlayerStateDown(ps) ? 1 : 0;
			duckEyeDone = 0;
			if (duckDowned)
			{
				ps->viewHeightTarget = 11;
				ps->viewHeightLerpTime = 0;
			}
			else if (ps->clientNum >= 0 && ps->clientNum < 2 && riseUntil[ps->clientNum])
			{
				// pm->cmd.serverTime in the window (a value left from another level or a load lies outside it)
				const int t = *reinterpret_cast<int*>(pm + 4);
				if (t < riseUntil[ps->clientNum] && t >= riseUntil[ps->clientNum] - RISE_MS)
					*reinterpret_cast<int*>(pm + 8) &= ~0x300; // pm->cmd.buttons: stand
			}
			return duckDowned;
		}

		void __cdecl CheckDuckLeave(std::uint8_t* pm)
		{
			if (duckDowned && duckEyeDone)
				(*reinterpret_cast<Game::playerState_s**>(pm))->viewHeightTarget = DOWN_EYE;
			duckDowned = duckEyeDone = 0;
		}

		void __declspec(naked) CheckDuck_Stub()
		{
			__asm
			{
				push edi                    // pm, kept for after the call
				push edi
				call CheckDuckEnter
				add esp, 4
				push dword ptr [esp + 8]    // pml (pm, return address above it)
				mov eax, 0x5B9E50
				call eax                    // EDI = pm
				add esp, 4
				pop edi
				push edi
				call CheckDuckLeave
				add esp, 4
				ret
			}
		}

		// Getting up (13 December: the eye went 22 -> ~12 -> 60). PM_ViewHeightAdjust lerps to a stance's height (11, 40, 60) along
		// fixed tables that start at a stance's height: rising from under 40 starts the prone-to-crouch one at 11, so an eye at the
		// downed 22 first dropped to 11. An eye at no stance's height with no lerp going (only the downed eye: the game's own lerps
		// end on a stance's height) now goes straight at the game's 180 units a second (its path for other targets) to the next
		// stance height on the way, and the table goes on from there: 22 -> 40 in 0.1 s, then crouch to stand as always.
		int eyeTarget = 0; // the stance's target, kept while the eye goes straight
		int eyeLevel = 0;  // the stance height it goes to

		int __cdecl EyeStraightEnter(std::uint8_t* pm)
		{
			auto* ps = *reinterpret_cast<Game::playerState_s**>(pm);
			const int target = ps->viewHeightTarget;
			const float eye = ps->viewHeightCurrent;
			if (ps->viewHeightLerpTime || eye == 0.0f || (target != 11 && target != 40 && target != 60) || eye == 11.0f || eye == 40.0f
				|| eye == 60.0f || eye == static_cast<float>(target))
				return 0;
			const bool up = eye < static_cast<float>(target);
			eyeTarget = target;
			eyeLevel = up ? (eye < 40.0f ? 40 : 60) : (eye > 40.0f ? 40 : 11);
			ps->viewHeightTarget = up ? eyeLevel + 1 : eyeLevel - 1; // no stance's height: straight
			return 1;
		}

		void __cdecl EyeStraightLeave(std::uint8_t* pm)
		{
			auto* ps = *reinterpret_cast<Game::playerState_s**>(pm);
			const float level = static_cast<float>(eyeLevel);
			if ((ps->viewHeightTarget > eyeLevel && ps->viewHeightCurrent >= level) || (ps->viewHeightTarget < eyeLevel && ps->viewHeightCurrent <= level))
				ps->viewHeightCurrent = level;
			ps->viewHeightTarget = eyeTarget;
		}

		void __declspec(naked) ViewHeightAdjust_Stub()
		{
			__asm
			{
				cmp duckDowned, 0
				jne down
				push ecx                    // pml
				push dword ptr [esp + 8]    // pm (the return address and pml above it)
				call EyeStraightEnter
				add esp, 4
				pop ecx
				test eax, eax
				jnz straight
				mov eax, 0x5B99C0
				jmp eax
			straight:
				push dword ptr [esp + 4]    // pm
				mov eax, 0x5B99C0
				call eax                    // ECX = pml
				add esp, 4
				push dword ptr [esp + 4]
				call EyeStraightLeave
				add esp, 4
				ret
			down:
				mov eax, [esp + 4]          // pm
				mov eax, [eax]              // ps
				mov dword ptr [eax + 0xF0], 22
				push dword ptr [esp + 4]    // pm
				mov eax, 0x5B99C0
				call eax                    // ECX (pml) untouched
				add esp, 4
				mov eax, [esp + 4]
				mov eax, [eax]
				mov dword ptr [eax + 0xF0], 11 // prone's bounds and flags after this call (IW4: 22 lies)
				mov duckEyeDone, 1
				ret
			}
		}

		// Triggers a player touches (trigger_multiple: flag_set, spawn and course triggers ...): G_RunFrame state 1 calls
		// G_UpdatePlayerTriggers 0x4A3F80 (EAX = entity; it also moves his sentient's path node, then G_TouchTriggers 0x4A2F30 with
		// EDI = entity) at 0x4BAB99 for g_entities[0] only, so player 2 never fired a trigger (killhouse: the top of the ladder on his
		// turn). Now it runs for every player, in entity order, on both PCs at the same tick.
		void UpdatePlayerTriggersFor(std::uint8_t* ent)
		{
			__asm
			{
				mov eax, ent
				mov ecx, 0x4A3F80
				call ecx
			}
		}

		// Levels set the threat bias (sentient +0x8, ent.threatbias) and the threat bias group (+0xC, setthreatbiasgroup) on
		// level.player only: the "player" / "allies" groups most levels put him in, ambush's "oblivious" scenes, _gameskill's bias.
		// Player 2 follows player 1's every frame so the AI treats both alike. (Not ignoreme: the last stand sets it per player.)
		void MirrorThreatBias()
		{
			auto* s1 = *reinterpret_cast<std::uint8_t**>(Coop::Entity(0) + ENT_SENTIENT);
			if (!s1)
				return;
			for (int n = 1; n < players; n++)
			{
				auto* s2 = *reinterpret_cast<std::uint8_t**>(Coop::Entity(n) + ENT_SENTIENT);
				if (!s2 || !Coop::Entity(n)[ENT_INUSE])
					continue;
				*reinterpret_cast<int*>(s2 + 0x8) = *reinterpret_cast<int*>(s1 + 0x8);
				*reinterpret_cast<int*>(s2 + 0xC) = *reinterpret_cast<int*>(s1 + 0xC);
			}
		}

		// The actor pool with two players: the stock game has 33 sentients = 32 actors + 1 player; player 2 takes one, so the 32nd
		// actor got no sentient and its spawn failed (The Coup's drive: "couldn't spawn from sneakattack_victim2 because there are
		// no free actors", then a script error on the undefined AI, fatal with developer 1). With two players ai_count (Actor_Alloc's
		// limit, 0x4770F0; dvar pointer 0xE0D980) is held at 31, and SP_actor makes room the stock way (Actor_FreeExpendable: the
		// farthest actor player 1 cannot see) for every spawn the stock game would still have had a slot for (fewer than 32 actors),
		// as it does for a forcespawn spawner (spawnflags 2). Spawns beyond that fail as in the stock game.
		constexpr DWORD AI_COUNT_DVAR = 0xE0D980;
		constexpr DWORD LEVEL_ACTOR_COUNT = 0xE18E64;
		constexpr DWORD SP_ACTOR_FORCE_TEST = 0x476DC7;
		bool actorRoomOk = false;
		int actorRoom = 0; // read by the naked stub

		void HoldActorLimit()
		{
			auto* d = *reinterpret_cast<Game::dvar_s**>(AI_COUNT_DVAR);
			if (!d)
				return;
			const int want = actorRoom ? 31 : 32;
			if (d->current.integer > want || (!actorRoom && d->current.integer == 31))
				d->current.integer = want;
		}

		// The client's entity events (CG_EntityEvent 0x418950, KisakCOD cg_event.cpp): SP takes an event as the local player's own
		// ("isPlayerView") for any ET_PLAYER entity (0x4189A8 CMP eType,1 / 0x4189B6 SETZ BL), so the other player's events ran as
		// this PC's player's: his EV_NOAMMO (Safehouse's designator, fired empty) made CG_OutOfAmmoChange switch this PC's player to
		// his next weapon (the shotgun) while the server still had him on the old one, and he fired nothing until he chose again
		// (runs vairB-vair9); the weapon of a "player view" event is also this PC's player's (0x418A04). Now only the entity of this
		// PC's player is the player view.
		int eventLocal = 0;

		int __cdecl EventLocalEntity()
		{
			if (CoopSplit::Context() == 1)
				return 1; // player 2's cgame frame on a split screen
			return CoopNet::Active() ? CoopNet::LocalClient() : 0;
		}

		void __declspec(naked) PlayerViewEvent_Stub()
		{
			__asm
			{
				setz bl
				test bl, bl
				jz done
				pushad
				call EventLocalEntity
				mov eventLocal, eax
				popad
				push eax
				movzx eax, word ptr [ebp + 0x76] // nextState.number
				cmp eax, eventLocal
				pop eax
				je done
				xor bl, bl
			done:
				mov ecx, dword ptr ds:[0x7F771C]
				push 0x4189B9
				ret
			}
		}

		void __declspec(naked) ActorRoom_Stub()
		{
			__asm
			{
				test byte ptr [ebx + 0x12C], 2
				jnz force
				cmp actorRoom, 0
				je fail
				mov eax, dword ptr ds:[0E18E64h]
				cmp eax, 32
				jge fail
			force:
				push 0x476DD0 // the stock forcespawn path: free expendable actors, then Actor_Alloc again
				ret
			fail:
				push 0x476E1E
				ret
			}
		}

		// Screenshots from the frame itself: the stock screenshot / screenshotJPEG read the screen (R_GetFrontBufferData 0x5F9620,
		// IDirect3DSwapChain9::GetFrontBufferData), so a window over the game (the test copies under the desktop app) was in the
		// picture, and a window partly off-screen gave none. The same function reads the device's back buffer instead (copied to
		// system memory; a multisampled one resolved first). Arguments as the exe calls it: width, height, buffer (3 bytes per pixel,
		// B G R, rows top-down), cdecl, returns bool.
		constexpr DWORD R_GET_FRONT_BUFFER_DATA = 0x5F9620;
		Game::dvar_s* r_screenshotBackBuffer = nullptr;

		bool __cdecl ScreenshotFromBackBuffer(int width, int height, std::uint8_t* buffer)
		{
			IDirect3DDevice9* dev = Game::dx ? Game::dx->device : nullptr;
			if (!dev || !buffer || width <= 0 || height <= 0)
				return false;
			IDirect3DSurface9* back = nullptr;
			if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || !back)
				return false;
			D3DSURFACE_DESC desc{};
			back->GetDesc(&desc);
			IDirect3DSurface9* source = back;
			IDirect3DSurface9* resolved = nullptr;
			if (desc.MultiSampleType != D3DMULTISAMPLE_NONE)
			{
				if (FAILED(dev->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &resolved, nullptr)) ||
					FAILED(dev->StretchRect(back, nullptr, resolved, nullptr, D3DTEXF_NONE)))
				{
					if (resolved)
						resolved->Release();
					back->Release();
					return false;
				}
				source = resolved;
			}
			IDirect3DSurface9* sys = nullptr;
			bool ok = SUCCEEDED(dev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &sys, nullptr)) && sys &&
				SUCCEEDED(dev->GetRenderTargetData(source, sys));
			D3DLOCKED_RECT lr{};
			if (ok && SUCCEEDED(sys->LockRect(&lr, nullptr, D3DLOCK_READONLY)))
			{
				const int w = width < static_cast<int>(desc.Width) ? width : static_cast<int>(desc.Width);
				const int h = height < static_cast<int>(desc.Height) ? height : static_cast<int>(desc.Height);
				std::memset(buffer, 0, static_cast<size_t>(width) * height * 3);
				for (int y = 0; y < h; y++)
				{
					const auto* src = static_cast<const std::uint8_t*>(lr.pBits) + static_cast<size_t>(y) * lr.Pitch;
					std::uint8_t* dst = buffer + static_cast<size_t>(y) * width * 3;
					for (int x = 0; x < w; x++, src += 4, dst += 3)
					{
						dst[0] = src[0];
						dst[1] = src[1];
						dst[2] = src[2];
					}
				}
				sys->UnlockRect();
			}
			else
				ok = false;
			if (sys)
				sys->Release();
			if (resolved)
				resolved->Release();
			back->Release();
			return ok;
		}

		// The screenshot command runs on the main thread while the render thread may still be drawing the frame (a shot read at that
		// moment lacked the last 2D draws: the version text, the name tags). So the read is done by the render thread right before
		// it presents the finished frame (RB_SwapBuffers' call of IDirect3DSwapChain9::Present), the main thread waits up to
		// 500 ms for it, else reads at once (a single-threaded renderer presents on the main thread itself).
		struct ShotRequest
		{
			int width = 0;
			int height = 0;
			std::uint8_t* buffer = nullptr;
			bool ok = false;
		};
		ShotRequest* volatile shotPending = nullptr;
		HANDLE shotDone = nullptr;
		// dxwrapper draws its brightness shader, frame limiter and frame counter in the device's Present (its
		// ApplyPrePresentFixes), while the game presents through the swap chain (RB_SwapBuffers 0x5FF450:
		// dx.windows[dx.targetWindowIndex].swapChain->Present): r_gamma did nothing in a window (QA dlm: the same picture at
		// r_gamma 0.6, 0.8 and 1.4 although the game sent its ramps). With dxwrapper, window 0's present (the device's own swap
		// chain, dx.targetWindowIndex 0x1626BF0 = 0) goes through the device's Present, the same frame.
		bool presentThroughDevice = false;

		// in RB_SwapBuffers 0x5FF464, where the engine takes Present's address from the swap chain's vtable: the call is patched,
		// not the vtable (the Steam overlay patches the code of whatever the vtable's slot points to about a second after a device
		// Reset: with our function there the two called each other until the stack was gone, MW2 Enhanced's commit a7281c9)
		HRESULT __stdcall SwapPresent_Hook(IDirect3DSwapChain9* sc, const RECT* src, const RECT* dst, HWND wnd, const RGNDATA* dirty, DWORD flags)
		{
			CoopConsole::Present(sc);
			ShotRequest* req = static_cast<ShotRequest*>(InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&shotPending), nullptr));
			if (req)
			{
				req->ok = ScreenshotFromBackBuffer(req->width, req->height, req->buffer);
				SetEvent(shotDone);
			}
			if (presentThroughDevice && *reinterpret_cast<const int*>(0x1626BF0) == 0)
				if (IDirect3DDevice9* dev = Game::dx ? Game::dx->device : nullptr)
					return dev->Present(src, dst, wnd, dirty);
			return sc->Present(src, dst, wnd, dirty, flags);
		}

		void HookSwapPresent()
		{
			// mov ecx, [eax]; mov edx, [ecx + 0xC] -> mov edx, SwapPresent_Hook (call edx follows; ECX is not read after)
			static const BYTE stock[5] = { 0x8B, 0x08, 0x8B, 0x51, 0x0C };
			if (std::memcmp(reinterpret_cast<const void*>(0x5FF464), stock, sizeof(stock)) != 0)
			{
				Coop::Log("present: RB_SwapBuffers is not the game's own code; no console panel and no back buffer screenshots");
				return;
			}
			shotDone = CreateEventW(nullptr, FALSE, FALSE, nullptr);
			Utils::Hook::Set<BYTE>(0x5FF464, 0xBA);
			Utils::Hook::Set<void*>(0x5FF465, reinterpret_cast<void*>(SwapPresent_Hook));
		}

		// the three screenshot callers' call (0x5F9AC7, 0x5F9B7C, 0x5F9BE7); the screen read stays there for r_screenshotBackBuffer 0
		bool __cdecl ScreenshotRead(int width, int height, std::uint8_t* buffer)
		{
			if (r_screenshotBackBuffer && r_screenshotBackBuffer->current.enabled)
			{
				if (shotDone)
				{
					ShotRequest req;
					req.width = width;
					req.height = height;
					req.buffer = buffer;
					ResetEvent(shotDone);
					InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&shotPending), &req);
					if (WaitForSingleObject(shotDone, 500) == WAIT_OBJECT_0)
					{
						if (req.ok)
							return true;
					}
					else if (InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&shotPending), nullptr) != &req)
					{
						WaitForSingleObject(shotDone, 500); // the render thread took it just now: let it finish with the buffer
						if (req.ok)
							return true;
					}
				}
				if (ScreenshotFromBackBuffer(width, height, buffer))
					return true;
				Coop::Log("screenshot: back buffer read failed, reading the screen");
			}
			return Utils::Hook::Call<bool(__cdecl)(int, int, std::uint8_t*)>(R_GET_FRONT_BUFFER_DATA)(width, height, buffer);
		}

		void __cdecl UpdatePlayerTriggersAll(std::uint8_t* first)
		{
			if (players > 1)
				MirrorThreatBias();
			if (actorRoomOk)
				HoldActorLimit();
			UpdatePlayerTriggersFor(first);
			for (int n = 1; n < players; n++)
			{
				std::uint8_t* ent = Coop::Entity(n);
				if (!ent[ENT_INUSE] || !*reinterpret_cast<void**>(ent + ENT_CLIENT) || !*reinterpret_cast<void**>(ent + ENT_SENTIENT))
					continue;
				if (*reinterpret_cast<int*>(Coop::GameClient(n) + GC_CONNECTED) != 2)
					continue;
				UpdatePlayerTriggersFor(ent);
			}
		}

		void __declspec(naked) UpdatePlayerTriggers_Stub()
		{
			__asm
			{
				push eax
				call UpdatePlayerTriggersAll
				add esp, 4
				ret
			}
		}

		// Per-player script HUD. SP has no newClientHudElem: HudElem_UpdateClient 0x4B4560 (cdecl client) copies every used
		// g_hudelems 0xC74818 entry (256 x 0xAC) into ps.hud (client +0x6D8), so both players saw every element. "player coophudnext()"
		// makes the next newHudElem that player's only: GScr_NewHudElem 0x4B31D0 inlines HudElem_Alloc and calls
		// HudElem_SetDefaults 0x4B2370 (EAX = hud in and out) at 0x4B31FD; the owner goes into the element's flags (+0xA8, SP uses
		// bits 1/2/4) as 0x100 << player, so a savegame keeps it. HudElem_UpdateClient is replaced by a copy that leaves out the
		// elements of the other player. All of it is simulation (both PCs build both players' ps alike).
		constexpr std::uintptr_t G_HUDELEMS = 0xC74818;
		constexpr int HUDELEM_SIZE = 0xAC;
		constexpr int HUDELEM_FLAGS = 0xA8;
		constexpr int PS_HUD = 0x6D8;
		int hudPending = -1;

		void __cdecl HudAllocated(std::uint8_t* hud)
		{
			if (hud && hudPending >= 0 && hudPending < 2)
				*reinterpret_cast<int*>(hud + HUDELEM_FLAGS) |= 0x100 << hudPending;
			hudPending = -1;
		}

		void __declspec(naked) HudSetDefaults_Stub()
		{
			__asm
			{
				mov ecx, 0x4B2370
				call ecx // EAX = hud, returned in EAX
				push eax
				push eax
				call HudAllocated
				add esp, 4
				pop eax
				ret
			}
		}

		void __cdecl HudUpdateClient(std::uint8_t* client)
		{
			int n = -1;
			for (int i = 0; i < players; i++)
			{
				if (Coop::GameClient(i) == client)
					n = i;
			}
			std::uint8_t* dest = client + PS_HUD;
			int count = 0;
			for (int h = 0; h < 256; h++)
			{
				const std::uint8_t* hud = reinterpret_cast<const std::uint8_t*>(G_HUDELEMS + h * HUDELEM_SIZE);
				if (!*reinterpret_cast<const int*>(hud))
					continue;
				const int owner = (*reinterpret_cast<const int*>(hud + HUDELEM_FLAGS) >> 8) & 3;
				if (owner && n >= 0 && !(owner & (1 << n)))
					continue;
				std::memcpy(dest + count * HUDELEM_SIZE, hud, HUDELEM_SIZE);
				count++;
			}
			for (; count < 256; count++)
			{
				int* rest = reinterpret_cast<int*>(dest + count * HUDELEM_SIZE);
				if (!*rest)
					break;
				std::memset(rest, 0, HUDELEM_SIZE);
			}
		}

		// this PC's player (one process: player 1)
		bool IsLocalPlayer(unsigned int entnum)
		{
			return static_cast<int>(entnum) == (CoopNet::Active() ? CoopNet::LocalClient() : 0);
		}

		// player coopsetreverb / coopdeactivatereverb / coopseteq / coopdeactivateeq / coopseteqlerp( the game's parameters ): the
		// game's setReverb, deactivateReverb, setEq, deactivateEq, setEqLerp (PlayerCmd_* 0x4A9C50, 0x4A9E30, 0x4A9890, 0x4A9AE0,
		// 0x4A9720, player method table from 0x6819A4) on this player's PC only, called as for player 1 (entity 0: these commands
		// go to client 0's buffer, the one each PC's client reads; only a server command, nothing of the level changes). For each
		// player's own ambience (maps/_coop_ambient.gsc); the game's own calls stay level-wide.
		template <DWORD Fn>
		void __cdecl LocalAudio(Game::scr_entref_t entref)
		{
			if (!entref.classnum && IsLocalPlayer(entref.entnum))
				Utils::Hook::Call<void(unsigned int)>(Fn)(0u);
		}

		// a naked vision set lerped on this PC only, as CG_VisionSetConfigString_Naked 0x430260 does for the configstring:
		// name into cg visionNameNaked 0x7292DC, CG_VisionSetStartLerp_To 0x430160 (ECX = name; mode 0 naked, duration ms)
		void VisionSetLocal(const char* name, int ms)
		{
			char* naked = reinterpret_cast<char*>(0x7292DC);
			strncpy_s(naked, 64, name, _TRUNCATE);
			__asm
			{
				push ms
				push 0
				mov ecx, 0x7292DC
				mov eax, 0x430160
				call eax
				add esp, 8
			}
		}

		// getweaponmodel( weapon [, index] ) (GScr_GetWeaponModel 0x4C9080, function table entry 0x6DDF30) reads
		// weaponDef (bg_weaponDefs 0x14227A8)->worldModel[index] (+0x2BC) and dereferences it unchecked: a weapon without a world
		// model (cargoship's intro gear) crashed at 0x4C9143. maps\_coop asks it every frame for the weapon in a body's hand: "" then.
		void __cdecl GetWeaponModel_Safe()
		{
			const char* name = Game::Scr_GetString(0);
			const int index = name && *name ? Utils::Hook::Call<int(const char*)>(0x5BEC90)(name) : 0; // BG_FindWeaponIndexForName
			if (index > 0 && index < 128)
			{
				const auto* def = *reinterpret_cast<const std::uint8_t* const*>(0x14227A8 + index * 4);
				const int model = Game::Scr_GetNumParam() > 1 ? Game::Scr_GetInt(1) : 0;
				if (!def || model < 0 || model >= 16 || !*reinterpret_cast<void* const*>(def + 0x2BC + model * 4))
				{
					Game::Scr_AddString("");
					return;
				}
			}
			Utils::Hook::Call<void()>(0x4C9080)();
		}

		void __declspec(naked) CmdScaleForStance_Stub()
		{
			__asm
			{
				mov ecx, [eax]           // pm->ps
				test dword ptr [ecx + 0xC], 0x08000000
				jnz down
				cmp dword ptr [ecx + 0xF0], 22 // (the client's prediction: the target 22 is all it gets of the mark)
				je down
				cmp duckDowned, 0
				jne down
				mov ecx, 0x5B82A0
				jmp ecx
			down:
				jmp CrawlScale           // float in ST0, like the original
			}
		}

		// when this level life began (G_InitGame): a start save written before it came with a loaded save (coopstartsave)
		FILETIME levelLifeStart{};
		std::string friendlyHit; // coopffnote: the last hit of a player on a friendly, and its level time
		int friendlyHitTime = 0;
		bool failureLogged = false; // LogFailure: once per level life (a dead player 1 arms the reload in every frame of his)

		void DecidePlayers()
		{
			GetSystemTimeAsFileTime(&levelLifeStart);
			failureLogged = false;
			botWeaponSelect = 0;
			CoopSplit::OnLevelStart();
			CoopVideo::LevelStarts();
			CoopNet::ClearShowOnly();
			int want = coop_players ? coop_players->current.integer : 1;
			if (CoopNet::Active())
			{
				want = 2;
				*reinterpret_cast<int*>(0x6DDAAC) = CoopNet::Seed(); // holdrand: same game RNG on both PCs (stock: timeGetTime at map load)
				Coop::Log("G_InitGame: session seed %d", CoopNet::Seed());
				CoopNet::OnLevelStart();
			}
			players = want >= 2 ? 2 : 1;
			// where this level's saves go: also here, as a level that comes with a savegame reads no scripts (FindScriptRawfile, where
			// the folder is chosen too), and the main menu's Resume after a co-op session went on saving into the co-op folder
			Coop::SetSaveFolder(players > 1);
			actorRoom = (players > 1 && actorRoomOk) ? 1 : 0;
			if (actorRoomOk)
				HoldActorLimit();
			Coop::Log("G_InitGame: %d player(s), level.clients %p, svs.clients %p", players, *reinterpret_cast<void**>(LEVEL_CLIENTS),
				*reinterpret_cast<void**>(SVS_CLIENTS));
		}

		// G_InitGame, after the client links: entities 0..players-1 are reserved for the players.
		void FixEntityCounts()
		{
			*reinterpret_cast<int*>(LEVEL_NUM_ENTITIES) = players;
			*reinterpret_cast<int*>(SV_NUM_ENTITIES) = players;
		}

		// ClientSpawn memsets gclient_s and does not restore ps.clientNum (always 0 in stock SP): put it back before the first ClientThink.
		void FixClientNums()
		{
			for (int i = 1; i < players; i++)
				*reinterpret_cast<int*>(Coop::GameClient(i) + GC_CLIENTNUM) = i;
		}

		// naked stubs
		void __declspec(naked) G_InitActors_Stub()
		{
			__asm
			{
				pushad
				call DecidePlayers
				popad
				push eax
				mov eax, players
				mov dword ptr ds:[0xE18E48], eax // level.maxclients (a literal: a named constexpr is a memory operand here)
				pop eax
				push 0x4778C0 // G_InitActors
				ret
			}
		}

		void __declspec(naked) G_InitGameTail_Stub()
		{
			__asm
			{
				pushad
				call FixEntityCounts
				popad
				push 0x4ADCF0
				ret
			}
		}

		// ClientThink_real 0x4A38D0, dead client past its respawn time: 0x4A6050 starts the SP death reload (snd_fade, reload after
		// g_deathDelay on a real-time timer, 0xE19878). Only player 1's death does that: with two players a player only dies when his
		// partner is down or dead too (PlayerDie_Hook), and maps\_coop fails the mission then. The script's missionfailed()
		// (GScr_MissionFailed 0x4D3080) arms the same reload from 0x4D30CB. In a session both go by simulation time instead.
		// (MW2 Enhanced, 2026-11-26: a failure 5 s into a level, and the log only had a death quote left from an earlier one) the log
		// says which of the two ways failed the mission, the quote the scripts set for it and both players' health
		void LogFailure(const char* how)
		{
			if (failureLogged || (!CoopNet::Active() && !CoopSplit::Active()))
				return;
			failureLogged = true;
			const auto* quote = Dvars::Functions::Dvar_FindVar("ui_deadquote");
			const int now = *reinterpret_cast<int*>(0xE18E50);
			Coop::Log("mission failed (%s) at level time %d: quote \"%s\", player 1's health %d, player 2's health %d", how,
				now, quote && quote->current.string ? quote->current.string : "",
				*reinterpret_cast<int*>(Coop::Entity(0) + 0x144), *reinterpret_cast<int*>(Coop::Entity(1) + 0x144));
			// which script function failed it, and the last hit on a friendly when that was just now (maps\_coop::ff_note)
			const std::string by = CoopScriptStack::Running();
			if (!by.empty())
				Coop::LogFileOnly(("mission failed in " + by).c_str());
			if (!friendlyHit.empty() && now >= friendlyHitTime && now - friendlyHitTime <= 1000)
				Coop::Log("mission failed after friendly fire: %s", friendlyHit.c_str());
		}

		void __cdecl DeathArmed()
		{
			LogFailure("player 1 died");
			CoopNet::OnDeathReloadArmed();
		}

		void __cdecl FailArmed()
		{
			LogFailure("a level script's missionfailed");
			CoopNet::OnDeathReloadArmed();
		}

		void __declspec(naked) DeathReload_Stub()
		{
			__asm
			{
				cmp ebx, dword ptr ds:[0xE18E18] // gclient in EBX == level.clients (client 0)?
				jne skip
				pushad
				mov eax, 0x4A6050
				call eax
				call DeathArmed // a session: the reload goes by simulation time on both PCs
				popad
			skip:
				ret
			}
		}

		void __declspec(naked) MissionFailedReload_Stub()
		{
			__asm
			{
				pushad
				mov eax, 0x4A6050
				call eax
				call FailArmed // a session: the reload goes by simulation time on both PCs
				popad
				ret
			}
		}

		void __declspec(naked) ClientSpawnInit_Stub()
		{
			__asm
			{
				pushad
				call FixClientNums
				popad
				push 0x4A5AB0
				ret
			}
		}
	}

	namespace
	{
		std::wstring EnvFolder(const wchar_t* name)
		{
			wchar_t buf[MAX_PATH] = {};
			const DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH);
			return n && n < MAX_PATH ? buf : L"";
		}

		// coop.log: <game>\cod4coop, or, where the game's folder takes no files (Windows' ransomware protection, a read-only
		// folder), %LOCALAPPDATA%\cod4coop. In a folder only administrators may write to (Program Files) Windows itself puts it into
		// %LOCALAPPDATA%\VirtualStore\... without an error, so its real place is asked for (11 December: a friend's game "had no
		// log"). Tried again every 30 s while it fails.
		void OpenLog()
		{
			static ULONGLONG next = 0;
			const ULONGLONG now = GetTickCount64();
			if (now < next)
				return;
			next = now + 30000;
			wchar_t exe[MAX_PATH] = {};
			GetModuleFileNameW(nullptr, exe, MAX_PATH);
			std::wstring game = exe;
			game.resize(game.find_last_of(L"\\/") + 1);
			DWORD error = 0;
			for (const auto& dir : { game + L"cod4coop", EnvFolder(L"LOCALAPPDATA") + L"\\cod4coop" })
			{
				CreateDirectoryW(dir.c_str(), nullptr);
				// The log goes on across the game's starts, as MW2 Enhanced's (log.c): it began anew with each start, so a player who
				// started the game again before sending it had lost the session (13 December, two PCs: "the friend's logs were never
				// written"). Past 8 MB at a start (an evening's session writes about 7.5) it becomes coop.log.old, which replaces the
				// one before, and a new coop.log begins: the session before stays in one of the two.
				const std::wstring path = dir + L"\\coop.log";
				WIN32_FILE_ATTRIBUTE_DATA info = {};
				if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) && (info.nFileSizeHigh || info.nFileSizeLow > 8u * 1024 * 1024))
					MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
				logFile = _wfsopen(path.c_str(), L"a", _SH_DENYNO);
				if (logFile)
				{
					logPath = path;
					break;
				}
				if (!error)
					error = GetLastError();
			}
			if (!logFile)
				return;
			// each start's first line, with the date (the lines themselves have the time only)
			SYSTEMTIME st;
			GetLocalTime(&st);
			fseek(logFile, 0, SEEK_END); // (where an "a" file starts reading is up to the C library)
			fprintf(logFile, "%s==== %04d-%02d-%02d %02d:%02d:%02d: the game starts (process %lu) ====\n", ftell(logFile) > 0 ? "\n" : "", st.wYear, st.wMonth,
				st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
			if (const std::string wine = CoopWine::Describe(); !wine.empty())
				fprintf(logFile, "wine: %s\n", wine.c_str());
			fflush(logFile);
			wchar_t real[1024] = {};
			const DWORD n = GetFinalPathNameByHandleW(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(logFile))), real, 1024, 0);
			if (n && n < 1024)
				logPath = wcsncmp(real, L"\\\\?\\", 4) || !wcsncmp(real, L"\\\\?\\UNC\\", 8) ? real : real + 4;
			const std::wstring local = EnvFolder(L"LOCALAPPDATA");
			if (!local.empty() && !_wcsnicmp(logPath.c_str(), local.c_str(), local.size()) && _wcsnicmp(game.c_str(), local.c_str(), local.size()))
			{
				const std::wstring rest = logPath.substr(local.size());
				char shown[1024] = {};
				WideCharToMultiByte(CP_ACP, 0, rest.c_str(), -1, shown, sizeof(shown) - 1, nullptr, nullptr);
				Coop::Log("log: the game's folder takes no files (error %lu): this log is %%LOCALAPPDATA%%%s (console: coop_log)", error, shown);
			}
		}
	}

	std::wstring Coop::LogPath()
	{
		return logPath;
	}

	void Coop::Log(const char* fmt, ...)
	{
		char buf[2048];
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(buf, sizeof(buf), fmt, ap);
		va_end(ap);
		if (!logFile)
			OpenLog();
		if (logFile)
		{
			SYSTEMTIME st;
			GetLocalTime(&st);
			fprintf(logFile, "%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
			fflush(logFile);
		}
		// (another thread's line, the rumble watchdog's for one, goes to coop.log only: Com_Printf is the main thread's)
		if (consoleReady && GetCurrentThreadId() == consoleThread)
			Game::Com_Printf(0, "^5coop^7: %s\n", buf);
	}

	// coop.log only, never the game's console (the hang watchdog's thread: Com_Printf is the main thread's)
	void Coop::LogFileOnly(const char* text)
	{
		if (!logFile)
			return;
		SYSTEMTIME st;
		GetLocalTime(&st);
		fprintf(logFile, "%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, text);
		fflush(logFile);
	}

	// the same for the lines a game writes all the time (the network's, the split frame's): they would push everything else out
	// of the console
	void Coop::LogQuiet(const char* fmt, ...)
	{
		char buf[2048];
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(buf, sizeof(buf), fmt, ap);
		va_end(ap);
		LogFileOnly(buf);
	}

	int Coop::Players()
	{
		return players;
	}

	bool Coop::LoadingTwoPlayers()
	{
		// the same rule as DecidePlayers (G_InitGame)
		return CoopNet::Active() || (coop_players && coop_players->current.integer >= 2);
	}

	// G_WriteGame (0x4C4FD0) -> 0x4FAD70 builds the save's file name with "save\%s.svg" (pushed at 0x4FAE0D) under the profile
	// ("profiles/<name>/", 0x532A40). In a session that format is "save\coop\<playthrough>\%s.svg": co-op checkpoints, level-start
	// saves and the pause menu's save never overwrite the player's own (MW2 Enhanced lesson: they did, and single player's Resume
	// loaded them, "Save game saved with different script files" in CoD4), nor another playthrough's. The loader takes the name
	// stored in the save (in memory or on disk), so loads follow. The game's rename from save\temp.svg does not make folders: they
	// are made here.
	char Coop::saveFormat[64] = "save\\%s.svg";

	namespace
	{
		std::string playthrough; // the session's playthrough key ("" = save\coop itself)

		// <fs_homepath>\players\profiles\<profile>\save\coop ("" without a profile)
		std::string CoopSaveDir()
		{
			const auto* home = Dvars::Functions::Dvar_FindVar("fs_homepath");
			const auto* profile = Dvars::Functions::Dvar_FindVar("com_playerProfile");
			if (!home || !profile || !home->current.string || !profile->current.string || !profile->current.string[0])
				return "";
			return std::string(home->current.string) + "\\players\\profiles\\" + profile->current.string + "\\save\\coop";
		}

		// a playthrough's folder ("" without a profile)
		std::string PlaythroughDir(const std::string& key)
		{
			const std::string dir = CoopSaveDir();
			return dir.empty() || key.empty() ? dir : dir + "\\" + key;
		}

		bool IsCoopSavePath(const char* s)
		{
			return s && (std::strstr(s, "save\\coop\\") || std::strstr(s, "save/coop/"));
		}

		// sv_lastSaveGame relative to the session's playthrough folder ('/' separators, lower case, no .svg); "" when it is not a
		// save of that playthrough. A loaded save's name has '/' only, a written one '\' (run cp4).
		std::string SessionSaveName(const char* last)
		{
			std::string save = last ? last : "";
			for (char& c : save)
				c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			const size_t at = save.find("save/coop/");
			if (at == std::string::npos)
				return "";
			save = save.substr(at + 10);
			if (save.size() > 4 && save.compare(save.size() - 4, 4, ".svg") == 0)
				save.resize(save.size() - 4);
			if (Coop::PlaythroughOfPath(save) != playthrough)
				return "";
			return playthrough.empty() ? save : save.substr(playthrough.size() + 1);
		}
	}

	std::string Coop::SaveDir()
	{
		return CoopSaveDir();
	}

	bool Coop::ValidPlaythroughKey(const std::string& key)
	{
		if (key.empty())
			return true;
		if (key.size() != 8)
			return false;
		for (const char c : key)
		{
			if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
				return false;
		}
		return true;
	}

	std::string Coop::PlaythroughOfPath(const std::string& path)
	{
		const size_t slash = path.find('/');
		if (slash == std::string::npos)
			return "";
		const std::string first = path.substr(0, slash);
		return !first.empty() && ValidPlaythroughKey(first) ? first : "";
	}

	void Coop::SetPlaythrough(const std::string& key)
	{
		const std::string k = ValidPlaythroughKey(key) ? key : "";
		if (k != playthrough)
			Log("saves: the session's playthrough is %s", k.empty() ? "save\\coop itself" : k.c_str());
		playthrough = k;
	}

	std::string Coop::Playthrough()
	{
		return playthrough;
	}

	std::string Coop::NewPlaythroughKey()
	{
		const std::string dir = CoopSaveDir();
		LARGE_INTEGER t{};
		QueryPerformanceCounter(&t);
		std::uint32_t x = static_cast<std::uint32_t>(t.QuadPart) ^ static_cast<std::uint32_t>(t.QuadPart >> 32) ^ GetCurrentProcessId() * 2654435761u;
		for (int i = 0; i < 64; i++)
		{
			x ^= x << 13;
			x ^= x >> 17;
			x ^= x << 5;
			char key[9];
			snprintf(key, sizeof(key), "%08x", x);
			if (dir.empty() || GetFileAttributesA((dir + "\\" + key).c_str()) == INVALID_FILE_ATTRIBUTES)
				return key;
		}
		return "";
	}

	void Coop::SetSaveFolder(bool coop)
	{
		static std::string state = "-";
		const std::string want = coop ? "coop:" + playthrough : "solo";
		if (state == want)
			return;
		state = want;
		if (!coop)
			std::strcpy(saveFormat, "save\\%s.svg");
		else if (playthrough.empty())
			std::strcpy(saveFormat, "save\\coop\\%s.svg");
		else
			snprintf(saveFormat, sizeof(saveFormat), "save\\coop\\%s\\%%s.svg", playthrough.c_str());
		Log("saves: %s", coop ? (playthrough.empty() ? "co-op folder save\\coop" : ("co-op folder save\\coop\\" + playthrough).c_str())
			: "the profile's own save folder");
		const std::string root = CoopSaveDir();
		const std::string dir = PlaythroughDir(playthrough);
		if (!coop)
		{
			KeepSoloLastSave();
			return;
		}
		if (dir.empty())
		{
			Log("saves: no fs_homepath / com_playerProfile, folders not made");
			return;
		}
		CreateDirectoryA(root.c_str(), nullptr);
		CreateDirectoryA(dir.c_str(), nullptr);
		CreateDirectoryA((dir + "\\autosave").c_str(), nullptr);
		Log("saves: folder %s", (dir + "\\autosave").c_str());
		// single player's last save (sv_lastSaveGame, archived in the profile's config: the main menu's Resume / loadgame_continue
		// load it) is kept in save\coop\solo_lastsave.txt: a co-op commit sets it to the co-op save, KeepSoloLastSave puts it back
		const auto* last = Dvars::Functions::Dvar_FindVar("sv_lastSaveGame");
		if (last && last->current.string && !IsCoopSavePath(last->current.string))
		{
			std::ofstream f(root + "\\solo_lastsave.txt", std::ios::binary | std::ios::trunc);
			f << last->current.string;
			Log("saves: single player's last save kept: \"%s\"", last->current.string);
		}
	}

	bool Coop::ReadProgress(Progress& out)
	{
		return ReadProgress(playthrough, out);
	}

	bool Coop::ReadProgress(const std::string& key, Progress& out)
	{
		out = {};
		const std::string dir = PlaythroughDir(key);
		if (dir.empty() || !ValidPlaythroughKey(key))
			return false;
		out.key = key;
		const std::string name = dir + "\\progress.txt";
		WIN32_FILE_ATTRIBUTE_DATA fa{};
		if (!GetFileAttributesExA(name.c_str(), GetFileExInfoStandard, &fa))
			return false;
		out.time = fa.ftLastWriteTime;
		std::ifstream f(name, std::ios::binary);
		std::string line;
		while (std::getline(f, line))
		{
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			const size_t sp = line.find(' ');
			if (sp == std::string::npos)
				continue;
			const std::string k = line.substr(0, sp);
			const std::string value = line.substr(sp + 1);
			if (k == "map")
				out.map = value;
			else if (k == "save")
				out.save = value;
			else if (k == "tag")
				out.tag = value;
			else if (k == "skill")
				out.skill = std::atoi(value.c_str());
			else if (k == "skill2")
				out.skill2 = std::atoi(value.c_str());
			else if (k == "role")
				out.split = value == "split";
			else if (k == "peer")
				out.peer = value;
			else if (k == "scripts")
				out.scripts = value;
			else if (k == "member" && !value.empty() && out.members.size() < 8)
				out.members.push_back(value);
		}
		out.current = !out.scripts.empty() && out.scripts == CoopScripts::FilesHash();
		// the save must still be there (and the names safe for a console command)
		if (out.map.empty() || out.save.empty() || out.tag.empty())
			return false;
		for (const char c : out.save + out.tag + out.map)
		{
			if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '/')
				return false;
		}
		std::string file = dir + "\\" + out.save + ".svg";
		for (char& c : file)
		{
			if (c == '/')
				c = '\\';
		}
		return GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES;
	}

	std::string Coop::CheckpointFile(const Progress& p)
	{
		std::string file = PlaythroughDir(p.key);
		if (file.empty())
			return "";
		file += "\\" + p.save + ".svg";
		std::replace(file.begin(), file.end(), '/', '\\');
		return file;
	}

	bool Coop::StoreCheckpoint(const Progress& p, const std::string& save)
	{
		const std::string root = CoopSaveDir(), dir = PlaythroughDir(p.key), file = CheckpointFile(p);
		if (dir.empty() || p.key.empty() || !ValidPlaythroughKey(p.key) || p.save.find("..") != std::string::npos)
			return false;
		CreateDirectoryA(root.c_str(), nullptr);
		CreateDirectoryA(dir.c_str(), nullptr);
		CreateDirectoryA((dir + "\\autosave").c_str(), nullptr);
		// this PC's own checkpoint of that playthrough, another one, is kept aside
		Progress before;
		std::vector<std::string> members = p.members;
		if (ReadProgress(p.key, before))
		{
			for (const std::string& m : before.members)
			{
				if (members.size() < 8 && std::find(members.begin(), members.end(), m) == members.end())
					members.push_back(m);
			}
			CopyFileA((dir + "\\progress.txt").c_str(), (dir + "\\progress.old.txt").c_str(), FALSE);
		}
		// both files written beside their places first: a write that fails (a full disk, an antivirus lock) leaves the checkpoint
		// and progress.txt as they were (before, the old checkpoint was moved aside and a cut-off new one stood in its place)
		const std::string saveTmp = file + ".tmp";
		{
			std::ofstream f(saveTmp, std::ios::binary | std::ios::trunc);
			f.write(save.data(), static_cast<std::streamsize>(save.size()));
			f.flush();
			if (!f)
			{
				f.close();
				DeleteFileA(saveTmp.c_str());
				Log("saves: %s cannot be written", saveTmp.c_str());
				return false;
			}
		}
		const std::string tmp = dir + "\\progress.tmp";
		{
			std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
			f << "map " << p.map << "\nsave " << p.save << "\ntag " << p.tag << "\nskill " << p.skill << "\nrole partner\nscripts " << p.scripts << "\n";
			for (const std::string& m : members)
			{
				if (!m.empty())
					f << "member " << m << "\n";
			}
			f.flush();
			if (!f)
			{
				f.close();
				DeleteFileA(tmp.c_str());
				DeleteFileA(saveTmp.c_str());
				Log("saves: %s cannot be written", tmp.c_str());
				return false;
			}
		}
		if (GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES)
			MoveFileExA(file.c_str(), (file + ".old").c_str(), MOVEFILE_REPLACE_EXISTING);
		if (!MoveFileExA(saveTmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING))
		{
			Log("saves: %s cannot be put in place (error %lu)", file.c_str(), GetLastError());
			DeleteFileA(tmp.c_str());
			return false;
		}
		MoveFileExA(tmp.c_str(), (dir + "\\progress.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
		Progress now;
		return ReadProgress(p.key, now) && now.tag == p.tag;
	}

	std::vector<Coop::Progress> Coop::ListProgress(size_t max, bool split)
	{
		std::vector<Progress> all;
		const std::string dir = CoopSaveDir();
		if (dir.empty())
			return all;
		Progress p;
		if (ReadProgress("", p) && p.split == split)
			all.push_back(p);
		WIN32_FIND_DATAA fd;
		const HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
		if (h != INVALID_HANDLE_VALUE)
		{
			do
			{
				const std::string key = fd.cFileName;
				if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !key.empty() && ValidPlaythroughKey(key) && ReadProgress(key, p) && p.split == split)
					all.push_back(p);
			} while (FindNextFileA(h, &fd));
			FindClose(h);
		}
		std::stable_sort(all.begin(), all.end(), [](const Progress& a, const Progress& b)
		{
			return CompareFileTime(&a.time, &b.time) > 0;
		});
		if (all.size() > max)
			all.resize(max);
		return all;
	}

	// Outside a session: sv_lastSaveGame naming a co-op save (set by a co-op commit; also after a crash or quit in a session, as the
	// value is archived) goes back to single player's own (MW2 Enhanced lesson: the game made the co-op save the profile's last save
	// and single player's Resume loaded it). Called by SetSaveFolder(false) and by the lobby's tick while no level runs.
	void Coop::KeepSoloLastSave()
	{
		const auto* last = Dvars::Functions::Dvar_FindVar("sv_lastSaveGame");
		if (!last || !IsCoopSavePath(last->current.string))
			return;
		std::string solo;
		const std::string dir = CoopSaveDir();
		if (!dir.empty())
		{
			std::ifstream f(dir + "\\solo_lastsave.txt", std::ios::binary);
			std::getline(f, solo);
		}
		if (IsCoopSavePath(solo.c_str()))
			solo.clear();
		Log("saves: sv_lastSaveGame \"%s\" (co-op) -> \"%s\" (single player's)", last->current.string, solo.c_str());
		Dvars::Functions::Dvar_SetStringByName("sv_lastSaveGame", solo.c_str());
	}

	std::uint8_t* Coop::Entity(int num)
	{
		return reinterpret_cast<std::uint8_t*>(G_ENTITIES + num * ENT_SIZE);
	}

	std::uint8_t* Coop::GameClient(int num)
	{
		return *reinterpret_cast<std::uint8_t**>(LEVEL_CLIENTS) + num * GCLIENT_SIZE;
	}

	std::uint8_t* Coop::ServerClient(int num)
	{
		return *reinterpret_cast<std::uint8_t**>(SVS_CLIENTS) + num * SVCL_SIZE;
	}

	// SV_InitGameVM calls ClientConnect (client 0 only); connect the second client right after it.
	int __cdecl Coop::ClientConnect_Hook()
	{
		const int result = Utils::Hook::Call<int()>(ClientConnect_f)();
		if (players > 1)
			ConnectSecondClient();
		return result;
	}

	// What SVC_DirectConnect 0x5C5920 and ClientConnect 0x4A61F0 do for client 0, for client 1.
	void Coop::ConnectSecondClient()
	{
		std::uint8_t* svcl = ServerClient(1);
		std::memset(svcl, 0, SVCL_SIZE);
		*reinterpret_cast<int*>(svcl) = 1;
		*reinterpret_cast<int*>(svcl + 0xD724) = 1;
		*reinterpret_cast<int*>(svcl + SVCL_LASTCMD) = LevelTime();
		*reinterpret_cast<std::uint8_t**>(svcl + SVCL_GENTITY) = Entity(1);

		std::uint8_t* cl = GameClient(1);
		std::memset(cl, 0, GCLIENT_SIZE);
		*reinterpret_cast<int*>(cl + GC_CONNECTED) = 1;
		*reinterpret_cast<float*>(cl + 0xB350) = 1.0f;
		*reinterpret_cast<float*>(cl + 0x5C8) = 1.0f;
		const int maxHealth = *reinterpret_cast<int*>(*reinterpret_cast<std::uint8_t**>(0xDCF77C) + 0xC);
		*reinterpret_cast<int*>(cl + 0xB34C) = maxHealth;
		*reinterpret_cast<int*>(cl + 0x12C) = maxHealth;
		*reinterpret_cast<int*>(cl + GC_CLIENTNUM) = 1;

		std::uint8_t* ent = Entity(1);
		G_InitGentity(ent);
		ent[ENT_HANDLER] = 0x11;
		*reinterpret_cast<std::uint8_t**>(ent + ENT_CLIENT) = cl;
		auto* sentient = Utils::Hook::Call<std::uint8_t*()>(Sentient_Alloc_f)();
		if (!sentient)
		{
			Log("ConnectSecondClient: no sentient left for player 2");
			return;
		}
		*reinterpret_cast<std::uint8_t**>(ent + ENT_SENTIENT) = sentient;
		*reinterpret_cast<float*>(sentient + 0x20) = *reinterpret_cast<float*>(0x6C7E88);
		*reinterpret_cast<std::uint8_t**>(sentient) = ent;
		*reinterpret_cast<float*>(sentient + 0x50) = 1.0f;
		*reinterpret_cast<int*>(sentient + 4) = 2; // TEAM_ALLIES, as player 1
		Log("client 1 connected: ent %p client %p sentient %p maxHealth %d", ent, cl, sentient, maxHealth);
	}

	// G_LoadLevel spawns client 0 (ClientBegin is inlined there); spawn client 1 after it.
	void __cdecl Coop::ClientSpawn_Hook(std::uint8_t* ent)
	{
		Utils::Hook::Call<void(std::uint8_t*)>(ClientSpawn_f)(ent);
		if (players < 2 || ent != Entity(0))
			return;
		std::uint8_t* cl = GameClient(1);
		if (*reinterpret_cast<int*>(cl + GC_CONNECTED) == 0)
			return;
		*reinterpret_cast<int*>(cl + GC_CONNECTED) = 2;
		spawning = 1;
		Utils::Hook::Call<void(std::uint8_t*)>(ClientSpawn_f)(Entity(1));
		spawning = -1;
		const float* o = reinterpret_cast<float*>(cl + GC_ORIGIN);
		const float* p = reinterpret_cast<float*>(Entity(0) + ENT_ORIGIN);
		Log("client 1 spawned at (%.0f %.0f %.0f), player 1 at (%.0f %.0f %.0f), clientNum %d, inuse %d",
			o[0], o[1], o[2], p[0], p[1], p[2], *reinterpret_cast<int*>(cl + GC_CLIENTNUM), Entity(1)[ENT_INUSE]);
	}

	// An actor spawner (or actor) within 64 units of c: an actor_* spawner refuses to spawn while a player stands on its point
	// ("couldn't spawn from ... because spawnpoint would telefrag"; War Room: player 2 spawned on Griggs' point, Griggs never
	// came and the level's start scripts hit undefined level.grigsby).
	static bool NearActorSpawn(const float* c)
	{
		// every entity in use (single player has 0x880; 1022 was multiplayer's limit and left the later spawners out)
		const int total = (std::min)(*reinterpret_cast<const int*>(LEVEL_NUM_ENTITIES), 0x880);
		for (int i = 0; i < total; i++)
		{
			std::uint8_t* e = Coop::Entity(i);
			if (!e || !e[ENT_INUSE])
				continue;
			const auto* g = reinterpret_cast<const Game::gentity_s*>(e);
			if (!g->classname)
				continue;
			const char* cn = Game::SL_ConvertToString(g->classname);
			if (!cn || std::strncmp(cn, "actor_", 6))
				continue;
			const float* o = reinterpret_cast<const float*>(e + ENT_ORIGIN);
			const float dx = o[0] - c[0], dy = o[1] - c[1], dz = o[2] - c[2];
			if (dx * dx + dy * dy < 64.0f * 64.0f && std::fabs(dz) < 96.0f)
				return true;
		}
		return false;
	}

	// A drop beside a standing player's spot: in one of eight directions he can walk off it within 48 units and falls more than
	// 160 (a step, a low roof or a slope is none).
	static bool AtDrop(const float* spot, const float* mins, const float* maxs, IgnoreEnt* ignore)
	{
		for (int i = 0; i < 8; i++)
		{
			const float a = static_cast<float>(i) * 3.14159265f / 4.0f;
			float from[3] = { spot[0], spot[1], spot[2] + 18.0f };
			float to[3] = { spot[0] + std::cos(a) * 48.0f, spot[1] + std::sin(a) * 48.0f, spot[2] + 18.0f };
			Trace tr{};
			SV_Trace(&tr, from, mins, maxs, to, ignore, MASK_PLAYER);
			if (tr.startsolid || tr.fraction < 1.0f)
				continue; // (a wall, a railing: he does not get there)
			float down[3] = { to[0], to[1], to[2] - 178.0f };
			SV_Trace(&tr, to, mins, maxs, down, ignore, MASK_PLAYER);
			if (!tr.startsolid && tr.fraction >= 1.0f)
				return true;
		}
		return false;
	}

	// A free spot for a standing player near center: rings of candidates, hull test, ground below, line of sight from center,
	// not on an actor spawner's point. One beside a drop only when every free spot is (MW2 Enhanced's rule for its regroup).
	bool Coop::FindSpotNear(const float* center, float yawDeg, float* out, bool overSpawners)
	{
		const float* mins = reinterpret_cast<float*>(PLAYER_MINS);
		const float* maxs = reinterpret_cast<float*>(PLAYER_MAXS);
		IgnoreEnt ignore{ 0x87F, -1, true, false, true, true };
		const float zero[3] = { 0, 0, 0 };
		// (40 and 34 last: a narrow place such as the bottom of War Room's vent shaft has nothing at 56-160, and two player hulls
		// of 32 units still do not overlap at 34; the survey found both players spawned on one spot there)
		const float radii[] = { 56.0f, 80.0f, 112.0f, 160.0f, 40.0f, 34.0f };
		const float dirs[] = { -90, 90, 180, -45, 45, -135, 135, 0 };
		float drop[3] = {};
		bool dropFound = false;
		for (float r : radii)
		{
			for (float d : dirs)
			{
				const float a = (yawDeg + d) * 3.14159265f / 180.0f;
				float c[3] = { center[0] + std::cos(a) * r, center[1] + std::sin(a) * r, center[2] + 18.0f };
				Trace tr{};
				// line of sight at chest height from player 1
				float eye[3] = { center[0], center[1], center[2] + 40.0f };
				float ceye[3] = { c[0], c[1], c[2] + 22.0f };
				SV_Trace(&tr, eye, zero, zero, ceye, &ignore, 1);
				if (tr.fraction < 1.0f)
					continue;
				SV_Trace(&tr, c, mins, maxs, c, &ignore, MASK_PLAYER);
				if (tr.startsolid || tr.allsolid)
					continue;
				float down[3] = { c[0], c[1], c[2] - 80.0f };
				SV_Trace(&tr, c, mins, maxs, down, &ignore, MASK_PLAYER);
				if (tr.startsolid || tr.fraction >= 1.0f || tr.normal[2] < 0.7f)
					continue;
				const float spot[3] = { c[0], c[1], c[2] + (down[2] - c[2]) * tr.fraction + 1.0f };
				if (!overSpawners && NearActorSpawn(spot))
				{
					Log("spot (%.0f %.0f %.0f) skipped: an actor spawner's point", spot[0], spot[1], spot[2]);
					continue;
				}
				if (AtDrop(spot, mins, maxs, &ignore))
				{
					if (!dropFound)
						std::copy(spot, spot + 3, drop);
					dropFound = true;
					continue;
				}
				if (dropFound)
					Log("spot (%.0f %.0f %.0f) is beside a drop: (%.0f %.0f %.0f) taken", drop[0], drop[1], drop[2], spot[0], spot[1], spot[2]);
				std::copy(spot, spot + 3, out);
				return true;
			}
		}
		if (dropFound)
		{
			Log("spot (%.0f %.0f %.0f) is beside a drop, as every free one here", drop[0], drop[1], drop[2]);
			std::copy(drop, drop + 3, out);
		}
		return dropFound;
	}

	// script method <brush model entity> coopclonebrushmodel( origin, angles [, sameNoteworthy] ): a new script_brushmodel entity on
	// the same brush model (the BSP's submodel: its look, its collision and surface types, so bullets go through wood as through
	// the original) at origin / angles; returns it. sameNoteworthy true: it gets the source's script_noteworthy too, so the level's
	// own getentarray( <name>, "script_noteworthy" ) loops move both. A script cannot spawn one: script_brushmodel is a map-only class (KisakCOD g_spawn.cpp
	// s_bspOnlySpawns). As GScr_Spawn 0x4C94C0 does it: G_Spawn 0x4EFCF0, the class name (the source's script string, one more
	// reference as Scr_SetString), the origin, then the class's spawn function, SP_script_brushmodel 0x4DC870 (SV_SetBrushModel
	// on s.index, InitScriptMover, link), and the entity to the script: Scr_GetEntityId 0x550C70 (number on the stack, class 0 in
	// EAX), Scr_AddObject 0x558C80 (id in EAX). Both PCs run it at the same tick (simulation): the same free entity on both.
	// F.N.G.'s second station gets the level's own plywood sheet this way (cod4_enhanced issue 1).
	void Coop::GScr_CloneBrushModel(Game::scr_entref_t entref)
	{
		static_assert(offsetof(Game::gentity_s, classname) == 0x11C, "gentity_s.classname");
		static_assert(offsetof(Game::gentity_s, script_noteworthy) == 0x120, "gentity_s.script_noteworthy");
		static_assert(offsetof(Game::gentity_s, r) + offsetof(Game::entityShared_t, currentOrigin) == 0xE0, "gentity_s.r.currentOrigin");
		if (entref.classnum != 0 || entref.entnum >= 1024)
			return;
		auto* src = reinterpret_cast<Game::gentity_s*>(Entity(entref.entnum));
		if (!src->r.inuse || !src->r.bmodel)
			return;
		float origin[3] = {};
		float angles[3] = {};
		__asm
		{
			lea ecx, origin
			xor eax, eax
			mov edx, 0x558720 // Scr_GetVector( index in EAX, out in ECX )
			call edx
			lea ecx, angles
			mov eax, 1
			mov edx, 0x558720
			call edx
			ASM_CALL_LOSES_SSE
		}
		auto* ent = reinterpret_cast<Game::gentity_s*>(Utils::Hook::Call<void*()>(0x4EFCF0)()); // G_Spawn
		const unsigned short classname = src->classname;
		if (classname)
			InterlockedIncrement(reinterpret_cast<volatile LONG*>(*reinterpret_cast<DWORD*>(0xFDBBC4) + classname * 0xC));
		ent->classname = classname;
		if (Game::Scr_GetNumParam() > 2 && Game::Scr_GetInt(2) && src->script_noteworthy)
		{
			InterlockedIncrement(reinterpret_cast<volatile LONG*>(*reinterpret_cast<DWORD*>(0xFDBBC4) + src->script_noteworthy * 0xC));
			ent->script_noteworthy = src->script_noteworthy;
		}
		for (int k = 0; k < 3; k++)
		{
			ent->r.currentOrigin[k] = origin[k];
			ent->r.currentAngles[k] = angles[k];
		}
		ent->s.index[0] = src->s.index[0];
		ent->s.index[1] = src->s.index[1];
		Utils::Hook::Call<void(Game::gentity_s*)>(0x4DC870)(ent); // SP_script_brushmodel
		if (!ent->r.inuse)
			return; // (it frees an entity whose brush model is not valid)
		const unsigned short number = *reinterpret_cast<unsigned short*>(reinterpret_cast<std::uint8_t*>(ent) + 0x76);
		Log("clonebrushmodel: entity %d on the brush model of entity %d at (%.0f %.0f %.0f)", number, entref.entnum, origin[0], origin[1],
			origin[2]);
		__asm
		{
			movzx eax, number
			push eax
			xor eax, eax
			mov edx, 0x550C70 // Scr_GetEntityId( number on the stack, class in EAX ) -> id in EAX
			call edx
			add esp, 4
			mov edx, 0x558C80 // Scr_AddObject( id in EAX )
			call edx
		}
	}

	// script function coophidesmodel( origin, model ): the map's static model <model> (a misc_model of the BSP, which no script
	// sees) standing within 8 units of origin is not drawn on this PC any more: its cullDist becomes 0, and the renderer culls a
	// static model whose distance is not below it, for every view and shadow (KisakCOD gfx_d3d/r_add_staticmodel.cpp). Drawing
	// only, so both PCs alike and no simulation state; its collision stays. The GfxWorld asset is the map's (coop_smodels has the
	// layout); kept per map and applied again at each new level life of that map (CoopNet::OnLevelStart: a checkpoint load), when
	// the map's zone is loaded. (Looked up every frame from Pump, the asset search waited for a world the game was unloading:
	// the game hung at quit, run s1.)
	namespace
	{
		struct HiddenSmodel
		{
			std::string map;
			float origin[3];
			std::string model;
		};
		std::vector<HiddenSmodel> hiddenSmodels;
		const void* hiddenAppliedWorld = nullptr;
		int hiddenAppliedLife = -1;

		std::uint8_t* CurrentGfxWorld(std::string& map)
		{
			const auto* mapname = Dvars::Functions::Dvar_FindVar("mapname");
			if (!mapname || !mapname->current.string || !*mapname->current.string)
				return nullptr;
			map = mapname->current.string;
			const std::string name = "maps/" + map + ".d3dbsp";
			return static_cast<std::uint8_t*>(Game::DB_FindXAssetHeader(static_cast<Game::XAssetType>(0x10), name.c_str()).data);
		}

		int HideStaticModels(std::uint8_t* world, const std::string& map)
		{
			const std::uint32_t count = *reinterpret_cast<std::uint32_t*>(world + 0x244);
			std::uint8_t* insts = *reinterpret_cast<std::uint8_t**>(world + 0x244 + 0x58);
			if (!insts || count > 100000)
				return 0;
			int hidden = 0;
			for (const auto& h : hiddenSmodels)
			{
				if (h.map != map)
					continue;
				for (std::uint32_t i = 0; i < count; i++)
				{
					std::uint8_t* inst = insts + i * 0x4C;
					const float* o = reinterpret_cast<const float*>(inst + 4);
					const float dx = o[0] - h.origin[0], dy = o[1] - h.origin[1], dz = o[2] - h.origin[2];
					if (dx * dx + dy * dy + dz * dz > 64.0f)
						continue;
					const auto* model = *reinterpret_cast<const char* const* const*>(inst + 0x38);
					if (!model || !*model || _stricmp(*model, h.model.c_str()))
						continue;
					*reinterpret_cast<float*>(inst) = 0.0f; // cullDist
					hidden++;
				}
			}
			return hidden;
		}
	}

	void Coop::GScr_HideStaticModel()
	{
		float origin[3] = {};
		__asm
		{
			lea ecx, origin
			xor eax, eax
			mov edx, 0x558720 // Scr_GetVector( index in EAX, out in ECX )
			call edx
			ASM_CALL_LOSES_SSE
		}
		const char* model = Game::Scr_GetNumParam() > 1 ? Game::Scr_GetString(1) : nullptr;
		std::string map;
		auto* world = CurrentGfxWorld(map);
		if (!model || !world)
			return;
		bool known = false;
		for (const auto& h : hiddenSmodels)
			known = known || (h.map == map && h.model == model && h.origin[0] == origin[0] && h.origin[1] == origin[1] && h.origin[2] == origin[2]);
		if (!known)
			hiddenSmodels.push_back({ map, { origin[0], origin[1], origin[2] }, model });
		const int n = HideStaticModels(world, map);
		Log("hidesmodel: %s at (%.0f %.0f %.0f) on %s: %d static model(s) hidden", model, origin[0], origin[1], origin[2], map.c_str(), n);
		hiddenAppliedWorld = world;
		hiddenAppliedLife = CoopNet::LevelLife();
	}

	// from CoopNet::OnLevelStart (G_InitGame in a session): the list again for this map
	void Coop::ApplyHiddenStaticModels()
	{
		const auto* mapname = Dvars::Functions::Dvar_FindVar("mapname");
		if (!mapname || !mapname->current.string)
			return;
		bool any = false;
		for (const auto& h : hiddenSmodels)
			any = any || h.map == mapname->current.string;
		if (!any)
			return;
		std::string map;
		auto* world = CurrentGfxWorld(map);
		if (!world)
			return;
		const int life = CoopNet::LevelLife();
		if (world == hiddenAppliedWorld && life == hiddenAppliedLife)
			return;
		hiddenAppliedWorld = world;
		hiddenAppliedLife = life;
		const int n = HideStaticModels(world, map);
		if (n)
			Log("hidesmodel: %d static model(s) of %s hidden again (level life %d)", n, map.c_str(), life);
	}

	// script function coopspotnear( center, yaw ) (registered in the constructor; inline asm cannot live in a lambda)
	void Coop::GScr_SpotNear()
	{
		float center[3] = {};
		__asm
		{
			lea ecx, center
			xor eax, eax
			mov edx, 0x558720 // Scr_GetVector( index in EAX, out in ECX )
			call edx
			ASM_CALL_LOSES_SSE
		}
		const float yaw = Game::Scr_GetNumParam() > 1 ? Game::Scr_GetFloat(1) : 0.0f;
		// third argument true: spots on actor spawners' points allowed (after those actors spawned)
		const bool overSpawners = Game::Scr_GetNumParam() > 2 && Game::Scr_GetInt(2) != 0;
		float spot[3] = {};
		if (!FindSpotNear(center, yaw, spot, overSpawners))
			return;
		__asm
		{
			lea esi, spot
			mov edx, 0x558E20 // Scr_AddVector( vector in ESI )
			call edx
		}
	}

	int __cdecl Coop::SelectSpawnPoint_Hook(float* origin, float* angles)
	{
		const int spot = Utils::Hook::Call<int(float*, float*)>(SelectSpawnPoint_f)(origin, angles);
		if (spawning > 0)
		{
			const float* p1 = reinterpret_cast<float*>(Entity(0) + ENT_ORIGIN);
			float out[3];
			if (FindSpotNear(p1, angles[1], out))
			{
				origin[0] = out[0];
				origin[1] = out[1];
				origin[2] = out[2];
				Log("spawn spot for client %d: (%.0f %.0f %.0f)", spawning, out[0], out[1], out[2]);
			}
			else
			{
				Log("spawn spot for client %d: none free near player 1, using the level spawn", spawning);
			}
		}
		return spot;
	}

	// Both places that hand player 1's usercmds to the game (G_RunFrame state 1 via 0x4A3F60, and state 7) call the player trail next.
	static void WatchEntities(); // (below, by LogBot)

	void __cdecl Coop::PlayerTrail_Hook(std::uint8_t* ent)
	{
		Utils::Hook::Call<void(std::uint8_t*)>(PlayerTrail_f)(ent);
		WatchEntities();
		if (players > 1 && !CoopNet::Active() && *reinterpret_cast<int*>(GameClient(1) + GC_CONNECTED) == 2 && !CoopSplit::RunPlayer2())
			BotThink();
	}

	// damage player n through G_Damage (QA of downed / revive): console coop_hurt (one process) or the session command coophurt
	void Coop::Hurt(int n, int damage)
	{
		Hurt(n, damage, 0, -1000.0f);
	}

	// mod: means of death index (IW3: 2 rifle bullet, 4 grenade splash, 14 explosive, ...); fromYaw: the world yaw the hit comes from
	// (-1000 = straight down, as before)
	void Coop::Hurt(int n, int damage, int mod, float fromYaw, int attacker)
	{
		if (n < 0 || n >= players || !Entity(n)[ENT_INUSE])
			return;
		std::uint8_t* by = attacker >= 0 && attacker < players && Entity(attacker)[ENT_INUSE] ? Entity(attacker) : nullptr;
		Log("hurt: player %d damage %d at tick %d (health %d)%s", n + 1, damage, LevelTime(), *reinterpret_cast<int*>(Entity(n) + 0x144),
			by ? Utils::String::VA(", by player %d", attacker + 1) : "");
		// the "damage" notify reads the direction and the point: real vectors (null crashed in Scr_AddVector)
		float dir[3] = { 0.0f, 0.0f, -1.0f };
		if (fromYaw > -999.0f)
		{
			const float r = fromYaw * 3.14159265f / 180.0f;
			dir[0] = -std::cos(r); // the damage travels from that side towards the player
			dir[1] = -std::sin(r);
			dir[2] = 0.0f;
		}
		const float* o = reinterpret_cast<float*>(Entity(n) + ENT_ORIGIN);
		const float point[3] = { o[0], o[1], o[2] + 40.0f };
		// G_Damage(targ, inflictor, attacker, dir, point, damage, dflags, mod, weapon, hitLoc, model, part): 12 stack arguments
		// (0x4AE8FC passes the last two, model and part name, to the "damage" notify; 0 = undefined)
		Utils::Hook::Call<void(void*, void*, void*, const float*, const float*, int, int, int, int, int, int, int)>(0x4AE5E0)(
			Entity(n), by, by, dir, point, damage, 0, mod, -1, 0, 0, 0);
		Log("hurt: player %d health now %d", n + 1, *reinterpret_cast<int*>(Entity(n) + 0x144));
	}

	void Coop::SetFriendlyFire(bool on)
	{
		friendlyFire = on;
	}

	// a key command notification of player n (CoopNet CommandNotify_Hook): notify his entity, as G_AddCommandNotify 0x4A8570 does
	// for entity 0; the notify string id is the one notifyOnCommand registered (table 0xF82408 command / 0xF8240A notify, count
	// 0xF7FBCC), so no new script string is made
	void Coop::CommandNotify(int n, const char* name)
	{
		if (n < 0 || n >= players || !name || !Entity(n)[ENT_INUSE])
			return;
		const int count = *reinterpret_cast<int*>(0xF7FBCC);
		for (int i = 0; i < count && i < 64; i++)
		{
			const unsigned int id = *reinterpret_cast<std::uint16_t*>(0xF8240A + i * 4);
			const char* s = id ? Game::SL_ConvertToString(id) : nullptr;
			if (!s || std::strcmp(s, name))
				continue;
			const int entnum = n;
			__asm
			{
				push id
				push 0
				push entnum
				xor eax, eax // no parameters
				mov ecx, 0x5571D0 // Scr_NotifyNum( entnum, classnum, notify ), EAX = parameter count
				call ecx
				add esp, 12
			}
			return;
		}
	}

	void Coop::SetBotWeaponSelect(int weapon)
	{
		botWeaponSelect = weapon;
	}

	int Coop::BotWeaponSelect()
	{
		return botWeaponSelect;
	}

	bool Coop::Downed(int n)
	{
		return IsDown(n);
	}

	int Coop::LevelTimeNow()
	{
		return LevelTime();
	}

	// Test input for player 2 (Phase 1). Lockstep input replaces this in Phase 2.
	// Revive use (IW4 uses a usable entity on the downed player, so Use revives instead of taking a weapon on the ground; IW3 SP
	// script models cannot be made usable): Use (buttons 0x28 = use | usereload) pressed within 128 units of the downed partner is
	// taken out of the player's usercmd before the game sees it (no weapon pickup, no door) and kept for the script
	// (coopreviveuse). Both PCs run the same usercmds, so both decide the same.
	void Coop::Think(int n, const std::uint8_t* cmd)
	{
		std::uint8_t* last = ServerClient(n) + SVCL_LASTCMD;
		std::memcpy(last, cmd, USERCMD_SIZE);
		if (n >= 0 && n < 2)
		{
			reviveUse[n] = 0;
			auto& buttons = *reinterpret_cast<int*>(last + 4);
			if (players > 1 && (buttons & 0x28) && IsDown(1 - n) && !IsDown(n))
			{
				const float* a = reinterpret_cast<float*>(Entity(n) + ENT_ORIGIN);
				const float* b = reinterpret_cast<float*>(Entity(1 - n) + ENT_ORIGIN);
				const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
				if (dx * dx + dy * dy + dz * dz < 128.0f * 128.0f)
				{
					reviveUse[n] = 1;
					buttons &= ~0x28;
				}
			}
		}
		ClientThink(n);
	}

	// Moves, angles, buttons and weapon of a test bot for player self (serverTime is left as it is).
	void Coop::FillBotCmd(int self, int other, std::uint8_t* cmd, const char* mode, bool fire)
	{
		std::uint8_t* cl = GameClient(self);
		const float* o = reinterpret_cast<float*>(cl + GC_ORIGIN);
		const float* p1 = reinterpret_cast<float*>(Entity(other) + ENT_ORIGIN);
		const float* delta = reinterpret_cast<float*>(cl + GC_DELTA_ANGLES);
		const float dx = p1[0] - o[0], dy = p1[1] - o[1];
		const float dist = std::sqrt(dx * dx + dy * dy);
		float yaw = reinterpret_cast<float*>(cl + GC_VIEWANGLES)[1];
		int forward = 0;
		const int t = LevelTime();
		bool reviving = false;
		if (!std::strcmp(mode, "follow"))
		{
			yaw = std::atan2(dy, dx) * 180.0f / 3.14159265f;
			forward = dist > 160.0f ? 127 : 0;
			if (IsDown(other) && !IsDown(self))
			{
				forward = dist > 40.0f ? 127 : 0; // a downed partner: go to him and hold use (QA of the revive, IW4 use radius 128)
				reviving = dist <= 100.0f;
			}
		}
		else if (!std::strcmp(mode, "front"))
		{
			// stand 150 units in front of the other player's view, facing him
			const float pyaw = reinterpret_cast<float*>(GameClient(other) + GC_VIEWANGLES)[1] * 3.14159265f / 180.0f;
			const float tx = p1[0] + std::cos(pyaw) * 150.0f - o[0], ty = p1[1] + std::sin(pyaw) * 150.0f - o[1];
			if (std::sqrt(tx * tx + ty * ty) > 24.0f)
			{
				yaw = std::atan2(ty, tx) * 180.0f / 3.14159265f;
				forward = 127;
			}
			else
			{
				yaw = std::atan2(dy, dx) * 180.0f / 3.14159265f;
			}
		}
		else if (!std::strcmp(mode, "walk"))
		{
			yaw = static_cast<float>((t / 3000) % 4) * 90.0f;
			forward = (t % 3000) < 2000 ? 127 : 0;
		}
		int buttons = 0;
		if (fire && (t % 4000) < 150 && !reviving)
			buttons |= 1; // attack
		if (reviving)
			buttons |= 1 << 3; // CMD_BUTTON_ACTIVATE (use)
		*reinterpret_cast<int*>(cmd + 0x4) = buttons;
		reinterpret_cast<int*>(cmd + 0x8)[0] = Angle2Short(0.0f - delta[0]);
		reinterpret_cast<int*>(cmd + 0x8)[1] = Angle2Short(yaw - delta[1]);
		reinterpret_cast<int*>(cmd + 0x8)[2] = Angle2Short(0.0f - delta[2]);
		// the weapon: a session bot keeps its client's selection (the server's weapon select, e.g. the script's switchToWeapon of the
		// start kit, reaches that client); the one-process bot has no client: its weapon in hand, else the other player's
		if (!cmd[0x14])
		{
			int w = *reinterpret_cast<int*>(cl + GC_WEAPON);
			if (!CoopNet::Active() && botWeaponSelect > 0)
				w = botWeaponSelect; // the server's switchToWeapon for the bot
			if (!w && !CoopNet::Active())
				w = *reinterpret_cast<int*>(GameClient(other) + GC_WEAPON);
			cmd[0x14] = static_cast<std::uint8_t>(w);
		}
		cmd[0x15] = static_cast<std::uint8_t>(*reinterpret_cast<int*>(cl + GC_OFFHAND));
		cmd[0x16] = static_cast<std::uint8_t>(forward);
		cmd[0x17] = 0;
		cmd[0x18] = 0;

		// QA of the body's poses (coop_botpose: words on top of the mode): moves, stance buttons (crouch 0x200 / prone 0x100 held),
		// sprint 0x2, ADS 0x800, actions pulsed so each happens once in a while (attack 1, reload 0x10, melee 0x4, frag 0x4000,
		// jump = gostand 0x400), view pitch
		const char* pose = coop_botpose ? coop_botpose->current.string : "";
		if (pose && *pose)
		{
			auto has = [pose](const char* word) { return std::strstr(pose, word) != nullptr; };
			auto move = [](int v) { return static_cast<std::uint8_t>(static_cast<std::int8_t>(v)); };
			const int full = has("slow") ? 50 : 127;
			auto& b = *reinterpret_cast<int*>(cmd + 4);
			if (has("forward"))
				cmd[0x16] = move(full);
			if (has("back"))
				cmd[0x16] = move(-full);
			if (has("left"))
				cmd[0x17] = move(-full);
			if (has("right"))
				cmd[0x17] = move(full);
			if (has("sprint"))
				b |= 0x2;
			if (has("crouch"))
				b |= 0x200;
			if (has("prone"))
				b |= 0x100;
			if (has("ads"))
				b |= 0x800;
			if (has("fire") && (t % 1000) < 100)
				b |= 1;
			if (has("reload") && (t % 4000) < 100)
				b |= 0x10;
			if (has("melee") && (t % 3000) < 100)
				b |= 0x4;
			if (has("meleehold")) // held while the word is set (QA of the dog takedown's melee window)
				b |= 0x4;
			if (has("frag") && (t % 5000) < 150)
				b |= 0x4000;
			if (has("jump") && (t % 2000) < 100)
				b |= 0x400; // +gostand (CoD4 jumps with it: the usercmd has no upmove)
			if (has("copyweapon"))
				cmd[0x14] = static_cast<std::uint8_t>(*reinterpret_cast<int*>(GameClient(other) + GC_WEAPON)); // the other player's weapon
			if (has("lookup"))
				reinterpret_cast<int*>(cmd + 0x8)[0] = Angle2Short(-40.0f - delta[0]);
			if (has("use"))
				b |= 0x28; // +activate / +usereload held
			if (has("lookdown"))
				reinterpret_cast<int*>(cmd + 0x8)[0] = Angle2Short(40.0f - delta[0]);
			if (const char* pitch = std::strstr(pose, "pitch="))
				reinterpret_cast<int*>(cmd + 0x8)[0] = Angle2Short(static_cast<float>(std::atof(pitch + 6)) - delta[0]); // degrees, + = down
		}
	}

	// One-process test (Phase 1): player 2 is a bot thinking right after player 1's input.
	void Coop::BotThink()
	{
		std::uint8_t* cl = GameClient(1);
		const int serverTime = *reinterpret_cast<int*>(ServerClient(0) + SVCL_LASTCMD);
		if (serverTime <= *reinterpret_cast<int*>(cl)) // ps.commandTime
			return;
		std::uint8_t cmd[USERCMD_SIZE] = {};
		*reinterpret_cast<int*>(cmd + 0x0) = serverTime;
		BotCmd(cmd);
		Think(1, cmd);
		LogBot();
	}

	void Coop::BotCmd(std::uint8_t* cmd)
	{
		std::uint8_t* cl = GameClient(1);
		const char* mode = coop_bot ? coop_bot->current.string : "follow";
		if (coop_botkit && coop_botkit->current.enabled && psLayoutOk && *reinterpret_cast<int*>(GameClient(0) + GC_WEAPON) != 0 &&
			*reinterpret_cast<int*>(cl + GC_WEAPON) == 0 && *reinterpret_cast<int*>(cl + GC_PMTYPE) < 4)
			MirrorKit();
		if (coop_botgod && coop_botgod->current.enabled && reinterpret_cast<Game::gentity_s*>(Entity(1))->health > 0)
			reinterpret_cast<Game::gentity_s*>(Entity(1))->health = 100; // test only: keep player 2 alive
		FillBotCmd(1, 0, cmd, mode, coop_botfire && coop_botfire->current.enabled);
	}

	// the level's entities in use (at 2174 the next G_Spawn is a script error)
	static int EntitiesInUse()
	{
		int count = 0;
		const int total = *reinterpret_cast<const int*>(0xE18E24); // level.num_entities
		for (int i = 0; i < total; ++i)
			count += *(Coop::Entity(i) + ENT_INUSE) != 0;
		return count;
	}

	// A flood of entities (12 December, Crew Expendable: the deck's and the holds' effect zones, a player in each, switched the
	// effects every frame, each switch a new entity per effect; the game crawled for 25 s, then "G_Spawn: no free entities"). Once
	// a second of level time the entities in use are counted by class; when they grew by 150 or more in that second and 1800 or
	// more are in use, coop.log names the classes that grew (at most every 5 s), so a flood shows its cause before the game stops.
	static void WatchEntities()
	{
		static int lastT = 0, lastUse = 0, lastWarn = -100000;
		static std::unordered_map<int, int> prev;
		const int t = LevelTime();
		if (t < lastT)
		{
			lastT = t; // another level or a load
			lastUse = 0;
			lastWarn = -100000;
			prev.clear();
		}
		if (t - lastT < 1000)
			return;
		lastT = t;

		std::unordered_map<int, int> now;
		int use = 0;
		const int total = (std::min)(*reinterpret_cast<const int*>(0xE18E24), 0x880); // level.num_entities
		for (int i = 0; i < total; ++i)
		{
			std::uint8_t* e = Coop::Entity(i);
			if (!e || !e[ENT_INUSE])
				continue;
			++use;
			const auto* g = reinterpret_cast<const Game::gentity_s*>(e);
			// by class; entities without one (spawnFx's effects ...) by entity type, as -1 - type
			now[g->classname ? static_cast<int>(g->classname) : -1 - static_cast<int>(static_cast<std::uint8_t>(e[0]))]++;
		}

		if (lastUse && use - lastUse >= 150 && use >= 1800 && t - lastWarn >= 5000)
		{
			lastWarn = t;
			std::vector<std::pair<int, int>> grew; // (growth, key)
			for (const auto& [key, n] : now)
			{
				const auto it = prev.find(key);
				const int d = n - (it == prev.end() ? 0 : it->second);
				if (d > 0)
					grew.emplace_back(d, key);
			}
			std::sort(grew.begin(), grew.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
			std::string list;
			for (std::size_t k = 0; k < grew.size() && k < 5; ++k)
			{
				const int key = grew[k].second;
				char item[96];
				if (key >= 0)
				{
					const char* cn = Game::SL_ConvertToString(static_cast<unsigned int>(key));
					std::snprintf(item, sizeof(item), "%s%s +%d (%d)", k ? ", " : "", cn ? cn : "?", grew[k].first, now[key]);
				}
				else
					std::snprintf(item, sizeof(item), "%sentity type %d +%d (%d)", k ? ", " : "", -1 - key, grew[k].first, now[key]);
				list += item;
			}
			Coop::Log("entities: %d in use, +%d in a second (the game stops at %d); grew: %s", use, use - lastUse, 0x880 - 2, list.c_str());
		}
		lastUse = use;
		prev.swap(now);
	}

	void Coop::LogBot()
	{
		std::uint8_t* cl = GameClient(1);
		const char* mode = coop_bot ? coop_bot->current.string : "follow";

		const int t = LevelTime();
		if (t - lastLog >= 1000 || t < lastLog)
		{
			lastLog = t;
			const float* o = reinterpret_cast<float*>(cl + GC_ORIGIN);
			const float* p1 = reinterpret_cast<float*>(Entity(0) + ENT_ORIGIN);
			const float dx = p1[0] - o[0], dy = p1[1] - o[1];
			const auto* e1 = reinterpret_cast<Game::gentity_s*>(Entity(1));
			const auto* e0 = reinterpret_cast<Game::gentity_s*>(Entity(0));
			const auto* ps2 = reinterpret_cast<Game::playerState_s*>(cl);
			int clip = -1; // all rounds in clips: falls when player 2 fires (ammoclip is indexed by clip index, not weapon)
			if (psLayoutOk)
			{
				clip = 0;
				for (int k = 0; k < 128; k++)
					clip += ps2->ammoclip[k];
			}
			LogQuiet("t %d p2 (%.0f %.0f %.0f) hp %d pm %d weapon %d clips %d | p1 (%.0f %.0f %.0f) hp %d weapon %d | dist %.0f mode %s | yaw %.1f ads %.2f breath %.2f lunge %d | entities %d",
				t, o[0], o[1], o[2], e1->health, *reinterpret_cast<int*>(cl + GC_PMTYPE), *reinterpret_cast<int*>(cl + GC_WEAPON), clip,
				p1[0], p1[1], p1[2], e0->health, *reinterpret_cast<int*>(GameClient(0) + GC_WEAPON), std::sqrt(dx * dx + dy * dy), mode,
				reinterpret_cast<float*>(cl + GC_VIEWANGLES)[1], ps2->fWeaponPosFrac, ps2->holdBreathScale, ps2->meleeChargeDist, EntitiesInUse());
		}
	}

	Coop::Coop()
	{
		Events::OnDvarInit([]
		{
			consoleReady = true;
			consoleThread = GetCurrentThreadId();
			r_screenshotBackBuffer = Dvars::Register::Dvar_RegisterBool("r_screenshotBackBuffer", "Screenshots from the game's own frame (0: read the screen, the stock way)", true, Game::none);
			coop_players =Dvars::Register::Dvar_RegisterInt("coop_players", "Players in the next level (1 or 2; 2 = co-op test: player 2 is a bot)", 1, 1, 2, Game::none);
			coop_bot = Dvars::Register::Dvar_RegisterString("coop_bot", "Test bot for player 2: follow, front, walk, stand", "follow", Game::none);
			coop_botfire = Dvars::Register::Dvar_RegisterBool("coop_botfire", "Test bot fires every 4 s", false, Game::none);
			coop_botgod = Dvars::Register::Dvar_RegisterBool("coop_botgod", "Test: player 2 cannot die", false, Game::none);
			coop_qa_nodown = Dvars::Register::Dvar_RegisterBool("coop_qa_nodown", "Test: players die without going down first", false, Game::none);
			coop_botpose = Dvars::Register::Dvar_RegisterString("coop_botpose", "Test: bot actions on top of its mode (forward back left right "
				"slow sprint crouch prone ads fire reload melee frag jump copyweapon lookup lookdown pitch=<deg> use)", "", Game::none);
			coop_botkit = Dvars::Register::Dvar_RegisterBool("coop_botkit", "Test: player 2 gets player 1's weapons as soon as player 1 has one", false, Game::none);
			coop_crawlscale = Dvars::Register::Dvar_RegisterFloat("coop_crawlscale", "Downed player's crawl speed scale (IW4 player_lastStandCrawlSpeedScale)", 0.2f, 0.0f, 1.0f, Game::none);
		});

		// Two-entry client arrays of our own (stock: one client_t at 0x14A39D0, one gclient_s at 0xE0DA00 packed against level_locals).
		Utils::Hook::Set<DWORD>(0x5C6A6C, reinterpret_cast<DWORD>(sv_clients));   // SV_Startup: svs.clients = ...
		Utils::Hook::Set<DWORD>(0x4B9922, 2 * GCLIENT_SIZE);                        // G_InitGame: memset size
		Utils::Hook::Set<DWORD>(0x4B9928, reinterpret_cast<DWORD>(g_clients));      // G_InitGame: memset dest
		Utils::Hook::Set<DWORD>(0x4B994A, reinterpret_cast<DWORD>(g_clients));      // G_InitGame: level.clients = ...

		// Savegames with two clients: the field writer/reader allow client index (+1) up to 2, the main-state writer saves both clients.
		// G_LoadMainState 0x4C5887 already accepts clientnum 1 (error only when > 1).
		Utils::Hook::Set<BYTE>(0x4C327C, 2);   // WriteField1: client index <= 1 -> <= 2 ("client out of range")
		Utils::Hook::Set<BYTE>(0x4C36B6, 2);   // ReadField: same
		Utils::Hook::Set<BYTE>(0x4C4BC6, 2);   // G_SaveMainState: for (i = 0; i < 1 -> 2; i++) write connected clients
		// G_WriteGame's filename (0x4FAD70: "save\%s.svg" into the profile path 0x532A40): our own format, switched by SetSaveFolder
		Utils::Hook::Set<DWORD>(0x4FAE0E, reinterpret_cast<DWORD>(saveFormat));

		Utils::Hook(0x4B9967, G_InitActors_Stub, HOOK_CALL).install()->quick();     // level.maxclients before the client links
		Utils::Hook(0x4B99D2, G_InitGameTail_Stub, HOOK_CALL).install()->quick();   // level/sv.num_entities after them
		Utils::Hook(0x5C6647, ClientConnect_Hook, HOOK_CALL).install()->quick();    // SV_InitGameVM
		Utils::Hook(0x4BA53A, ClientSpawn_Hook, HOOK_CALL).install()->quick();      // G_LoadLevel
		Utils::Hook(0x4A62C1, SelectSpawnPoint_Hook, HOOK_CALL).install()->quick(); // ClientSpawn
		Utils::Hook(0x4A64D3, ClientSpawnInit_Stub, HOOK_CALL).install()->quick();  // ClientSpawn, after the memset
		Utils::Hook(0x4A3D1B, DeathReload_Stub, HOOK_CALL).install()->quick();      // ClientThink_real: death reload only for player 1
		Utils::Hook(0x4D30CB, MissionFailedReload_Stub, HOOK_CALL).install()->quick(); // GScr_MissionFailed: the same reload
		for (const DWORD at : { 0x5BD09B, 0x5BD13A, 0x5BD1C5, 0x5BD231 })               // last stand: PM_CheckDuck (PmoveSingle)
			Utils::Hook(at, CheckDuck_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x5BA547, ViewHeightAdjust_Stub, HOOK_CALL).install()->quick();    // last stand eye height 22 (PM_CheckDuck)
		Utils::Hook(0x5B8539, CmdScaleForStance_Stub, HOOK_CALL).install()->quick();   // last stand crawl speed
		Utils::Hook(0x5BAB5E, CmdScaleForStance_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x4BB123, PlayerTrail_Hook, HOOK_CALL).install()->quick();      // G_RunFrame state 7
		Utils::Hook(0x4A3F70, PlayerTrail_Hook, HOOK_CALL).install()->quick();      // G_RunFrame state 1 (0x4A3F60)
		Utils::Hook(0x4BAB99, UpdatePlayerTriggers_Stub, HOOK_CALL).install()->quick(); // G_UpdatePlayerTriggers for every player
		Utils::Hook(0x4B31FD, HudSetDefaults_Stub, HOOK_CALL).install()->quick();        // newHudElem: owner of the new element
		Utils::Hook::Set<void*>(0x6DDF34, reinterpret_cast<void*>(GetWeaponModel_Safe)); // getweaponmodel: "" for a weapon without a world model
		Utils::Hook(0x4B4560, HudUpdateClient, HOOK_JUMP).install()->quick();           // ps.hud without the other player's elements
		{
			// screenshots from the back buffer (ScreenshotRead): the callers' "call R_GetFrontBufferData"
			bool ok = true;
			for (const DWORD at : { 0x5F9AC7u, 0x5F9B7Cu, 0x5F9BE7u })
			{
				const auto* p = reinterpret_cast<const std::uint8_t*>(at);
				ok = ok && p[0] == 0xE8 && at + 5 + *reinterpret_cast<const std::int32_t*>(p + 1) == R_GET_FRONT_BUFFER_DATA;
			}
			if (ok)
			{
				for (const DWORD at : { 0x5F9AC7u, 0x5F9B7Cu, 0x5F9BE7u })
					Utils::Hook(at, ScreenshotRead, HOOK_CALL).install()->quick();
			}
			else
				Coop::Log("screenshot: the screenshot code differs from the known exe: screenshots read the screen");
		}
		{
			// actor pool with two players (HoldActorLimit): SP_actor's "test byte [ebx+12Ch], 2; jz fail" and Actor_Alloc's limit check
			static const std::uint8_t forceTest[] = { 0xF6, 0x83, 0x2C, 0x01, 0x00, 0x00, 0x02, 0x74, 0x4E };
			static const std::uint8_t allocLimit[] = { 0xA1, 0x80, 0xD9, 0xE0, 0x00, 0x8B, 0x0D, 0x64, 0x8E, 0xE1, 0x00, 0x3B, 0x48, 0x0C };
			actorRoomOk = std::memcmp(reinterpret_cast<const void*>(SP_ACTOR_FORCE_TEST), forceTest, sizeof(forceTest)) == 0 &&
				std::memcmp(reinterpret_cast<const void*>(0x4770F0), allocLimit, sizeof(allocLimit)) == 0;
			if (actorRoomOk)
			{
				Utils::Hook(SP_ACTOR_FORCE_TEST, ActorRoom_Stub, HOOK_JUMP).install()->quick();
				Utils::Hook::Nop(SP_ACTOR_FORCE_TEST + 5, 4);
			}
			else
				Coop::Log("actor pool: SP_actor / Actor_Alloc differ from the known exe: no room making for player 2's sentient");
		}
		{
			// the other player's entity events are not this PC's player's (PlayerViewEvent_Stub): MOV ECX,[7F771C] / SETZ BL
			static const std::uint8_t playerView[] = { 0x8B, 0x0D, 0x1C, 0x77, 0x7F, 0x00, 0x0F, 0x94, 0xC3 };
			if (std::memcmp(reinterpret_cast<const void*>(0x4189B0), playerView, sizeof(playerView)) == 0)
			{
				Utils::Hook(0x4189B0, PlayerViewEvent_Stub, HOOK_JUMP).install()->quick();
				Utils::Hook::Nop(0x4189B5, 4);
			}
			else
				Coop::Log("entity events: CG_EntityEvent differs from the known exe: the other player's events stay this PC's player's");
		}

		psLayoutOk = sizeof(Game::playerState_s) == 0xB2D8 && offsetof(Game::playerState_s, clientNum) == GC_CLIENTNUM &&
			offsetof(Game::playerState_s, viewangles) == GC_VIEWANGLES && offsetof(Game::playerState_s, weapon) == GC_WEAPON;
		// coop_give: player 1's weapons to player 2 (test kit)
		GSC::AddMethod("coopdowned", [](Game::scr_entref_t entref)
		{
			Game::Scr_AddInt(IsDown(entref.entnum) ? 1 : 0);
		}, false);
		// the body's animation inputs (maps\_coop body_follow): playerState pm_flags (+0xC: ladder 0x8, mantle 0x4, jumping 0x4000,
		// sprinting 0x8000, ...) and weaponstate (+0xC8: reload 7-11, melee 12-14, offhand 15-20, ...); the same on both PCs
		GSC::AddMethod("coopflags", [](Game::scr_entref_t entref)
		{
			Game::Scr_AddInt(entref.entnum < static_cast<unsigned>(players) ? *reinterpret_cast<int*>(GameClient(entref.entnum) + 0xC) : 0);
		}, false);
		// the body's jump (maps\_coop body_update): playerState jumpTime (the command time of his newest jump: a new value = a new jump;
		// pm_flags 0x4000 stays set through the landing slowdown, so a jump right after a landing showed no new jump) and whether he
		// stands on something (groundEntityNum != ENTITYNUM_NONE 2175)
		GSC::AddMethod("coopjumptime", [](Game::scr_entref_t entref)
		{
			Game::Scr_AddInt(entref.entnum < static_cast<unsigned>(players) && psLayoutOk ?
				reinterpret_cast<Game::playerState_s*>(GameClient(entref.entnum))->jumpTime : 0);
		}, false);
		GSC::AddMethod("cooponground", [](Game::scr_entref_t entref)
		{
			Game::Scr_AddInt(entref.entnum < static_cast<unsigned>(players) && psLayoutOk ?
				(reinterpret_cast<Game::playerState_s*>(GameClient(entref.entnum))->groundEntityNum != 2175 ? 1 : 0) : 1);
		}, false);
		GSC::AddMethod("coopweaponstate", [](Game::scr_entref_t entref)
		{
			Game::Scr_AddInt(entref.entnum < static_cast<unsigned>(players) ? *reinterpret_cast<int*>(GameClient(entref.entnum) + 0xC8) : 0);
		}, false);
		GSC::AddMethod("coopreviveuse", [](Game::scr_entref_t entref)
		{
			Game::Scr_AddInt(entref.entnum < 2 ? reviveUse[entref.entnum] : 0);
		}, false);
		// cooprespawn(): the lobby's "If not revived" row: 1 = back beside the partner, 0 = the mission fails
		GSC::AddFunction("cooprespawn", []()
		{
			Game::Scr_AddInt(CoopNet::Respawn() ? 1 : 0);
		}, false);
		// player cooplinked(): linked to something by a script (a ride, a rig: pm_type PM_NORMAL_LINKED)
		GSC::AddMethod("cooplinked", [](Game::scr_entref_t entref)
		{
			Game::Scr_AddInt(entref.entnum < static_cast<unsigned>(players) && *reinterpret_cast<int*>(GameClient(entref.entnum) + GC_PMTYPE) == 1 ? 1 : 0);
		}, false);
		// player cooppush(): the quarter of the compass (0-3) his newest usercmd moves him to, -1 when he pushes nothing or could not
		// move by it anyway: controls frozen by a script (gclient +0xB35C, freezecontrols 0x4A9680), no speed, dead, on a turret
		// (maps\_coop push_watch). The usercmds are the same on both PCs.
		GSC::AddMethod("cooppush", [](Game::scr_entref_t entref)
		{
			int way = -1;
			if (entref.entnum < static_cast<unsigned>(players) && psLayoutOk)
			{
				const auto* client = GameClient(entref.entnum);
				const auto* ps = reinterpret_cast<const Game::playerState_s*>(client);
				const auto* cmd = reinterpret_cast<const Game::usercmd_s*>(ServerClient(entref.entnum) + SVCL_LASTCMD);
				const float f = static_cast<signed char>(cmd->forwardmove), r = static_cast<signed char>(cmd->rightmove);
				if (f * f + r * r > 40.0f * 40.0f && !*reinterpret_cast<const int*>(client + 0xB35C) && ps->pm_type == 0 && ps->speed > 0 &&
					!(ps->eFlags & 0x300))
				{
					float dir = ps->viewangles[1] - std::atan2(r, f) * 180.0f / 3.14159265f + 45.0f;
					dir -= std::floor(dir / 360.0f) * 360.0f;
					way = static_cast<int>(dir / 90.0f) & 3;
				}
			}
			Game::Scr_AddInt(way);
		}, false);
		GSC::AddMethod("coopsetdowned", [](Game::scr_entref_t entref)
		{
			SetDown(entref.entnum, Game::Scr_GetInt(0) != 0);
		}, false);
		// ent coopshowonlyto( n ): this entity only on player n's PC (0 / 1: a first-person rig); n -1 = on both again
		GSC::AddMethod("coopshowonlyto", [](Game::scr_entref_t entref)
		{
			const int n = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetInt(0) : -1;
			CoopNet::ShowOnlyTo(static_cast<int>(entref.entnum), n >= 0 && n < 2 ? n : -1);
		}, false);
		// player coopspectate( n ): his PC shows player n's camera (his view, head look, shell shock, HUD); -1 or no argument: his
		// own again. Call on both PCs alike (cleared at level start)
		GSC::AddMethod("coopspectate", [](Game::scr_entref_t entref)
		{
			const int n = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetInt(0) : -1;
			CoopNet::Spectate(static_cast<int>(entref.entnum), n);
		}, false);
		// coopspotnear( center, yaw [, overSpawners] ): a free spot for a standing player near center (FindSpotNear: rings of
		// 56-160 units around yaw, then 40 and 34, line of sight from center, hull fits, floor below, not on an actor spawner's
		// point unless overSpawners), or undefined. Scr_GetVector 0x558720 (index in EAX, out in ECX),
		// Scr_AddVector 0x558E20 (vector in ESI), as playerphysicstrace 0x4CFAC0 calls them.
		GSC::AddFunction("coopspotnear", GScr_SpotNear, false);
		// cooplog( text ): a line of the co-op scripts in coop.log ("script: <text>"); both PCs run the scripts, so it shows in both logs
		GSC::AddFunction("cooplog", []()
		{
			const char* text = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetString(0) : nullptr;
			Coop::Log("script: %s", text ? text : "");
		}, false);
		// coopffnote( text ): a player hit a friendly (maps\_coop::ff_note), for the line of a failed mission
		GSC::AddFunction("coopffnote", []()
		{
			const char* text = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetString(0) : nullptr;
			friendlyHit = text ? text : "";
			friendlyHitTime = *reinterpret_cast<int*>(0xE18E50);
		}, false);
		GSC::AddMethod("coopclonebrushmodel", GScr_CloneBrushModel, false);
		GSC::AddFunction("coophidesmodel", GScr_HideStaticModel, false);

		// coopcheckpoint( tag ): a co-op checkpoint was committed (maps/_coop_saves.gsc committed(), after the autosave's commitSave
		// on both PCs at the same tick): this PC's progress.txt of the session's playthrough (save\coop\<key>) names it (the save from
		// sv_lastSaveGame, which the commit set), with the tag <map>_<level time> that is the same on both PCs, and the partners who
		// played the playthrough (member lines). The lobby's "continue from the checkpoint" reads it: both PCs load their own copy
		// when the playthrough and the tag match (MW2 Enhanced's snapshot tags); a partner who has not that checkpoint can get the
		// host's copy in the lobby (CoopSaveShare.cpp).
		// coopstartsave(): this PC's last save when it is one of this level's start saves, the engine's (sv_saveOnStartMap, "Start
		// Level Save": <playthrough>\<map>.svg) or the "levelstart" autosave (<playthrough>\autosave\<map>.svg), as "<map>" or
		// "autosave/<map>"; "" otherwise. maps/_coop_saves.gsc start_checkpoint records them (sv_lastSaveGame is archived, so the
		// scripts' getdvar sees only its default in a session).
		GSC::AddFunction("coopstartsave", []()
		{
			const auto* last = Dvars::Functions::Dvar_FindVar("sv_lastSaveGame");
			const auto* map = Dvars::Functions::Dvar_FindVar("mapname");
			std::string rest = SessionSaveName(last ? last->current.string : nullptr);
			const std::string name = map && map->current.string ? map->current.string : "";
			if (!(CoopNet::Active() || CoopSplit::Active()) || name.empty() || (rest != name && rest != "autosave/" + name))
				rest.clear();
			// only a save written in this level life: a level loaded from a save brings back start_checkpoint's thread too (run cp4
			// resume_view: it tried to record the loaded start save once more)
			if (!rest.empty())
			{
				std::string file = PlaythroughDir(playthrough) + "\\" + rest + ".svg";
				for (char& c : file)
				{
					if (c == '/')
						c = '\\';
				}
				WIN32_FILE_ATTRIBUTE_DATA fa{};
				if (!GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &fa) || CompareFileTime(&fa.ftLastWriteTime, &levelLifeStart) < 0)
					rest.clear();
			}
			Game::Scr_AddString(rest.c_str());
		}, false);

		GSC::AddFunction("coopcheckpoint", []()
		{
			const char* tag = Game::Scr_GetString(0);
			const auto* last = Dvars::Functions::Dvar_FindVar("sv_lastSaveGame");
			const std::string dir = PlaythroughDir(playthrough);
			const bool network = CoopNet::Active();
			if (!tag || !last || !last->current.string || dir.empty() || !(network || CoopSplit::Active()))
			{
				Log("checkpoint %s: not recorded (%s)", tag ? tag : "?", !last || !last->current.string ? "no sv_lastSaveGame" :
					dir.empty() ? "no co-op save folder" : "no session");
				return;
			}
			const std::string save = SessionSaveName(last->current.string);
			if (save.empty())
			{
				Log("checkpoint %s: sv_lastSaveGame \"%s\" is not a save of this playthrough (%s), not recorded", tag, last->current.string,
					playthrough.empty() ? "save\\coop" : playthrough.c_str());
				return;
			}
			// the partners who played this playthrough: the ones before, and this session's when it is new
			Progress before;
			ReadProgress(playthrough, before);
			std::vector<std::string> members = before.members;
			const std::string peerNick = network ? CoopNet::PeerNickUtf8() : "";
			if (!peerNick.empty() && std::find(members.begin(), members.end(), peerNick) == members.end())
			{
				if (members.size() >= 8)
					members.erase(members.begin());
				members.push_back(peerNick);
			}
			const auto* skill = Dvars::Functions::Dvar_FindVar("g_gameskill");
			const auto* map = Dvars::Functions::Dvar_FindVar("mapname");
			const std::string tmp = dir + "\\progress.tmp";
			{
				std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
				f << "map " << (map && map->current.string ? map->current.string : "") << "\n";
				f << "save " << save << "\n";
				f << "tag " << tag << "\n";
				int own[2];
				if (!network && CoopSplit::Skills(own))
					f << "skill " << own[0] << "\nskill2 " << own[1] << "\n"; // (each player's own; the level's is the higher one)
				else
					f << "skill " << (skill ? skill->current.integer : 1) << "\n";
				f << "role " << (!network ? "split" : CoopNet::Role() == CoopNet::ROLE_HOST ? "host" : "partner") << "\n";
				if (network)
					f << "peer " << CoopNet::NickForDraw(1 - CoopNet::LocalClient()) << "\n";
				f << "scripts " << CoopScripts::FilesHash() << "\n";
				for (const std::string& m : members)
					f << "member " << m << "\n";
			}
			MoveFileExA(tmp.c_str(), (dir + "\\progress.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
			Log("checkpoint %s: save\\coop\\%s recorded", tag, (playthrough.empty() ? save : playthrough + "/" + save).c_str());
		}, false);
		// player coophudnext(): the next newHudElem() is this player's only
		GSC::AddMethod("coophudnext", [](Game::scr_entref_t entref)
		{
			hudPending = entref.entnum < 2 ? static_cast<int>(entref.entnum) : -1;
		}, false);
		// player coopsetsaveddvar( name, value ): setsaveddvar on this player's PC only (a client dvar such as cg_fov; no effect on
		// the simulation): the game's own GScr_SetSavedDvar 0x4C8A10 on the same script parameters
		GSC::AddMethod("coopsetsaveddvar", [](Game::scr_entref_t entref)
		{
			if (IsLocalPlayer(entref.entnum))
				Utils::Hook::Call<void()>(0x4C8A10)();
		}, false);
		// player coopsetblur( blur, seconds ): setblur on this player's PC only (the level's setblur reaches both screens): the
		// game's GScr_SetBlur 0x4D1790 on the same script parameters
		GSC::AddMethod("coopsetblur", [](Game::scr_entref_t entref)
		{
			if (IsLocalPlayer(entref.entnum))
				Utils::Hook::Call<void()>(0x4D1790)();
		}, false);
		// player coopvisionlocal( name, seconds ): a naked vision set on this player's PC only (the level's VisionSetNaked is a
		// configstring, the same on both PCs)
		GSC::AddMethod("coopvisionlocal", [](Game::scr_entref_t entref)
		{
			if (!IsLocalPlayer(entref.entnum))
				return;
			const char* name = Game::Scr_GetString(0);
			const int ms = Game::Scr_GetNumParam() > 1 ? static_cast<int>(Game::Scr_GetFloat(1) * 1000.0f + 0.5f) : 0;
			if (name && *name)
				VisionSetLocal(name, ms);
		}, false);
		GSC::AddMethod("coopsetreverb", LocalAudio<0x4A9C50>, false);
		GSC::AddMethod("coopdeactivatereverb", LocalAudio<0x4A9E30>, false);
		GSC::AddMethod("coopseteq", LocalAudio<0x4A9890>, false);
		GSC::AddMethod("coopdeactivateeq", LocalAudio<0x4A9AE0>, false);
		GSC::AddMethod("coopseteqlerp", LocalAudio<0x4A9720>, false);
		Utils::Hook::Set<void*>(0x6DEBF4, reinterpret_cast<void*>(PlayerDie_Hook)); // entityHandlers[0x11].die
		Utils::Hook(0x4AE5E0, G_Damage_Stub, HOOK_JUMP).install()->quick();

		// coop_log: Explorer on coop.log (OpenLog: it may be somewhere else than in the game's folder)
		Command::Add("coop_log", [](Command::Params*)
		{
			if (!logPath.empty())
				ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + logPath + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
		});

		// coop_hurt <client> <damage>: damage a player through G_Damage (QA of downed / revive). Inflictor and attacker: the world.
		Command::Add("coop_hurt", [](Command::Params* params)
		{
			if (params->size() < 3)
				return;
			const int mod = params->size() > 3 ? std::atoi(params->get(3)) : 0;
			const float yaw = params->size() > 4 ? static_cast<float>(std::atof(params->get(4))) : -1000.0f;
			Hurt(std::atoi(params->get(1)), std::atoi(params->get(2)), mod, yaw);
		});

		Command::Add("coop_give", []
		{
			if (!psLayoutOk || players < 2)
			{
				Log("coop_give: not available (layout ok %d, players %d)", psLayoutOk, players);
				return;
			}
			MirrorKit();
		});

		// coop_status: both players' state into cod4coop\coop.log (QA)
		Command::Add("coop_status", []
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			if (!running || !running->current.enabled)
			{
				Log("status: no level running");
				return;
			}
			const auto* sp = Dvars::Functions::Dvar_FindVar("coop_script_players");
			const auto* skill = Dvars::Functions::Dvar_FindVar("g_gameskill");
			Log("status: g_gameskill %d", skill ? skill->current.integer : -1);
			Log("status: level.time %d maxclients %d num_entities %d players %d | script level.players.size %s", LevelTime(),
				*reinterpret_cast<int*>(LEVEL_MAXCLIENTS), *reinterpret_cast<int*>(LEVEL_NUM_ENTITIES), players, sp ? sp->current.string : "(unset)");
			for (int i = 0; i < players; i++)
			{
				const auto* hits = Dvars::Functions::Dvar_FindVar(i ? "coop_hits1" : "coop_hits0");
				if (hits && hits->type == Game::dvar_type::string && hits->current.string)
					Log("status: hits on player %d: %s", i + 1, hits->current.string);
				const auto* bd = Dvars::Functions::Dvar_FindVar(i ? "coop_body1" : "coop_body0");
				if (bd && bd->type == Game::dvar_type::string && bd->current.string && *bd->current.string)
				{
					const int bn = std::atoi(bd->current.string);
					if (bn > 1 && bn < 0x880)
					{
						const float* bo = reinterpret_cast<float*>(Entity(bn) + ENT_ORIGIN);
						Log("status: body of player %d = entity %d inuse %d at (%.0f %.0f %.0f)", i + 1, bn, Entity(bn)[ENT_INUSE], bo[0], bo[1], bo[2]);
					}
				}
				std::uint8_t* cl = GameClient(i);
				std::uint8_t* ent = Entity(i);
				const float* o = reinterpret_cast<float*>(cl + GC_ORIGIN);
				const auto* ps = reinterpret_cast<const Game::playerState_s*>(cl);
				// weapon state, weapon flags (8: a friendly within g_friendlyfireDist in the crosshair, no shot; 0x80 weapons off) and
				// the lock-on (2 locked, 0x10 too close, 0x20 no clearance; a lock-on weapon fires only with 2): PM_Weapon_ShouldBeFiring
				Log("status: client %d weapons %08x %08x weaponstate %d weapflags %x lock %x on %d", i, *reinterpret_cast<std::uint32_t*>(cl + 0x534),
					*reinterpret_cast<std::uint32_t*>(cl + 0x538), ps->weaponstate, ps->weapFlags, ps->weapLockFlags, ps->weapLockedEntnum);
				Log("status: client %d downed %d pmf %x eye %d/%.1f connected %d clientNum %d pm %d weapon %d origin (%.0f %.0f %.0f) view yaw %.0f ads %.2f | ent inuse %d health %d client %p sentient %p",
					i, IsDown(i) ? 1 : 0, *reinterpret_cast<std::uint32_t*>(cl + 0xC), *reinterpret_cast<int*>(cl + 0xF0), *reinterpret_cast<float*>(cl + 0xF4),
					*reinterpret_cast<int*>(cl + GC_CONNECTED), *reinterpret_cast<int*>(cl + GC_CLIENTNUM), *reinterpret_cast<int*>(cl + GC_PMTYPE), *reinterpret_cast<int*>(cl + GC_WEAPON),
					o[0], o[1], o[2], reinterpret_cast<float*>(cl + GC_VIEWANGLES)[1], reinterpret_cast<Game::playerState_s*>(cl)->fWeaponPosFrac, ent[ENT_INUSE],
					reinterpret_cast<Game::gentity_s*>(ent)->health, *reinterpret_cast<void**>(ent + ENT_CLIENT), *reinterpret_cast<void**>(ent + ENT_SENTIENT));
			}
		});

		HookSwapPresent(); // (the developer console is drawn there too)
		CoopConsole::Install();
		CoopScripts::Install();
		CoopScriptStack::Install();
		CoopQA::Install();
		CoopNet::Install();
		CoopMenus::Install();
		CoopOptions::Install();
		CoopCinema::Install();
		CoopShadow::Install();
		CoopLogo::Install();
		CoopLobby::Install();
		CoopWatchdog::Install();
		CoopPing::Install();
		CoopChat::Install();
		CoopFirewall::Install();
		CoopReport::Install();
		CoopUpdate::Install();
		CoopVoice::Install();
		CoopDisplay::Install();
		CoopDxWrapper::Install();
		CoopStartGuard::Install();
		CoopGpu::Install();
		CoopPads::Install();
		CoopRumble::Install();
		CoopInput::Install();
		CoopAim::Install();
		CoopWorld::Install();
		CoopMapCheck::Install();
		CoopLooks::Install();
		CoopLooksRoom::Install();
		CoopModelLight::Install();
		CoopFxMesh::Install();
		CoopFxPool::Install();
		CoopVideo::Install();
		Scheduler::Loop([]
		{
			if (presentThroughDevice || !CoopDxWrapper::Active() || !Game::dx || !Game::dx->device)
				return;
			presentThroughDevice = shotDone != nullptr;
			if (presentThroughDevice)
				Log("dxwrapper: the game's present goes through the device's Present (brightness, frame limit, frame counter)");
		}, Scheduler::Pipeline::MAIN);
		CoopHud::Install();
		CoopUpnp::Install();
		CoopSteam::Install();
		CoopShaderStats::Install();
		CoopSplit::Install();
		CoopFlash::Install();

		Log("playerState_s layout %s (size 0x%x, ammo +0x%x, weapons +0x%x)", psLayoutOk ? "matches the exe" : "DOES NOT MATCH",
			static_cast<int>(sizeof(Game::playerState_s)), static_cast<int>(offsetof(Game::playerState_s, ammo)),
			static_cast<int>(offsetof(Game::playerState_s, weapons)));
		Log("co-op module loaded (gentity_s.health at +0x%x, client +0x%x, sentient +0x%x)",
			static_cast<int>(offsetof(Game::gentity_s, health)), static_cast<int>(offsetof(Game::gentity_s, client)),
			static_cast<int>(offsetof(Game::gentity_s, sentient)));
	}
}
