#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopFlash.hpp"
#include "CoopNet.hpp"
#include "CoopSplit.hpp"

// The other player's muzzle flash. The engine plays a weapon's world flash (and its spent cases) on the entity that fired
// (CG_FireWeapon 0x434590: WeaponFlash 0x433690, CG_EjectWeaponBrass 0x4344C0), at its model's tag_flash; a player's entity has no
// model in the single-player game, so the other player's shots had none. They go to his body (the script's model with his weapon
// in its hand, maps/_coop.gsc) instead.
//
// Split screen: one effects system for both halves (MW2 Enhanced's fx_owner_bone, weaponfov.c: each player's first-person flash
// placed with his own view), so the other half drew it as well, at the place of the first-person gun and over everything nearer.
// Each effect of one player's is drawn in his half only: his first-person weapon's in his own, the one at his body in the other
// player's. Player 1's cgame starts the world's effects; it has no body of player 1 (left out of his own snapshot), so the flash at
// his body is placed from player 2's client state (handle BODY_HANDLE, CoopSplit.cpp WeaponBone_Stub).
namespace Components
{
	namespace
	{
		constexpr std::uintptr_t FX_SYSTEM = 0xC21580;
		constexpr std::uintptr_t CG_ENTITIES = 0x72B6E8; // centity_t, 0x180 each: +0x16C in this frame's snapshot
		constexpr std::size_t CENTITY = 0x180;
		constexpr std::uintptr_t CLIENT_OBJECTS = 0xFC2C30; // a client entity's DObj: an index into the DObjs, 0 none
		constexpr std::uintptr_t DOBJS = 0xF8F918;          // 0x64 each
		constexpr std::size_t EFFECTS = 1024, EFFECT = 0x80; // FxEffect: +0 its definition, +0x18 handle (12 bits), +0x20 start

		Game::dvar_s* coop_partner_flash = nullptr;

		// which player's half an effect is in (the two that the handle does not tell)
		struct Tag
		{
			const void* def;
			int start;
			int view;
		};
		Tag tags[EFFECTS]{};
		int startingView = -1; // the effect being started is drawn in this player's half only (-1: not one player's)
		bool starting = false;

		int flashes[2] = {}, hiddenDraws[2] = {}, brass = 0; // QA

		bool On()
		{
			return !coop_partner_flash || coop_partner_flash->current.enabled;
		}

		// A flash at the camera fills the view with one white sprite: a shot whose barrel is this near to the one who sees it has none.
		constexpr float NEAREST = 40.0f;

		bool AtCamera(const void* dobj, const void* pose, unsigned int tag, const float* eye)
		{
			float at[3]{};
			float* place = at;
			int found = 0;
			__asm // CG_DObjGetWorldTagPos 0x416B80 (the DObj in EDI, the tag in ECX; pose, origin)
			{
				push edi
				mov edi, dobj
				mov ecx, tag
				push place
				push pose
				mov eax, 0x416B80
				call eax
				add esp, 8
				mov found, eax
				pop edi
			}
			if (!found)
				return false;
			const float d[3] = { at[0] - eye[0], at[1] - eye[1], at[2] - eye[2] };
			return d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < NEAREST * NEAREST;
		}

		const void* ClientObject(int entity)
		{
			const int object = reinterpret_cast<const short*>(CLIENT_OBJECTS)[entity];
			return object ? reinterpret_cast<const void*>(DOBJS + object * 0x64) : nullptr;
		}

		constexpr std::uintptr_t VIEW_ORIGIN = 0x720078 + 0x18; // cg.refdef.vieworg

		void __cdecl TagEffect(const std::uint8_t* effect)
		{
			if (!effect || startingView < 0)
				return;
			const auto* pool = *reinterpret_cast<const std::uint8_t* const*>(FX_SYSTEM + 0x170);
			const auto index = static_cast<std::size_t>(effect - pool) / EFFECT;
			if (index < EFFECTS)
				tags[index] = { *reinterpret_cast<const void* const*>(effect), *reinterpret_cast<const int*>(effect + 0x20), startingView };
		}

