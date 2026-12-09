#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopDisplay.hpp"

// The game's window (from MW2 Enhanced: src/d3dcap.c's borderless device and window_fit).
//
// Full screen without a lost device (coop_borderless 1, saved, the default). In exclusive full screen the Direct3D 9 device is
// lost when the window loses the focus (Alt+Tab): the game stops drawing until it is back and then rebuilds its world, materials
// and images (R_RecoverLostDevice: seconds in which this PC runs no frame, so the other PC of a session waits too). The game's
// full screen window is already a popup of the mode's size (R_CreateWindow); where that size is the monitor's own, the device is
// asked for as a windowed one (R_SetD3DPresentParameters 0x5D81A0: Windowed 1, no refresh rate), so nothing can be lost; the
// picture is the same. The window is put at the monitor's corner (the game makes it at vid_xpos / vid_ypos, its place in windowed
// mode) and is not topmost (WS_EX_TOPMOST: a borderless window is not minimized when it loses the focus, and a topmost one would
// stay over the window Alt+Tab brings). A full screen mode smaller than the monitor stays exclusive (a windowed device cannot
// change the display's mode). The hardware gamma ramp (r_gamma) belongs to exclusive full screen: borderless, the picture is as
// bright as in a window.
//
// A window that fits (coop_window_fit 1, saved, the default). In windowed mode the window's client area is r_mode's size, and the
// default mode is the monitor's own: with its title bar and frame the window went past the monitor and under the taskbar. Where
// the window does not fit in the work area of its monitor, the client area is made the largest of the same shape that does (even
// sizes) and the window is moved inside the work area (R_SetWndParms 0x5D97D0, whose sizes the device and its resets take).
// A size that fits is left alone, and a window without a frame (r_noborder) too.

namespace Components
{
	namespace
	{
		Game::dvar_s* coop_borderless = nullptr;
		Game::dvar_s* coop_window_fit = nullptr;
		bool borderless = false; // R_SetWndParms decided it for this window (its device and the device's resets)

		bool DvarOn(const Game::dvar_s* d)
		{
			return !d || d->current.enabled; // (on before the dvars exist)
		}

		bool QaAnyMode()
		{
			const auto* d = Dvars::Functions::Dvar_FindVar("coop_qa_borderless_any");
			return d && d->current.enabled && GetEnvironmentVariableA("COD4COOP_QA", nullptr, 0);
		}

		// GfxWindowParms: hwnd 0, hz 4, fullscreen 8, x 0xC, y 0x10, sceneWidth 0x14, sceneHeight 0x18, displayWidth 0x1C,
		// displayHeight 0x20, aaSamples 0x24
		void __cdecl AfterWndParms(std::uint8_t* p)
		{
			const bool fullscreen = p[8] != 0;
			int& x = *reinterpret_cast<int*>(p + 0xC);
			int& y = *reinterpret_cast<int*>(p + 0x10);
			int& w = *reinterpret_cast<int*>(p + 0x1C);
			int& h = *reinterpret_cast<int*>(p + 0x20);
			borderless = false;
			MONITORINFO mi{};
			mi.cbSize = sizeof(mi);
			const HMONITOR mon = MonitorFromPoint(POINT{ x, y }, MONITOR_DEFAULTTOPRIMARY);
			if (!mon || !GetMonitorInfoA(mon, &mi) || w <= 0 || h <= 0)
				return;
			const int monW = mi.rcMonitor.right - mi.rcMonitor.left, monH = mi.rcMonitor.bottom - mi.rcMonitor.top;
			if (fullscreen)
			{
				if (!DvarOn(coop_borderless))
					return;
				if ((w != monW || h != monH) && !QaAnyMode())
				{
					Coop::Log("display: full screen %dx%d is not the monitor's %dx%d: exclusive full screen (the device can be lost on Alt+Tab)", w, h, monW, monH);
					return;
				}
				borderless = true;
				x = mi.rcMonitor.left;
				y = mi.rcMonitor.top;
				Coop::Log("display: full screen %dx%d as a borderless window at the monitor's corner %d,%d%s", w, h, x, y,
					w != monW || h != monH ? " (QA: coop_qa_borderless_any, not the monitor's size)" : "");
				return;
			}
			const auto* noborder = Dvars::Functions::Dvar_FindVar("r_noborder");
			if (!DvarOn(coop_window_fit) || (noborder && noborder->current.enabled))
				return;
			RECT frame{ 0, 0, 0, 0 };
			AdjustWindowRectEx(&frame, WS_VISIBLE | WS_CAPTION | WS_SYSMENU, FALSE, 0);
			const int frameW = frame.right - frame.left, frameH = frame.bottom - frame.top;
			const RECT& work = mi.rcWork;
			const int roomW = work.right - work.left - frameW, roomH = work.bottom - work.top - frameH;
			if (roomW <= 0 || roomH <= 0)
				return;
			if (w > roomW || h > roomH)
			{
				const int oldW = w, oldH = h;
				int nw = roomW, nh = static_cast<int>(static_cast<long long>(roomW) * oldH / oldW);
				if (nh > roomH)
				{
					nh = roomH;
					nw = static_cast<int>(static_cast<long long>(roomH) * oldW / oldH);
				}
				nw &= ~1;
				nh &= ~1;
				if (nw < 320 || nh < 240)
					return;
				w = nw;
				h = nh;
				*reinterpret_cast<int*>(p + 0x14) = nw; // (the scene's size follows the display's, as R_SetWndParms set it)
				*reinterpret_cast<int*>(p + 0x18) = nh;
				Coop::Log("display: a %dx%d window does not fit in the work area %ldx%ld with its frame: %dx%d", oldW, oldH,
					work.right - work.left, work.bottom - work.top, nw, nh);
			}
			// (the window's outer corner inside the work area)
			const int outerW = w + frameW, outerH = h + frameH;
			const int nx = std::clamp(x, static_cast<int>(work.left), static_cast<int>(work.right) - outerW);
			const int ny = std::clamp(y, static_cast<int>(work.top), static_cast<int>(work.bottom) - outerH);
			if (nx != x || ny != y)
			{
				Coop::Log("display: the window at %d,%d moved to %d,%d (inside the work area)", x, y, nx, ny);
				x = nx;
				y = ny;
			}
		}

