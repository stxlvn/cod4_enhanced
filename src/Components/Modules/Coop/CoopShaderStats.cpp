// QA measure for MW2 Enhanced's shader cache ([native] shadercache: IW4 makes the same Direct3D shaders again for every copy in a
// level and for the next level; the mod made each once and gave it back): does IW3 do that too? With coop_qa_shaderstats 1 (set
// on the command line or before the first level) the device's CreateVertexShader / CreatePixelShader (vtable 91 / 106, patched in
// d3d9's vtable once the device is there) count the shaders made and those whose bytecode was made before in this process, and
// the counts go into coop.log when they change. Nothing is changed: each call goes on to Direct3D.
#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopShaderStats.hpp"
#include <d3d9.h>
#include <atomic>
#include <mutex>
#include <unordered_set>

namespace Components
{
	namespace
	{
		Game::dvar_s* coop_qa_shaderstats = nullptr;
		using CreateVS_t = HRESULT(__stdcall*)(IDirect3DDevice9*, const DWORD*, IDirect3DVertexShader9**);
		using CreatePS_t = HRESULT(__stdcall*)(IDirect3DDevice9*, const DWORD*, IDirect3DPixelShader9**);
		CreateVS_t origVS = nullptr;
		CreatePS_t origPS = nullptr;
		std::mutex statLock;
		std::unordered_set<std::uint64_t> seenVS;
		std::unordered_set<std::uint64_t> seenPS;
		std::atomic<int> madeVS{ 0 };
		std::atomic<int> dupVS{ 0 };
		std::atomic<int> madePS{ 0 };
		std::atomic<int> dupPS{ 0 };
		std::atomic<std::uint64_t> bytesDup{ 0 };
		std::atomic<std::uint64_t> createTicks{ 0 };   // the time inside Direct3D's Create*Shader (QueryPerformanceCounter ticks)
		std::atomic<std::uint64_t> dupTicks{ 0 };      // of it, for shaders made before

		std::uint64_t Now()
		{
			LARGE_INTEGER t;
			QueryPerformanceCounter(&t);
			return static_cast<std::uint64_t>(t.QuadPart);
		}

		// the bytecode's length: up to the end token 0x0000FFFF, comments (0xFFFE, length in the high word) skipped
		size_t BytecodeDwords(const DWORD* code)
		{
			size_t i = 1; // the version token
			while (i < 65536)
			{
				const DWORD t = code[i];
				if (t == 0x0000FFFF)
					return i + 1;
				if ((t & 0xFFFF) == 0xFFFE)
					i += 1 + ((t >> 16) & 0x7FFF);
				else
					i++;
			}
			return i;
		}

		std::uint64_t Hash(const DWORD* code, size_t dwords)
		{
			std::uint64_t h = 1469598103934665603ull;
			const auto* b = reinterpret_cast<const std::uint8_t*>(code);
			for (size_t i = 0; i < dwords * 4; i++)
				h = (h ^ b[i]) * 1099511628211ull;
			return h ^ (dwords << 1);
		}

		bool Count(const DWORD* code, std::unordered_set<std::uint64_t>& seen, std::atomic<int>& made, std::atomic<int>& dup)
		{
			if (!code)
				return false;
			const size_t n = BytecodeDwords(code);
			const std::uint64_t h = Hash(code, n);
			std::lock_guard<std::mutex> g(statLock);
			made++;
			if (!seen.insert(h).second)
			{
				dup++;
				bytesDup += n * 4;
				return true;
			}
			return false;
		}

		HRESULT __stdcall CreateVS_Hook(IDirect3DDevice9* device, const DWORD* code, IDirect3DVertexShader9** out)
		{
			const bool again = Count(code, seenVS, madeVS, dupVS);
			const std::uint64_t t0 = Now();
			const HRESULT hr = origVS(device, code, out);
			const std::uint64_t dt = Now() - t0;
			createTicks += dt;
			if (again)
				dupTicks += dt;
			return hr;
		}

		HRESULT __stdcall CreatePS_Hook(IDirect3DDevice9* device, const DWORD* code, IDirect3DPixelShader9** out)
		{
			const bool again = Count(code, seenPS, madePS, dupPS);
			const std::uint64_t t0 = Now();
			const HRESULT hr = origPS(device, code, out);
			const std::uint64_t dt = Now() - t0;
			createTicks += dt;
			if (again)
				dupTicks += dt;
			return hr;
		}

		void PatchVtable(IDirect3DDevice9* device)
		{
			void** vtable = *reinterpret_cast<void***>(device);
			DWORD old = 0;
			if (!VirtualProtect(&vtable[91], sizeof(void*) * 17, PAGE_READWRITE, &old))
			{
				Coop::Log("shaders: the device's table could not be written (%lu)", GetLastError());
				return;
			}
			origVS = reinterpret_cast<CreateVS_t>(vtable[91]);
			origPS = reinterpret_cast<CreatePS_t>(vtable[106]);
			vtable[91] = reinterpret_cast<void*>(CreateVS_Hook);
			vtable[106] = reinterpret_cast<void*>(CreatePS_Hook);
			VirtualProtect(&vtable[91], sizeof(void*) * 17, old, &old);
			Coop::Log("shaders: counting the shaders the game makes (QA)");
		}
	}

	void CoopShaderStats::Install()
	{
		Scheduler::Once([]
		{
			coop_qa_shaderstats = Dvars::Register::Dvar_RegisterBool("coop_qa_shaderstats", "QA: count the Direct3D shaders the game makes "
				"and those it made before (coop.log)", false, Game::none);
		}, Scheduler::Pipeline::MAIN);
		Scheduler::Loop([]
		{
			static bool patched = false;
			static int lastVS = -1;
			static int lastPS = -1;
			if (!coop_qa_shaderstats || !coop_qa_shaderstats->current.enabled)
				return;
			if (!patched)
			{
				if (auto* device = Game::GetDevice())
				{
					patched = true;
					PatchVtable(device);
				}
				return;
			}
			if (madeVS != lastVS || madePS != lastPS)
			{
				lastVS = madeVS;
				lastPS = madePS;
				LARGE_INTEGER f;
				QueryPerformanceFrequency(&f);
				Coop::Log("shaders: vertex %d made (%d made before), pixel %d made (%d made before), %llu KB made again; %.1f ms in "
					"Direct3D's Create*Shader, %.1f ms of it for the ones made before", madeVS.load(), dupVS.load(), madePS.load(), dupPS.load(),
					static_cast<unsigned long long>(bytesDup.load() / 1024), createTicks.load() * 1000.0 / f.QuadPart,
					dupTicks.load() * 1000.0 / f.QuadPart);
			}
		}, Scheduler::Pipeline::MAIN, 1000ms);
	}
}
