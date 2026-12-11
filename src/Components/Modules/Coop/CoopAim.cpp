#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopAim.hpp"

// See CoopAim.hpp (2026-12-10, with player 2's aim assist on the split screen: MW2 Enhanced's split screen has it, and IW4 keeps a
// target list per client, CoD4 one for player 1).
//
// The server's list: AimTarget_ProcessEntity 0x403710 (ESI-free usercall, EAX = the entity) runs for each entity every server
// frame: AimTarget_IsTargetValid 0x403350 (ESI = the entity: an alive axis actor, or a brush model with EF_AIM_ASSIST, in front
// of the player) and AimTarget_IsTargetVisible 0x403430 (EAX = the entity, the vis bone on the stack: a trace from the player's
// eye), both reading the player as level.gentities [0xE18E1C] (G_GetPlayer). For an entity that fails for player 1 they run
// again with level.gentities pointed at player 2's entity for the call (they read only its client, number and origin; the trace
// goes through the server's own entity pointers). AimTarget_CreateTarget then takes the squared distance from player 1, so the
// screen targets of a view get it again from the view's eye: AimAssist_UpdateScreenTargets 0x4022E0 (EAX view origin, ECX view
// angles, the local client and the two half FOV tangents on the stack, caller pops) is wrapped at its one call (0x42F9D7 in
// CG_DrawActiveFrame).

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t LEVEL_GENTITIES = 0xE18E1C;
		constexpr int ENT_CLIENT = 0x100;
		int partnerTargets = 0; // entities player 2's tests added (QA log)

		bool PartnerAims()
		{
			if (Coop::Players() != 2)
				return false;
			const auto* client = *reinterpret_cast<std::uint8_t* const*>(Coop::Entity(1) + ENT_CLIENT);
			if (!client)
				return false;
			const auto session = *reinterpret_cast<const unsigned*>(client + 4);
			return session - 2 > 3; // AimTarget_ProcessEntity's own test of the player (dead, spectating, intermission)
		}

		bool __cdecl PartnerValid(std::uint8_t* ent)
		{
			if (!PartnerAims() || ent == Coop::Entity(1) || ent == Coop::Entity(0))
				return false;
			auto*& gentities = *reinterpret_cast<std::uint8_t**>(LEVEL_GENTITIES);
			std::uint8_t* const was = gentities;
			gentities = Coop::Entity(1);
			bool ok;
			__asm
			{
				push esi
				mov esi, ent
				mov eax, 0x403350
				call eax
				mov ok, al
				pop esi
			}
			gentities = was;
			return ok;
		}

		bool __cdecl PartnerVisible(std::uint8_t* ent, int visBone)
		{
			if (!PartnerAims())
				return false;
			auto*& gentities = *reinterpret_cast<std::uint8_t**>(LEVEL_GENTITIES);
			std::uint8_t* const was = gentities;
			gentities = Coop::Entity(1);
			bool ok;
			__asm
			{
				push visBone
				mov eax, ent
				mov edx, 0x403430
				call edx
				add esp, 4
				mov ok, al
			}
			gentities = was;
			if (ok && partnerTargets < 20)
			{
				++partnerTargets;
				Coop::LogQuiet("aim: entity %d is an aim target for player 2 (player 1 does not see it)",
					static_cast<int>((ent - Coop::Entity(0)) / (Coop::Entity(1) - Coop::Entity(0))));
			}
			return ok;
		}

		// at 0x40373F: ESI = the entity, AL the answer
		void __declspec(naked) TargetValid_Stub()
		{
			__asm
			{
				mov eax, 0x403350
				call eax
				test al, al
				jnz done
				push esi
				call PartnerValid
				add esp, 4
			done:
				retn
			}
		}

		// at 0x4037A6: EAX = the entity, the vis bone on the stack (the caller pops it)
		void __declspec(naked) TargetVisible_Stub()
		{
			__asm
			{
				mov ecx, [esp + 4]
				push eax
				push ecx
				mov eax, [esp + 4]
				mov edx, 0x403430
				call edx
				add esp, 4
				pop ecx
				test al, al
				jnz done
				push dword ptr [esp + 4]
				push ecx
				call PartnerVisible
				add esp, 8
			done:
				retn
			}
		}

		void __cdecl ScreenTargetDistances()
		{
			if (Coop::Players() != 2)
				return;
			auto& aa = Game::aaGlobArray[0];
			for (int i = 0; i < aa.screenTargetCount && i < 64; ++i)
			{
				auto& t = aa.screenTargets[i];
				const float dx = t.aimPos[0] - aa.viewOrigin[0], dy = t.aimPos[1] - aa.viewOrigin[1], dz = t.aimPos[2] - aa.viewOrigin[2];
				t.distSqr = dx * dx + dy * dy + dz * dz;
			}
		}

		void __declspec(naked) UpdateScreenTargets_Stub()
		{
			__asm
			{
				push dword ptr [esp + 12]
				push dword ptr [esp + 12]
				push dword ptr [esp + 12]
				mov edx, 0x4022E0
				call edx
				add esp, 12
				pushad
				call ScreenTargetDistances
				popad
				retn
			}
		}
	}

	void CoopAim::Install()
	{
		Utils::Hook(0x40373F, TargetValid_Stub, HOOK_CALL).install()->quick();       // AimTarget_ProcessEntity: IsTargetValid
		Utils::Hook(0x4037A6, TargetVisible_Stub, HOOK_CALL).install()->quick();     // AimTarget_ProcessEntity: IsTargetVisible
		Utils::Hook(0x42F9D7, UpdateScreenTargets_Stub, HOOK_CALL).install()->quick(); // CG_DrawActiveFrame
	}
}
