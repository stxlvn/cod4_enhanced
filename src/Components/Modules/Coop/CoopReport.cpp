#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include "CoopChat.hpp"
#include "CoopReport.hpp"
#include "CoopWine.hpp"

#include <set>

// "Report a bug" (from MW2 Enhanced's src/report.c: one button gathers into a zip the logs of both PCs (the other PC's over the
// network), a screenshot and the crash dump, without private paths).
//
// The pause menu's "Report a bug" (a copy of its "Quit to desktop" row, added to the loaded pausedmenu) and the console command
// coop_report make <game dir>\cod4coop\reports\cod4coop-report-<date>-<time>.zip:
//   README.txt              what is in it: the mod's build, Windows' version, the map, the time, what could not be added
//   coop.log                this PC's co-op log (its last 8 MB)
//   console.log             the game's console log (its last 2 MB), when the game writes one (logfile)
//   other-coop.log          the other PC's co-op log (its last 1 MB), asked for over CoopNet's socket in a network session (the
//                           other PC sends it in pieces of 1000 bytes; the missing ones are asked for once more)
//   screenshot.jpg          the frame the game draws when the report is made (the pause menu closes first)
//   crash.dmp               the newest crash dump of iw3sp_data\minidumps, if there is one
// Private paths go out of every text: the Windows user folder becomes %USERPROFILE%, the game's folder <game dir>, the user and the
// PC's names <user> and <pc>. The zip is stored (no compression: the format needs nothing but a CRC), so any archiver opens it.

namespace Components
{
	namespace
	{
		constexpr unsigned OWN_LOG_MAX = 8u << 20, CONSOLE_LOG_MAX = 2u << 20, OTHER_LOG_MAX = 1u << 20;
		constexpr int PART = 1000; // bytes of the other PC's log in one packet

		std::string gameDir;      // <game dir>\ (with the backslash)
		volatile LONG busy = 0;
		std::string reportId;
		ULONGLONG shotAt = 0; // when the main thread takes the report's screenshot

		// ---- private paths out of a text

		std::string userDir, gameDirNoSlash, userName, pcName, linuxHome[2], linuxName[2];

		// one pass into a new string: replacing in place moved the rest of a megabyte of log once per match, seconds for a name
		// that the log holds thousands of times
		void ReplaceAll(std::string& s, const std::string& what, const std::string& with)
		{
			if (what.size() < 3)
				return;
			const int first = std::tolower(static_cast<unsigned char>(what[0]));
			std::string out;
			bool any = false;
			size_t from = 0;
			for (size_t i = 0; i + what.size() <= s.size();)
			{
				if (std::tolower(static_cast<unsigned char>(s[i])) == first && !_strnicmp(s.c_str() + i, what.c_str(), what.size()))
				{
					if (!any)
						out.reserve(s.size() + s.size() / 8);
					any = true;
					out.append(s, from, i - from);
					out += with;
					i += what.size();
					from = i;
				}
				else
					i++;
			}
			if (!any)
				return;
			out.append(s, from, std::string::npos);
			s.swap(out);
		}

		void Scrub(std::string& s)
		{
			ReplaceAll(s, gameDirNoSlash, "<game dir>"); // (first: the game's folder may be inside the user's)
			ReplaceAll(s, userDir, "%USERPROFILE%");
			for (int i = 0; i < 2; i++) // (under Wine; empty ones do nothing)
			{
				ReplaceAll(s, linuxHome[i], "<home>");
				ReplaceAll(s, linuxName[i], i ? "/<user>/" : "\\<user>\\");
			}
			ReplaceAll(s, userName, "<user>");
			ReplaceAll(s, pcName, "<pc>");
		}

