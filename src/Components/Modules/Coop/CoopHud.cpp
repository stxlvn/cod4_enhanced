#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopHud.hpp"

// The HUD stays on the screen while a subtitle shows (MW2 Enhanced 2026-12-04, owner there: "remove subtitle_active from the item
// definitions, then the subtitles will not hide the whole HUD every time; that was made for the consoles and their text sizes, on a
// PC everything fits"). The PC HUD (IW3SP-MOD's ui/hud.menu, the game's own terms) hides the compass, the ammunition, the stance
// figure and the action slots with "!SUBTITLES_ACTIVE", gameMsgWndActive( 2 ): while the subtitle window has a line, which in
// CoD4 is most of a mission's dialogue. In the split screen the subtitles show in player 1's half only, and both halves lost their
// HUD with them. The expression's function (GetGameMessageWindowActive 0x560B80; Con_IsGameMessageWindowActive inlined) answers 0
// for window 2 when coop_hud_subtitles is 1 (saved, the default); window 2's lines themselves are drawn as before. Nothing else in
// the game's menus asks for window 2.

namespace Components
{
	namespace
	{
		Game::dvar_s* coop_hud_subtitles = nullptr;

		bool KeepHud(int window)
		{
			return window == 2 && coop_hud_subtitles && coop_hud_subtitles->current.enabled;
		}

		// GetGameMessageWindowActive past its index check (0x560BC7): EAX the window, EDI the local client (pushed at the function's
		// start), ESI the result (VAL_INT 0 already); the original: con.messageBuffer[client].gamemsgWindows[window].activeLineCount > 0
		// (0x813510, 0x4858 a client, 0x34 a window)
		__declspec(naked) void MsgWndActive_Stub()
		{
			__asm
			{
				push eax
				push ecx
				push edx
				push eax
				call KeepHud
				add esp, 4
				test al, al
				pop edx
				pop ecx
				pop eax
				jnz keep

				imul edi, edi, 0x4858
				imul eax, eax, 0x34
				xor ecx, ecx
				cmp [edi + eax + 0x813510], ecx
				pop edi
				setg cl
				mov [esi + 4], ecx
				retn

			keep:
				pop edi
				retn
			}
		}
	}

	void CoopHud::Install()
	{
		Events::OnDvarInit([]
		{
			coop_hud_subtitles = Dvars::Register::Dvar_RegisterBool("coop_hud_subtitles", "The HUD (compass, ammunition, stance) stays on the "
				"screen while a subtitle shows (0: the game's way, hidden)", true, Game::saved);
		});
		Utils::Hook(0x560BC7, MsgWndActive_Stub, HOOK_JUMP).install()->quick();
	}
}
