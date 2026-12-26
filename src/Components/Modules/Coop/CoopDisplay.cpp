#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopDisplay.hpp"
#include "CoopSplit.hpp"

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
//
// Films in their own shape (MW2 Enhanced's bink_fit_movie_viewport). The game's films are 16:9. Its one function for a film over the
// whole screen (R_Cinematic_DrawLetterbox_OptionalCinematic 0x5D7A70: the start films, a level's loading film and first film, the
// films a script plays, a menu's film) makes the film as wide as the screen and leaves bars above and below on a narrower one; on a
// wider one it stretched the film sideways (1.31 times at 21:9, twice at 32:9). FilmQuad is that function with bars at the sides too.
// In a split screen's half it drew the film for the whole screen, so each half had its upper part only: there it takes the half's size.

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

		// The intro films at start (MW2 Enhanced's enhopts "skip the intro at start", on by default). Com_Init (0x534AC0) plays
		// "cinematic IW_logo" and sets nextmap to "cinematic atvi; set nextmap cinematic cod_intro" while com_introPlayed (the dvar
		// at 0xF8DFFC, saved in the profile's config, which runs before) is 0, and then sets it to 1: the game plays them once, at a
		// profile's first start. coop_skipintro 1 (the Enhanced row; also when the profile has no config yet) skips that block,
		// 0x535142..0x5351C4, every time; 0: the game's own rule. The value is read as the config's seta left it: the dvar may not be
		// registered yet.
		bool SkipIntro()
		{
			const auto* d = Dvars::Functions::Dvar_FindVar("coop_skipintro");
			bool skip = true;
			if (d && d->type == Game::dvar_type::boolean)
				skip = d->current.enabled;
			else if (d && d->type == Game::dvar_type::string && d->current.string && *d->current.string)
				skip = std::atoi(d->current.string) != 0;
			const auto* played = Dvars::Functions::Dvar_FindVar("com_introPlayed");
			if (played && !played->current.enabled)
				Coop::Log("display: the intro films %s (coop_skipintro %d, com_introPlayed 0)", skip ? "are skipped" : "play", skip ? 1 : 0);
			return skip;
		}

		__declspec(naked) void IntroCheck_Stub()
		{
			__asm
			{
				pushad
				call SkipIntro
				mov[esp + 0x1C], eax // (popad gives it back in EAX)
				popad
				test al, al
				jnz skip
				mov ecx, dword ptr ds : [0xF8DFFC]
				cmp byte ptr[ecx + 0xC], 0
				jnz skip
				push 0x53514E
				retn
			skip:
				push 0x5351C4
				retn
			}
		}

		constexpr float SHAPE = 16.0f / 9.0f;

		// how many times as wide as high the screen's pixels are (vidConfig.aspectRatioDisplayPixel; 1 before it is set)
		float PixelRatio()
		{
			const float pixel = *reinterpret_cast<const float*>(0x1621DCC);
			return pixel > 0.1f && pixel < 10.0f ? pixel : 1.0f;
		}

		// The place of a 16:9 film on a screen of width x height
		struct Rect
		{
			float x, y, w, h;
		};

		Rect FilmRect(float width, float height, float pixel)
		{
			Rect r{ 0.0f, 0.0f, width, height };
			const float filmHeight = width * pixel / SHAPE, filmWidth = height * SHAPE / pixel;
			if (filmHeight < height)
				r.h = filmHeight;
			else if (filmWidth < width - 1.0f) // (1366x768 is 16:9 but for half a pixel)
				r.w = std::floor(filmWidth + 0.5f);
			r.x = std::floor((width - r.w) * 0.5f);
			r.y = (height - r.h) * 0.5f;
			return r;
		}

		// replaces 0x5D7A70 (cdecl). drawFilm false: only the bars, fading out after the film (CG_DrawActiveFrame's 0x410C20)
		void __cdecl FilmQuad(bool drawFilm, float barAlpha)
		{
			auto width = static_cast<float>(*reinterpret_cast<const int*>(0x1621DB4)); // vidConfig.displayWidth, displayHeight
			auto height = static_cast<float>(*reinterpret_cast<const int*>(0x1621DB8));
			CoopSplit::HalfSize(width, height); // (a half's 2D is drawn from the half's own corner)
			auto* const white = *reinterpret_cast<Game::Material**>(0x1623E34); // rgp.whiteMaterial
			auto* const film = *reinterpret_cast<Game::Material**>(0x1623EB0);  // rgp.cinematicMaterial
			Rect r = FilmRect(width, height, PixelRatio());
			// A menu's film item (UI_CINEMATIC, the main menu's background) is painted with no film too: then it stays as the game has
			// it, over the whole width, or the moving fog at the sides of the main menu would go
			if (drawFilm && r.w < width && !Game::cinematicGlob->currentCinematicName[0] && !Game::cinematicGlob->targetCinematicName[0])
			{
				r.x = 0.0f;
				r.w = width;
			}
			float bar[4] = { 0.0f, 0.0f, 0.0f, barAlpha };
			float full[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			const auto fill = [&](float x, float y, float w, float h)
			{
				if (w > 0.0f && h > 0.0f)
					Game::R_AddCmdDrawStretchPic(white, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, bar);
			};
			fill(0.0f, 0.0f, width, r.y);
			fill(0.0f, r.y + r.h, width, height - r.y - r.h);
			fill(0.0f, r.y, r.x, r.h);
			fill(r.x + r.w, r.y, width - r.x - r.w, r.h);
			if (drawFilm)
				Game::R_AddCmdDrawStretchPic(film, r.x, r.y, r.w, r.h, 0.0f, 0.0f, 1.0f, 1.0f, full);
			static float told = 0.0f;
			if (drawFilm && r.w < width && told != r.w)
			{
				told = r.w;
				Coop::Log("display: films are drawn %.0f x %.0f at %.0f,%.0f of %.0f x %.0f (16:9, black at the sides)", r.w, r.h, r.x, r.y,
					width, height);
			}
		}
	}

	float CoopDisplay::WiderThan16x9(float width, float height)
	{
		if (width < 1.0f || height < 1.0f)
			return 1.0f;
		const float f = width * PixelRatio() / height / SHAPE;
		return f > 1.01f ? f : 1.0f; // (1366x768)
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
			Dvars::Register::Dvar_RegisterBool("coop_safearea_auto", "On a screen wider than 16:9 the menus and the HUD keep to a strip "
				"as wide as on 16:9 (the safe area's share lowered by 16:9 / the screen's ratio)", true, Game::saved);
			Dvars::Register::Dvar_RegisterBool("coop_skipintro", "Skip the intro films at start (the Infinity Ward and Activision logos, "
				"the game's intro); 0: the game plays them at a profile's first start (at the next start)", true, Game::saved);
		});

		Utils::Hook(0x535142, IntroCheck_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x5D7A70, FilmQuad, HOOK_JUMP).install()->quick(); // (its four callers push the two arguments and take them back)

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