		// replaces the call at 0x5D99A6: R_SetWndParms(wndParms in ESI), then ours
		__declspec(naked) void SetWndParms_Stub()
		{
			__asm
			{
				mov eax, 0x5D97D0
				call eax
				pushad
				push esi
				call AfterWndParms
				add esp, 4
				popad
				ret
			}
		}

		// D3DPRESENT_PARAMETERS (32-bit): hDeviceWindow 0x1C, Windowed 0x20, FullScreen_RefreshRateInHz 0x30
		void __cdecl AfterPresentParams(std::uint8_t* pp)
		{
			BOOL& windowed = *reinterpret_cast<BOOL*>(pp + 0x20);
			if (windowed || !borderless)
				return;
			windowed = TRUE;
			*reinterpret_cast<UINT*>(pp + 0x30) = 0;
			const HWND wnd = *reinterpret_cast<HWND*>(pp + 0x1C);
			static bool told = false;
			if (!told)
			{
				told = true;
				Coop::Log("display: the full screen device is made a windowed one (%ux%u): Alt+Tab loses nothing",
					*reinterpret_cast<UINT*>(pp), *reinterpret_cast<UINT*>(pp + 4));
			}
			if (wnd && (GetWindowLongA(wnd, GWL_EXSTYLE) & WS_EX_TOPMOST))
			{
				SetWindowPos(wnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
				Coop::Log("display: the full screen window is no longer topmost (Alt+Tab can put another window over it)");
			}
		}

		// replaces the calls at 0x5D9463 (R_CreateDevice) and 0x5D9F43 (R_ResetDevice): R_SetD3DPresentParameters(d3dpp in ESI,
		// wndParms in EAX), then ours
		__declspec(naked) void SetPresentParams_Stub()
		{
			__asm
			{
				push ecx
				mov ecx, 0x5D81A0
				call ecx
				pop ecx
				pushad
				push esi
				call AfterPresentParams
				add esp, 4
				popad
				ret
			}
		}
	}

	void CoopDisplay::Install()
	{
		Events::OnDvarInit([]
		{
			coop_borderless = Dvars::Register::Dvar_RegisterBool("coop_borderless", "Full screen as a borderless window of the monitor's size "
				"(Alt+Tab loses no graphics device; at the next vid_restart)", true, Game::saved);
			coop_window_fit = Dvars::Register::Dvar_RegisterBool("coop_window_fit", "A window that does not fit in the screen's work area is made "
				"smaller (the same shape; at the next vid_restart)", true, Game::saved);
			Dvars::Register::Dvar_RegisterBool("coop_qa_borderless_any", "QA: a full screen of any size made borderless", false, Game::none);
		});

		Utils::Hook(0x5D99A6, SetWndParms_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x5D9463, SetPresentParams_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x5D9F43, SetPresentParams_Stub, HOOK_CALL).install()->quick();

		// QA: coop_qa_window minimize|restore (the game's window, as Alt+Tab or the taskbar would)
		Command::Add("coop_qa_window", [](Command::Params* params)
		{
			HWND h = Window::GetWindow();
			const std::string what = params->size() > 1 ? params->get(1) : "";
			if (!h || (what != "minimize" && what != "restore"))
				return;
			ShowWindow(h, what == "minimize" ? SW_MINIMIZE : SW_RESTORE);
			RECT r{};
			GetWindowRect(h, &r);
			Coop::Log("display: QA: the window %s (%ld,%ld %ldx%ld, exstyle %lx)", what == "minimize" ? "minimized" : "restored", r.left, r.top,
				r.right - r.left, r.bottom - r.top, static_cast<unsigned long>(GetWindowLongA(h, GWL_EXSTYLE)));
		});
	}
}
