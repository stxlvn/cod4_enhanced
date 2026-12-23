#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopDxWrapper.hpp"

// dxwrapper for the game's Direct3D 9 (asked 2026-12-10: "внедри проект https://github.com/elishacloud/dxwrapper").
//
// Why: the mod's borderless full screen (CoopDisplay, the default) and a window get a windowed Direct3D device, and a windowed
// device has no hardware gamma ramp: the game's brightness (r_gamma, Options > Graphics) did nothing there, and the picture was the
// one without the ramp, brighter than the game's own full screen at the default r_gamma 0.8 (R_CalcGammaRamp: exponent 1 / r_gamma).
// dxwrapper's WindowModeGammaShader 2 draws the ramp the game sets (R_SetColorMappings -> SetGammaRamp) with a shader at Present.
// dxwrapper also has an exact frame limiter (the game's com_maxfps counts whole milliseconds), forced anisotropic filtering on
// every texture, a frame counter of its own and Direct3D 9Ex flip-model presentation.
//
// How: dxwrapper.dll (the official release's, unchanged; its license is License.txt next to it) is loaded from cod4coop\dxwrapper\
// at the renderer's Direct3DCreate9 (R_PreCreateWindow, before the window and the device; not at the game's first one, which reads
// the video card's name before the config: D3D9Ex.cpp), and its exported Direct3DCreate9 /
// Direct3DCreate9Ex make the game's Direct3D object; dxwrapper wraps it and loads the system's d3d9.dll itself. Its settings file
// cod4coop\dxwrapper\dxwrapper.ini is written from the coop_dxw_* dvars just before (dxwrapper reads it once, when it loads: the
// dvars apply at the next start); a dxwrapper-iw3sp_mod.ini of the player's own in that folder wins (dxwrapper reads that name
// first). Not loaded when coop_dxwrapper is 0, the DLL is missing, a dxwrapper is already in the game (the player's own stub), or
// the game folder has a d3d9.dll of its own (ReShade, DXVK and the like: dxwrapper would go around it to the system's).

namespace Components
{
	namespace
	{
		using Create9_t = IDirect3D9* (WINAPI*)(UINT);
		using Create9Ex_t = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);

		bool tried = false;
		Create9_t create9 = nullptr;
		Create9Ex_t create9Ex = nullptr;

