#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopDxWrapper.hpp"
#include "CoopLobby.hpp"
#include "CoopMenus.hpp"
#include "CoopOptions.hpp"
#include "CoopShadow.hpp"
#include "CoopUpdate.hpp"

// See CoopOptions.hpp.
//
// The page scrolls (MW2 Enhanced: "make the page scrollable, we have too many options"). The rows are 22 units apart and 19 of them
// fit; the menu file goes on below that. The items between the markers coop_scroll_begin and coop_scroll_end are the page's rows:
// here each gets its place for the row at the top, and one outside the window waits far above the screen, where the mouse cannot
// reach it. The wheel and Page Up / Down move the page; the arrow keys and a pad move the focus row by row as on any page, also to
// a row outside the window, and the page follows it (with the section's title for a section's first row).

namespace Components
{
	namespace
	{
		constexpr const char* PAGE = "iw3sp_mod_options";
		constexpr float ROW_H = 22.0f, TOP = 10.0f, PARKED = -2000.0f;
		constexpr int VIEW = 19;                       // rows in the window
		constexpr int HAS_FOCUS = 0x2, VISIBLE = 0x4;  // window.dynamicFlags
		constexpr int DECORATION = 0x100000;           // window.staticFlags

		struct Item
		{
			Game::itemDef_s* def;
			float y; // on the page unscrolled
			int row;
		};

		struct Page
		{
			Game::menuDef_t* menu = nullptr;
			std::vector<Item> items;
			Game::itemDef_s* thumb = nullptr;
			Game::itemDef_s* track = nullptr;
			Game::itemDef_s* focus = nullptr;
			int rows = 0, at = 0, shown = -1;
		} page;

		bool wasOpen = false;   // the page, in the last frame
		bool askRestart = false;
		std::string asked;      // the options the restart question was last asked for: once for each set of them
		bool byKeys = false;    // the focus was last moved by the keyboard, the mouse has stood still since

		void Place(Game::itemDef_s* item, float y)
		{
			item->window.rect.y = y;
			item->window.rectClient.y = y;
			item->textRect[0] = {}; // (kept from the text's first paint: worked out again where it is now)
		}

		bool Named(const Game::itemDef_s* item, const char* name)
		{
			return item && item->window.name && !_stricmp(item->window.name, name);
		}

		Game::menuDef_t* OpenPage(const char* name = PAGE)
		{
			const Game::UiContext& dc = Game::uiInfo->uiDC;
			for (int m = 0; m < dc.openMenuCount; m++)
			{
				Game::menuDef_t* menu = dc.menuStack[m];
				if (menu && menu->window.name && (menu->window.dynamicFlags[0] & VISIBLE) && !_stricmp(menu->window.name, name))
					return menu;
			}
			return nullptr;
		}

		// the page's items as the menu file has them. Read again whenever the game made the menu anew (a level, a picture restart).
		void Read(Game::menuDef_t* menu)
		{
			page = {};
			page.menu = menu;
			bool in = false;
			for (int i = 0; i < menu->itemCount; i++)
			{
				Game::itemDef_s* item = menu->items[i];
				if (Named(item, "coop_scroll_begin"))
					in = true;
				else if (Named(item, "coop_scroll_end"))
					in = false;
				else if (Named(item, "coop_scroll_thumb"))
					page.thumb = item;
				else if (Named(item, "coop_scroll_track"))
					page.track = item;
				else if (in && item)
				{
					const float y = item->window.rectClient.y;
					// (a row's parts lie up to 3 units above and 16 below its top)
					page.items.push_back({ item, y, static_cast<int>(std::floor((y - TOP + 3.0f) / ROW_H)) });
				}
			}
			for (const Item& it : page.items)
				page.rows = std::max(page.rows, it.row + 1);
			Coop::Log("options page: %d items, %zu of them in %d rows, %d at once", menu->itemCount, page.items.size(), page.rows, VIEW);
		}

		// the menu was made again in the same place: its items are not where Apply put them
		bool Fresh()
		{
			if (page.shown < 0 || page.items.empty())
				return false;
			const Item& it = page.items.front();
			const bool in = it.row >= page.shown && it.row < page.shown + VIEW;
			return std::fabs(it.def->window.rectClient.y - (in ? it.y - static_cast<float>(page.shown) * ROW_H : PARKED)) > 0.5f;
		}

		void Apply()
		{
			if (page.shown == page.at)
				return;
			for (const Item& it : page.items)
			{
				const bool in = it.row >= page.at && it.row < page.at + VIEW;
				Place(it.def, in ? it.y - static_cast<float>(page.at) * ROW_H : PARKED);
			}
			const bool scrolls = page.rows > VIEW;
			const float height = VIEW * ROW_H;
			if (page.track)
				Place(page.track, scrolls ? TOP : PARKED);
			if (page.thumb)
			{
				const float rows = static_cast<float>(std::max(page.rows, 1));
				page.thumb->window.rect.h = page.thumb->window.rectClient.h = height * std::min(1.0f, VIEW / rows);
				Place(page.thumb, scrolls ? TOP + height * static_cast<float>(page.at) / rows : PARKED);
			}
			page.shown = page.at;
		}

