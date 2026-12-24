#include "STDInc.hpp"
#include "CoopInput.hpp"
#include "CoopSplit.hpp"
#include "CoopConsole.hpp"
#include <bitset>
#include <deque>

// Several keyboards and mice on one PC: the split screen's player 2 on his own keyboard and mouse (MW2 Enhanced's split screen
// has one keyboard and mouse, for either player; here a second one plays too).
//
// Windows turns every keyboard's keys into the same WM_KEYDOWN / WM_KEYUP / WM_CHAR, and every mouse into one cursor and one
// set of button messages, so the game plays every device as player 1 (KisakCOD win_wndproc.cpp: MapKey -> Sys_QueEvent for the
// keys, IN_MouseEvent for the buttons from any mouse message's MK_ bits; win_input.cpp IN_MouseMove and IW3SP-MOD's RawMouse
// for the movement). Raw input (RegisterRawInputDevices, WM_INPUT) names the device of each event (RAWINPUTHEADER.hDevice).
// While a split screen level runs with player 2 on a keyboard (and mouse) and no menu, console or chat line has the keys:
// - the merged key messages are dropped; each raw key of player 1's keyboards goes to the game's window procedure as its
//   WM_KEYDOWN / WM_KEYUP (the game's own MapKey 0x596790 and binds then), each of player 2's to his state, from which
//   CoopSplit builds his usercmd through the same binds;
// - with player 2's mouse: the merged mouse messages (WM_MOUSEMOVE carries the buttons too) are dropped, player 1's buttons
//   and wheel are sent from his mice's raw input; RawMouse leaves player 2's mouse out of player 1's view, CoopSplit turns
//   player 2 by it.
// So in a level the game hears only raw input, and which of a key's WM_INPUT and WM_KEYDOWN comes first does not matter.
// With a menu, the console or the chat line open the merged messages pass as before (every keyboard types, every mouse
// points); player 2's state still follows his raw keys, so nothing of his sticks, and a key the game holds from a menu is let
// go there when he lets it go. Player 2's Escape opens the pause menu, as his pad's Start does. If raw keys stop coming
// (another program took the keyboard's raw input) the merged messages pass again.
// Player 1 on a gamepad: every keyboard and mouse is player 2's (CoopInput::All()).
// QA: coop_qa_raw feeds made-up devices through the same code (the test PC has one keyboard and one mouse, in the user's use).

namespace Components
{
	namespace
	{
		const HANDLE ALL = reinterpret_cast<HANDLE>(static_cast<intptr_t>(-1));
		constexpr ULONGLONG STALE_MS = 3000;

		bool wanted = false;      // the split screen lobby opened: raw input stays registered (again after a new window)
		bool registered = false;
		HANDLE p2Keyboard = nullptr, p2Mouse = nullptr;
		bool synthetic = false;   // a message this module sends passes its own filter
		ULONGLONG lastRawKey = 0, lastRawMouse = 0;
		bool p1Key[256] = {};     // player 1's keys held (the game's key numbers)
		std::map<HANDLE, std::bitset<256>> keyboards; // each keyboard's virtual keys down (presses without the repeats)
		std::map<HANDLE, unsigned> mice;               // each mouse's buttons down (bit i: button i + 1)
		std::deque<CoopInput::Press> presses;
		struct
		{
			bool down[256];
			std::vector<int> pressed, released;
			int dx, dy;
		} p2{};
		int dropLogs = 0, keyLogs = 0, staleLogs = 0;

		bool IsPlayer2Keyboard(HANDLE d)
		{
			return p2Keyboard && (p2Keyboard == ALL || d == p2Keyboard);
		}

		bool IsPlayer2Mouse(HANDLE d)
		{
			return p2Mouse && (p2Mouse == ALL || d == p2Mouse);
		}

		bool InSplitLevel()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			return running && running->current.enabled && CoopSplit::Active() && CoopSplit::TwoViews();
		}

		// no menu, console or chat line has the keys (the co-op chat line takes its keys before this module: Window.cpp)
		bool Free()
		{
			return Game::clientUIActive->keyCatchers == 0 && !CoopConsole::Open();
		}

		bool RouteKeys()
		{
			return p2Keyboard && registered && InSplitLevel() && Free();
		}