		// A dvar's value by name (a string where the config file's "seta" line came before the mod's registration)
		int Value(const char* name, int def)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(name);
			if (!d)
				return def;
			switch (d->type)
			{
			case Game::dvar_type::boolean: return d->current.enabled ? 1 : 0;
			case Game::dvar_type::integer: return d->current.integer;
			case Game::dvar_type::string: return d->current.string && *d->current.string ? atoi(d->current.string) : def;
			default: return def;
			}
		}

		std::wstring GameDir()
		{
			wchar_t path[MAX_PATH]{};
			GetModuleFileNameW(nullptr, path, MAX_PATH);
			std::wstring p(path);
			const auto slash = p.find_last_of(L"\\/");
			return slash == std::wstring::npos ? L"." : p.substr(0, slash);
		}

		// the game's d3d9.dll comes from the game folder (another wrapper: ReShade, DXVK, a dxwrapper stub)
		bool D3d9InGameFolder(const std::wstring& gameDir)
		{
			HMODULE h = GetModuleHandleW(L"d3d9.dll");
			wchar_t path[MAX_PATH]{};
			if (!h || !GetModuleFileNameW(h, path, MAX_PATH))
				return false;
			std::wstring p(path);
			const auto slash = p.find_last_of(L"\\/");
			return slash != std::wstring::npos && _wcsicmp(p.substr(0, slash).c_str(), gameDir.c_str()) == 0;
		}

		// cod4coop\dxwrapper\dxwrapper.ini from the dvars (written only when it changes)
		void WriteIni(const std::wstring& file, int gamma, int aniso, int fps, int counter, int flip)
		{
			char text[2048];
			_snprintf_s(text, _TRUNCATE,
				";; Written by CoD4 Enhanced at each start from its coop_dxw_* dvars (Options > Enhanced or the console; they apply at\r\n"
				";; the next start). Settings of your own: put them in dxwrapper-iw3sp_mod.ini in this folder, which dxwrapper reads\r\n"
				";; instead of this file. Every setting: https://github.com/elishacloud/dxwrapper/wiki\r\n"
				"[General]\r\nRealDllPath = AUTO\r\nWrapperMode = AUTO\r\n"
				"[Compatibility]\r\nEnableD3d9Wrapper = 1\r\nD3d9to9Ex = %d\r\n"
				"[d3d9]\r\nWindowModeGammaShader = %d\r\nAnisotropicFiltering = %d\r\nLimitPerFrameFPS = %d\r\nShowFPSCounter = %d\r\n"
				"FlipEx = %d\r\n",
				flip ? 1 : 0, gamma ? 2 : 0, aniso, fps, counter ? 1 : 0, flip ? 1 : 0);

			std::string old;
			if (FILE* f = _wfopen(file.c_str(), L"rb"))
			{
				char buf[4096];
				const size_t n = fread(buf, 1, sizeof(buf), f);
				old.assign(buf, n);
				fclose(f);
			}
			if (old == text)
				return;
			if (FILE* f = _wfopen(file.c_str(), L"wb"))
			{
				fwrite(text, 1, strlen(text), f);
				fclose(f);
			}
			else
			{
				Coop::Log("dxwrapper: could not write cod4coop\\dxwrapper\\dxwrapper.ini (error %d): dxwrapper keeps the file there", errno);
			}
		}

		// what the options ask for, "off" or their values; running: as they were when this run made its Direct3D
		std::string running;
		bool refused = false; // (another wrapper is in the game: the options do nothing here)

		std::string Wanted()
		{
			if (!Value("coop_dxwrapper", 1))
				return "off";
			return Utils::String::VA("gamma %d aniso %d fps %d counter %d flip %d", Value("coop_dxw_gamma", 1), Value("coop_dxw_aniso", 0),
				Value("coop_dxw_fpslimit", 0), Value("coop_dxw_fpscounter", 0), Value("coop_dxw_flip", 0));
		}

		void Load()
		{
			if (tried)
				return;
			tried = true;
			running = Wanted();

			if (!Value("coop_dxwrapper", 1))
			{
				Coop::Log("dxwrapper: off (coop_dxwrapper 0): the system's Direct3D 9");
				return;
			}
			if (GetModuleHandleW(L"dxwrapper.dll"))
			{
				Coop::Log("dxwrapper: one is already in the game (the player's own): the mod's is not loaded");
				refused = true;
				return;
			}
			const std::wstring gameDir = GameDir();
			if (D3d9InGameFolder(gameDir))
			{
				Coop::Log("dxwrapper: the game folder has a d3d9.dll of its own (ReShade, DXVK or the like): dxwrapper is not loaded");
				refused = true;
				return;
			}
			const std::wstring dir = gameDir + L"\\cod4coop\\dxwrapper\\";
			const std::wstring dll = dir + L"dxwrapper.dll";
			if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES)
			{
				Coop::Log("dxwrapper: cod4coop\\dxwrapper\\dxwrapper.dll is not there: the system's Direct3D 9");
				refused = true;
				return;
			}

			int aniso = Value("coop_dxw_aniso", 0);
			aniso = aniso <= 0 ? 0 : aniso >= 16 ? 16 : aniso >= 8 ? 8 : aniso >= 4 ? 4 : 2;
			int fps = Value("coop_dxw_fpslimit", 0);
			fps = fps < 0 ? 0 : fps > 1000 ? 1000 : fps;
			const int gamma = Value("coop_dxw_gamma", 1);
			const int counter = Value("coop_dxw_fpscounter", 0);
			const int flip = Value("coop_dxw_flip", 0);
			WriteIni(dir + L"dxwrapper.ini", gamma, aniso, fps, counter, flip);

			HMODULE h = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
			if (!h)
			{
				Coop::Log("dxwrapper: cod4coop\\dxwrapper\\dxwrapper.dll did not load (error %lu): the system's Direct3D 9", GetLastError());
				return;
			}
			create9 = reinterpret_cast<Create9_t>(GetProcAddress(h, "Direct3DCreate9"));
			create9Ex = reinterpret_cast<Create9Ex_t>(GetProcAddress(h, "Direct3DCreate9Ex"));
			const bool own = GetFileAttributesW((dir + L"dxwrapper-iw3sp_mod.ini").c_str()) != INVALID_FILE_ATTRIBUTES;
			Coop::Log("dxwrapper: loaded%s; brightness shader %d, anisotropy %d, frame limit %d, frame counter %d, flip model %d%s", create9 ? "" : " (no Direct3DCreate9 export!)",
				gamma ? 1 : 0, aniso, fps, counter ? 1 : 0, flip ? 1 : 0, own ? "; the player's own dxwrapper-iw3sp_mod.ini is used instead" : "");
		}
	}

	namespace
	{
		// QA: the game's gamma ramp calls on the device (IDirect3DDevice9::SetGammaRamp, vtable slot 21): the game sends its r_gamma
		// ramp only when the device has D3DCAPS2_FULLSCREENGAMMA (R_SetColorMappings: vidConfig.deviceSupportsGamma) and
		// r_ignoreHwGamma is 0, at the end of a frame after r_gamma changed (QA dlm2: one ramp per change, 0.6 -> red[128] 20777)
		using SetGammaRamp_t = void(__stdcall*)(IDirect3DDevice9*, UINT, DWORD, const D3DGAMMARAMP*);
		SetGammaRamp_t origSetGammaRamp = nullptr;
		int gammaCalls = 0;
		unsigned short gammaMid = 0; // the last ramp's red value at 128

		void __stdcall SetGammaRamp_Hook(IDirect3DDevice9* device, UINT swapChain, DWORD flags, const D3DGAMMARAMP* ramp)
		{
			gammaCalls++;
			if (ramp)
				gammaMid = ramp->red[128];
			origSetGammaRamp(device, swapChain, flags, ramp);
		}

		void PatchGamma()
		{
			auto* device = Game::GetDevice();
			if (!device)
				return;
			void** vtable = *reinterpret_cast<void***>(device);
			if (vtable[21] == reinterpret_cast<void*>(SetGammaRamp_Hook))
				return;
			DWORD old = 0;
			if (!VirtualProtect(&vtable[21], sizeof(void*), PAGE_READWRITE, &old))
				return;
			origSetGammaRamp = reinterpret_cast<SetGammaRamp_t>(vtable[21]);
			vtable[21] = reinterpret_cast<void*>(SetGammaRamp_Hook);
			VirtualProtect(&vtable[21], sizeof(void*), old, &old);
		}
	}

	IDirect3D9* CoopDxWrapper::Create9(UINT sdk)
	{
		Load();
		if (create9)
		{
			if (IDirect3D9* d3d = create9(sdk))
				return d3d;
			Coop::Log("dxwrapper: its Direct3DCreate9 failed: the system's");
		}
		return Direct3DCreate9(sdk);
	}

	HRESULT CoopDxWrapper::Create9Ex(UINT sdk, IDirect3D9Ex** out)
	{
		Load();
		if (create9Ex)
		{
			const HRESULT hr = create9Ex(sdk, out);
			if (SUCCEEDED(hr))
				return hr;
			Coop::Log("dxwrapper: its Direct3DCreate9Ex failed (0x%08lX): the system's", static_cast<unsigned long>(hr));
		}
		return Direct3DCreate9Ex(sdk, out);
	}

	bool CoopDxWrapper::Active()
	{
		return create9 != nullptr;
	}

	std::string CoopDxWrapper::WaitForRestart()
	{
		const std::string wanted = Wanted();
		return tried && !refused && wanted != running ? wanted : "";
	}

	void CoopDxWrapper::Install()
	{
		Events::OnDvarInit([]
		{
			Dvars::Register::Dvar_RegisterBool("coop_dxwrapper", "dxwrapper (cod4coop\\dxwrapper) for the game's Direct3D 9: brightness in a "
				"window and borderless, the coop_dxw_* options (next start)", true, Game::saved);
			Dvars::Register::Dvar_RegisterBool("coop_dxw_gamma", "Brightness (r_gamma) in a window and in borderless full screen, drawn by "
				"dxwrapper's shader (next start)", true, Game::saved);
			Dvars::Register::Dvar_RegisterInt("coop_dxw_aniso", "Anisotropic filtering forced on every texture by dxwrapper: 0 the game's "
				"own, 2, 4, 8, 16 (next start)", 0, 0, 16, Game::saved);
			Dvars::Register::Dvar_RegisterInt("coop_dxw_fpslimit", "Frame rate limit by dxwrapper, exact frame pacing (0 off; the game's "
				"com_maxfps still limits too; next start)", 0, 0, 1000, Game::saved);
			Dvars::Register::Dvar_RegisterBool("coop_dxw_fpscounter", "dxwrapper's frame rate counter in the corner (next start)", false,
				Game::saved);
			Dvars::Register::Dvar_RegisterBool("coop_dxw_flip", "Flip-model presentation through Direct3D 9Ex (dxwrapper's D3d9to9Ex and "
				"FlipEx; experimental; next start)", false, Game::saved);
		});

		Command::Add("coop_dxwrapper_status", []
		{
			Coop::Log("dxwrapper: %s; gamma ramps sent since the device was found %d (red at 128: %u)", create9 ? "active (the game's Direct3D 9 goes through it)" : "not active",
				gammaCalls, gammaMid);
		});

		Scheduler::Loop([]
		{
			PatchGamma();
		}, Scheduler::Pipeline::MAIN);
	}
}
