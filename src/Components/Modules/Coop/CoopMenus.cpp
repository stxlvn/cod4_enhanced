#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopMenus.hpp"

// Our own menus (the co-op lobby) as text .menu files, parsed at run time by the game's own menu parser.
//
// The PC exe kept the text path of the IW3 UI next to the fastfile one (KisakCOD ui_shared.cpp UI_LoadMenus): UI_Init loads
// "ui/menus.txt" through 0x5754F0 (fastfile) or 0x575340 (text, UI_LoadMenus_LoadObj) by useFastFile and hands the list to
// UI_AddMenuList 0x571B20 (dc = &uiInfo.uiDC 0x1290F50 in ESI). Right after that call (0x567BD6) we load
// "ui/coop_menus.txt" with the text loader and add it the same way, so IW3SP-MOD's iw3sp_mod.ff stays untouched.
// The files live in cod4coop/ui_raw (a read-only search folder added before IW3SP-MOD's iw3sp_data, which stays the folder
// the game writes to: screenshots, console.log, configs), so nothing else of cod4coop
// becomes a raw file the game could pick up. The text loader falls back to ui/default.menu and then Com_Error's, and
// default.menu is not a loose file in a fastfile game: we only call it after FS_FOpenFileByMode found our list.

namespace Components
{
	namespace
	{
		constexpr const char* MENU_LIST = "ui/coop_menus.txt";

		bool FileVisible(const char* name)
		{
			int f = 0;
			const int len = Utils::Hook::Call<int(const char*, int*, int)>(0x5782C0)(name, &f, 0); // FS_FOpenFileByMode(name, &f, FS_READ)
			if (!f)
				return false;
			__asm
			{
				mov eax, f
				mov ecx, 0x577D10 // FS_FCloseFile(f in EAX)
				call ecx
			}
			return len > 0;
		}

		void LoadCoopMenus()
		{
			if (!FileVisible(MENU_LIST))
			{
				Coop::Log("menus: %s not found (cod4coop\\ui_raw missing?)", MENU_LIST);
				return;
			}
			void* list = Utils::Hook::Call<void*(const char*, int)>(0x575340)(MENU_LIST, 3); // UI_LoadMenus_LoadObj
			if (!list)
				return;
			const int count = *reinterpret_cast<int*>(reinterpret_cast<char*>(list) + 4); // MenuList { name, menuCount, menus }
			void** menus = *reinterpret_cast<void***>(reinterpret_cast<char*>(list) + 8);
			for (int i = 0; i < count && menus; ++i)
			{
				// menuDef_t starts with windowDef_t, whose first field is the name
				const char* name = menus[i] ? *reinterpret_cast<const char**>(menus[i]) : nullptr;
				Coop::Log("menus: loaded %s", name ? name : "(no name)");
			}
			// what UI_AddMenuList 0x571B20 does, minus its DB_FindXAssetHeader(ASSET_TYPE_MENU, name) per menu in a fastfile
			// game (0x45AD10: a 0.7 s wait and "Could not load menu" for a menu that only exists as text):
			// dc->Menus[dc->menuCount++] = menu, Menus at dc + 0x30, menuCount at dc + 0xA30, at most 640
			char* dc = reinterpret_cast<char*>(0x1290F50); // uiInfo.uiDC
			int& menuCount = *reinterpret_cast<int*>(dc + 0xA30);
			void** dcMenus = reinterpret_cast<void**>(dc + 0x30);
			int added = 0;
			for (int i = 0; i < count && menus; ++i)
			{
				if (menuCount >= 640)
				{
					Coop::Log("menus: the UI's menu list is full (640)");
					break;
				}
				dcMenus[menuCount++] = menus[i];
				++added;
			}
			Coop::Log("menus: %d menu(s) from %s added (UI now has %d)", added, MENU_LIST, menuCount);
		}

		// replaces the call at 0x567BD6: the game's UI_AddMenuList( dc in ESI, list on the stack ), then ours
		__declspec(naked) void AddMenuList_Stub()
		{
			__asm
			{
				push [esp + 4]
				mov eax, 0x571B20
				call eax
				add esp, 4
				pushad
				call LoadCoopMenus
				popad
				ret
			}
		}
	}

	void CoopMenus::Install()
	{
		FileSystem::FS_AddReadOnlyFolder("cod4coop/ui_raw");
		Utils::Hook(0x567BD6, AddMenuList_Stub, HOOK_CALL).install()->quick();
	}
}
