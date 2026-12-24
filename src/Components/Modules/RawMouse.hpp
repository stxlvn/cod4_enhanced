#pragma once

namespace Components
{
	class RawMouse : public Component
	{
	public:
		RawMouse();
		~RawMouse();

		static void IN_MouseMove();
		static int CL_MouseEvent(int x, int y, int dx, int dy); //for Gamepad.cpp
		// co-op fork: a made-up mouse's movement for player 1's view (QA: CoopInput's coop_qa_raw)
		static void AddMove(int dx, int dy);
		// QA: from here on player 1's view takes made-up movement only, whatever window is in front, and the real cursor is left
		// alone; and with that: the mouse is not read for ms (as while another window is in front)
		static void QaMadeUpOnly();
		static void QaAway(int ms);
	private:
		static int MouseRawX, MouseRawY;
		static ULONGLONG QaAwayUntil;
		static bool QaOnly;
		static void TakeMovement(int& dx, int& dy);
		static void IN_ShowSystemCursor(bool show);
		static void IN_ClampMouseMove();
		static BOOL OnRawInput(LPARAM lParam, WPARAM);
		static void IN_RawMouseMove();
		static void IN_RawMouse_Init();
		static void IN_Init();
	};
}