		// is this effect left out of the half being drawn?
		bool __cdecl Hidden(const std::uint8_t* effect)
		{
			if (!CoopSplit::Drawing())
				return false;
			int view = -1;
			const auto* pool = *reinterpret_cast<const std::uint8_t* const*>(FX_SYSTEM + 0x170);
			const auto index = static_cast<std::size_t>(effect - pool) / EFFECT;
			if (index < EFFECTS && tags[index].def && tags[index].def == *reinterpret_cast<const void* const*>(effect)
				&& tags[index].start == *reinterpret_cast<const int*>(effect + 0x20))
				view = tags[index].view;
			else
			{
				const int handle = *reinterpret_cast<const int*>(effect + 0x18) & 0xFFF;
				if (handle >= 0x880 && handle < 0x900)
					view = 0; // on player 1's first-person weapon
				else if (handle >= 0x900 && handle <= CoopFlash::BODY_HANDLE)
					view = 1; // on player 2's, or at player 1's body
			}
			if (view < 0 || view == CoopSplit::Context())
				return false;
			hiddenDraws[CoopSplit::Context() & 1]++;
			return true;
		}

		void __declspec(naked) DrawSprites_Stub()
		{
			// FxGenerateVerts' loop over the effects (0x46A22C): the effect in ESI
			__asm
			{
				pushad
				push esi
				call Hidden
				add esp, 4
				test al, al
				popad
				jnz skip
				mov eax, [esp + 0x8C4]
				push 0x46A233
				retn
			skip:
				push 0x46A283
				retn
			}
		}

		void __declspec(naked) DrawModels_Stub()
		{
			// the loop over the effects' lights and models (0x46A0FF): the effect in EAX
			__asm
			{
				mov [esp + 0xC], eax
				mov [esp + 0xAC], ecx
				pushad
				push eax
				call Hidden
				add esp, 4
				test al, al
				popad
				jnz skip
				push 0x46A10A
				retn
			skip:
				push 0x46A122
				retn
			}
		}

		void __declspec(naked) SpawnBolted_Stub()
		{
			// CG_PlayBoltedEffect's FX_SpawnBoltedEffect 0x471F50 (the bone in EAX, the local client in EDX; definition, time, handle)
			__asm
			{
				push dword ptr [esp + 12]
				push dword ptr [esp + 12]
				push dword ptr [esp + 12]
				mov ecx, 0x471F50
				call ecx
				add esp, 12
				push eax
				push eax
				call TagEffect
				add esp, 4
				pop eax
				retn
			}
		}

		void __cdecl ViewFlashStarts()
		{
			starting = true;
			startingView = CoopSplit::Drawing() ? CoopSplit::Context() : -1;
		}

		void __cdecl Started()
		{
			starting = false;
			startingView = -1;
		}

		void __declspec(naked) ViewFlash_Stub()
		{
			// the first-person flash (0x433B9B): CG_PlayBoltedEffect 0x418690, the client in EAX, the bone in EDX, the handle in EDI
			__asm
			{
				pushad
				call ViewFlashStarts
				popad
				push dword ptr [esp + 4]
				mov ecx, 0x418690
				call ecx
				add esp, 4
				pushad
				call Started
				popad
				retn
			}
		}

		// The entity a shot's world effect is put on: the body of the player who fired, -1 for none.
		int __cdecl ShooterEntity(const std::uint8_t* state)
		{
			const int number = *reinterpret_cast<const std::uint16_t*>(state + 0x76);
			if (state[0] != 1 || number > 1) // ET_PLAYER
				return number;
			if (!On())
				return -1;
			const int body = CoopFlash::BodyOf(number);
			if (body < 0 || !reinterpret_cast<const std::uint8_t*>(CG_ENTITIES + body * CENTITY)[0x16C])
				return -1;
			return body;
		}