		bool RouteMouse()
		{
			return p2Mouse && registered && InSplitLevel() && Free();
		}

		// the game's MapKey (0x596790; usercall: EAX lParam, ESI wParam, the key number in AL; KisakCOD win_wndproc.cpp)
		int MapKey(LPARAM lp, unsigned vk)
		{
			int result = 0;
			__asm
			{
				push esi
				mov eax, lp
				mov esi, vk
				mov edx, 0x596790
				call edx
				movzx eax, al
				mov result, eax
				pop esi
			}
			return result;
		}

		void Send(UINT msg, WPARAM w, LPARAM l)
		{
			const HWND h = Window::GetWindow();
			if (!h)
				return;
			synthetic = true;
			SendMessageA(h, msg, w, l);
			synthetic = false;
		}

		unsigned Player1Buttons()
		{
			unsigned b = 0;
			for (const auto& [device, state] : mice)
				if (!IsPlayer2Mouse(device))
					b |= state;
			return b;
		}

		// player 1's mouse buttons to the game (its handler reads the MK_ bits of any button message: IN_MouseEvent)
		void SendButtons()
		{
			const unsigned b = Player1Buttons();
			WPARAM mk = 0;
			if (b & 1) mk |= MK_LBUTTON;
			if (b & 2) mk |= MK_RBUTTON;
			if (b & 4) mk |= MK_MBUTTON;
			if (b & 8) mk |= MK_XBUTTON1;
			if (b & 16) mk |= MK_XBUTTON2;
			Send(WM_LBUTTONDOWN, mk, 0);
		}

		void Player2Key(int key, bool down)
		{
			if (key <= 0 || key > 255)
				return;
			// (a press while a menu, the console or a chat line has the keys is that menu's: not a command once it closes)
			if (down && !p2.down[key] && p2.pressed.size() < 32 && Free())
				p2.pressed.push_back(key);
			if (!down && p2.down[key] && p2.released.size() < 32)
				p2.released.push_back(key);
			p2.down[key] = down;
			if (down && keyLogs < 24)
			{
				++keyLogs;
				const char* bind = Game::playerKeys[0].keys[key].binding;
				Coop::Log("input: player 2's key %d down (bound to \"%s\")", key, bind ? bind : "");
			}
		}

		void LobbyPress(HANDLE device, bool keyboard, int code, bool down)
		{
			if (wanted && presses.size() < 64)
				presses.push_back({ device, keyboard, code, down });
		}

		void Keyboard(HANDLE device, unsigned make, unsigned flags, unsigned vk)
		{
			if (vk == 0 || vk >= 255) // (255: the extra code of Pause and the like)
				return;
			lastRawKey = GetTickCount64();
			const bool down = !(flags & RI_KEY_BREAK);
			auto& state = keyboards[device];
			const bool was = state[vk];
			state[vk] = down;
			if (was != down)
				LobbyPress(device, true, static_cast<int>(vk), down);
			LPARAM lp = 1 | (static_cast<LPARAM>(make & 0xFF) << 16) | ((flags & RI_KEY_E0) ? (1 << 24) : 0);
			if (!down)
				lp |= 0xC0000000;
			else if (was)
				lp |= 0x40000000;
			const int key = MapKey(lp, vk);
			if (key <= 0 || key > 255)
				return;
			if (IsPlayer2Keyboard(device))
			{
				Player2Key(key, down);
				if (RouteKeys())
				{
					if (key == Game::K_ESCAPE && down && !was)
					{
						// his Escape: the pause menu, as his pad's Start (CL_KeyEvent 0x443D60, as CoopSplit's PadKey)
						Coop::Log("input: player 2's Escape: the pause menu");
						const unsigned t = GetTickCount();
						Utils::Hook::Call<void(int, int, int, unsigned)>(0x443D60)(0, Game::K_ESCAPE, 1, t);
						Utils::Hook::Call<void(int, int, int, unsigned)>(0x443D60)(0, Game::K_ESCAPE, 0, t);
					}
					else if (!down && Game::playerKeys[0].keys[key].down && !p1Key[key])
						Send(WM_KEYUP, vk, lp); // held in the game since a menu: let go there too
				}
				return;
			}
			p1Key[key] = down;
			if (RouteKeys())
				Send(down ? WM_KEYDOWN : WM_KEYUP, vk, lp);
		}

