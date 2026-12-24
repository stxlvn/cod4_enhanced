#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopMenus.hpp"
#include "CoopLobby.hpp"
#include "CoopLogo.hpp"
#include <version.hpp>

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

		// A menu's items while its file is read (g_load.items 0x12A461C; Menu_PostParse then copies them into an array of their own
		// size). The game's has room for 256 and MenuParse_itemDef leaves the 257th in the file: "unknown menu keyword {", and the whole
		// menu is gone. The options page is past that since its row 43.
		constexpr DWORD MAX_ITEMS = 512;
		void* parsedItems[MAX_ITEMS];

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
			CoopLobby::RegisterStrings(); // COOP_MENU_* in this game's language, before the menus parse them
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
			// a menu of ours with the name of a loaded one takes its place (coop_main_text.menu: IW3SP-MOD's main_text with a Co-op
			// button); the others are appended
			char* dc = reinterpret_cast<char*>(0x1290F50); // uiInfo.uiDC
			int& menuCount = *reinterpret_cast<int*>(dc + 0xA30);
			void** dcMenus = reinterpret_cast<void**>(dc + 0x30);
			int added = 0, replaced = 0;
			for (int i = 0; i < count && menus; ++i)
			{
				const char* name = menus[i] ? *reinterpret_cast<const char**>(menus[i]) : nullptr;
				int same = -1;
				for (int k = 0; name && k < menuCount; ++k)
				{
					const char* other = dcMenus[k] ? *reinterpret_cast<const char**>(dcMenus[k]) : nullptr;
					if (other && !_stricmp(other, name))
					{
						same = k;
						break;
					}
				}
				if (same >= 0)
				{
					dcMenus[same] = menus[i];
					++replaced;
					Coop::Log("menus: %s replaces the game's", name);
					continue;
				}
				if (menuCount >= 640)
				{
					Coop::Log("menus: the UI's menu list is full (640)");
					break;
				}
				dcMenus[menuCount++] = menus[i];
				++added;
			}
			Coop::Log("menus: %d menu(s) from %s added, %d replaced (UI now has %d)", added, MENU_LIST, replaced, menuCount);
			CoopLogo::Apply(); // the main menu's ENHANCED line (an item of coop_main_text.menu)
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

	bool CoopMenus::ErrorShown()
	{
		const Game::UiContext& dc = Game::uiInfo->uiDC;
		for (int m = 0; m < dc.openMenuCount; m++)
		{
			const Game::menuDef_t* menu = dc.menuStack[m];
			if (menu && menu->window.name && !_strnicmp(menu->window.name, "error_popmenu", 13) && (menu->window.dynamicFlags[0] & 4)) // (visible)
				return true;
		}
		return false;
	}

	bool CoopMenus::PopupShown()
	{
		static constexpr const char* NAMES[] = { "coop_update", "coop_rejoin", "coop_restart", "coop_start_note", "coop_gpu", "coop_firewall", "coop_notice" };
		const Game::UiContext& dc = Game::uiInfo->uiDC;
		for (int m = 0; m < dc.openMenuCount; m++)
		{
			const Game::menuDef_t* menu = dc.menuStack[m];
			if (!menu || !menu->window.name || !(menu->window.dynamicFlags[0] & 4))
				continue;
			for (const char* name : NAMES)
				if (!_stricmp(menu->window.name, name))
					return true;
		}
		return ErrorShown();
	}

	void CoopMenus::Install()
	{
		FileSystem::FS_AddReadOnlyFolder("cod4coop/ui_raw");
		Utils::Hook(0x567BD6, AddMenuList_Stub, HOOK_CALL).install()->quick();
		Utils::Hook::Set<void**>(0x57278E, parsedItems);     // Menu_Init: menu->items = g_load.items
		Utils::Hook::Set<void**>(0x574FEF, parsedItems);     // Menu_PostParse: memcpy(menu->items, g_load.items, 4 * itemCount)
		Utils::Hook::Set<DWORD>(0x572FEC, MAX_ITEMS);        // MenuParse_itemDef: if (menu->itemCount < 256)

		// The About page (ui/coop_about.menu, MW2 Enhanced's "About the mod"): its build line, and coop_open_url <n> for its link
		// buttons (1: the source and the builds on GitHub, 2: our Discord server). A QA run (COD4COOP_QA) logs the address instead of opening a browser.
		Scheduler::Once([]
		{
			std::string line = CoopLobby::Tr("T_VERSION");
			Utils::String::Replace(line, "%s", GIT_DESCRIBE);
			Dvars::Register::Dvar_RegisterString("ui_coop_about_version", "Co-op: the About page's build line", line.c_str(), Game::none);
		}, Scheduler::Pipeline::MAIN);
		Command::Add("coop_open_url", [](Command::Params* params)
		{
			static const char* const urls[] = { "https://github.com/stxlvn/cod4_enhanced", "https://discord.gg/5cyCznrVw" };
			const int n = params->size() > 1 ? std::atoi(params->get(1)) : 0;
			if (n < 1 || n > static_cast<int>(std::size(urls)))
			{
				Coop::Log("coop_open_url: no page %d", n);
				return;
			}
			char qa[8] = {};
			if (GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
			{
				Coop::Log("about: QA run, the browser is not opened (%s)", urls[n - 1]);
				return;
			}
			Coop::Log("about: opening %s", urls[n - 1]);
			ShellExecuteA(nullptr, "open", urls[n - 1], nullptr, nullptr, SW_SHOWNORMAL);
		});
	}
}
