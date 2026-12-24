#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLobby.hpp"
#include "CoopMenus.hpp"
#include "CoopTexts.hpp"
#include "CoopUpdate.hpp"
#include "CoopUpdateCore.hpp"

#include <atomic>

// The mod's updates from the game itself (MW2 Enhanced's src/update.c).
//
// At start, 3 s after the game is up, a thread asks GitHub for the repository's newest release (one HTTPS request with nothing
// about the player but the mod's version; the Options row "Enable autoupdate", iw3sp_auto_update 0, turns it off). When its
// version is newer than this build's, the main menu shows the popup coop_update: "Update" downloads the mod's archive
// (cod4_enhanced-<version>.zip), checks it against the SHA-256 GitHub gives for it and the release's own <archive>.sha256 (both
// must agree), unpacks it into cod4coop\update\staging, then, at the main menu, moves each file into place. A file in use
// (game.dll, SDL3.dll) is renamed out of the way first (cod4coop\update\old, emptied at the next start), so nothing waits for the
// game to quit; a step that fails puts every file back. The archive's manifest (cod4coop\release.txt) lists its files: one that
// the previous release had and this one has not is moved out too, when nobody changed it. Then the game starts again on request.
// Never: a file outside the mod's own places, a draft, a pre-release (the nightly builds), an archive without a checksum. A build
// between releases (git describe's tail, or a nightly) is offered nothing.
//
// Console: coop_update (check now and say what was found; the About page's button does it too). QA: COD4COOP_UPDATE_URL=<a
// release's JSON> (plain http allowed then: a local test server), COD4COOP_UPDATE_AS=<version> (pretend to be that version),
// COD4COOP_QA_NEXT=<steps file> (the QA steps of the game that Restart starts). A QA run without the URL asks nobody at the start.

namespace Components
{
	namespace
	{
		namespace fs = std::filesystem;
		using namespace CoopUpdateCore;

		const char* const API_URL = "https://api.github.com/repos/stxlvn/cod4_enhanced/releases/latest";
		const char* const DOWNLOAD_URL = "https://github.com/stxlvn/cod4_enhanced/releases/download/";
		constexpr size_t MAX_ARCHIVE = 64u * 1024 * 1024;
		constexpr size_t MAX_FILES = 1024;

		enum State { IDLE, CHECKING, AVAILABLE, NEWEST, DEV, NO_ANSWER, WORKING, DONE, FAILED };
		enum Popup { POPUP_ASK = 1, POPUP_WORKING, POPUP_DONE, POPUP_NOTE }; // ui_coop_upd_state
		std::atomic<int> state{ IDLE };
		std::atomic<int> percent{ 0 };
		std::atomic<bool> placing{ false };            // the files go in (after the download)
		std::atomic<bool> checking{ false }, manual{ false }, atMenu{ false };
		std::atomic<ULONGLONG> menuTickAt{ 0 };
		// The files go in while the game's main thread stands still at the main menu: it gives the word (placeGate 2) and waits
		// until they are in (3). Placed beside a running menu, a mission or a lobby could start half way through them (the
		// thread checked the menu once, then took seconds), and quitting then left half of the old files and half of the new.
		std::atomic<int> placeGate{ 0 }; // 0 nothing, 1 the thread waits for the word, 2 placing, 3 done
		std::atomic<const char*> failKey{ nullptr };   // the text key of why the update was not installed

		struct Asset
		{
			std::string name, url, sha256;
			long long size = -1;
		};
		struct Release
		{
			std::string tag;
			bool draft = false, prerelease = false;
			std::vector<Asset> assets;

			const Asset* Find(const std::string& name) const
			{
				for (const Asset& a : assets)
				{
					if (a.name == name)
						return &a;
				}
				return nullptr;
			}
		};
		std::mutex relLock;
		Release rel; // the release on offer (under relLock)

		// the threads log through here: Coop::Log prints to the game's console too, the main thread's (Flush)
		std::mutex logLock;
		std::vector<std::string> logLines;

		void Say(_Printf_format_string_ const char* fmt, ...)
		{
			char buf[900];
			va_list ap;
			va_start(ap, fmt);
			vsnprintf(buf, sizeof(buf), fmt, ap);
			va_end(ap);
			std::lock_guard<std::mutex> g(logLock);
			logLines.emplace_back(buf);
		}

