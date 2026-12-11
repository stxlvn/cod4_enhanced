#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopModelLight.hpp"

// 2026-12-10. Each static model the game draws holds one block (4x4x4 texels) of the model lighting volume texture; a block is
// taken away from its model only after 4 frames unused (R_AllocStaticModelLighting 0x615AC0). The engine sizes it for one
// view: 4096 blocks (256 x 256 x 4 texels), 1024 of them for moving models. Two players who look different ways in a level full of
// grass need more: "Too many visible static models - not drawing static model", and part of the grass and props is missing
// (One Shot, One Kill's fairground: in most frames). Here the texture gets 512 rows: 8192 blocks, 6144 of them for static models.
//
// The moving models' blocks run out as well: a model that moves takes a new block each frame and keeps the old ones for three, so
// 1024 blocks are 340 models (soldiers, their weapons, helicopters, the player's own gun) in both views together. Those that ask
// last are not drawn ("model light cache alloc failed - not drawing model"): enemies and weapons vanished for moments in crowded
// places (Charlie Don't Surf, Crew Expendable). 2048 here, as MW2 Enhanced has for its split screen ([native] lightcache).

namespace Components
{
	namespace
	{
		constexpr int BLOCKS = 8192;
		constexpr int MOVING_BLOCKS = 2048;
		constexpr int STATIC_BLOCKS = BLOCKS - MOVING_BLOCKS;
		constexpr int NEW_PER_FRAME = 2000; // the back end takes 4096 new blocks a frame (modelLightingPatchList), 2048 may be moving models'
		// a level's first frame, with nothing lit yet: as many as the game's own 3072 (the Bog's start from the air needs 2433: with
		// 2000 the rest was not drawn for that frame); the moving models have the game's own 1024 left
		constexpr int NEW_FIRST_FRAME = 3072;
		constexpr std::uintptr_t ENTRY_LIMIT = 0x1DA8300, ASSIGNED = 0x1DA8304, FREEABLE = 0x1DA8308; // smodelLightGlob.local

		// smodelLightGlob's three arrays of 4096, made longer
		std::uint16_t freeableHandles[BLOCKS];
		std::uint16_t smodelIndex[BLOCKS];
		std::uint32_t usedFrameCount[BLOCKS];
		bool applied = false;
		int warm = 0; // frames since the renderer's start, up to 4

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
			// R_InitModelLightingGlobals: 1024 moving models' blocks for each view (gfxCfg.maxClientViews, 1 in single player)
			Utils::Hook::Set<BYTE>(0x616281, 0xB8); // mov eax, imm32
			Utils::Hook::Set<DWORD>(0x616282, MOVING_BLOCKS / 1024);
			// and at least this many static blocks (2048 before): 13 bits of blocks, 512 rows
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
			warm = 0;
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
					Coop::Log("models: light for %d static models at once, %d blocks for moving ones", STATIC_BLOCKS, MOVING_BLOCKS);
				}
				else
					Coop::Log("models: light for 3072 static models at once (volume textures up to %lu)", extent);
			}
			reinterpret_cast<void(__cdecl*)()>(0x616280)();
		}

		// how close the moving models came to their last block (modelLightGlob), to the log when it is near
		void Watch()
		{
			static int frames = 0, failed = 0;
			if (warm < 4) // the ring of the last frames' blocks starts empty (after a vid_restart it points at freed memory)
			{
				++warm;
				return;
			}
			static unsigned fewest = ~0u;
			const auto* const* bits = reinterpret_cast<const unsigned* const*>(0x1DA84C8); // the two frames' before and this one's
			const unsigned words = *reinterpret_cast<const unsigned*>(0x1DA84D8);
			if (!bits[0] || !bits[1] || !bits[2])
				return;
			unsigned unused = 0;
			for (unsigned w = 0; w < words; ++w)
				unused += std::popcount(bits[0][w] & bits[1][w] & bits[2][w]);
			fewest = std::min(fewest, unused);
			if (*reinterpret_cast<const int*>(0x1DA84B4)) // allocModelFail
				++failed;
			if (++frames < 600)
				return;
			if (failed || fewest < words * 8) // a quarter
				Coop::Log("models: light for moving models: fewest blocks free %u of %u, ran out in %d of %d frames", fewest, words * 32, failed, frames);
			frames = failed = 0;
			fewest = ~0u;
		}

		// R_ToggleModelLightingFrame 0x615E40, at each frame's start
		void __cdecl ToggleFrame_Hk()
		{
			Watch();
			reinterpret_cast<void(__cdecl*)()>(0x615E40)();
			if (!applied)
				return;
			const unsigned assigned = *reinterpret_cast<const unsigned*>(ASSIGNED);
			const unsigned room = assigned ? NEW_PER_FRAME : NEW_FIRST_FRAME;
			const unsigned grow = std::min<unsigned>(room, STATIC_BLOCKS - std::min<unsigned>(assigned, STATIC_BLOCKS));
			*reinterpret_cast<unsigned*>(ENTRY_LIMIT) = assigned + grow;
			auto& freeable = *reinterpret_cast<unsigned*>(FREEABLE);
			freeable = std::min<unsigned>(freeable, room - grow);
		}
	}

	void CoopModelLight::Install()
	{
		Utils::Hook(0x5DA2C6, InitGlobals_Hk, HOOK_CALL).install()->quick();
		Utils::Hook(0x5DB1C9, ToggleFrame_Hk, HOOK_CALL).install()->quick();
	}
}