		ULONGLONG absoluteAt = 0;   // when a mouse that gives places last moved (AbsoluteMove)
		bool cursorPutBack = false; // the cursor was put into the middle since: its next place is no movement

		void Mouse(HANDLE device, USHORT flags, USHORT buttonFlags, USHORT buttonData, LONG x, LONG y, bool sink)
		{
			const bool player2 = IsPlayer2Mouse(device);
			if (player2 && !sink)
			{
				int dx = x, dy = y;
				if (flags & MOUSE_MOVE_ABSOLUTE)
					CoopInput::AbsoluteMove(device, flags, x, y, dx, dy);
				p2.dx += dx;
				p2.dy += dy;
			}
			if (sink) // (the game is not in front: these buttons are another window's)
				return;
			lastRawMouse = GetTickCount64();
			static constexpr USHORT downs[5] = { RI_MOUSE_BUTTON_1_DOWN, RI_MOUSE_BUTTON_2_DOWN, RI_MOUSE_BUTTON_3_DOWN,
				RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN };
			static constexpr USHORT ups[5] = { RI_MOUSE_BUTTON_1_UP, RI_MOUSE_BUTTON_2_UP, RI_MOUSE_BUTTON_3_UP, RI_MOUSE_BUTTON_4_UP,
				RI_MOUSE_BUTTON_5_UP };
			unsigned& state = mice[device];
			const unsigned before = state;
			for (int i = 0; i < 5; i++)
			{
				if (buttonFlags & downs[i])
					state |= 1u << i;
				if (buttonFlags & ups[i])
					state &= ~(1u << i);
			}
			const int wheel = (buttonFlags & RI_MOUSE_WHEEL) ? static_cast<short>(buttonData) : 0;
			for (int i = 0; i < 5; i++)
				if ((before ^ state) & (1u << i))
					LobbyPress(device, false, i + 1, (state >> i) & 1);
			if (player2)
			{
				for (int i = 0; i < 5; i++)
					if ((before ^ state) & (1u << i))
						Player2Key(Game::K_MOUSE1 + i, (state >> i) & 1);
				if (wheel)
				{
					const int key = wheel > 0 ? Game::K_MWHEELUP : Game::K_MWHEELDOWN;
					Player2Key(key, true);
					Player2Key(key, false);
				}
				if (RouteMouse() && (before & ~state))
					SendButtons(); // a button the game holds from a menu: let go there too
				return;
			}
			if (!RouteMouse())
				return;
			if (state != before)
				SendButtons();
			if (wheel)
				Send(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(static_cast<short>(wheel))), 0);
		}

		void Raw(WPARAM w, LPARAM l)
		{
			alignas(8) BYTE buffer[sizeof(RAWINPUT) + 16];
			UINT size = sizeof(buffer);
			if (GetRawInputData(reinterpret_cast<HRAWINPUT>(l), RID_INPUT, buffer, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
				return;
			const auto* raw = reinterpret_cast<const RAWINPUT*>(buffer);
			const bool sink = GET_RAWINPUT_CODE_WPARAM(w) == RIM_INPUTSINK;
			if (raw->header.dwType == RIM_TYPEKEYBOARD)
			{
				if (!sink)
					Keyboard(raw->header.hDevice, raw->data.keyboard.MakeCode, raw->data.keyboard.Flags, raw->data.keyboard.VKey);
			}
			else if (raw->header.dwType == RIM_TYPEMOUSE)
			{
				const auto& m = raw->data.mouse;
				Mouse(raw->header.hDevice, m.usFlags, m.usButtonFlags, m.usButtonData, m.lLastX, m.lLastY, sink);
			}
		}

		// the game lost the keyboard (another window in front): everything of player 2's is let go
		void LetGo()
		{
			for (int k = 1; k < 256; k++)
				if (p2.down[k])
					Player2Key(k, false);
			keyboards.clear();
			mice.clear();
			std::memset(p1Key, 0, sizeof(p1Key));
		}

		bool Stale(ULONGLONG last)
		{
			if (GetTickCount64() - last <= STALE_MS)
				return false;
			if (staleLogs++ < 4)
				Coop::Log("input: no raw input for %llu ms: the merged messages pass (another program has the raw input?)",
					GetTickCount64() - last);
			return true;
		}

		void LogDevices()
		{
			UINT count = 0;
			if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || !count)
				return;
			std::vector<RAWINPUTDEVICELIST> list(count);
			if (GetRawInputDeviceList(list.data(), &count, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1))
				return;
			int kb = 0, ms = 0;
			for (UINT i = 0; i < count; i++)
			{
				kb += list[i].dwType == RIM_TYPEKEYBOARD;
				ms += list[i].dwType == RIM_TYPEMOUSE;
			}
			// (Windows also lists virtual devices: remote desktop, some drivers' own; the count is not the number of real ones)
			Coop::Log("input: raw input on: Windows lists %d keyboard(s) and %d mouse device(s)", kb, ms);
		}
	}

	HANDLE CoopInput::All()
	{
		return ALL;
	}

	bool CoopInput::Register()
	{
		wanted = true;
		const HWND h = Window::GetWindow();
		if (!h)
			return false;
		RAWINPUTDEVICE rid[2] = {};
		rid[0].usUsagePage = 0x01; // HID_USAGE_PAGE_GENERIC
		rid[0].usUsage = 0x06;     // HID_USAGE_GENERIC_KEYBOARD: while the game is in front (no RIDEV_INPUTSINK: never another
		rid[0].dwFlags = 0;        // window's typing)
		rid[0].hwndTarget = h;
		rid[1].usUsagePage = 0x01;
		rid[1].usUsage = 0x02;     // HID_USAGE_GENERIC_MOUSE, as RawMouse registers it
		rid[1].dwFlags = RIDEV_INPUTSINK;
		rid[1].hwndTarget = h;
		const bool was = registered;
		registered = RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE)) != FALSE;
		if (!registered)
			Coop::Log("input: RegisterRawInputDevices failed (%lu): player 2 cannot have his own keyboard", GetLastError());
		else if (!was)
			LogDevices();
		return registered;
	}

	bool CoopInput::Registered()
	{
		return registered;
	}

	void CoopInput::SetPlayer2(HANDLE keyboard, HANDLE mouse)
	{
		if (keyboard != p2Keyboard || mouse != p2Mouse)
			Coop::Log("input: player 2's keyboard %s, mouse %s", keyboard == ALL ? "every one" : keyboard ? "his own" : "none",
				mouse == ALL ? "every one" : mouse ? "his own" : "none");
		LetGo();
		p2Keyboard = keyboard;
		p2Mouse = mouse;
		p2.pressed.clear();
		p2.released.clear();
		p2.dx = p2.dy = 0;
		dropLogs = keyLogs = 0;
	}

	bool CoopInput::Player2Kbm()
	{
		return p2Keyboard != nullptr;
	}

	bool CoopInput::Player2Mouse(HANDLE device)
	{
		return IsPlayer2Mouse(device);
	}

	// Windows' RAWMOUSE page: the coordinates go from 0 to 65535 over the primary screen, or over the whole desktop with
	// MOUSE_VIRTUAL_DESKTOP. IW3SP-MOD took them for a movement in pixels, so the view leapt; player 2's were left out. A leap of more
	// than a sixth of the screen between two events is no movement: a pen set down elsewhere, or the cursor put back into the middle
	// (as SDL does it for a relative mouse over Remote Desktop).
	void CoopInput::AbsoluteMove(HANDLE device, USHORT flags, LONG x, LONG y, int& dx, int& dy)
	{
		struct Place { int x, y; };
		static std::map<HANDLE, Place> last;
		static bool told = false;
		const bool all = (flags & MOUSE_VIRTUAL_DESKTOP) != 0;
		const int w = GetSystemMetrics(all ? SM_CXVIRTUALSCREEN : SM_CXSCREEN), h = GetSystemMetrics(all ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);
		const Place now = { MulDiv(x, w, 65535), MulDiv(y, h, 65535) };
		const auto was = last.find(device);
		dx = was == last.end() ? 0 : now.x - was->second.x;
		dy = was == last.end() ? 0 : now.y - was->second.y;
		last[device] = now;
		if (cursorPutBack || std::abs(dx) > h / 6 || std::abs(dy) > h / 6)
			dx = dy = 0;
		cursorPutBack = false;
		absoluteAt = GetTickCount64();
		if (!told)
		{
			told = true;
			Coop::Log("input: a mouse that gives places, not movement (Remote Desktop, a virtual machine or a tablet)");
		}
	}

	bool CoopInput::MayRecenter(int x, int y)
	{
		if (!absoluteAt || GetTickCount64() - absoluteAt > 2000)
			return true;
		RECT r{};
		if (!GetClientRect(Window::GetWindow(), &r))
			return true;
		const int marginX = r.right / 8, marginY = r.bottom / 8;
		cursorPutBack = x < marginX || y < marginY || x >= r.right - marginX || y >= r.bottom - marginY;
		return cursorPutBack;
	}

	bool CoopInput::Player2HasAllMice()
	{
		return p2Mouse == ALL;
	}

	bool CoopInput::TakePress(Press& out)
	{
		if (presses.empty())
			return false;
		out = presses.front();
		presses.pop_front();
		return true;
	}

	void CoopInput::ClearPresses()
	{
		presses.clear();
	}

	void CoopInput::TakePlayer2(Player2Input& out)
	{
		std::memcpy(out.down, p2.down, sizeof(out.down));
		out.pressedCount = static_cast<int>(std::min<std::size_t>(p2.pressed.size(), 32));
		std::copy_n(p2.pressed.begin(), out.pressedCount, out.pressed);
		out.releasedCount = static_cast<int>(std::min<std::size_t>(p2.released.size(), 32));
		std::copy_n(p2.released.begin(), out.releasedCount, out.released);
		out.dx = p2.dx;
		out.dy = p2.dy;
		p2.pressed.clear();
		p2.released.clear();
		p2.dx = p2.dy = 0;
	}

	bool CoopInput::WindowMessage(HWND, UINT msg, WPARAM w, LPARAM l)
	{
		if (synthetic)
			return false;
		switch (msg)
		{
		case WM_INPUT:
			Raw(w, l);
			return false; // (RawMouse reads it too)
		case WM_ACTIVATE:
			if (LOWORD(w) == WA_INACTIVE)
				LetGo();
			return false;
		case WM_KILLFOCUS:
			LetGo();
			return false;
		case WM_KEYDOWN:
		case WM_KEYUP:
		case WM_SYSKEYDOWN:
		case WM_SYSKEYUP:
		case WM_CHAR:
		case WM_SYSCHAR:
		case WM_DEADCHAR:
		case WM_SYSDEADCHAR:
			if (!RouteKeys() || Stale(lastRawKey))
				return false;
			if (dropLogs < 8 && msg == WM_KEYDOWN)
			{
				++dropLogs;
				Coop::Log("input: a merged key message (virtual key 0x%X) dropped: the level takes the keyboards' raw input",
					static_cast<unsigned>(w));
			}
			return true;
		case WM_MOUSEMOVE:
		case WM_LBUTTONDOWN:
		case WM_LBUTTONUP:
		case WM_LBUTTONDBLCLK:
		case WM_RBUTTONDOWN:
		case WM_RBUTTONUP:
		case WM_RBUTTONDBLCLK:
		case WM_MBUTTONDOWN:
		case WM_MBUTTONUP:
		case WM_MBUTTONDBLCLK:
		case WM_XBUTTONDOWN:
		case WM_XBUTTONUP:
		case WM_XBUTTONDBLCLK:
		case WM_MOUSEWHEEL:
			return RouteMouse() && !Stale(lastRawMouse);
		default:
			return false;
		}
	}

	void CoopInput::Install()
	{
		Window::OnCreate([]
		{
			if (wanted)
				Register();
		});
		// QA: made-up devices through the same code (ids 1..99; the real ones are never these handles)
		//   coop_qa_raw kb <id> <virtual key> <1 down | 0 up>
		//   coop_qa_raw mouse <id> move <dx> <dy> | button <1..5> <1|0> | wheel <delta>
		//   coop_qa_raw where   (both players' origins and view angles into the log, and whether the game's window is in front)
		//   coop_qa_raw only    (from here on player 1's view takes made-up movement only, whatever window is in front)
		//   coop_qa_raw away <ms>   (after "only": the movement is not read for that long, as with another window in front)
		Command::Add("coop_qa_raw", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || params->size() < 2)
				return;
			const std::string kind = params->get(1);
			if (kind == "where")
			{
				for (int n = 0; n < 2; n++)
				{
					const auto* ps = reinterpret_cast<const Game::playerState_s*>(Coop::GameClient(n));
					const int w = static_cast<int>(ps->weapon) & 127;
					const auto* def = w ? Game::bg_weaponDefs[w] : nullptr;
					Coop::Log("qa: player %d at %.0f %.0f %.0f, looking %.1f %.1f, weapon %d (clip %d), ADS %.2f, stance flags 0x%x", n + 1,
						ps->origin[0], ps->origin[1], ps->origin[2], ps->viewangles[0], ps->viewangles[1], w,
						def ? ps->ammoclip[def->iClipIndex & 127] : -1, ps->fWeaponPosFrac, ps->pm_flags & 3);
				}
				// without "only" the mouse turns player 1 only while the game's window is in front
				Coop::Log("qa: the game's window is %s", GetForegroundWindow() == Window::GetWindow() ? "in front" : "NOT in front");
				return;
			}
			if (kind == "only")
			{
				RawMouse::QaMadeUpOnly();
				return;
			}
			if (kind == "away")
			{
				RawMouse::QaAway(params->size() > 2 ? std::atoi(params->get(2)) : 0);
				return;
			}
			if (params->size() < 4)
				return;
			const int id = std::max(1, std::min(99, std::atoi(params->get(2))));
			const std::string what = params->get(3);
			if (kind == "kb" && params->size() >= 5)
			{
				const HANDLE device = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x7F000000 + id));
				const unsigned vk = std::strtoul(params->get(3), nullptr, 0) & 0xFF;
				const bool down = std::atoi(params->get(4)) != 0;
				const unsigned make = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
				const bool e0 = vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_INSERT || vk == VK_DELETE ||
					vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT;
				Coop::Log("qa: made-up keyboard %d: key 0x%X %s", id, vk, down ? "down" : "up");
				Keyboard(device, make, (down ? 0 : RI_KEY_BREAK) | (e0 ? RI_KEY_E0 : 0), vk);
				return;
			}
			if (kind == "mouse")
			{
				const HANDLE device = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x7F000100 + id));
				const int a = params->size() > 4 ? std::atoi(params->get(4)) : 0;
				const int b = params->size() > 5 ? std::atoi(params->get(5)) : 0;
				Coop::Log("qa: made-up mouse %d: %s %d %d", id, what.c_str(), a, b);
				if (what == "abs") // a place, 0 to 65535 (Remote Desktop, a virtual machine)
				{
					if (IsPlayer2Mouse(device))
						Mouse(device, MOUSE_MOVE_ABSOLUTE, 0, 0, a, b, false);
					else
					{
						int dx = 0, dy = 0;
						AbsoluteMove(device, MOUSE_MOVE_ABSOLUTE, a, b, dx, dy);
						RawMouse::AddMove(dx, dy);
						Coop::Log("qa: absolute place %d %d: movement %d %d", a, b, dx, dy);
					}
				}
				else if (what == "move")
				{
					Mouse(device, MOUSE_MOVE_RELATIVE, 0, 0, a, b, false);
					if (!IsPlayer2Mouse(device))
						RawMouse::AddMove(a, b); // (player 1's view: RawMouse reads real WM_INPUT only)
				}
				else if (what == "button" && a >= 1 && a <= 5)
				{
					static constexpr USHORT downs[5] = { RI_MOUSE_BUTTON_1_DOWN, RI_MOUSE_BUTTON_2_DOWN, RI_MOUSE_BUTTON_3_DOWN,
						RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN };
					Mouse(device, 0, static_cast<USHORT>(b ? downs[a - 1] : downs[a - 1] << 1), 0, 0, 0, false);
				}
				else if (what == "wheel")
					Mouse(device, 0, RI_MOUSE_WHEEL, static_cast<USHORT>(static_cast<short>(a)), 0, 0, false);
			}
		});
	}
}
