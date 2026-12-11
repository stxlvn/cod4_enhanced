#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopHud.hpp"
#include "CoopNet.hpp"
#include "CoopSplit.hpp"

// The HUD stays on the screen while a subtitle shows (MW2 Enhanced 2026-12-04, owner there: "remove subtitle_active from the item
// definitions, then the subtitles will not hide the whole HUD every time; that was made for the consoles and their text sizes, on a
// PC everything fits"). The PC HUD (IW3SP-MOD's ui/hud.menu, the game's own terms) hides the compass, the ammunition, the stance
// figure and the action slots with "!SUBTITLES_ACTIVE", gameMsgWndActive( 2 ): while the subtitle window has a line, which in
// CoD4 is most of a mission's dialogue. In the split screen the subtitles show in player 1's half only, and both halves lost their
// HUD with them. The expression's function (GetGameMessageWindowActive 0x560B80; Con_IsGameMessageWindowActive inlined) answers 0
// for window 2 when coop_hud_subtitles is 1 (saved, the default); window 2's lines themselves are drawn as before. Nothing else in
// the game's menus asks for window 2.
//
// The popup name of the friendly a player looks at, per player (MW2 Enhanced's exp11friend: IW4 has a pair of configstrings for
// each local client; asked 2026-12-10, "Все что можешь сам, то делай"). CoD4's server writes the friendly's name and his weapon
// into configstrings 9 and 10 (G_UpdateFriendlyOverlay 0x4F9A70, EAX = the player's entity, from Player_UpdateCursorHints at
// 0x4F9D87 for every player every server frame): one pair for both players, and player 2's update ran last, so both views
// showed what player 2 looked at. Player 2's update now keeps its two strings here (its nine SV_SetConfigstring calls go
// through OverlayConfigstring), and the cgame's CG_DrawFriendOverlay 0x410CE0 (EAX = the local client; it reads
// cl.gameState.stringOffsets[9] / [10] at 0x8670A6 / 0x8670A8, script string ids, outside the split screen's swapped client
// state) draws player 2's view (the split screen's context 1, the partner's PC) with his strings in their place for the call.

namespace Components
{
	namespace
	{
		Game::dvar_s* coop_hud_subtitles = nullptr;

		constexpr std::uintptr_t CL_CS_FRIEND = 0x8670A6; // cl.gameState.stringOffsets[9] (u16 script string ids); [10] follows
		bool overlayPlayer2 = false;                      // G_UpdateFriendlyOverlay runs for player 2
		std::string player2Overlay[2];                    // his configstrings 9 and 10 (empty: none yet)
		int overlayLogs = 0;

		void __cdecl OverlayFor(std::uint8_t* ent)
		{
			overlayPlayer2 = Coop::Players() == 2 && ent == Coop::Entity(1);
		}

		void __cdecl OverlayConfigstring(int index, const char* text)
		{
			if (!overlayPlayer2 || (index != 9 && index != 10))
			{
				Game::SV_SetConfigstring(index, text);
				return;
			}
			std::string& mine = player2Overlay[index - 9];
			const char* now = text ? text : "";
			if (mine == now)
				return;
			mine = now;
			if (index == 9 && overlayLogs < 30)
			{
				++overlayLogs;
				Coop::Log("hud: player 2 looks at \"%s\" (his own popup name; player 1's stays in configstring 9)", now);
			}
		}

		// at 0x4F9D87: EAX = the player's entity
		void __declspec(naked) UpdateOverlay_Stub()
		{
			__asm
			{
				push eax
				push eax
				call OverlayFor
				add esp, 4
				pop eax
				mov edx, 0x4F9A70
				call edx
				mov overlayPlayer2, 0
				retn
			}
		}

		unsigned short savedFriend[2] = {};
		unsigned int drawnIds[2] = {};
		bool friendSwapped = false;

		void RemoveStringRef(unsigned int id)
		{
			__asm
			{
				mov eax, id
				mov edx, 0x54D5A0 // SL_RemoveRefToString (EAX)
				call edx
			}
		}

		void __cdecl FriendOverlayIn()
		{
			friendSwapped = false;
			const int context = CoopSplit::Context();
			if (Coop::Players() != 2 || !(context == 1 || (context == 0 && CoopNet::LocalClient() == 1)))
				return;
			auto* cs = reinterpret_cast<unsigned short*>(CL_CS_FRIEND);
			for (int i = 0; i < 2; ++i)
			{
				savedFriend[i] = cs[i];
				const std::string& text = player2Overlay[i];
				drawnIds[i] = text.empty() ? 0 : Game::SL_GetStringOfSize(text.c_str(), 0, text.size() + 1);
				cs[i] = static_cast<unsigned short>(drawnIds[i]);
			}
			friendSwapped = true;
		}

		void __cdecl FriendOverlayOut()
		{
			if (!friendSwapped)
				return;
			auto* cs = reinterpret_cast<unsigned short*>(CL_CS_FRIEND);
			for (int i = 0; i < 2; ++i)
			{
				cs[i] = savedFriend[i];
				if (drawnIds[i])
					RemoveStringRef(drawnIds[i]);
				drawnIds[i] = 0;
			}
			friendSwapped = false;
		}

		// at 0x411088 (CG_Draw2D): EAX = the local client
		void __declspec(naked) DrawFriendOverlay_Stub()
		{
			__asm
			{
				push eax
				call FriendOverlayIn
				pop eax
				mov edx, 0x410CE0
				call edx
				call FriendOverlayOut
				retn
			}
		}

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

		// The weapon's name stands where a long subtitle ends. The game never draws both (it hides the HUD under a subtitle); with the HUD kept, the name waits.
		// At 0x422209 (CG_DrawPlayerWeaponName): the call of CG_FadeHudMenu (0x4219B0), whose result is the name's alpha (0: not drawn).
		__declspec(naked) void WeaponNameFade_Stub()
		{
			__asm
			{
				cmp dword ptr ds:[0x813578], 0 // the subtitle window's lines: 0x813510 + 2 * 0x34
				jg hide
				push 0x4219B0
				retn

			hide:
				fldz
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
		Utils::Hook(0x422209, WeaponNameFade_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x4F9D87, UpdateOverlay_Stub, HOOK_CALL).install()->quick();     // Player_UpdateCursorHints
		for (const std::uintptr_t call : { 0x4F9AD9u, 0x4F9B3Cu, 0x4F9B83u, 0x4F9BACu, 0x4F9BBDu, 0x4F9BF9u, 0x4F9C18u, 0x4F9C29u, 0x4F9C45u })
			Utils::Hook(call, OverlayConfigstring, HOOK_CALL).install()->quick(); // G_UpdateFriendlyOverlay's SV_SetConfigstring
		Utils::Hook(0x411088, DrawFriendOverlay_Stub, HOOK_CALL).install()->quick(); // CG_Draw2D: CG_DrawFriendOverlay
	}
}
