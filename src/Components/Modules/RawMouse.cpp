#include "STDInc.hpp"
#include "Coop/CoopOptions.hpp"
#include "Coop/CoopPing.hpp"
#include "Coop/CoopConsole.hpp"
#include "Coop/CoopInput.hpp"

namespace Components
{
	int RawMouse::MouseRawX = 0;
	int RawMouse::MouseRawY = 0;
	ULONGLONG RawMouse::QaAwayUntil = 0;
	bool RawMouse::QaOnly = false;

	void RawMouse::IN_ShowSystemCursor(bool show)
	{
		int desiredShow;
		int actualShow;

		desiredShow = show - 1;
		for (actualShow = ShowCursor(show); actualShow != desiredShow; actualShow = ShowCursor(actualShow < desiredShow))
			;
	}

	int RawMouse::CL_MouseEvent(int x, int y, int dx, int dy)
	{
		// co-op fork: the open developer console has the mouse
		if (CoopConsole::Open())
		{
			CoopConsole::FreeMouse();
			return 0;
		}

		// devgui works with pc keyboard only in current moment
		if (!Gamepad::IsGamePadInUse() && Devgui::DevGui_IsActive())
		{
			Devgui::DevGui_MouseEvent(dx, dy);
			return 0;
		}

		if (!Gamepad::IsGamePadInUse() && Game::Key_IsCatcherActive(Game::KEYCATCH_UI))
		{
			if (!CoopOptions::KeepsFocus(x, y))
				Game::UI_MouseEvent(x, y);
			return 0;
		}
		if (Game::Key_IsCatcherActive(Game::KEYCATCH_CONSOLE))
		{
			IN_ShowSystemCursor(Dvars::Functions::Dvar_FindVar("r_fullscreen")->current.enabled == 0);
			return 0;
		}
		if (Gamepad::IsGamePadInUse())
		{
			ShowCursor(false);
			return 0;
		}
		else
		{
			for (int i = ShowCursor(0); i != -1; i = ShowCursor(i < -1))
				;
			// co-op fork: the open marker wheel takes the mouse (CoopPing), the view stays
			if (CoopPing::WheelMouse(dx, dy))
				return 1;
			if (!Dvars::Functions::Dvar_FindVar("sv_running")->current.enabled || 
				Dvars::Functions::Dvar_FindVar("cl_paused")->current.integer != 1)
			{
				Game::clients->mouseDx[Game::clients->mouseIndex] += dx;
				Game::clients->mouseDy[Game::clients->mouseIndex] += dy;
			}
			return 1;
		}
	}

	void RawMouse::IN_ClampMouseMove()
	{
		tagRECT rc;
		tagPOINT curPos;

		GetCursorPos(&curPos);
		GetWindowRect(Window::GetWindow(), &rc);
		auto isClamped = false;
		if (curPos.x >= rc.left)
		{
			if (curPos.x >= rc.right)
			{
				curPos.x = rc.right - 1;
				isClamped = true;
			}
		}
		else
		{
			curPos.x = rc.left;
			isClamped = true;
		}
		if (curPos.y >= rc.top)
		{
			if (curPos.y >= rc.bottom)
			{
				curPos.y = rc.bottom - 1;
				isClamped = true;
			}
		}
		else
		{
			curPos.y = rc.top;
			isClamped = true;
		}

		if (isClamped)
		{
			SetCursorPos(curPos.x, curPos.y);
		}
	}

