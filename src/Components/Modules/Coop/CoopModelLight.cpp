#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopModelLight.hpp"

// 2026-12-10. Each static model the game draws holds one block (4x4x4 texels) of the model lighting volume texture; a block is
// taken away from its model only after 4 frames unused (R_AllocStaticModelLighting 0x615AC0). The engine sizes it for one
// view: 4096 blocks (256 x 256 x 4 texels), 1024 of them for moving models. Two players who look different ways in a level full of
// grass need more: "Too many visible static models - not drawing static model", and part of the grass and props is missing
// (One Shot, One Kill's fairground: in most frames). Here the texture gets 512 rows: 8192 blocks, 7168 of them for static models.

namespace Components
{
	namespace
	{
		constexpr int BLOCKS = 8192;
		constexpr int STATIC_BLOCKS = BLOCKS - 1024;
		constexpr int NEW_PER_FRAME = 3000; // the back end takes 4096 new blocks a frame (modelLightingPatchList), 1024 may be moving models'
		constexpr std::uintptr_t ENTRY_LIMIT = 0x1DA8300, ASSIGNED = 0x1DA8304, FREEABLE = 0x1DA8308; // smodelLightGlob.local

		// smodelLightGlob's three arrays of 4096, made longer
		std::uint16_t freeableHandles[BLOCKS];
		std::uint16_t smodelIndex[BLOCKS];
		std::uint32_t usedFrameCount[BLOCKS];
		bool applied = false;

		void Apply()
		{
			const auto point = [](std::initializer_list<DWORD> places, const void* array)
			{
				for (const DWORD place : places)
					Utils::Hook::Set<DWORD>(place, reinterpret_cast<DWORD>(array));
			};
			point({ 0x615B2C, 0x615EDF }, freeableHandles);
			point({ 0x615B43, 0x615B7B, 0x6164D4 }, smodelIndex);
			point({ 0x615AE4, 0x615B39, 0x615B9D, 0x615EC9 }, usedFrameCount);
			// R_InitModelLightingGlobals: at least this many static blocks (2048 before): 13 bits of blocks, 512 rows
			Utils::Hook::Set<DWORD>(0x6162BA, STATIC_BLOCKS - 0x400);
			Utils::Hook::Set<DWORD>(0x6162D2, STATIC_BLOCKS - 0x400);
			// the static model cache's packed coordinates (0x602D70): a byte of 256ths, y = (row * 4 + 2) / 512
			Utils::Hook::Set<BYTE>(0x602DA8, 5);
			Utils::Hook::Set<BYTE>(0x602DAB, 0xFE);
			Utils::Hook::Set<DWORD>(0x602D98, 512);
			Utils::Hook::Nop(0x602DBB, 2);
			applied = true;
		}

		// the largest volume texture of the graphics card (the game has no device yet when the renderer sizes the texture)
		DWORD VolumeExtent()
		{
			IDirect3D9* const d3d = Direct3DCreate9(D3D_SDK_VERSION);
			if (!d3d)
				return 0;
			D3DCAPS9 caps{};
			const bool known = SUCCEEDED(d3d->GetDeviceCaps(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps));
			d3d->Release();
			return known ? caps.MaxVolumeExtent : 0;
		}

		// R_InitModelLightingGlobals 0x616280, at each start of the renderer
		void __cdecl InitGlobals_Hk()
		{
			static bool asked = false;
			if (!asked)
			{
				asked = true;
				char off[4];
				const auto extent = VolumeExtent();
				if (GetEnvironmentVariableA("COD4COOP_OLDLIGHT", off, sizeof(off)))
					Coop::Log("models: the game's own room for static models' light (COD4COOP_OLDLIGHT)");
				else if (extent >= 512)
				{
					Apply();
					Coop::Log("models: light for %d static models at once", STATIC_BLOCKS);
				}
				else
					Coop::Log("models: light for 3072 static models at once (volume textures up to %lu)", extent);
			}
			reinterpret_cast<void(__cdecl*)()>(0x616280)();
		}

		// R_ToggleModelLightingFrame 0x615E40, at each frame's start
		void __cdecl ToggleFrame_Hk()
		{
			reinterpret_cast<void(__cdecl*)()>(0x615E40)();
			if (!applied)
				return;
			const unsigned assigned = *reinterpret_cast<const unsigned*>(ASSIGNED);
			const unsigned grow = std::min<unsigned>(NEW_PER_FRAME, STATIC_BLOCKS - std::min<unsigned>(assigned, STATIC_BLOCKS));
			*reinterpret_cast<unsigned*>(ENTRY_LIMIT) = assigned + grow;
			auto& freeable = *reinterpret_cast<unsigned*>(FREEABLE);
			freeable = std::min<unsigned>(freeable, NEW_PER_FRAME - grow);
		}
	}

	void CoopModelLight::Install()
	{
		Utils::Hook(0x5DA2C6, InitGlobals_Hk, HOOK_CALL).install()->quick();
		Utils::Hook(0x5DB1C9, ToggleFrame_Hk, HOOK_CALL).install()->quick();
	}
}
