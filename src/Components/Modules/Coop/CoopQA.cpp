#include "STDInc.hpp"
#include "CoopQA.hpp"

// QA script runner for automated test runs: the file named by the environment variable COD4COOP_QA, one step per line.
//   wait <ms>        real time
//   waitlevel <ms>   until a level runs and level.time >= ms
//   waitreload [timeout ms]   until level.time is lower than it was (a checkpoint loaded, or the level started again; 60 s)
//   waitdvar <name> <value> [timeout ms]   until the dvar has that value (default timeout 120 s; the log says if it timed out)
//   logdvar <name>   the dvar's value into coop.log
//   anything else    a console command (e.g. "screenshotJPEG", "quit")
// and, in a QA run only, the console command coop_qa_key <esc|up|down|enter> [count]: the key pressed in the game's window (its
// WM_KEYDOWN and WM_KEYUP, which the game reads keys from: the pause menu the way a player opens and uses it).
// Lines starting with '#' are comments. Every step is written to cod4coop\coop.log.

namespace Components
{
	namespace
	{
		std::vector<std::string> steps;
		size_t next = 0;
		ULONGLONG waitUntil = 0;
		int waitLevel = -1;
		int waitBack = -1; // waitreload: the highest level time seen since the step began
		ULONGLONG waitBackUntil = 0;
		int waitMenu = -1;
		ULONGLONG waitMenuUntil = 0;
		std::string waitDvar, waitDvarValue;
		ULONGLONG waitDvarUntil = 0;
		bool started = false;

		int LevelTimeIfRunning()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			if (!running || !running->current.enabled)
				return -1;
			return *reinterpret_cast<int*>(0xE18E50);
		}

