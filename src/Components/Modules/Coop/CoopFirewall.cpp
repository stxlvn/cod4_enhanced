#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLobby.hpp"
#include "CoopMenus.hpp"
#include "CoopFirewall.hpp"

// Windows Firewall, the in-game way (MW2 Enhanced's src/firewall.c): the first time this PC holds a lobby as host in a run, a
// hidden PowerShell checks whether the game's exe may receive UDP (cod4coop\cod4coop-firewall.ps1 -Check, no administrator
// rights: enabled inbound rules for that exe allow UDP on every network profile, Radmin VPN and the like being Public, and none
// blocks it; Windows adds block rules when its own "Allow access?" prompt was cancelled). If not, the popup coop_firewall asks
// (in the menus only, never over a level); "Yes" runs the script with administrator rights (one UAC prompt) to remove the block
// rules and add (or repair) the mod's allow rule for this exe. What the script found (cod4coop\firewall-check.txt,
// firewall-apply.txt) goes into coop.log.
// QA runs (COD4COOP_QA set) skip the automatic check and the popup unless the dvar coop_qa_firewall is 1; "coop_firewall_check"
// runs the check alone (it only reads).

namespace Components
{
	namespace
	{
		volatile LONG checkState = 0; // 0 not yet, 1 running, 2 fine, 3 blocked or no rule, 4 could not be read
		volatile LONG popupWanted = 0;
		volatile LONG stateShown = 0;
		// the check's thread logs through here: Coop::Log prints to the game's console too, the main thread's (Flush)
		std::mutex logLock;
		std::vector<std::string> logLines;

		void Say(_Printf_format_string_ const char* fmt, ...)
		{
			char buf[600];
			va_list ap;
			va_start(ap, fmt);
			vsnprintf(buf, sizeof(buf), fmt, ap);
			va_end(ap);
			std::lock_guard<std::mutex> g(logLock);
			logLines.emplace_back(buf);
		}

		// main thread
		void Flush()
		{
			std::vector<std::string> lines;
			{
				std::lock_guard<std::mutex> g(logLock);
				lines.swap(logLines);
			}
			for (const auto& l : lines)
				Coop::Log("%s", l.c_str());
			const LONG s = checkState;
			if (s >= 2 && InterlockedExchange(&stateShown, s) != s)
				Dvars::Functions::Dvar_SetStringByName("coop_firewall_state", std::to_string(s).c_str()); // (QA)
		}
		char gameDir[MAX_PATH] = {}, exePath[MAX_PATH] = {};

		void Paths()
		{
			if (exePath[0])
				return;
			GetModuleFileNameA(nullptr, exePath, MAX_PATH);
			lstrcpynA(gameDir, exePath, MAX_PATH);
			if (char* slash = std::strrchr(gameDir, '\\'))
				slash[1] = 0;
		}

		std::string ReportPath(const char* file)
		{
			return std::string(gameDir) + "cod4coop\\" + file;
		}

		DWORD RunScript(const char* mode, bool elevated)
		{
			char args[2 * MAX_PATH + 160];
			snprintf(args, sizeof(args),
				"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"%scod4coop\\cod4coop-firewall.ps1\" -Exe \"%s\" %s",
				gameDir, exePath, mode);
			SHELLEXECUTEINFOA info{};
			info.cbSize = sizeof(info);
			info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NO_CONSOLE;
			info.lpVerb = elevated ? "runas" : "open";
			info.lpFile = "powershell.exe";
			info.lpParameters = args;
			info.nShow = SW_HIDE;
			if (!ShellExecuteExA(&info) || !info.hProcess)
				return static_cast<DWORD>(-1); // also: UAC declined
			WaitForSingleObject(info.hProcess, 60000);
			DWORD code = static_cast<DWORD>(-1);
			GetExitCodeProcess(info.hProcess, &code);
			CloseHandle(info.hProcess);
			return code;
		}