	BOOL RawMouse::OnRawInput(LPARAM lParam, WPARAM)
	{
		auto dwSize = sizeof(RAWINPUT);
		static BYTE lpb[sizeof(RAWINPUT)];
		if (QaOnly)
			return TRUE;

		GetRawInputData((HRAWINPUT)lParam, RID_INPUT, lpb, &dwSize, sizeof(RAWINPUTHEADER));

		auto* raw = reinterpret_cast<RAWINPUT*>(lpb);
		// co-op fork: the split screen's player 2 has his own mouse: its movement turns him, not player 1 (CoopInput)
		if (raw->header.dwType == RIM_TYPEMOUSE && !CoopInput::Player2Mouse(raw->header.hDevice))
		{
			// co-op fork: Remote Desktop, a virtual machine and a drawing tablet give places, not movement
			if (raw->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
			{
				int dx = 0, dy = 0;
				CoopInput::AbsoluteMove(raw->header.hDevice, raw->data.mouse.usFlags, raw->data.mouse.lLastX, raw->data.mouse.lLastY, dx, dy);
				MouseRawX += dx;
				MouseRawY += dy;
			}
			else
			{
				MouseRawX += raw->data.mouse.lLastX;
				MouseRawY += raw->data.mouse.lLastY;
			}
		}

		return TRUE;
	}

	// co-op fork: the raw movement since the last read. The raw mouse is heard in the background too (RIDEV_INPUTSINK) and read only
	// while the game's window is in front: the movement of a whole Alt+Tab, or of a load, came at once and spun the view (as MW2
	// Enhanced's rawinput.c). A read after more than 250 ms without one, longer than any hitch of the game, starts from nothing
	void RawMouse::TakeMovement(int& dx, int& dy)
	{
		static int oldX = 0, oldY = 0;
		static ULONGLONG lastRead = 0;
		const auto now = GetTickCount64();
		const bool late = now - lastRead > 250;
		lastRead = now;
		dx = late ? 0 : MouseRawX - oldX;
		dy = late ? 0 : MouseRawY - oldY;
		oldX = MouseRawX;
		oldY = MouseRawY;
	}

	void RawMouse::IN_RawMouseMove()
	{
		if (GetForegroundWindow() == Window::GetWindow() && !QaOnly)
		{
			if (Dvars::Functions::Dvar_FindVar("r_fullscreen")->current.enabled)
				IN_ClampMouseMove();

			int dx = 0, dy = 0;
			TakeMovement(dx, dy);

			// Don't use raw input for menu?
			// Because it needs to call the ScreenToClient
			tagPOINT curPos;
			GetCursorPos(&curPos);
			Game::s_wmv->oldPos = curPos;
			ScreenToClient(Window::GetWindow(), &curPos);

			Gamepad::OnMouseMove(curPos.x, curPos.y, dx, dy);
			auto recenterMouse = CL_MouseEvent(curPos.x, curPos.y, dx, dy);

			// co-op fork: a cursor put back into the middle every frame would come back as movement from such a mouse
			if (recenterMouse && CoopInput::MayRecenter(curPos.x, curPos.y))
				Game::IN_RecenterMouse();
		}
	}

	void RawMouse::IN_RawMouse_Init()
	{
		if (Window::GetWindow() && Dvars::M_RawInput->current.enabled && !Gamepad::IsGamePadInUse())
		{
			RAWINPUTDEVICE Rid[1];
			Rid[0].usUsagePage = 0x01; // HID_USAGE_PAGE_GENERIC
			Rid[0].usUsage = 0x02; // HID_USAGE_GENERIC_MOUSE
			Rid[0].dwFlags = RIDEV_INPUTSINK;
			Rid[0].hwndTarget = Window::GetWindow();

			RegisterRawInputDevices(Rid, ARRAYSIZE(Rid), sizeof(Rid[0]));
		}
	}

	void RawMouse::IN_Init()
	{
		Game::IN_Init();
		IN_RawMouse_Init();
	}

	void RawMouse::AddMove(int dx, int dy)
	{
		MouseRawX += dx;
		MouseRawY += dy;
	}

	void RawMouse::QaAway(int ms)
	{
		QaAwayUntil = GetTickCount64() + ms;
	}

	void RawMouse::QaMadeUpOnly()
	{
		if (QaOnly)
			return;
		QaOnly = true;
		Scheduler::Loop([]
		{
			if (GetTickCount64() < QaAwayUntil)
				return;
			int dx = 0, dy = 0;
			TakeMovement(dx, dy);
			if (!Game::Key_IsCatcherActive(Game::KEYCATCH_UI))
				CL_MouseEvent(0, 0, dx, dy);
		}, Scheduler::Pipeline::MAIN);
	}

	void RawMouse::IN_MouseMove()
	{
		// co-op fork: with the split screen's player 2 on a mouse of his own, player 1's view takes only his own mice's raw
		// movement (the cursor moves by every mouse)
		if ((Dvars::M_RawInput->current.enabled || CoopInput::Player2Kbm()) && !Gamepad::IsGamePadInUse())
		{
			IN_RawMouseMove();
		}
		else if (CoopConsole::Open())
		{
			// co-op fork: the same for the game's own mouse code; the movement counts from here when the console closes
			CoopConsole::FreeMouse();
			GetCursorPos(&Game::s_wmv->oldPos);
		}
		else
		{
			Game::IN_MouseMove();
		}
	}

	RawMouse::RawMouse()
	{
		Utils::Hook(0x5948F0, IN_MouseMove, HOOK_JUMP).install()->quick();
		Utils::Hook(0x594913, IN_MouseMove, HOOK_JUMP).install()->quick();

		Utils::Hook(0x595756, IN_Init, HOOK_CALL).install()->quick();
		Utils::Hook(0x5958FD, IN_Init, HOOK_CALL).install()->quick();

		Dvars::M_RawInput = Dvars::Register::Dvar_RegisterBool("m_rawinput", "Use raw mouse input, Improves accuracy & has better support for higher polling rates", true, Game::saved);
		Window::OnWndMessage(WM_INPUT, OnRawInput);
		Window::OnCreate(IN_RawMouse_Init);
	}

	RawMouse::~RawMouse()
	{
	}
}