		void Flush()
		{
			std::vector<std::string> lines;
			{
				std::lock_guard<std::mutex> g(logLock);
				lines.swap(logLines);
			}
			for (const auto& l : lines)
				Coop::Log("%s", l.c_str());
		}

		std::string Env(const char* name)
		{
			char v[1024];
			const DWORD n = GetEnvironmentVariableA(name, v, sizeof(v));
			return n > 0 && n < sizeof(v) ? std::string(v, n) : "";
		}

		// this build's version
		const std::string& ThisVersion()
		{
			static const std::string v = !Env("COD4COOP_QA").empty() && !Env("COD4COOP_UPDATE_AS").empty() ? Env("COD4COOP_UPDATE_AS") : GIT_DESCRIBE;
			return v;
		}

		// a local test server's address instead of GitHub's (QA runs only)
		const std::string& TestUrl()
		{
			static const std::string v = Env("COD4COOP_QA").empty() ? "" : Env("COD4COOP_UPDATE_URL");
			return v;
		}

		std::string WithoutV(const std::string& tag)
		{
			return !tag.empty() && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
		}

		const fs::path& GameDir()
		{
			static const fs::path dir = []
			{
				wchar_t exe[MAX_PATH * 2] = {};
				GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)) - 1);
				return fs::path(exe).parent_path();
			}();
			return dir;
		}

		fs::path UpdateDir()
		{
			return GameDir() / "cod4coop" / "update";
		}

		// ---- files

		bool ReadAll(const fs::path& p, std::string& out, size_t max)
		{
			out.clear();
			std::error_code ec;
			const auto size = fs::file_size(p, ec);
			if (ec || size > max)
				return false;
			std::ifstream f(p, std::ios::binary);
			out.resize(static_cast<size_t>(size));
			return f && (size == 0 || f.read(out.data(), static_cast<std::streamsize>(size)));
		}

		bool WriteAll(const fs::path& p, const std::string& data)
		{
			std::error_code ec;
			fs::create_directories(p.parent_path(), ec);
			std::ofstream f(p, std::ios::binary | std::ios::trunc);
			f.write(data.data(), static_cast<std::streamsize>(data.size()));
			f.flush();
			return static_cast<bool>(f);
		}

		// every file under a folder of ours; one in use stays for the next start
		void ClearFolder(const fs::path& dir)
		{
			std::error_code ec;
			std::vector<fs::path> files, dirs;
			for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
				(it->is_directory(ec) ? dirs : files).push_back(it->path());
			for (const auto& f : files)
			{
				SetFileAttributesW(f.c_str(), FILE_ATTRIBUTE_NORMAL);
				DeleteFileW(f.c_str());
			}
			for (auto it = dirs.rbegin(); it != dirs.rend(); ++it)
				RemoveDirectoryW(it->c_str());
			RemoveDirectoryW(dir.c_str());
		}

		// out of the way, into cod4coop\update\old: a file in use can be renamed on its drive, not written
		bool MoveOut(const fs::path& target, fs::path& moved)
		{
			static std::atomic<int> count{ 0 };
			std::error_code ec;
			const fs::path dir = UpdateDir() / "old";
			fs::create_directories(dir, ec);
			moved = dir / (std::to_wstring(++count) + L"_" + target.filename().wstring());
			SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
			return MoveFileExW(target.c_str(), moved.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
		}

		// ---- the network

		bool HttpGet(const std::string& url, size_t max, std::string& out, size_t expect = 0)
		{
			out.clear();
			const bool secure = url.rfind("https://", 0) == 0;
			if (!secure && TestUrl().empty())
			{
				Say("update: refused an address that is not https");
				return false;
			}
			const std::string agent = "cod4_enhanced-updater/" + ThisVersion();
			const HINTERNET net = InternetOpenA(agent.c_str(), INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
			if (!net)
				return false;
			DWORD ms = 15000;
			InternetSetOptionA(net, INTERNET_OPTION_CONNECT_TIMEOUT, &ms, sizeof(ms));
			ms = 30000;
			InternetSetOptionA(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &ms, sizeof(ms));
			const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_AUTH |
				INTERNET_FLAG_NO_UI | (secure ? INTERNET_FLAG_SECURE : 0);
			bool ok = false;
			const HINTERNET req = InternetOpenUrlA(net, url.c_str(), nullptr, 0, flags, 0); // (a redirect to plain http is an error)
			if (!req)
				Say("update: no answer from %s (error %lu)", url.c_str(), GetLastError());
			else
			{
				DWORD status = 0, size = sizeof(status);
				HttpQueryInfoA(req, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, nullptr);
				if (status != 200)
					Say("update: %s answered HTTP %lu", url.c_str(), status);
				else
				{
					std::vector<char> buf(64 * 1024);
					for (;;)
					{
						DWORD got = 0;
						if (!InternetReadFile(req, buf.data(), static_cast<DWORD>(buf.size()), &got))
						{
							Say("update: %s broke off after %zu bytes (error %lu)", url.c_str(), out.size(), GetLastError());
							break;
						}
						if (!got)
						{
							ok = true;
							break;
						}
						if (out.size() + got > max)
						{
							Say("update: %s is larger than %zu bytes", url.c_str(), max);
							break;
						}
						out.append(buf.data(), got);
						if (expect)
							percent = static_cast<int>(out.size() >= expect ? 100 : out.size() * 100ull / expect);
					}
				}
				InternetCloseHandle(req);
			}
			InternetCloseHandle(net);
			return ok;
		}

		std::string Lower(std::string s)
		{
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		bool IsSha(const std::string& s)
		{
			return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
		}

		// GitHub's "get a release" answer
		bool ParseRelease(const std::string& text, Release& out)
		{
			out = {};
			const auto j = nlohmann::json::parse(text, nullptr, false);
			if (!j.is_object())
				return false;
			const auto flag = [&j](const char* key) { return j.contains(key) && j[key].is_boolean() && j[key].get<bool>(); };
			const auto str = [](const nlohmann::json& o, const char* key)
			{
				return o.contains(key) && o[key].is_string() ? o[key].get<std::string>() : std::string();
			};
			out.tag = str(j, "tag_name");
			// (the tag goes into a file name, a log line and the popup)
			if (out.tag.empty() || out.tag.size() > 40 || out.tag.find_first_not_of(
				"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-_") != std::string::npos)
				return false;
			out.draft = flag("draft");
			out.prerelease = flag("prerelease");
			if (j.contains("assets") && j["assets"].is_array())
			{
				for (const auto& a : j["assets"])
				{
					if (!a.is_object())
						continue;
					Asset x;
					x.name = str(a, "name");
					x.url = str(a, "browser_download_url");
					const std::string digest = Lower(str(a, "digest"));
					if (digest.rfind("sha256:", 0) == 0 && IsSha(digest.substr(7)))
						x.sha256 = digest.substr(7);
					if (a.contains("size") && a["size"].is_number_integer())
						x.size = a["size"].get<long long>();
					out.assets.push_back(std::move(x));
				}
			}
			return true;
		}

		std::string ArchiveName(const std::string& tag)
		{
			return "cod4_enhanced-" + WithoutV(tag) + ".zip";
		}

		// ---- the check

		int Check()
		{
			std::string text;
			Release r;
			if (!HttpGet(TestUrl().empty() ? API_URL : TestUrl(), 1u << 20, text))
				return NO_ANSWER;
			if (!ParseRelease(text, r))
			{
				Say("update: the answer is not a release");
				return NO_ANSWER;
			}
			Version mine, theirs;
			if (!ParseVersion(ThisVersion(), mine) || mine.dev)
			{
				Say("update: this build %s is between releases (the newest is %s): nothing offered", ThisVersion().c_str(), r.tag.c_str());
				return DEV;
			}
			if (r.draft || r.prerelease || !ParseVersion(r.tag, theirs) || theirs.dev)
			{
				Say("update: the newest release %s is a draft, a pre-release or no version: left alone", r.tag.c_str());
				return NEWEST;
			}
			if (!Newer(theirs, mine))
			{
				Say("update: this build %s, the newest release %s: nothing newer", ThisVersion().c_str(), r.tag.c_str());
				return NEWEST;
			}
			if (!r.Find(ArchiveName(r.tag)))
			{
				Say("update: the release %s has no %s", r.tag.c_str(), ArchiveName(r.tag).c_str());
				return NEWEST;
			}
			Say("update: this build %s, the newest release %s: newer", ThisVersion().c_str(), r.tag.c_str());
			std::lock_guard<std::mutex> g(relLock);
			rel = std::move(r);
			return AVAILABLE;
		}

		void StartCheck()
		{
			const int s = state;
			if (s == WORKING || s == DONE || checking.exchange(true))
				return;
			state = CHECKING;
			std::thread([]
			{
				const int next = Check();
				int was = CHECKING;
				state.compare_exchange_strong(was, next);
				checking = false;
			}).detach();
		}

		// ---- the installation

		struct Job
		{
			std::string name;       // in the game folder
			fs::path staged, moved; // the unpacked file; where the file it replaces went (empty: there was none)
			bool done = false;
		};

		bool Fail(const char* key, const char* what)
		{
			Say("update: %s", what);
			failKey = key;
			return false;
		}

		// the archive, downloaded, checked and unpacked into the staging folder
		bool Stage(const Release& r, const fs::path& staging, std::vector<Job>& jobs)
		{
			const Asset* a = r.Find(ArchiveName(r.tag));
			if (!a)
				return Fail("T_UPD_E_ASSET", "the release has no archive");
			const Asset* sum = r.Find(a->name + ".sha256");
			for (const Asset* x : { a, sum })
			{
				if (x && TestUrl().empty() && x->url.rfind(DOWNLOAD_URL, 0) != 0)
					return Fail("T_UPD_E_ASSET", "the release's files are not at the repository's address");
			}
			std::string want = a->sha256;
			if (sum) // "<hex>  <name>"
			{
				std::string text;
				if (!HttpGet(sum->url, 4096, text))
					return Fail("T_UPD_E_NET", "the checksum file could not be downloaded");
				const std::string hex = Lower(text.substr(0, 64));
				if (!IsSha(hex) || (!want.empty() && want != hex))
					return Fail("T_UPD_E_HASH", "GitHub's digest and the release's checksum file differ");
				want = hex;
			}
			if (want.empty())
				return Fail("T_UPD_E_HASH", "the release gives no SHA-256 for the archive");
			std::string zip;
			if (!HttpGet(a->url, MAX_ARCHIVE, zip, a->size > 0 ? static_cast<size_t>(a->size) : 0))
				return Fail("T_UPD_E_NET", "the archive could not be downloaded");
			const std::string got = Sha256(zip);
			Say("update: %s: %zu bytes, SHA-256 %s", a->name.c_str(), zip.size(), got.c_str());
			if (got != want || (a->size > 0 && static_cast<long long>(zip.size()) != a->size))
				return Fail("T_UPD_E_HASH", "the archive's SHA-256 is not the release's");
			std::vector<ZipEntry> entries;
			if (!ZipList(zip, entries, MAX_FILES) || entries.empty())
				return Fail("T_UPD_E_ARCHIVE", "the archive's file list cannot be read");
			for (const ZipEntry& e : entries)
			{
				Job j;
				std::string data;
				if (!SafePath(e.path, j.name))
				{
					Say("update: %s is not a file the mod's archive may write", e.path.c_str());
					return Fail("T_UPD_E_ARCHIVE", "the archive has a file outside the mod's places");
				}
				if (!ZipExtract(zip, e, data))
					return Fail("T_UPD_E_ARCHIVE", "a file of the archive is damaged");
				j.staged = staging / j.name;
				if (!WriteAll(j.staged, data))
					return Fail("T_UPD_E_WRITE", "the staging folder cannot be written");
				jobs.push_back(std::move(j));
			}
			if (std::none_of(jobs.begin(), jobs.end(), [](const Job& j) { return !_stricmp(j.name.c_str(), "game.dll"); }))
				return Fail("T_UPD_E_ARCHIVE", "the archive has no game.dll");
			return true;
		}

		// cod4coop\release.txt: "<sha256> <path>" a line, after a first line that names the release
		std::vector<std::pair<std::string, std::string>> ReadManifest()
		{
			std::vector<std::pair<std::string, std::string>> out;
			std::string text, line;
			if (!ReadAll(GameDir() / "cod4coop" / "release.txt", text, 1u << 20))
				return out;
			std::istringstream in(text);
			while (std::getline(in, line))
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				std::string name;
				if (line.size() > 66 && line[64] == ' ' && IsSha(line.substr(0, 64)) && SafePath(line.substr(65), name))
					out.emplace_back(line.substr(0, 64), name);
			}
			return out;
		}

		bool Place(std::vector<Job>& jobs)
		{
			int changed = 0;
			for (Job& j : jobs)
			{
				const fs::path target = GameDir() / j.name;
				std::error_code ec;
				const bool there = fs::exists(target, ec);
				if (there)
				{
					std::string a, b;
					if (ReadAll(target, a, MAX_ARCHIVE) && ReadAll(j.staged, b, MAX_ARCHIVE) && a == b)
						continue;
				}
				fs::create_directories(target.parent_path(), ec);
				if (there && !MoveOut(target, j.moved))
				{
					Say("update: %s cannot be moved (error %lu)", j.name.c_str(), GetLastError());
					j.moved.clear();
					return Fail("T_UPD_E_WRITE", "a file of the mod cannot be replaced");
				}
				if (!MoveFileExW(j.staged.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
				{
					Say("update: %s cannot be put in place (error %lu)", j.name.c_str(), GetLastError());
					if (!j.moved.empty())
						MoveFileExW(j.moved.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING);
					return Fail("T_UPD_E_WRITE", "a file of the mod cannot be written");
				}
				j.done = true;
				changed++;
			}
			Say("update: %d files replaced or added, %d unchanged", changed, static_cast<int>(jobs.size()) - changed);
			return true;
		}

		void PutBack(std::vector<Job>& jobs)
		{
			for (auto j = jobs.rbegin(); j != jobs.rend(); ++j)
			{
				if (!j->done)
					continue;
				const fs::path target = GameDir() / j->name;
				fs::path tmp;
				MoveOut(target, tmp); // the new file out again
				if (!j->moved.empty() && !MoveFileExW(j->moved.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
					Say("update: %s could not be put back: it is in cod4coop\\update\\old", j->name.c_str());
			}
			Say("update: every file put back as it was");
		}

		bool DoInstall(const Release& r)
		{
			const fs::path staging = UpdateDir() / "staging";
			ClearFolder(staging);
			std::vector<Job> jobs;
			if (!Stage(r, staging, jobs))
				return false;
			const auto previous = ReadManifest(); // before it is replaced
			// the files go in while the main menu is up, never while a lobby or a level uses them (the menu's tick stops while a
			// level loads: an old "main menu" does not count)
			placing = true;
			placeGate = 1;
			while (placeGate != 2)
				Sleep(50);
			struct GateOpen
			{
				~GateOpen() { placeGate = 3; } // (whatever way this ends, the main thread goes on)
			} gateOpen;
			if (!Place(jobs))
			{
				PutBack(jobs);
				return false;
			}
			for (const auto& [sha, name] : previous)
			{
				bool kept = false;
				for (const Job& j : jobs)
					kept = kept || !_stricmp(j.name.c_str(), name.c_str());
				std::string data;
				fs::path moved;
				if (!kept && ReadAll(GameDir() / name, data, MAX_ARCHIVE) && Sha256(data) == sha && MoveOut(GameDir() / name, moved))
					Say("update: %s is no longer part of the mod: moved out", name.c_str());
			}
			WriteAll(UpdateDir() / "installed.txt", ThisVersion() + "\n" + r.tag + "\n");
			Say("update: %s installed", r.tag.c_str());
			return true;
		}

		void Go()
		{
			int was = AVAILABLE;
			if (!state.compare_exchange_strong(was, WORKING))
				return;
			failKey = nullptr;
			percent = 0;
			placing = false;
			Release r;
			{
				std::lock_guard<std::mutex> g(relLock);
				r = rel;
			}
			Coop::Log("update: installing %s", r.tag.c_str());
			std::thread([r]
			{
				const bool ok = DoInstall(r);
				ClearFolder(UpdateDir() / "staging");
				RemoveDirectoryW(UpdateDir().c_str()); // (when it is empty)
				state = ok ? DONE : FAILED;
			}).detach();
		}

		// the game again, the same exe and command line; the new process waits for this one to end (WaitForPrevious)
		void RestartNow(const char* who)
		{
			SetEnvironmentVariableA("COD4COOP_AFTER_PID", std::to_string(GetCurrentProcessId()).c_str());
			if (!Env("COD4COOP_QA").empty()) // (a QA run: the new game has its own steps and asks nobody again)
			{
				const std::string next = Env("COD4COOP_QA_NEXT");
				SetEnvironmentVariableA("COD4COOP_QA", next.empty() ? nullptr : next.c_str());
				SetEnvironmentVariableA("COD4COOP_QA_NEXT", nullptr);
				SetEnvironmentVariableA("COD4COOP_UPDATE_URL", nullptr);
				SetEnvironmentVariableA("COD4COOP_UPDATE_AS", nullptr);
			}
			wchar_t exe[MAX_PATH * 2] = {};
			GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)) - 1);
			std::wstring line = GetCommandLineW();
			STARTUPINFOW si{};
			si.cb = sizeof(si);
			PROCESS_INFORMATION pi{};
			if (CreateProcessW(exe, line.data(), nullptr, nullptr, FALSE, 0, nullptr, GameDir().c_str(), &si, &pi))
			{
				CloseHandle(pi.hThread);
				CloseHandle(pi.hProcess);
				Coop::Log("%s: restarting the game", who);
			}
			else
				Coop::Log("%s: the game could not be started again (error %lu): it quits, start it by hand", who, GetLastError());
			// (a moment later: the config file is written at a frame's end, and a setting changed with this command would be lost)
			Scheduler::Once([] { Command::Execute("quit", false); }, Scheduler::Pipeline::MAIN, 300ms);
		}

		void Restart()
		{
			if (state == DONE)
				RestartNow("update");
		}

		// ---- the popup

		void SetDvar(const char* name, const std::string& value)
		{
			Dvars::Functions::Dvar_SetStringByName(name, value.c_str());
		}

		std::string Text(const char* key, const std::string& a = "", const std::string& b = "")
		{
			const std::string f = CoopTexts::GameFormat(key, "ss");
			char buf[300];
			snprintf(buf, sizeof(buf), f.c_str(), a.c_str(), b.c_str());
			return buf;
		}

		void Show(Popup what, const std::string& l1, const std::string& l2 = "", const std::string& l3 = "")
		{
			SetDvar("ui_coop_upd_state", std::to_string(what));
			SetDvar("ui_coop_upd_1", l1);
			SetDvar("ui_coop_upd_2", l2);
			SetDvar("ui_coop_upd_3", l3);
			Command::Execute("openmenu coop_update", false);
		}

		void Tick()
		{
			Flush();
			static ULONGLONG menuSince = 0;
			const ULONGLONG now = GetTickCount64();
			if (!CoopLobby::AtMainMenu())
				menuSince = 0;
			else if (!menuSince)
				menuSince = now;
			atMenu = menuSince && now - menuSince > 1500; // (a moment after the menu came up)
			menuTickAt = now;
			if (placeGate == 1 && atMenu)
			{
				// one frame with "placing the files" on the popup, then this thread waits for them (60 s at most)
				static bool shown = false;
				if (!shown)
				{
					shown = true;
					SetDvar("ui_coop_upd_state", std::to_string(POPUP_WORKING));
					SetDvar("ui_coop_upd_1", Text("T_UPD_PLACING"));
					return;
				}
				placeGate = 2;
				const ULONGLONG since = GetTickCount64();
				while (placeGate != 3 && GetTickCount64() - since < 60000)
					Sleep(10);
				Coop::Log("update: the main thread waited %llu ms for the files", GetTickCount64() - since);
			}

			static bool asked = false, doneShown = false;
			const int s = state;
			std::string next;
			{
				std::lock_guard<std::mutex> g(relLock);
				next = WithoutV(rel.tag);
			}
			const std::string mine = WithoutV(ThisVersion());
			if (s == WORKING)
			{
				SetDvar("ui_coop_upd_1", placing ? Text("T_UPD_PLACING") : Text("T_UPD_LOADING", next, std::to_string(percent)));
				SetDvar("ui_coop_upd_2", "");
				SetDvar("ui_coop_upd_3", "");
			}
			if (!atMenu || CoopMenus::ErrorShown())
				return;
			switch (s)
			{
			case AVAILABLE:
			{
				const bool byHand = manual.exchange(false);
				if (asked && !byHand)
					break; // asked once a run ("Later")
				asked = true;
				Coop::Log("update: %s offered", next.c_str());
				Show(POPUP_ASK, Text("T_UPD_ASK1", next, mine), Text("T_UPD_ASK2"), Text("T_UPD_ASK3"));
				break;
			}
			case NEWEST:
			case DEV:
			case NO_ANSWER:
				if (!manual.exchange(false))
					break;
				if (s == NEWEST)
					Show(POPUP_NOTE, Text("T_UPD_NEWEST", mine));
				else if (s == DEV)
					Show(POPUP_NOTE, Text("T_UPD_DEV1"), Text("T_UPD_DEV2"));
				else
					Show(POPUP_NOTE, Text("T_UPD_NOANSWER1"), Text("T_UPD_NOANSWER2"));
				break;
			case DONE:
				if (doneShown)
					break;
				doneShown = true;
				Show(POPUP_DONE, Text("T_UPD_DONE1", next), Text("T_UPD_DONE2"));
				break;
			case FAILED:
			{
				const char* why = failKey;
				state = IDLE; // (coop_update tries again)
				Show(POPUP_NOTE, Text("T_UPD_FAIL1"), Text(why ? why : "T_UPD_E_WRITE"), Text("T_UPD_FAIL2"));
				break;
			}
			default:
				break;
			}
		}
	}

	void CoopUpdate::RestartGame(const char* who)
	{
		RestartNow(who);
	}

	void CoopUpdate::WaitForPrevious()
	{
		const std::string pid = Env("COD4COOP_AFTER_PID");
		if (pid.empty())
			return;
		SetEnvironmentVariableA("COD4COOP_AFTER_PID", nullptr);
		if (const HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, std::strtoul(pid.c_str(), nullptr, 10)))
		{
			WaitForSingleObject(h, 60000);
			CloseHandle(h);
		}
	}

	void CoopUpdate::Install()
	{
		Events::OnDvarInit([]
		{
			// (IW3SP-MOD's own name: its Options row "Enable autoupdate"; IW3SP-MOD's updater would put its own game.dll here)
			Dvars::Register::Dvar_RegisterBool("iw3sp_auto_update", "Ask GitHub at the start whether a newer version of the mod is out.", true,
				Game::saved);
		});
		Command::Add("coop_update", [](Command::Params*)
		{
			manual = true;
			StartCheck();
		});
		Command::Add("coop_update_go", [](Command::Params*)
		{
			Go();
			if (state == WORKING)
			{
				SetDvar("ui_coop_upd_state", std::to_string(POPUP_WORKING));
				Tick();
			}
		});
		Command::Add("coop_update_restart", [](Command::Params*) { Restart(); });

		Scheduler::Loop(Tick, Scheduler::Pipeline::MAIN, 200ms);
		Scheduler::Once([]
		{
			// what the previous update left
			ClearFolder(UpdateDir() / "old");
			ClearFolder(UpdateDir() / "staging");
			std::string note;
			if (ReadAll(UpdateDir() / "installed.txt", note, 1024))
			{
				std::istringstream in(note);
				std::string from, to;
				in >> from >> to;
				Coop::Log("update: the first start after %s was installed over %s", to.c_str(), from.c_str());
				DeleteFileW((UpdateDir() / "installed.txt").c_str());
			}
			RemoveDirectoryW(UpdateDir().c_str()); // (when it is empty)

			const auto* on = Dvars::Functions::Dvar_FindVar("iw3sp_auto_update");
			Version v;
			const bool qa = !Env("COD4COOP_QA").empty() && TestUrl().empty();
			if (qa || (on && !on->current.enabled) || !ParseVersion(ThisVersion(), v) || v.dev)
			{
				Coop::Log("update: this build is %s: no check at the start", ThisVersion().c_str());
				return;
			}
			StartCheck();
		}, Scheduler::Pipeline::MAIN, 3s);
	}
}