		int __cdecl FlashEntity(const std::uint8_t* state, unsigned int tag)
		{
			const int entity = ShooterEntity(state);
			if (state[0] == 1 && entity >= 0)
			{
				const void* dobj = ClientObject(entity);
				if (!dobj || AtCamera(dobj, reinterpret_cast<const void*>(CG_ENTITIES + entity * CENTITY), tag & 0xFFFF, reinterpret_cast<const float*>(VIEW_ORIGIN)))
					return -1;
				flashes[state[0x76] & 1]++;
				starting = true;
				startingView = CoopSplit::Drawing() ? CoopSplit::Context() : -1;
			}
			return entity;
		}

		void __declspec(naked) WorldFlash_Stub()
		{
			// CG_FireWeapon's WeaponFlash 0x433690 (the weapon in EAX, the tag in EDX, the entity in EDI; client, on a turret), not for
			// this PC's own player's shots; the entity's state in EBP
			__asm
			{
				push edi
				push eax
				push edx
				push edx
				push ebp
				call FlashEntity
				add esp, 8
				mov edi, eax
				pop edx
				pop eax
				test edi, edi
				js none
				push dword ptr [esp + 12]
				push dword ptr [esp + 12]
				mov ecx, 0x433690
				call ecx
				add esp, 8
				call Started
			none:
				pop edi
				retn
			}
		}

		int __cdecl BrassEntity(const std::uint8_t* state, int entity)
		{
			if (state[0] != 1 || entity > 1)
				return entity; // (0x880 + weapon: this PC's own player's)
			if (CoopSplit::Drawing())
				return -1; // his own half's cases are in the world for both
			const int body = ShooterEntity(state);
			if (body >= 0)
				brass++;
			return body;
		}

		void __declspec(naked) Brass_Stub()
		{
			// CG_EjectWeaponBrass' CG_PlayBoltedEffect (0x43457B): the client in EAX, the bone in EDX, the entity in EDI; the definition.
			// The entity's state was in EAX when it was called: ESI holds the weapon by now, so it is found by the entity's number.
			__asm
			{
				push edi
				push eax
				push edx
				imul eax, edi, 0x180
				add eax, 0x72B7B0 // CG_ENTITIES + 0xC8, its state
				cmp edi, 1
				ja other
				push edi
				push eax
				call BrassEntity
				add esp, 8
				mov edi, eax
			other:
				pop edx
				pop eax
				test edi, edi
				js none
				push dword ptr [esp + 8]
				mov ecx, 0x418690
				call ecx
				add esp, 4
			none:
				pop edi
				retn
			}
		}

		// Player 1's shot (CG_FireWeapon's branch for the own player): in the split screen his flash for player 2's half, at his body.
		void __cdecl OwnShot(unsigned int weapon, unsigned int tag)
		{
			if (CoopSplit::Context() != 0 || !CoopSplit::Drawing() || !On() || weapon >= 128)
				return;
			const int body = CoopFlash::BodyOf(0);
			const auto* his = reinterpret_cast<const std::uint8_t*>(CoopSplit::Player2Address(CG_ENTITIES));
			if (body < 0 || !his || !his[body * CENTITY + 0x16C])
				return;
			const void* dobj = ClientObject(body);
			const auto* weaponDef = reinterpret_cast<const std::uint8_t* const*>(0x14227A8)[weapon];
			if (!dobj || !weaponDef)
				return;
			const void* flash = *reinterpret_cast<const void* const*>(weaponDef + 0x150); // worldFlashEffect
			const auto* eye = reinterpret_cast<const float*>(CoopSplit::Player2Address(VIEW_ORIGIN));
			if (!flash || (eye && AtCamera(dobj, his + body * CENTITY, tag, eye)))
				return;
			std::uint8_t bone = 0xFE;
			int found = 0;
			__asm // DObjGetBoneIndex 0x59A090 (the DObj in ECX; tag, the index)
			{
				lea eax, bone
				push eax
				push tag
				mov ecx, dobj
				mov eax, 0x59A090
				call eax
				add esp, 8
				mov found, eax
			}
			if (!found)
				return;
			const int now = *reinterpret_cast<const int*>(0x714B9C); // cg.time
			const int index = bone;
			const int handle = CoopFlash::BODY_HANDLE;
			std::uint8_t* effect = nullptr;
			starting = true;
			startingView = 1;
			__asm
			{
				push handle
				push now
				push flash
				mov eax, index
				xor edx, edx
				mov ecx, 0x471F50
				call ecx
				add esp, 12
				mov effect, eax
			}
			if (effect)
			{
				TagEffect(effect);
				flashes[0]++;
				// as CG_PlayBoltedEffect lets go of it
				if (*reinterpret_cast<std::uint16_t*>(effect + 4) == 1)
					Utils::Hook::Call<void(std::uintptr_t, void*)>(0x471600)(FX_SYSTEM, effect);
				InterlockedDecrement(reinterpret_cast<volatile LONG*>(effect + 4));
			}
			Started();
		}

