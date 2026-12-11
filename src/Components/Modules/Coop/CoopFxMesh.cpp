#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopFxMesh.hpp"

// 2026-12-11. The effects (sprites, smoke trails, tracers) of one view are put together each frame in one buffer
// (GfxBackEndData::codeMesh, two of them): 24576 indices and 16384 vertices. Once it is full the rest of the effects is left out of
// that frame ("GFX_CODE_MESH_INDEX_LIMIT exceeded"), and the trails come last: rocket and missile smoke flickered or was missing
// in big fights (Blackout, Charlie Don't Surf). The effects system itself holds far more (2048 pieces of 4 vertices and 6 indices,
// 2048 pieces of trails), so the buffer is made to hold all of them.
// And the decals on moving things (the game's "brush models": doors, wrecks, signs): room for 512 surfaces in a view, and once it is
// full a whole model is left out ("Max scene drawsurfs exceed from R_AddBModelSurfacesCamera"): Hunted from the helicopter.

namespace Components
{
	namespace
	{
		constexpr DWORD INDICES = 0x10000;       // 0x6000 in the game
		constexpr DWORD VERTICES = 0x8000;       // 0x4000; an index has 16 bits
		constexpr DWORD VERTEX_SIZE = 0x20;      // GfxPackedVertex
		constexpr DWORD OLD_INDICES = 0x6000;

		constexpr DWORD DECALS = 0x1000; // scene.maxDrawSurfCount[DRAW_SURF_BMODEL_CAMERA_DECAL], 0x200 in the game
		std::uint64_t decals[DECALS];

		// R_Init's call of R_InitScene
		void InitScene()
		{
			Utils::Hook::Call<void()>(0x5D4690)();
			*reinterpret_cast<std::uint64_t**>(0x15B0924) = decals;
			*reinterpret_cast<DWORD*>(0x15B0814) = DECALS;
		}

		// the same log for the surfaces of brush models
		void Surfaces()
		{
			static DWORD most[3] = {}, logged[3] = { 0x1000, 0x180, 0x1000 };
			static int frames = 0;
			constexpr DWORD STAGES[3] = { 2, 5, 11 }; // lit, decal, emissive
			for (int i = 0; i < 3; ++i)
				most[i] = std::max(most[i], reinterpret_cast<const DWORD*>(0x15B0888)[STAGES[i]]); // scene.drawSurfCount
			if (++frames < 600)
				return;
			bool more = false;
			for (int i = 0; i < 3; ++i)
				if (most[i] > logged[i] + logged[i] / 10)
				{
					logged[i] = most[i];
					more = true;
				}
			if (more)
				Coop::Log("picture: up to %lu lit, %lu decal and %lu glowing surfaces of brush models in a view", most[0], most[1], most[2]);
			frames = 0;
			std::fill(std::begin(most), std::end(most), 0);
		}

		// The most the effects filled in one frame, to the log each time it is a new record (from half of the game's own room on).
		void __cdecl Filled(const std::uint8_t* data)
		{
			static DWORD most = 0, logged = OLD_INDICES / 2;
			static DWORD vertices = 0;
			static long trails = 0, pieces = 0;
			static int frames = 0;
			Surfaces();
			const DWORD indices = *reinterpret_cast<const DWORD*>(data + 0xB0000); // codeMesh.indexCount
			if (indices > most)
			{
				most = indices;
				vertices = *reinterpret_cast<const DWORD*>(data + 0xB000C) / VERTEX_SIZE; // codeMesh.vb.used
				const auto* system = reinterpret_cast<const volatile long*>(0xC21580); // FxSystem
				pieces = system[0x194 / 4]; // activeElemCount
				trails = system[0x198 / 4]; // activeTrailElemCount
			}
			if (++frames < 600)
				return;
			if (most > logged + logged / 10)
			{
				Coop::Log("effects: up to %lu indices of %lu and %lu vertices of %lu in a frame (%ld pieces, %ld of trails)", most,
					INDICES, vertices, VERTICES, pieces, trails);
				logged = most;
			}
			frames = 0;
			most = 0;
		}

		// R_ToggleSmpFrame 0x5DB25A, before it empties the buffer of the frame before last: MOV [EAX + 0xB000C], ESI
		void __declspec(naked) Toggle_Stub()
		{
			__asm
			{
				pushad
				push eax
				call Filled
				add esp, 4
				popad
				mov dword ptr [eax + 0xB000C], esi
				retn
			}
		}
	}

	void CoopFxMesh::Install()
	{
		// R_InitRenderBuffers: the index array's VirtualAlloc (reserve, commit), totalIndexCount, vb.total, CreateVertexBuffer's size
		Utils::Hook::Set<DWORD>(0x5DA71E, INDICES * 2);
		Utils::Hook::Set<DWORD>(0x5DA72F, INDICES * 2);
		Utils::Hook::Set<DWORD>(0x5DA751, INDICES);
		Utils::Hook::Set<DWORD>(0x5DA765, VERTICES * VERTEX_SIZE);
		Utils::Hook::Set<DWORD>(0x5DA782, VERTICES * VERTEX_SIZE);
		Utils::Hook::Set<DWORD>(0x5DAAB2, VERTICES * VERTEX_SIZE); // the size in its error message
		// R_TessCodeMeshList: the vertices its two DrawIndexedPrimitive calls may use
		Utils::Hook::Set<DWORD>(0x624662, VERTICES);
		Utils::Hook::Set<DWORD>(0x624739, VERTICES);
		Utils::Hook(0x5D954C, InitScene, HOOK_CALL).install()->quick();
		Utils::Hook(0x5DB25A, Toggle_Stub, HOOK_CALL).install()->quick();
		Utils::Hook::Nop(0x5DB25F, 1);
	}
}