		// the script's report (one finding a line) into the log; an old report is never logged as this run's
		void LogReport(const char* file)
		{
			std::ifstream f(ReportPath(file));
			std::string line;
			for (int n = 0; n < 40 && std::getline(f, line); n++)
			{
				while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
					line.pop_back();
				// (the script writes UTF-8 with a BOM)
				if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF && static_cast<unsigned char>(line[1]) == 0xBB)
					line.erase(0, 3);
				if (!line.empty())
					Say("firewall:   %s", line.c_str());
			}
		}

		DWORD WINAPI CheckThread(LPVOID fix)
		{
			if (fix)
			{
				DeleteFileA(ReportPath("firewall-apply.txt").c_str());
				const DWORD r = RunScript("-Apply", true);
				Say("firewall: fix %s", r == 0 ? "done" : r == static_cast<DWORD>(-1) ? "not done (administrator rights not given?)" :
					"not done (the rule could not be made)");
				if (r != static_cast<DWORD>(-1))
					LogReport("firewall-apply.txt");
			}
			DeleteFileA(ReportPath("firewall-check.txt").c_str());
			const DWORD code = RunScript("-Check", false);
			InterlockedExchange(&checkState, code == 0 ? 2 : code == 1 ? 3 : 4);
			Say("firewall: %s", code == 0 ? "the game may receive co-op traffic" : code == 1 ? "the game is blocked or has no rule for every network" :
				"the firewall could not be checked");
			LogReport("firewall-check.txt");
			if (code == 1 && !fix) // the popup only when the fix can help: not when the rules could not be read
				InterlockedExchange(&popupWanted, 1);
			return 0;
		}

		void StartCheck(bool fix)
		{
			Paths();
			InterlockedExchange(&checkState, 1);
			InterlockedExchange(&stateShown, 0);
			if (HANDLE t = CreateThread(nullptr, 0, CheckThread, fix ? reinterpret_cast<LPVOID>(1) : nullptr, 0, nullptr))
				CloseHandle(t);
		}

		bool QaRun()
		{
			char v[8];
			return GetEnvironmentVariableA("COD4COOP_QA", v, sizeof(v)) > 0;
		}

		bool LevelRunning()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			return running && running->current.enabled;
		}
	}

	void CoopFirewall::Install()
	{
		// the popup's Yes
		Command::Add("coop_firewall_fix", [](Command::Params*) { StartCheck(true); });
		// QA (and by hand): the check alone, its result in coop.log and coop_firewall_state (2 fine, 3 blocked, 4 not read)
		Command::Add("coop_firewall_check", [](Command::Params*)
		{
			if (checkState != 1)
				StartCheck(false);
		});

		Scheduler::Loop([]
		{
			Flush();
			static const bool qa = QaRun();
			if (qa)
			{
				const auto* on = Dvars::Functions::Dvar_FindVar("coop_qa_firewall"); // (QA: the automatic way, firewall_auto_one)
				if (!on || !on->current.string || on->current.string[0] != '1')
					return;
			}
			const bool hosting = CoopLobby::Hosting();
			if (Utils::IsWineEnvironment())
			{
				// Linux: there is no Windows Firewall, and Wine's powershell.exe is a stand-in that does nothing and says it went well:
				// asked, it would let the mod write "the game may receive co-op traffic" about a firewall nobody looked at
				if (hosting && InterlockedCompareExchange(&checkState, 2, 0) == 0)
					Coop::Log("firewall: under Wine the Windows Firewall is not checked; if this Linux has a firewall of its own (ufw, "
						"firewalld), it has to let the co-op port in (UDP 28960)");
				return;
			}
			if (hosting && checkState == 0)
				StartCheck(false);
			// (over the menus only: never in a level; a popup that is up already is left alone)
			if (hosting && popupWanted && !LevelRunning() && Game::Key_IsCatcherActive(Game::KEYCATCH_UI) && !CoopMenus::ErrorShown())
			{
				InterlockedExchange(&popupWanted, 0);
				Command::Execute("openmenu coop_firewall", false);
				Coop::Log("firewall: asked to fix it (popup)");
			}
		}, Scheduler::Pipeline::MAIN, 500ms);
	}
}