		void Step()
		{
			if (next >= steps.size())
				return;
			if (waitUntil && GetTickCount64() < waitUntil)
				return;
			waitUntil = 0;
			if (waitLevel >= 0)
			{
				if (LevelTimeIfRunning() < waitLevel)
					return;
				Coop::Log("qa: level.time %d reached", LevelTimeIfRunning());
				waitLevel = -1;
			}
			if (waitBack >= 0)
			{
				const int t = LevelTimeIfRunning();
				if ((t < 0 || t >= waitBack) && GetTickCount64() < waitBackUntil)
				{
					waitBack = (std::max)(waitBack, t);
					return;
				}
				Coop::Log("qa: level.time %d after %d: %s", t, waitBack, t >= 0 && t < waitBack ? "reloaded" : "NOT reloaded (timeout)");
				waitBack = -1;
			}
			if (waitMenu >= 0)
			{
				const int type = *reinterpret_cast<int*>(0x1E209B4); // g_currentMenuType (5 = pregame / briefing)
				if (type != waitMenu && GetTickCount64() < waitMenuUntil)
					return;
				Coop::Log("qa: menu type %d %s", type, type == waitMenu ? "reached" : "NOT reached (timeout)");
				waitMenu = -1;
			}
			if (!waitDvar.empty())
			{
				const auto* d = Dvars::Functions::Dvar_FindVar(waitDvar.c_str());
				std::string value;
				if (d && d->type == Game::dvar_type::string && d->current.string)
					value = d->current.string;
				else if (d && d->type == Game::dvar_type::integer)
					value = std::to_string(d->current.integer);
				else if (d && d->type == Game::dvar_type::boolean)
					value = d->current.enabled ? "1" : "0";
				if (value != waitDvarValue && GetTickCount64() < waitDvarUntil)
					return;
				Coop::Log("qa: dvar %s = \"%s\" %s", waitDvar.c_str(), value.c_str(), value == waitDvarValue ? "reached" : "NOT reached (timeout)");
				waitDvar.clear();
			}
			const std::string line = steps[next++];
			if (line.rfind("waitdvar ", 0) == 0)
			{
				std::istringstream in(line.substr(9));
				ULONGLONG timeout = 120000;
				in >> waitDvar >> waitDvarValue >> timeout;
				waitDvarUntil = GetTickCount64() + timeout;
				Coop::Log("qa: wait for dvar %s = %s", waitDvar.c_str(), waitDvarValue.c_str());
				return;
			}
			if (line.rfind("waitmenu ", 0) == 0)
			{
				waitMenu = std::atoi(line.c_str() + 9);
				waitMenuUntil = GetTickCount64() + 120000;
				Coop::Log("qa: wait for menu type %d", waitMenu);
				return;
			}
			if (line.rfind("logdvar ", 0) == 0)
			{
				// the value of a dvar into coop.log (a script's first setdvar of a new dvar is not in the console log)
				const std::string name = line.substr(8);
				const auto* d = Dvars::Functions::Dvar_FindVar(name.c_str());
				std::string value = "(none)";
				if (d && d->type == Game::dvar_type::string && d->current.string)
					value = d->current.string;
				else if (d && d->type == Game::dvar_type::integer)
					value = std::to_string(d->current.integer);
				else if (d && d->type == Game::dvar_type::boolean)
					value = d->current.enabled ? "1" : "0";
				else if (d && d->type == Game::dvar_type::value)
					value = Utils::String::VA("%g", d->current.value);
				Coop::Log("qa: dvar %s is \"%s\"", name.c_str(), value.c_str());
				return;
			}
			if (line.rfind("wait ", 0) == 0)
			{
				waitUntil = GetTickCount64() + std::strtoul(line.c_str() + 5, nullptr, 10);
				return;
			}
			if (line.rfind("waitreload", 0) == 0)
			{
				const unsigned long ms = line.size() > 11 ? std::strtoul(line.c_str() + 11, nullptr, 10) : 0;
				waitBack = (std::max)(LevelTimeIfRunning(), 0);
				waitBackUntil = GetTickCount64() + (ms ? ms : 60000);
				Coop::Log("qa: wait for a reload (level.time %d now)", waitBack);
				return;
			}
			if (line.rfind("waitlevel ", 0) == 0)
			{
				waitLevel = std::atoi(line.c_str() + 10);
				Coop::Log("qa: wait for level.time %d", waitLevel);
				return;
			}
			Coop::Log("qa: %s", line.c_str());
			Game::Cbuf_AddText(0, (line + "\n").c_str());
			if (next >= steps.size())
				Coop::Log("qa: done");
		}
	}

	void CoopQA::Install()
	{
		char path[MAX_PATH] = {};
		if (!GetEnvironmentVariableA("COD4COOP_QA", path, sizeof(path)) || !path[0])
			return;
		std::ifstream f(path);
		std::string line;
		while (std::getline(f, line))
		{
			while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
				line.pop_back();
			if (line.empty() || line[0] == '#')
				continue;
			steps.push_back(line);
		}
		Coop::Log("qa: %zu steps from %s", steps.size(), path);
		Command::Add("coop_qa_key", [](Command::Params* params)
		{
			struct Key
			{
				const char* name;
				WPARAM vk;
				LPARAM scan; // the scan code and the extended key flag, as the game's MapKey reads them
			};
			static const Key keys[] = { { "esc", VK_ESCAPE, 0x01 }, { "up", VK_UP, 0x48 | 0x100 }, { "down", VK_DOWN, 0x50 | 0x100 },
				{ "enter", VK_RETURN, 0x1c } };
			const char* name = params->size() > 1 ? params->get(1) : "";
			const int count = params->size() > 2 ? std::max(1, std::min(20, std::atoi(params->get(2)))) : 1;
			for (const Key& k : keys)
				if (!_stricmp(k.name, name))
				{
					HWND h = Window::GetWindow();
					for (int i = 0; i < count && h; i++)
					{
						PostMessageA(h, WM_KEYDOWN, k.vk, 1 | (k.scan << 16));
						PostMessageA(h, WM_KEYUP, k.vk, 1 | (k.scan << 16) | (3u << 30));
					}
					Coop::Log("qa: key %s pressed %d time(s)", k.name, count);
					return;
				}
			Coop::Log("qa: coop_qa_key: unknown key \"%s\" (esc, up, down, enter)", name);
		});
		// coop_qa_toast <n>: IW3SP-MOD's "achievement earned" box for achievement n, as it is shown when one is earned, without
		// giving it (nothing is written to achievements.bin): for a frame of its text's size
		Command::Add("coop_qa_toast", [](Command::Params* params)
		{
			const int id = params->size() > 1 ? std::max(0, std::min(37, std::atoi(params->get(1)))) : 1;
			Game::Material* material = Game::DB_FindXAssetHeader(Game::ASSET_TYPE_MATERIAL, Utils::String::VA("trophy_%d", id)).material;
			const std::string title = Game::UI_SafeTranslateString("ACHIEVEMENT_EARNED");
			const std::string name = Game::UI_SafeTranslateString(Utils::String::VA("ACHIEVEMENT_NAME_%i", id)); // (Achievements::GetAchievementName)
			Toast::Show(material, title, name, 4000, true);
			Coop::Log("qa: toast %d: \"%s\" / \"%s\"; objectiveFont %d unit(s) per pixel, height %d; bigFont %d, height %d", id, title.c_str(),
				name.c_str(), Fonts::UnitsPerPixel(Game::sharedUiInfo->assets.objectiveFont), Game::sharedUiInfo->assets.objectiveFont->pixelHeight,
				Fonts::UnitsPerPixel(Game::sharedUiInfo->assets.bigFont), Game::sharedUiInfo->assets.bigFont->pixelHeight);
		});
		Scheduler::Loop([]
		{
			if (!started)
			{
				started = true;
				Coop::Log("qa: start");
			}
			Step();
		}, Scheduler::Pipeline::MAIN);
	}
}