		void __declspec(naked) OwnShot_Stub()
		{
			// CG_FireWeapon's call 0x434615 for the own player (EAX: his first-person model; EBX: the weapon; the tag at [ESP+34h])
			__asm
			{
				pushad
				movzx eax, word ptr [esp + 0x20 + 4 + 0x34]
				push eax
				push ebx
				call OwnShot
				add esp, 8
				popad
				push 0x433970
				retn
			}
		}
	}

	bool CoopFlash::Starting()
	{
		return starting;
	}

	int CoopFlash::BodyOf(int player)
	{
		const auto* d = Dvars::Functions::Dvar_FindVar(player ? "coop_body1" : "coop_body0");
		if (!d || d->type != Game::dvar_type::string || !d->current.string)
			return -1;
		const int n = std::atoi(d->current.string);
		return n > 1 && n < 0x87E ? n : -1;
	}

	void CoopFlash::Install()
	{
		const std::uint8_t sprites[] = { 0x8B, 0x84, 0x24, 0xC4, 0x08, 0x00, 0x00 };
		const std::uint8_t models[] = { 0x89, 0x44, 0x24, 0x0C, 0x89, 0x8C, 0x24, 0xAC, 0x00, 0x00, 0x00 };
		const auto calls = [](std::uintptr_t at, std::uintptr_t to)
		{
			return *reinterpret_cast<const std::uint8_t*>(at) == 0xE8 && at + 5 + *reinterpret_cast<const std::int32_t*>(at + 1) == to;
		};
		if (std::memcmp(reinterpret_cast<const void*>(0x46A22C), sprites, sizeof(sprites)) != 0
			|| std::memcmp(reinterpret_cast<const void*>(0x46A0FF), models, sizeof(models)) != 0 || !calls(0x4186E2, 0x471F50)
			|| !calls(0x433B9B, 0x418690) || !calls(0x43467D, 0x433690) || !calls(0x43457B, 0x418690) || !calls(0x434615, 0x433970))
		{
			Coop::Log("muzzle flash: the exe differs from the known one: the other player's shots have no flash");
			return;
		}
		Utils::Hook(0x46A22C, DrawSprites_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x46A0FF, DrawModels_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x4186E2, SpawnBolted_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x433B9B, ViewFlash_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x43467D, WorldFlash_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x43457B, Brass_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x434615, OwnShot_Stub, HOOK_CALL).install()->quick();

		Scheduler::Once([]
		{
			coop_partner_flash = Dvars::Register::Dvar_RegisterBool("coop_partner_flash", "The other player's muzzle flash and spent cases", true,
				Game::none);
			Command::Add("coop_qa_flash", [](Command::Params*)
			{
				Coop::Log("muzzle flash: player 1's %d, player 2's %d, cases %d; effects left out of a half: player 1's %d, player 2's %d",
					flashes[0], flashes[1], brass, hiddenDraws[0], hiddenDraws[1]);
			});
		}, Scheduler::Pipeline::MAIN);
	}
}
