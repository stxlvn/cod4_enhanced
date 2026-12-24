#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLobby.hpp"
#include "CoopMenus.hpp"
#include "CoopStartGuard.hpp"

// The guard of the game's start, after MW2 Enhanced's natguard.c (its DirectX 11 / 12 renderers).
//
// Some options take effect at the start of the renderer (dxwrapper and what it does, Direct3D 9Ex, large shadow maps, a lot of
// anti-aliasing) or load a DLL there (SDL). Where one of them does not get along with a driver or an overlay the game died at every
// start, and the way out was the player's config file. So the start is marked in cod4coop\start.ini before the renderer starts, and
// the mark goes when enough pictures were shown, or when the game quits by itself. A mark found at a start is a start that failed:
// - once: what is more than the game's own (EXTRAS) goes back to its default;
// - again right after it: dxwrapper and SDL are turned off too (BASICS), which are on by default.
// The options stay off (they are saved), and a note over the main menu names them: the player turns them on again on the Enhanced
// page. One failed start with every option at its default changes nothing: it may have been a power cut.

namespace Components
{
	namespace
	{
		constexpr const char* SECTION = "start";
		constexpr int GOOD_FRAMES = 120;
		constexpr ULONGLONG GOOD_MS = 5000;

		struct Option
		{
			const char* dvar;
			int most;          // more than this is turned down to it
			const char* text;  // its name in the menus (cod4coop.str), or a text of its own
		};
		constexpr Option EXTRAS[] = {
			{ "coop_dxw_flip", 0, "COOP_ENH_LOWLAT" },
			{ "coop_dxw_aniso", 0, "COOP_ENH_ANISO" },
			{ "coop_sunshadow", 0, "COOP_ENH_SUNSHADOW" },
			{ "r_d3d9ex", 0, "r_d3d9ex" },
			{ "r_increaseRenderBuffers", 0, "r_increaseRenderBuffers" },
			{ "r_aaSamples", 4, "r_aaSamples" },
		};
		constexpr Option BASICS[] = {
			{ "coop_dxwrapper", 0, "COOP_ENH_DXWRAPPER" },
			{ "coop_sdl_pads", 0, "coop_sdl_pads" },
		};

		std::string file;          // <game dir>\cod4coop\start.ini
		bool begun = false, good = false;
		ULONGLONG begunAt = 0;
		int frames = 0;
		std::vector<const char*> turnedOff; // their names, for the note

		std::string Read(const char* key)
		{
			char v[64] = {};
			GetPrivateProfileStringA(SECTION, key, "", v, sizeof(v), file.c_str());
			return v;
		}

		bool Write(const char* key, const std::string& value) // (empty: the key goes)
		{
			return WritePrivateProfileStringA(SECTION, key, value.empty() ? nullptr : value.c_str(), file.c_str()) != 0;
		}

		std::string Born(HANDLE process)
		{
			FILETIME born{}, a{}, b{}, c{};
			if (!GetProcessTimes(process, &born, &a, &b, &c))
				return {};
			return std::format("{:08x}{:08x}", born.dwHighDateTime, born.dwLowDateTime);
		}

		// the mark is of another copy of the game from this folder that is starting right now
		bool StarterRuns()
		{
			const DWORD pid = std::strtoul(Read("pid").c_str(), nullptr, 10);
			const std::string born = Read("born");
			if (!pid || born.empty() || pid == GetCurrentProcessId())
				return false;
			const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
			if (!p)
				return false;
			const bool runs = WaitForSingleObject(p, 0) == WAIT_TIMEOUT && Born(p) == born;
			CloseHandle(p);
			return runs;
		}

		void ClearMark()
		{
			Write("pid", "");
			Write("born", "");
		}

		int Value(const Game::dvar_s* d)
		{
			switch (d->type)
			{
			case Game::dvar_type::boolean: return d->current.enabled ? 1 : 0;
			case Game::dvar_type::integer:
			case Game::dvar_type::enumeration: return d->current.integer;
			case Game::dvar_type::string: return d->current.string ? std::atoi(d->current.string) : 0;
			default: return 0;
			}
		}

		void TurnDown(const Option& o)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(o.dvar);
			if (!d || Value(d) <= o.most)
				return;
			Coop::Log("start guard: %s %d -> %d", o.dvar, Value(d), o.most);
			Dvars::Functions::Dvar_SetFromStringByName(o.dvar, std::to_string(o.most).c_str());
			turnedOff.push_back(o.text);
		}

