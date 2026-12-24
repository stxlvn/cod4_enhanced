#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopWorld.hpp"

// See CoopWorld.hpp (2026-12-10). CoD4's engine has one player: each of these functions finds him itself. IW4's versions were read
// in the MW2 exe (32 bits, VA) and do the same thing per player: turret_isTargetTooCloseToPlayer 0x5E2530 takes the player and
// is called in a loop (0x5E289C); the two sight checks of an actor's teleport run for both players (0x5AB774, 0x5AB7A9), so does
// the spawner's (0x4D10CF, 0x4D10F0); Actor_FreeExpendable 0x414F30 wants an actor neither player sees.

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t LEVEL_GENTITIES = 0xE18E1C;
		constexpr std::uintptr_t CORPSE_ENTNUM = 0xE3A23C; // actorCorpseInfo[i].entnum, 0x20 apart
		constexpr std::uintptr_t CORPSE_COUNT = 0xE18E60;  // level.actorCorpseCount
		constexpr int ENT_NUMBER = 0x76, ENT_ORIGIN = 0xE0, ENT_CLIENT = 0x100, ENT_SENTIENT = 0x108;
		constexpr int GC_VIEWANGLES = 0xE4;

		// QA: what the second player's checks changed this session (logged the first times)
		int turretHeld = 0, sightAdded = 0, corpseChosen = 0, pushed = 0;

		// player 2, when he is in the level and alive
		std::uint8_t* Partner()
		{
			if (Coop::Players() != 2)
				return nullptr;
			std::uint8_t* const ent = Coop::Entity(1);
			const auto* client = *reinterpret_cast<std::uint8_t* const*>(ent + ENT_CLIENT);
			if (!client || !*reinterpret_cast<void**>(ent + ENT_SENTIENT))
				return nullptr;
			const auto session = *reinterpret_cast<const unsigned*>(client + 4);
			return session - 2 > 3 ? ent : nullptr; // (2..5: dead, spectating, intermission)
		}

		// Sentient_GetEyePosition 0x4FCF00 (EAX = the sentient, ESI = the vector)
		void EyePosition(std::uint8_t* ent, float* out3)
		{
			void* const sentient = *reinterpret_cast<void**>(ent + ENT_SENTIENT);
			__asm
			{
				push esi
				mov esi, out3
				mov eax, sentient
				mov edx, 0x4FCF00
				call edx
				pop esi
				ASM_CALL_LOSES_SSE
			}
		}

		// ---- friendly turrets: turret_isTargetTooCloseToPlayer 0x4FFD10 (EAX = the turret, EDI = the target, the muzzle on the
		// stack; the player is level.gentities, of which it reads only his team and place) ----
		int __cdecl TooCloseToPartner(void* turret, void* target, const float* muzzle)
		{
			std::uint8_t* const partner = Partner();
			if (!partner)
				return 0;
			auto*& gentities = *reinterpret_cast<std::uint8_t**>(LEVEL_GENTITIES);
			std::uint8_t* const was = gentities;
			gentities = partner;
			int held;
			__asm
			{
				push edi
				push muzzle
				mov eax, turret
				mov edi, target
				mov edx, 0x4FFD10
				call edx
				add esp, 4
				mov held, eax
				pop edi
			}
			gentities = was;
			if (held && turretHeld++ < 5)
				Coop::Log("world: a friendly turret holds its fire for player 2");
			return held;
		}

		// at 0x500034
		void __declspec(naked) TurretTooClose_Stub()
		{
			__asm
			{
				push eax
				push dword ptr [esp + 8]
				mov edx, 0x4FFD10
				call edx
				add esp, 4
				pop ecx
				test eax, eax
				jnz done
				push dword ptr [esp + 4]
				push edi
				push ecx
				call TooCloseToPartner
				add esp, 12
			done:
				retn
			}
		}

		// ---- PointCouldSeeSpawn 0x49C680( eye, place, the player's number, the actor's number ): may the actor appear, go or be
		// deleted there? Not where player 2 sees it either. ----
		int __cdecl CouldSee(const float* eye, const float* place, int player, int actor)
		{
			const auto original = reinterpret_cast<int(__cdecl*)(const float*, const float*, int, int)>(0x49C680);
			if (const int seen = original(eye, place, player, actor))
				return seen;
			std::uint8_t* const partner = Partner();
			if (!partner)
				return 0;
			float eye2[3];
			EyePosition(partner, eye2);
			const int seen = original(eye2, place, *reinterpret_cast<std::uint16_t*>(partner + ENT_NUMBER), actor);
			if (seen && sightAdded++ < 20)
				Coop::Log("world: player 2 sees the place of actor %d (player 1 does not)", actor);
			return seen;
		}

		// ---- bodies: G_GetFreeActorCorpseIndex 0x482C40( take a free place ). Full: the body farthest behind the player goes,
		// else the farthest to his side, else the farthest. With two players: behind both, else out of both views, else the
		// farthest, all by the distance of the nearer player. ----
		int __cdecl FreeCorpse(int takeFree)
		{
			std::uint8_t* const partner = Partner();
			std::uint8_t* const first = Coop::Entity(0);
			if (!partner || !*reinterpret_cast<void**>(first + ENT_SENTIENT) || !*reinterpret_cast<void**>(first + ENT_CLIENT))
				return reinterpret_cast<int(__cdecl*)(int)>(0x482C40)(takeFree);
			std::uint8_t* const players[2] = { first, partner };
			float eye[2][3], forward[2][2];
			for (int n = 0; n < 2; ++n)
			{
				EyePosition(players[n], eye[n]);
				const auto* client = *reinterpret_cast<std::uint8_t* const*>(players[n] + ENT_CLIENT);
				const float yaw = reinterpret_cast<const float*>(client + GC_VIEWANGLES)[1] * 3.14159265f / 180.0f;
				forward[n][0] = std::cos(yaw);
				forward[n][1] = std::sin(yaw);
			}
			const double cone = *reinterpret_cast<const double*>(0x6C71B0); // the game's own cos^2 of the view cone's half
			const int count = *reinterpret_cast<const int*>(CORPSE_COUNT);
			int best[3] = { -1, -1, -1 };
			float bestDist[3] = { -1.0f, -1.0f, -1.0f };
			for (int i = 0; i < count; ++i)
			{
				const int num = *reinterpret_cast<const int*>(CORPSE_ENTNUM + i * 0x20);
				if (num == -1)
				{
					if (takeFree)
						return i;
					continue;
				}
				const float* origin = reinterpret_cast<const float*>(Coop::Entity(0) + num * 0x274 + ENT_ORIGIN);
				bool behind = true, aside = true;
				float nearest = 0.0f;
				for (int n = 0; n < 2; ++n)
				{
					const float dx = origin[0] - eye[n][0], dy = origin[1] - eye[n][1];
					const float dist = dx * dx + dy * dy;
					const float ahead = dx * forward[n][0] + dy * forward[n][1];
					if (ahead >= 0.0f)
					{
						behind = false;
						if (ahead * ahead > cone * dist)
							aside = false;
					}
					nearest = n == 0 || dist < nearest ? dist : nearest;
				}
				const bool fits[3] = { behind, aside, true };
				for (int k = 0; k < 3; ++k)
				{
					if (fits[k] && nearest > bestDist[k])
					{
						bestDist[k] = nearest;
						best[k] = i;
					}
				}
			}
			const int index = best[0] >= 0 ? best[0] : best[1] >= 0 ? best[1] : best[2];
			if (index < 0)
				return -1;
			int& num = *reinterpret_cast<int*>(CORPSE_ENTNUM + index * 0x20);
			if (corpseChosen++ < 10)
				Coop::Log("world: body %d of %d (entity %d) removed, %s, %.0f from the nearer player", index, count, num,
					best[0] >= 0 ? "behind both players" : best[1] >= 0 ? "out of both views" : "the farthest",
					std::sqrt(bestDist[best[0] >= 0 ? 0 : best[1] >= 0 ? 1 : 2]));
			reinterpret_cast<void(__cdecl*)(void*)>(0x4EFF90)(Coop::Entity(0) + num * 0x274); // G_FreeEntity
			num = -1;
			return index;
		}

		// ---- friendlies step out of a player's way: Actor_UpdatePlayerPush 0x4781A0 (EAX = the actor, the player on the stack,
		// which it pops), called by Actor_UpdateCloseEnt for player 1 unless he is the actor's close entity himself ----
		void __cdecl PartnerPush(void* actor, const std::uint16_t* closeEnt)
		{
			std::uint8_t* const partner = Partner();
			if (!partner || !*closeEnt || Coop::Entity(*closeEnt - 1) == partner)
				return;
			if (pushed++ == 0)
				Coop::Log("world: friendlies step aside for player 2 too");
			__asm
			{
				push partner
				mov eax, actor
				mov edx, 0x4781A0
				call edx
			}
		}

		// at 0x478458: EAX = EDI = the actor, ESI = its close entity's handle, the player on the stack
		void __declspec(naked) PlayerPush_Stub()
		{
			__asm
			{
				push dword ptr [esp + 4]
				mov edx, 0x4781A0
				call edx
				pushad
				push esi
				push edi
				call PartnerPush
				add esp, 8
				popad
				retn 4
			}
		}
	}

	void CoopWorld::Install()
	{
		Utils::Hook(0x500034, TurretTooClose_Stub, HOOK_CALL).install()->quick();  // turret's target test (0x4FFF30)
		Utils::Hook(0x477430, CouldSee, HOOK_CALL).install()->quick();             // Actor_FreeExpendable
		Utils::Hook(0x497C77, CouldSee, HOOK_CALL).install()->quick();             // actor teleport( , ): its new place
		Utils::Hook(0x497CC1, CouldSee, HOOK_CALL).install()->quick();             // and the place it leaves
		Utils::Hook(0x49C8B5, CouldSee, HOOK_CALL).install()->quick();             // SpawnActor
		Utils::Hook(0x48399A, FreeCorpse, HOOK_CALL).install()->quick();           // a new body
		Utils::Hook(0x4AD966, FreeCorpse, HOOK_CALL).install()->quick();           // the commands that empty a place (g_cmds.cpp)
		Utils::Hook(0x478458, PlayerPush_Stub, HOOK_CALL).install()->quick();      // Actor_UpdateCloseEnt
	}
}