		void Paths()
		{
			if (!gameDir.empty())
				return;
			char path[MAX_PATH] = {};
			GetModuleFileNameA(nullptr, path, MAX_PATH);
			gameDir = path;
			gameDir.resize(gameDir.find_last_of('\\') + 1);
			gameDirNoSlash = gameDir.substr(0, gameDir.size() - 1);
			char buf[MAX_PATH] = {};
			if (GetEnvironmentVariableA("USERPROFILE", buf, MAX_PATH))
				userDir = buf;
			// the Linux home folder and name, with back slashes and with slashes (Wine and Proton write both)
			std::string name;
			CoopWine::Home(linuxHome[0], name);
			if (!name.empty())
			{
				linuxName[0] = "\\" + name + "\\";
				linuxHome[1] = linuxHome[0];
				linuxName[1] = linuxName[0];
				std::replace(linuxHome[1].begin(), linuxHome[1].end(), '\\', '/');
				std::replace(linuxName[1].begin(), linuxName[1].end(), '\\', '/');
			}
			DWORD n = sizeof(buf);
			if (GetUserNameA(buf, &n))
				userName = buf;
			n = sizeof(buf);
			if (GetComputerNameA(buf, &n))
				pcName = buf;
		}

		// the last <max> bytes of a file (from the start of a line), NULs as spaces, scrubbed; false if there is none
		bool ReadTail(HANDLE h, unsigned max, std::string& out)
		{
			if (h == INVALID_HANDLE_VALUE)
				return false;
			LARGE_INTEGER size{};
			GetFileSizeEx(h, &size);
			const unsigned n = size.QuadPart > max ? max : static_cast<unsigned>(size.QuadPart);
			LARGE_INTEGER at{};
			at.QuadPart = size.QuadPart - n;
			SetFilePointerEx(h, at, nullptr, FILE_BEGIN);
			out.assign(n, '\0');
			DWORD got = 0;
			if (n && !ReadFile(h, out.data(), n, &got, nullptr))
				got = 0;
			CloseHandle(h);
			out.resize(got);
			if (at.QuadPart > 0) // (a cut line at the start goes)
			{
				const size_t nl = out.find('\n');
				out.erase(0, nl == std::string::npos ? out.size() : nl + 1);
			}
			for (char& c : out)
				if (!c)
					c = ' ';
			Scrub(out);
			return true;
		}

		bool ReadTail(const std::string& path, unsigned max, std::string& out)
		{
			return ReadTail(CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
				OPEN_EXISTING, 0, nullptr), max, out);
		}

		bool ReadLogTail(unsigned max, std::string& out)
		{
			return ReadTail(CreateFileW(Coop::LogPath().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
				nullptr, OPEN_EXISTING, 0, nullptr), max, out);
		}