		void ScrollTo(int row)
		{
			page.at = std::clamp(row, 0, std::max(0, page.rows - VIEW));
			Apply();
		}

		bool HasControl(int row)
		{
			return std::any_of(page.items.begin(), page.items.end(), [row](const Item& it)
			{
				return it.row == row && !(it.def->window.staticFlags & DECORATION);
			});
		}

		// the row that got the focus by a key is brought into the window
		void Follow()
		{
			for (const Item& it : page.items)
			{
				if (!(it.def->window.dynamicFlags[0] & HAS_FOCUS))
					continue;
				if (it.def == page.focus)
					return; // (the wheel may take the page away from it)
				page.focus = it.def;
				int first = it.row;
				while (first > 0 && !HasControl(first - 1))
					first--; // (its section's title)
				if (first < page.at)
					ScrollTo(first);
				else if (it.row >= page.at + VIEW)
					ScrollTo(it.row - VIEW + 1);
				return;
			}
		}

		void Tick()
		{
			Game::menuDef_t* menu = OpenPage();
			if (menu)
			{
				if (menu != page.menu || Fresh())
					Read(menu);
				if (!wasOpen)
				{
					page.focus = nullptr;
					page.at = 0; // it opens at its top
				}
				Follow();
				Apply();
			}
			else if (wasOpen)
				askRestart = true;
			wasOpen = menu != nullptr;

			// "Restart needed": over the main menu only (a restart would end a mission: asked when the player is back), and not while
			// the page's own sub page is open
			if (!askRestart || menu || OpenPage("coop_pad2_options") || !CoopLobby::AtMainMenu() || CoopMenus::ErrorShown())
				return;
			askRestart = false;
			const std::string wanted = CoopDxWrapper::WaitForRestart() + CoopShadow::WaitForRestart();
			if (!wanted.empty() && wanted != asked)
			{
				Coop::Log("options: a change takes effect at the next start: asked to restart");
				Command::Execute("openmenu coop_restart", false);
			}
			asked = wanted;
		}
	}

	bool CoopOptions::KeepsFocus(int x, int y)
	{
		static int lastX = 0, lastY = 0;
		if (x != lastX || y != lastY || !OpenPage())
			byKeys = false;
		lastX = x;
		lastY = y;
		return byKeys;
	}

	bool CoopOptions::Key(int key, bool down)
	{
		if ((key == Game::K_UPARROW || key == Game::K_DOWNARROW || key == Game::K_TAB) && OpenPage())
		{
			byKeys = true;
			return false; // (the game moves the focus)
		}
		if (key != Game::K_MWHEELDOWN && key != Game::K_MWHEELUP && key != Game::K_PGDN && key != Game::K_PGUP)
			return false;
		if (!page.menu || page.rows <= VIEW || OpenPage() != page.menu || !(page.menu->window.dynamicFlags[0] & HAS_FOCUS) ||
			Game::Key_IsCatcherActive(Game::KEYCATCH_CONSOLE) || !Game::Key_IsCatcherActive(Game::KEYCATCH_UI))
			return false;
		if (down)
			ScrollTo(page.at + (key == Game::K_MWHEELDOWN ? 3 : key == Game::K_MWHEELUP ? -3 : key == Game::K_PGDN ? VIEW - 1 : 1 - VIEW));
		return true;
	}

	void CoopOptions::Install()
	{
		Scheduler::Loop(Tick, Scheduler::Pipeline::MAIN);
		Command::Add("coop_restart_game", [](Command::Params*)
		{
			if (CoopLobby::AtMainMenu())
				CoopUpdate::RestartGame("options");
		});
		// QA: what the page shows ("options page: row 3 at the top, 27 rows, focus on row 5")
		Command::Add("coop_qa_page", [](Command::Params* params)
		{
			if (params->size() > 1) // a key as the player's: pgdn, pgup, wheeldown, wheelup
			{
				const std::string name = params->get(1);
				const int key = name == "pgdn" ? Game::K_PGDN : name == "pgup" ? Game::K_PGUP : name == "wheeldown" ? Game::K_MWHEELDOWN : Game::K_MWHEELUP;
				const bool used = Key(key, true);
				Key(key, false);
				Coop::Log("options page: qa key %s %s", name.c_str(), used ? "used" : "NOT used");
			}
			int focus = -1, in = 0;
			for (const Item& it : page.items)
			{
				if (it.def->window.dynamicFlags[0] & HAS_FOCUS)
					focus = it.row;
				in += it.def->window.rect.y > 0.0f ? 1 : 0;
			}
			Coop::Log("options page: open %d, row %d at the top, %d rows, focus on row %d, %d of %zu items in the window", OpenPage() ? 1 : 0,
				page.at, page.rows, focus, in, page.items.size());
		});
	}
}
