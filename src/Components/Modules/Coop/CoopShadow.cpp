#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopShadow.hpp"

// See CoopShadow.hpp.
//
// The sun's shadow map is one target of two squares, one under the other: the near part of the view and the far one. The game makes
// it 1024 x 2048 at the renderer's start. Its layout (R_SetupSunShadowMaps, KisakCOD r_sunshadow.cpp) is worked out in parts of 1024
// and goes to the shaders as parts of the whole, so it holds for a map of any size and is left alone: the same ground, with more
// texels on it. What counts in texels, and so grows with the map:
//   0x615770  the map's creation (R_InitShadowmapRenderTarget, eax = the side), before the clear squares below
//   0x5DA5D1  fld 1024.0f, 0x5DA5F7 fadd 1024.0: the two squares that clear it for spot lights (R_InitSpotShadowMeshes)
//   0x6392EB  mov ecx, 400h, 0x639310 shl edi, 0Ah: the square's viewport (R_DrawSunShadowMap)
//   0x639190  the scissor rectangle of the part in use (its callback)
//   0x614D8B  shl eax, 0Ah, 0x614D9E mov eax, 400h: with no sun in sight the first two spot lights use the sun's map, a square each
//             (sm_qualitySpotShadow; in MW2 those were dark rectangles on the floor while that place still said 1024)
// The picture only: nothing of the simulation reads it, each PC has its own setting.

namespace Components
{
	namespace
	{
		Game::dvar_s* coop_sunshadow = nullptr;
		unsigned int side = 0;  // the running game's, 0 = not made yet
		DWORD shift = 0;        // 1024 << shift = side
		float sideF = 1024.0f;
		double sideD = 1024.0;
		int chosen = 0;         // coop_sunshadow at the start
		int drawn = 0;          // QA: scissor rectangles scaled

		// once: a Reset makes the map again, and the clear squares with it
		unsigned int __cdecl Side()
		{
			if (side)
				return side;
			coop_sunshadow = Dvars::Register::Dvar_RegisterInt("coop_sunshadow", "The sun's shadow map: 0 = 1024 (the game's), 1 = 2048, "
				"2 = 4096 texels a side (from the next start; only on this PC)", 0, 0, 2, Game::saved);
			chosen = coop_sunshadow->current.integer;
			shift = static_cast<DWORD>(chosen);
			D3DCAPS9 caps{};
			auto* device = *reinterpret_cast<IDirect3DDevice9**>(0x1623F88);
			if (shift && (!device || FAILED(device->GetDeviceCaps(&caps))))
				shift = 0;
			while (shift && (caps.MaxTextureHeight < (2048u << shift) || caps.MaxTextureWidth < (1024u << shift)))
				shift--;
			side = 1024u << shift;
			if (shift)
			{
				sideF = static_cast<float>(side);
				sideD = static_cast<double>(side);
				Utils::Hook::Set<const float*>(0x5DA5D3, &sideF);
				Utils::Hook::Set<const double*>(0x5DA5F9, &sideD);
				Utils::Hook::Set<DWORD>(0x6392EC, side);
				Utils::Hook::Set<BYTE>(0x639312, static_cast<BYTE>(10 + shift));
				Utils::Hook::Set<BYTE>(0x614D8D, static_cast<BYTE>(10 + shift));
				Utils::Hook::Set<DWORD>(0x614D9F, side);
			}
			Coop::Log("shadow: the sun's shadow map is %u x %u (coop_sunshadow %d)", side, side * 2, chosen);
			return side;
		}

		// in place of "call R_InitShadowmapRenderTarget" with eax = 1024: the same call with the chosen side
		__declspec(naked) void CreateStub()
		{
			__asm
			{
				pushad
				call Side
				popad
				mov eax, side
				push 0x6153F0
				retn
			}
		}

		// in place of "mov eax, [ecx+12Ch]" (SetScissorRect) with the RECT at esp+10h: x, y + square * 1024 and their ends, in texels of
		// the map as it is
		__declspec(naked) void ScissorStub()
		{
			__asm
			{
				push ecx
				mov ecx, shift
				shl dword ptr [esp + 0x18], cl
				shl dword ptr [esp + 0x1C], cl
				shl dword ptr [esp + 0x20], cl
				shl dword ptr [esp + 0x24], cl
				inc drawn
				pop ecx
				mov eax, dword ptr [ecx + 0x12C]
				retn
			}
		}
	}

	std::string CoopShadow::WaitForRestart()
	{
		return side && coop_sunshadow->current.integer != chosen ? std::format(" sunshadow {}", coop_sunshadow->current.integer) : "";
	}

	void CoopShadow::Install()
	{
		Utils::Hook(0x615770, CreateStub, HOOK_CALL).install()->quick();
		Utils::Hook(0x639190, ScissorStub, HOOK_CALL).install()->quick();
		Utils::Hook::Nop(0x639195, 1);
		// QA: the map's side and the squares drawn since the last question
		Command::Add("coop_qa_shadow", [](Command::Params*)
		{
			Coop::Log("shadow: side %u, %d squares drawn", side, drawn);
			drawn = 0;
		});
	}
}