		bool ReadWhole(const std::string& path, std::string& out, unsigned max)
		{
			HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
			if (h == INVALID_HANDLE_VALUE)
				return false;
			LARGE_INTEGER size{};
			GetFileSizeEx(h, &size);
			if (size.QuadPart > max)
			{
				CloseHandle(h);
				return false;
			}
			out.assign(static_cast<size_t>(size.QuadPart), '\0');
			DWORD got = 0;
			if (!out.empty() && !ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr))
				got = 0;
			CloseHandle(h);
			out.resize(got);
			return true;
		}

		// the newest file in a folder by a pattern (none of <skip>, when given); empty if none
		std::string Newest(const std::string& dir, const char* pattern, const std::set<std::string>* skip, FILETIME* when)
		{
			WIN32_FIND_DATAA f;
			HANDLE h = FindFirstFileA((dir + pattern).c_str(), &f);
			if (h == INVALID_HANDLE_VALUE)
				return {};
			std::string best;
			FILETIME bestTime{};
			do
			{
				if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
					continue;
				if (skip && skip->count(f.cFileName))
					continue;
				if (best.empty() || CompareFileTime(&f.ftLastWriteTime, &bestTime) > 0)
				{
					best = dir + f.cFileName;
					bestTime = f.ftLastWriteTime;
				}
			} while (FindNextFileA(h, &f));
			FindClose(h);
			if (when)
				*when = bestTime;
			return best;
		}

		// ---- the zip (stored)

		std::uint32_t Crc32(const void* data, size_t n, std::uint32_t crc = 0) // (crc: of the bytes before these)
		{
			static std::uint32_t table[256];
			if (!table[1])
				for (std::uint32_t i = 0; i < 256; i++)
				{
					std::uint32_t c = i;
					for (int k = 0; k < 8; k++)
						c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
					table[i] = c;
				}
			std::uint32_t c = crc ^ 0xffffffffu;
			const auto* p = static_cast<const std::uint8_t*>(data);
			for (size_t i = 0; i < n; i++)
				c = table[(c ^ p[i]) & 0xff] ^ (c >> 8);
			return c ^ 0xffffffffu;
		}

		struct Zip
		{
			struct Entry
			{
				std::string name;
				std::uint32_t crc, size, offset;
			};
			HANDLE h = INVALID_HANDLE_VALUE;
			std::uint32_t at = 0;
			std::vector<Entry> entries;
			std::uint16_t dosTime = 0, dosDate = 0;

			void Put(const void* data, std::uint32_t n)
			{
				DWORD w = 0;
				WriteFile(h, data, n, &w, nullptr);
				at += w;
			}

			static void Put16(std::uint8_t* p, std::uint16_t v)
			{
				p[0] = static_cast<std::uint8_t>(v);
				p[1] = static_cast<std::uint8_t>(v >> 8);
			}

			static void Put32(std::uint8_t* p, std::uint32_t v)
			{
				Put16(p, static_cast<std::uint16_t>(v));
				Put16(p + 2, static_cast<std::uint16_t>(v >> 16));
			}

			void Add(const std::string& name, const std::string& data)
			{
				Header(Entry{ name, Crc32(data.data(), data.size()), static_cast<std::uint32_t>(data.size()), at });
				Put(data.data(), static_cast<std::uint32_t>(data.size()));
			}

			// a file of up to <max> bytes, read a megabyte at a time (a crash dump of a few hundred MB in one string could not be
			// had in this 32-bit process and threw on the report's thread); false if there is none or it is too big
			bool AddFile(const std::string& name, const std::string& path, std::uint32_t max)
			{
				HANDLE f = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
				if (f == INVALID_HANDLE_VALUE)
					return false;
				LARGE_INTEGER size{};
				GetFileSizeEx(f, &size);
				if (size.QuadPart <= 0 || size.QuadPart > max)
				{
					CloseHandle(f);
					return false;
				}
				const auto total = static_cast<std::uint32_t>(size.QuadPart);
				std::vector<char> buf(1u << 20);
				std::uint32_t crc = 0, seen = 0;
				DWORD got = 0;
				while (seen < total && ReadFile(f, buf.data(), (std::min)(static_cast<std::uint32_t>(buf.size()), total - seen), &got, nullptr) && got)
				{
					crc = Crc32(buf.data(), got, crc);
					seen += got;
				}
				if (seen != total)
				{
					CloseHandle(f);
					return false;
				}
				Header(Entry{ name, crc, total, at });
				LARGE_INTEGER zero{};
				SetFilePointerEx(f, zero, nullptr, FILE_BEGIN);
				std::uint32_t put = 0;
				while (put < total && ReadFile(f, buf.data(), (std::min)(static_cast<std::uint32_t>(buf.size()), total - put), &got, nullptr) && got)
				{
					Put(buf.data(), got);
					put += got;
				}
				std::fill(buf.begin(), buf.end(), '\0');
				while (put < total) // (shorter the second time: zeros keep the zip's offsets right; its CRC will not match)
				{
					const std::uint32_t n = (std::min)(static_cast<std::uint32_t>(buf.size()), total - put);
					Put(buf.data(), n);
					put += n;
				}
				CloseHandle(f);
				return true;
			}

			void Header(const Entry& e)
			{
				const std::string& name = e.name;
				std::uint8_t hdr[30] = {};
				Put32(hdr, 0x04034b50);
				Put16(hdr + 4, 20);
				Put16(hdr + 10, dosTime);
				Put16(hdr + 12, dosDate);
				Put32(hdr + 14, e.crc);
				Put32(hdr + 18, e.size);
				Put32(hdr + 22, e.size);
				Put16(hdr + 26, static_cast<std::uint16_t>(name.size()));
				Put(hdr, 30);
				Put(name.data(), static_cast<std::uint32_t>(name.size()));
				entries.push_back(e);
			}

			void End()
			{
				const std::uint32_t cd = at;
				for (const Entry& e : entries)
				{
					std::uint8_t hdr[46] = {};
					Put32(hdr, 0x02014b50);
					Put16(hdr + 4, 20);
					Put16(hdr + 6, 20);
					Put16(hdr + 12, dosTime);
					Put16(hdr + 14, dosDate);
					Put32(hdr + 16, e.crc);
					Put32(hdr + 20, e.size);
					Put32(hdr + 24, e.size);
					Put16(hdr + 28, static_cast<std::uint16_t>(e.name.size()));
					Put32(hdr + 42, e.offset);
					Put(hdr, 46);
					Put(e.name.data(), static_cast<std::uint32_t>(e.name.size()));
				}
				std::uint8_t end[22] = {};
				Put32(end, 0x06054b50);
				Put16(end + 8, static_cast<std::uint16_t>(entries.size()));
				Put16(end + 10, static_cast<std::uint16_t>(entries.size()));
				Put32(end + 12, at - cd);
				Put32(end + 16, cd);
				Put(end, 22);
			}
		};

		// ---- the other PC's log over the network

		std::mutex otherLock;
		std::string otherBuf;       // the other PC's log as it comes
		int otherTotal = -1;        // its length (-1: nothing yet)
		ULONGLONG otherPieceAt = 0; // when the last piece came
		std::vector<bool> otherHave; // a flag for each piece
		std::string otherId;        // the report it is for

		// this PC, for the other's report: pieces to send, a few each frame (main thread)
		struct SendJob
		{
			std::string id, text;
			std::vector<int> offsets;
			size_t next = 0;
		};
		std::deque<SendJob> sendJobs;
		// jobs whose log a worker thread has read and scrubbed (the main thread takes them in PumpSends)
		std::mutex readyLock;
		std::deque<SendJob> readyJobs;
		volatile LONG reading = 0;
		// the log as read for the last report asked for (under readyLock): its pieces asked for again come from the same text (read
		// again, the log had grown and every piece had another total, which the other PC threw away)
		std::string sentId, sentText;
		constexpr int PARTS_PER_SECOND = 120; // (1 MB in about 9 s: a burst of a megabyte lost pieces and the game's own packets)

		void OnPart(const std::string& text)
		{
			// "coopReportPart <id> <off> <total> <data>"
			size_t p = 0;
			std::string fields[4];
			for (int i = 0; i < 4; i++)
			{
				const size_t sp = text.find(' ', p);
				if (sp == std::string::npos)
					return;
				fields[i] = text.substr(p, sp - p);
				p = sp + 1;
			}
			const int off = std::atoi(fields[2].c_str()), total = std::atoi(fields[3].c_str());
			std::lock_guard<std::mutex> g(otherLock);
			if (fields[1] != otherId || total <= 0 || total > static_cast<int>(OTHER_LOG_MAX) || off < 0 || off >= total || off % PART)
				return;
			if (otherTotal < 0)
			{
				otherTotal = total;
				otherBuf.assign(total, ' ');
				otherHave.assign(total / PART + 1, false);
			}
			const int n = static_cast<int>(text.size() - p);
			if (total == otherTotal && n > 0 && off + n <= total)
			{
				std::memcpy(otherBuf.data() + off, text.data() + p, n);
				otherHave[off / PART] = true;
				otherPieceAt = GetTickCount64();
			}
		}

		std::vector<int> MissingPieces(size_t max)
		{
			std::vector<int> list;
			std::lock_guard<std::mutex> g(otherLock);
			for (int i = 0; otherTotal > 0 && i * PART < otherTotal && list.size() < max; i++)
				if (!otherHave[i])
					list.push_back(i * PART);
			return list;
		}

		void PumpSends()
		{
			{
				std::lock_guard<std::mutex> g(readyLock);
				while (!readyJobs.empty())
				{
					SendJob& job = readyJobs.front();
					Coop::Log("report: the other player asks for this PC's log (%s%s)", job.id.c_str(), job.offsets.empty() ? "" : ", pieces again");
					if (sendJobs.size() >= 3) // (asked again and again: the oldest goes)
						sendJobs.pop_front();
					sendJobs.push_back(std::move(job));
					readyJobs.pop_front();
				}
			}
			static ULONGLONG last = 0;
			static double budget = 0.0;
			const ULONGLONG now = GetTickCount64();
			if (sendJobs.empty())
			{
				last = now;
				budget = 0.0;
				return;
			}
			budget = (std::min)(budget + (now - last) * PARTS_PER_SECOND / 1000.0, PARTS_PER_SECOND / 5.0);
			last = now;
			for (int sent = 0; budget >= 1.0 && !sendJobs.empty();)
			{
				SendJob& job = sendJobs.front();
				const int len = static_cast<int>(job.text.size());
				const size_t count = job.offsets.empty() ? (len + PART - 1) / PART : job.offsets.size();
				if (job.next >= count)
				{
					Coop::Log("report: sent %d piece(s) of this PC's log (%d bytes) for the other player's report %s", static_cast<int>(count), len, job.id.c_str());
					sendJobs.pop_front();
					continue;
				}
				const int off = job.offsets.empty() ? static_cast<int>(job.next) * PART : job.offsets[job.next];
				job.next++;
				if (off < 0 || off >= len)
					continue;
				const int n = (std::min)(PART, len - off);
				CoopNet::SendText("coopReportPart " + job.id + " " + std::to_string(off) + " " + std::to_string(len) + " " + job.text.substr(off, n));
				sent++;
				budget -= 1.0;
			}
		}

		// ---- making the report

		std::string OsVersion()
		{
			const std::string wine = CoopWine::Describe();
			if (!wine.empty())
				return wine;
			typedef LONG(WINAPI * Rtl)(OSVERSIONINFOW*);
			OSVERSIONINFOW v{};
			v.dwOSVersionInfoSize = sizeof(v);
			const auto rtl = reinterpret_cast<Rtl>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion"));
			if (rtl && rtl(&v) == 0)
				return "Windows " + std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + " build " + std::to_string(v.dwBuildNumber);
			return "Windows (version unknown)";
		}

		struct MakeArgs
		{
			bool askedOther;
			std::set<std::string> oldShots; // the screenshots there before the report's
			std::string map;
		};

		volatile LONG doneReady = 0;
		std::string donePath; // written by the maker before doneReady
		std::vector<std::string> makerLog;
		std::vector<std::string> makerSends; // messages to the other PC from the maker thread (sent by the main thread)
		std::mutex makerLogLock;

		void Say(const std::string& line)
		{
			std::lock_guard<std::mutex> g(makerLogLock);
			makerLog.push_back(line);
		}

		DWORD WINAPI MakeThread(LPVOID arg)
		{
			std::unique_ptr<MakeArgs> a(static_cast<MakeArgs*>(arg));
			std::string notes;
			// the screenshot (the next frames), the other PC's log (pieces, one more ask for the missing ones)
			std::string shot;
			for (int i = 0; i < 60 && shot.empty(); i++)
			{
				Sleep(100);
				shot = Newest(gameDir + "iw3sp_data\\screenshots\\", "*.jpg", &a->oldShots, nullptr);
			}
			if (a->askedOther)
			{
				const ULONGLONG start = GetTickCount64();
				int askedAgain = 0;
				ULONGLONG askedAt = 0;
				for (;;)
				{
					Sleep(250);
					int total;
					ULONGLONG pieceAt;
					{
						std::lock_guard<std::mutex> g(otherLock);
						total = otherTotal;
						pieceAt = otherPieceAt;
					}
					const std::vector<int> missing = total > 0 ? MissingPieces(40) : std::vector<int>();
					if (total > 0 && missing.empty())
						break;
					// the missing ones again once 2 s went by without a piece (1 MB comes in about 9 s: PARTS_PER_SECOND), 3 times at most
					const ULONGLONG now = GetTickCount64();
					if (!missing.empty() && askedAgain < 3 && now - start > 3000 && now - pieceAt > 2000 && now - askedAt > 2000)
					{
						std::string text = "coopReportAgain " + reportId;
						for (const int off : missing)
							text += " " + std::to_string(off);
						Say("report: " + std::to_string(missing.size()) + " piece(s) of the other player's log asked for again");
						{
							std::lock_guard<std::mutex> g(makerLogLock);
							makerSends.push_back(text);
						}
						askedAgain++;
						askedAt = now;
					}
					if (GetTickCount64() - start > 20000)
						break;
				}
			}
			SYSTEMTIME t;
			GetLocalTime(&t);
			CreateDirectoryA((gameDir + "cod4coop\\reports").c_str(), nullptr);
			const std::string rel = "cod4coop\\reports\\cod4coop-report-" + reportId + ".zip";
			Zip z;
			z.h = CreateFileA((gameDir + rel).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
			if (z.h == INVALID_HANDLE_VALUE)
			{
				Say("report: " + rel + " could not be made (" + std::to_string(GetLastError()) + ")");
				donePath.clear();
				InterlockedExchange(&doneReady, 1);
				return 0;
			}
			z.dosTime = static_cast<std::uint16_t>((t.wHour << 11) | (t.wMinute << 5) | (t.wSecond / 2));
			z.dosDate = static_cast<std::uint16_t>(((t.wYear - 1980) << 9) | (t.wMonth << 5) | t.wDay);
			std::string data;
			if (ReadLogTail(OWN_LOG_MAX, data))
				z.Add("coop.log", data);
			else
				notes += "- this PC's co-op log could not be read\r\n";
			if (ReadTail(gameDir + "iw3sp_data\\console.log", CONSOLE_LOG_MAX, data))
				z.Add("console.log", data);
			if (a->askedOther)
			{
				std::lock_guard<std::mutex> g(otherLock);
				if (otherTotal > 0)
				{
					int missing = 0;
					for (int i = 0; i * PART < otherTotal; i++)
						missing += !otherHave[i];
					z.Add("other-coop.log", otherBuf);
					if (missing)
						notes += "- the other player's log: " + std::to_string(missing) + " piece(s) of 1000 bytes did not arrive (blank there)\r\n";
				}
				else
					notes += "- the other player's log did not arrive (an older mod on that PC, or no connection)\r\n";
			}
			else
				notes += "- no other player in a network session: no other player's log\r\n";
			if (!shot.empty() && ReadWhole(shot, data, 64u << 20))
			{
				z.Add("screenshot.jpg", data);
				DeleteFileA(shot.c_str()); // (made for the report only)
			}
			else
				notes += "- no screenshot (no frame was drawn)\r\n";
			FILETIME dumpTime{};
			const std::string dump = Newest(gameDir + "iw3sp_data\\minidumps\\", "*.dmp", nullptr, &dumpTime);
			if (!dump.empty() && z.AddFile("crash.dmp", dump, 256u << 20))
			{
				SYSTEMTIME ct{}, lt{};
				if (FileTimeToSystemTime(&dumpTime, &ct) && SystemTimeToTzSpecificLocalTime(nullptr, &ct, &lt))
				{
					char m[96];
					snprintf(m, sizeof(m), "- crash.dmp is from %04u-%02u-%02u %02u:%02u\r\n", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute);
					notes += m;
				}
			}
			char readme[4096];
			const int rn = snprintf(readme, sizeof(readme),
				"Call of Duty 4: Modern Warfare Enhanced bug report %s\r\n\r\nbuild: IW3SP-MOD %s\r\n%s\r\nmap: %s\r\nmade: %04u-%02u-%02u %02u:%02u:%02u\r\n\r\n"
				"Private paths are replaced: %%USERPROFILE%% (the Windows user folder), <game dir>, <user>, <pc>.\r\n\r\n%s%s",
				reportId.c_str(), VERSION, OsVersion().c_str(), a->map.empty() ? "(none: menus)" : a->map.c_str(), t.wYear, t.wMonth, t.wDay, t.wHour,
				t.wMinute, t.wSecond, notes.empty() ? "" : "Notes:\r\n", notes.c_str());
			z.Add("README.txt", std::string(readme, rn > 0 && rn < static_cast<int>(sizeof(readme)) ? rn : sizeof(readme) - 1));
			z.End();
			CloseHandle(z.h);
			Say("report: written " + rel + " (" + std::to_string(z.entries.size()) + " file(s))");
			{
				std::lock_guard<std::mutex> g(otherLock);
				otherTotal = -1;
				otherBuf.clear();
				otherHave.clear();
				otherId.clear();
			}
			donePath = rel;
			InterlockedExchange(&doneReady, 1);
			return 0;
		}

		void MakeReport()
		{
			Paths();
			if (InterlockedExchange(&busy, 1))
			{
				Coop::Log("report: one is being made already");
				return;
			}
			SYSTEMTIME t;
			GetLocalTime(&t);
			char id[32];
			snprintf(id, sizeof(id), "%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
			reportId = id;
			auto* args = new MakeArgs();
			{
				WIN32_FIND_DATAA f;
				HANDLE h = FindFirstFileA((gameDir + "iw3sp_data\\screenshots\\*.jpg").c_str(), &f);
				if (h != INVALID_HANDLE_VALUE)
				{
					do
						args->oldShots.insert(f.cFileName);
					while (FindNextFileA(h, &f));
					FindClose(h);
				}
			}
			const auto* map = Dvars::Functions::Dvar_FindVar("mapname");
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			args->map = running && running->current.enabled && map && map->current.string ? map->current.string : "";
			Command::Execute("closemenu pausedmenu", false); // (the picture of the game, not of the menu: Install's loop takes it)
			shotAt = GetTickCount64() + 300;
			args->askedOther = CoopNet::Active() && Coop::Players() >= 2;
			if (args->askedOther)
			{
				{
					std::lock_guard<std::mutex> g(otherLock);
					otherId = reportId;
					otherTotal = -1;
				}
				CoopNet::SendText("coopReportReq " + reportId);
			}
			Coop::Log("report: making %s (%s)", reportId.c_str(), args->askedOther ? "the other player's log is asked for" : "no other player in a network session");
			if (HANDLE h = CreateThread(nullptr, 0, MakeThread, args, 0, nullptr))
				CloseHandle(h);
			else
			{
				delete args;
				InterlockedExchange(&busy, 0);
			}
		}

		// ---- the pause menu's button: a copy of its "Quit to desktop" rows (one for each language layout), a row under them

		struct Clone
		{
			Game::itemDef_s* item;
			Game::itemDef_s* source;
		};
		std::vector<Clone> clones;
		Game::menuDef_t* patchedMenu = nullptr;     // the pause menu the clones are in
		Game::itemDef_s** patchedItems = nullptr;   // its item list, ours: while the menu still holds it, the sources are alive

		Game::menuDef_t* FindPauseMenu()
		{
			char* dc = reinterpret_cast<char*>(0x1290F50); // uiInfo.uiDC (CoopMenus.cpp)
			const int menuCount = *reinterpret_cast<int*>(dc + 0xA30);
			auto** menus = reinterpret_cast<Game::menuDef_t**>(dc + 0x30);
			for (int m = 0; m < menuCount && m < 640; m++)
				if (menus[m] && menus[m]->window.name && !_stricmp(menus[m]->window.name, "pausedmenu"))
					return menus[m];
			return nullptr;
		}

		// a level's load brings the UI's in-game menus again: clones of a menu that is gone are forgotten (never touched)
		bool ClonesValid()
		{
			if (clones.empty())
				return false;
			Game::menuDef_t* menu = FindPauseMenu();
			if (menu == patchedMenu && menu && menu->items == patchedItems)
				return true;
			clones.clear();
			patchedMenu = nullptr;
			patchedItems = nullptr;
			return false;
		}
		const char* const REPORT_ITEM = "coop_report_bug";
		// (the menu closes in the row's own script, as "Resume game" does: UI_KeyEvent then gives the keys back to the game and
		// unpauses it at once, which coop_report's closemenu, run a frame later from the command buffer, would not)
		const char* const REPORT_ACTION = "\"play\" \"mouse_click\" ; \"close\" \"pausedmenu\" ; \"exec\" \"coop_report\" ; ";

		void PatchPauseMenu()
		{
			ClonesValid();
			{
				Game::menuDef_t* menu = FindPauseMenu();
				if (!menu || !menu->items || menu->itemCount <= 0 || menu->itemCount > 256)
					return;
				std::vector<Game::itemDef_s*> sources;
				bool patched = false;
				for (int i = 0; i < menu->itemCount; i++)
				{
					Game::itemDef_s* it = menu->items[i];
					if (!it || !it->window.name)
						continue;
					if (!std::strcmp(it->window.name, REPORT_ITEM))
						patched = true;
					else if (!std::strcmp(it->window.name, "quit_to_desktop"))
						sources.push_back(it);
				}
				if (patched || sources.empty())
					return;
				auto** items = new Game::itemDef_s*[menu->itemCount + sources.size()];
				std::memcpy(items, menu->items, sizeof(Game::itemDef_s*) * menu->itemCount);
				int count = menu->itemCount;
				for (Game::itemDef_s* src : sources)
				{
					auto* item = new Game::itemDef_s(*src);
					item->window.name = REPORT_ITEM;
					item->text = "@COOP_MENU_REPORT";
					item->action = REPORT_ACTION;
					item->rectYExp.numEntries = 0; // (placed by Install's loop: the row under its source, which an expression moves)
					item->rectYExp.entries = nullptr;
					item->window.rectClient.y = src->window.rectClient.y + 15.0f;
					items[count++] = item;
					clones.push_back({ item, src });
				}
				menu->items = items; // (the old list stays: the UI's memory)
				menu->itemCount = count;
				patchedMenu = menu;
				patchedItems = items;
				Coop::Log("report: the pause menu has its \"Report a bug\" row (%d cop%s of \"Quit to desktop\")", static_cast<int>(sources.size()),
					sources.size() == 1 ? "y" : "ies");
			}
		}
	}

	void CoopReport::OnPacket(const std::string& cmd, const std::string& text)
	{
		Paths();
		if (cmd == "coopReportPart")
		{
			OnPart(text);
			return;
		}
		std::istringstream in(text);
		std::string word, id;
		in >> word >> id;
		for (char& c : id)
			if (!((c >= '0' && c <= '9') || c == '-'))
				c = '_';
		if (id.empty() || id.size() > 31)
			return;
		SendJob job;
		job.id = id;
		if (cmd == "coopReportAgain")
		{
			int off;
			while (job.offsets.size() < 40 && (in >> off))
				job.offsets.push_back(off);
		}
		else if (cmd != "coopReportReq")
			return;
		if (cmd == "coopReportAgain")
		{
			std::lock_guard<std::mutex> g(readyLock);
			if (sentId == id)
			{
				job.text = sentText;
				readyJobs.push_back(std::move(job));
				return;
			}
		}
		// the log is read and scrubbed on a thread of its own (a megabyte: not in a game frame); two at most at a time
		if (InterlockedIncrement(&reading) > 2)
		{
			InterlockedDecrement(&reading);
			return;
		}
		std::thread([job = std::move(job)]() mutable
		{
			if (ReadLogTail(OTHER_LOG_MAX, job.text))
			{
				if (job.text.size() > OTHER_LOG_MAX)
					job.text.resize(OTHER_LOG_MAX); // (scrubbing may have grown it)
				std::lock_guard<std::mutex> g(readyLock);
				sentId = job.id;
				sentText = job.text;
				readyJobs.push_back(std::move(job));
			}
			InterlockedDecrement(&reading);
		}).detach();
	}

	void CoopReport::Install()
	{
		Command::Add("coop_report", [](Command::Params*) { MakeReport(); });

		Scheduler::Loop([]
		{
			PumpSends();
			{
				std::vector<std::string> lines, sends;
				{
					std::lock_guard<std::mutex> g(makerLogLock);
					lines.swap(makerLog);
					sends.swap(makerSends);
				}
				for (const auto& l : lines)
					Coop::Log("%s", l.c_str());
				for (const auto& s : sends)
					CoopNet::SendText(s);
			}
			if (doneReady && InterlockedExchange(&doneReady, 0))
			{
				if (!donePath.empty())
				{
					static int made = 0;
					Dvars::Functions::Dvar_SetStringByName("coop_report_last", donePath.c_str()); // (QA)
					Dvars::Functions::Dvar_SetStringByName("coop_report_n", std::to_string(++made).c_str());
					std::string line = CoopLobby::Tr("T_REPORT_DONE");
					const size_t at = line.find("%s");
					if (at != std::string::npos)
						line.replace(at, 2, donePath);
					CoopChat::LocalLine(line);
				}
				InterlockedExchange(&busy, 0);
			}
			// the clones' rows: under their source rows (an expression places those)
			// Menu_Paint puts every row at its parsed place (window.rectClient + the menu's place, Menu_UpdatePosition) and then lets
			// the row's expression move it (Item_Paint): the source row's place of the last frame, one row lower, is the clone's
			if (ClonesValid())
				for (const Clone& c : clones)
					c.item->window.rectClient.y = c.source->window.rect.y + 15.0f - patchedMenu->window.rect.y;
			// the report's screenshot: a few frames after the pause menu closed (a frame being drawn still has it)
			if (shotAt && GetTickCount64() >= shotAt)
			{
				shotAt = 0;
				Command::Execute("screenshotJPEG", false);
			}
		}, Scheduler::Pipeline::MAIN);

		Scheduler::Loop(PatchPauseMenu, Scheduler::Pipeline::MAIN, 1000ms);
	}
}