		// QA (with COD4COOP_QA only): COD4COOP_QA_STARTFAIL=<crash|hang|kill>:<dvar>: the start fails so while that option is on
		void QaFail()
		{
			char qa[8], v[80];
			const DWORD n = GetEnvironmentVariableA("COD4COOP_QA_STARTFAIL", v, sizeof(v));
			if (!n || n >= sizeof(v) || !GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
				return;
			const std::string what = v;
			const size_t colon = what.find(':');
			if (colon == std::string::npos)
				return;
			const auto* d = Dvars::Functions::Dvar_FindVar(what.c_str() + colon + 1);
			if (!d || !Value(d))
				return;
			Coop::Log("start guard: QA: this start fails (%s)", what.c_str());
			if (what[0] == 'c')
				*reinterpret_cast<volatile int*>(16) = 1;
			else if (what[0] == 'h')
				Sleep(INFINITE);
			else
				TerminateProcess(GetCurrentProcess(), 1);
		}

		void Frame()
		{
			if (!begun || good)
				return;
			if (++frames == 20)
				QaFail();
			if (frames < GOOD_FRAMES || GetTickCount64() - begunAt < GOOD_MS)
				return;
			good = true;
			if (std::strtoul(Read("pid").c_str(), nullptr, 10) == GetCurrentProcessId())
				ClearMark();
			Write("failed", "");
		}

		void Note()
		{
			static ULONGLONG since = 0;
			if (turnedOff.empty())
				return;
			if (!CoopLobby::AtMainMenu() || CoopMenus::PopupShown())
			{
				since = 0;
				return;
			}
			if (!since)
				since = GetTickCount64();
			if (GetTickCount64() - since < 1500)
				return;
			// three lines of the popup, about 44 characters each
			std::string lines[3];
			size_t at = 0;
			for (size_t i = 0; i < turnedOff.size(); i++)
			{
				std::string name = std::strncmp(turnedOff[i], "COOP_", 5) ? turnedOff[i] : CoopLobby::Tr(turnedOff[i]);
				while (!name.empty() && name.back() == '*')
					name.pop_back();
				if (i + 1 < turnedOff.size())
					name += ",";
				if (!lines[at].empty() && at < 2 && lines[at].size() + name.size() > 44)
					at++;
				lines[at] += (lines[at].empty() ? "" : " ") + name;
			}
			for (int i = 0; i < 3; i++)
				Dvars::Functions::Dvar_SetStringByName(Utils::String::VA("ui_coop_start_%d", i + 1), lines[i].c_str());
			Coop::Log("start guard: the main menu says what was turned off (%zu option(s))", turnedOff.size());
			turnedOff.clear();
			Command::Execute("openmenu coop_start_note", false);
		}
	}

	void CoopStartGuard::Begin()
	{
		if (begun) // (a vid_restart: the renderer has started before)
			return;
		begun = true;
		begunAt = GetTickCount64();
		char path[MAX_PATH] = {};
		GetModuleFileNameA(nullptr, path, MAX_PATH);
		file = path;
		file = file.substr(0, file.find_last_of('\\') + 1) + "cod4coop\\start.ini";

		if (!Read("pid").empty() && !StarterRuns())
		{
			const int failed = std::atoi(Read("failed").c_str()) + 1;
			Coop::Log("start guard: the last start did not get to its first pictures (a crash, a hang, or the game was ended); %d in a row", failed);
			for (const Option& o : EXTRAS)
				TurnDown(o);
			if (failed > 1)
				for (const Option& o : BASICS)
					TurnDown(o);
			if (turnedOff.empty())
				Coop::Log("start guard: nothing to turn off%s", failed > 1 ? ": every option that takes effect at the start is off" : " (once with the options at their defaults may be an accident)");
			Write("failed", std::to_string(failed));
		}
		Write("born", Born(GetCurrentProcess()));
		if (!Write("pid", std::to_string(GetCurrentProcessId())))
			Coop::Log("start guard: cod4coop\\start.ini cannot be written (error %lu): a start that fails is not noticed", GetLastError());
	}

	void CoopStartGuard::Exit(bool quit)
	{
		// (closed by the player within the first seconds: no failure. Win32 file calls only: the process is ending)
		if (begun && !good && quit && std::strtoul(Read("pid").c_str(), nullptr, 10) == GetCurrentProcessId())
			ClearMark();
	}

	bool CoopStartGuard::Started()
	{
		return good;
	}

	void CoopStartGuard::Install()
	{
		Events::OnDvarInit([]
		{
			Dvars::Register::Dvar_RegisterString("ui_coop_start_1", "Co-op: what the start guard turned off, line 1", "", Game::none);
			Dvars::Register::Dvar_RegisterString("ui_coop_start_2", "Co-op: what the start guard turned off, line 2", "", Game::none);
			Dvars::Register::Dvar_RegisterString("ui_coop_start_3", "Co-op: what the start guard turned off, line 3", "", Game::none);
		});
		Scheduler::Loop(Frame, Scheduler::Pipeline::MAIN);
		Scheduler::Loop(Note, Scheduler::Pipeline::MAIN, 200ms);
	}
}
