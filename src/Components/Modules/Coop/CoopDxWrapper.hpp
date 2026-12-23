#pragma once

namespace Components
{
	// dxwrapper (Elisha Riedlinger and contributors, zlib license, https://github.com/elishacloud/dxwrapper), loaded from
	// cod4coop\dxwrapper\ for the game's Direct3D 9 device: brightness (r_gamma) in a window and in borderless full screen, an
	// exact frame limiter, forced anisotropic filtering, a frame counter and flip-model presentation, set by coop_dxw_* dvars.
	struct CoopDxWrapper
	{
		static void Install();
		// the game's Direct3DCreate9 / Direct3DCreate9Ex: through dxwrapper when coop_dxwrapper is on and its DLL is there, else
		// the system's (IW3SP-MOD's D3D9Ex stub calls these)
		static IDirect3D9* Create9(UINT sdk);
		static HRESULT Create9Ex(UINT sdk, IDirect3D9Ex** out);
		static bool Active();
		// the options the next start would use (dxwrapper on or off, coop_dxw_*) when they are others than this run's, else ""
		static std::string WaitForRestart();
	};
}
