#include "STDInc.hpp"
#include "CoopWatchdog.hpp"
#include "CoopSplit.hpp"
#include "CoopScriptStack.hpp"
#include "CoopStartGuard.hpp"
#include <tlhelp32.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "version.lib")

// Hang detector. An owner's game froze on 6 December (a still frame after a change of the screen settings; no log line, no
// dump, no Windows event) and the same settings on the test copies did not freeze it. A thread of its own watches the main
// thread's frames (Scheduler MAIN; the RENDERER pipeline runs on the main thread too, a test of 6 December):
//   - no frame for 3 s: the main thread's stack (one line; the owner's second freeze, 01:19, left nothing: the game was closed
//     before 15 s);
//   - no frame for 15 s: coop.log gets every thread of the game, each with its instruction pointer and the return addresses
//     found on its stack (module+offset; the exe's as absolute addresses, as the decompilations have them); again at 60 s;
//   - no frame for 30 s: a minidump, iw3sp_data\minidumps\hang-<time>.dmp (the threads, their stacks and the handles: what
//     each one waits on), at most two in a run;
//   - frames again: the log says after how long (a long level load stops the frames too: then the main thread's stack is in
//     the loader, and the frames come back by themselves).
// (Not Sys_IsDatabaseReady2 to tell a load: it reads the game's event with a wait, which would take an auto-reset event away
// from the game, and it said "not ready" in the main menu.)
// While a thread is suspended the watchdog only reads its context and copies its stack into a static buffer (no heap, no
// lock the suspended thread could hold); it reads the module list through psapi, not the loader lock.
// Also the game's errors (Com_Error, Sys_Error) go to coop.log, "error:" lines (LogError), and a crash, "crash:" lines (Crash,
// from Exception::ExceptionFilter, before its minidump and its dialog; each thread line says where the thread started).
// QA (only in a QA run, COD4COOP_QA set): coop_qa_hang <ms> stops the main thread; coop_qa_error <code> <text> calls
// Com_Error(code), or Sys_Error for code -1; coop_qa_crash [thread] makes an access violation; coop_qa_fps <ms> logs the
// frame rate and the slowest frames (a player's own command for it: coop_fps [seconds]); coop_qa_discordhook loads Discord's overlay hook as Discord would (refused unless coop_discord_overlay 1; a
// copy Discord does not know gets only its "HookEvents" part, see Install).
// And one cause of such freezes and crashes, Discord's overlay hook, is kept out of the game (Install; coop_discord_overlay 1
// lets it in).

namespace Components
{
	namespace
	{
		std::atomic<unsigned> mainBeat{ 0 };
		std::atomic<bool> quitting{ false };
		std::atomic<DWORD> mainThreadId{ 0 };
		DWORD watchdogThreadId = 0;
		ULONGLONG fpsUntil = 0, fpsSince = 0; // coop_qa_fps, main thread only
		std::vector<float> fpsFrames;         // each frame's milliseconds
		LONGLONG fpsLast = 0;
		bool fpsQa = false;

		// an average hides a stutter: the slowest 1 % and 0.1 % of the frames say it (MW2 Enhanced's fpslog.c has the same numbers)
		void MeasureFps(int ms, bool qa)
		{
			LARGE_INTEGER now;
			QueryPerformanceCounter(&now);
			fpsLast = now.QuadPart;
			fpsFrames.clear();
			fpsFrames.reserve(static_cast<size_t>(ms)); // (1000 fps)
			fpsQa = qa;
			fpsSince = GetTickCount64();
			fpsUntil = fpsSince + ms;
		}

		void FpsFrame()
		{
			LARGE_INTEGER now, second;
			QueryPerformanceCounter(&now);
			QueryPerformanceFrequency(&second);
			fpsFrames.push_back(static_cast<float>((now.QuadPart - fpsLast) * 1000.0 / second.QuadPart));
			fpsLast = now.QuadPart;
			if (GetTickCount64() < fpsUntil)
				return;
			const ULONGLONG ms = GetTickCount64() - fpsSince;
			const size_t n = fpsFrames.size();
			std::sort(fpsFrames.begin(), fpsFrames.end());
			// the time that all but <part> of the frames kept
			const auto kept = [n](double part) { return fpsFrames[std::min<size_t>(n - 1, static_cast<size_t>(std::ceil(n * (1.0 - part))) - 1)]; };
			std::string line = std::format("fps {:.1f} ({} frames in {} ms)", ms ? n * 1000.0 / ms : 0.0, n, ms);
			if (n >= 100)
				line += std::format(", 1% low {:.1f} ({:.1f} ms)", 1000.0 / kept(0.01), kept(0.01));
			if (n >= 1000)
				line += std::format(", 0.1% low {:.1f} ({:.1f} ms)", 1000.0 / kept(0.001), kept(0.001));
			line += std::format(", a frame in the middle {:.1f} ms, the longest {:.1f} ms", kept(0.5), fpsFrames.back());
			const auto* backend = Dvars::Functions::Dvar_FindVar("r_smp_backend");
			Coop::Log("%s%s, r_smp_backend %d", fpsQa ? "qa: " : "", line.c_str(), backend ? backend->current.enabled : -1);
			fpsUntil = 0;
		}

		// Discord's overlay hook (see Install)
		Game::dvar_s* coop_discord_overlay = nullptr;
		std::atomic<Game::dvar_s*> discordOverlay{ nullptr };
		std::atomic<unsigned> discordRefused{ 0 }, discordLetIn{ 0 };
		unsigned discordRefusedLogged = 0, discordLetInLogged = 0; // main thread
		ULONGLONG discordLoggedAt = 0;

		struct DllNotification
		{
			ULONG flags;
			const UNICODE_STRING* fullName;
			const UNICODE_STRING* baseName;
			void* base;
			ULONG size;
		};

		bool IsDiscordHook(const UNICODE_STRING* name)
		{
			static const wchar_t hook[] = L"discordhook.dll";
			constexpr USHORT length = ARRAYSIZE(hook) - 1;
			if (!name || !name->Buffer || name->Length != length * sizeof(wchar_t))
				return false;
			for (USHORT i = 0; i < length; i++)
			{
				wchar_t c = name->Buffer[i];
				if (c >= L'A' && c <= L'Z')
					c += L'a' - L'A';
				if (c != hook[i])
					return false;
			}
			return true;
		}

		void PatchCode(uint8_t* at, const uint8_t* code, size_t size)
		{
			DWORD old = 0;
			if (!VirtualProtect(at, size, PAGE_EXECUTE_READWRITE, &old))
				return;
			for (size_t i = 0; i < size; i++)
				at[i] = code[i];
			VirtualProtect(at, size, old, &old);
			FlushInstructionCache(GetCurrentProcess(), at, size);
		}

		// The loader's callback, on the loading thread (Discord's injecting thread) under the loader lock, after the DLL is
		// mapped and relocated and before any of its code runs (TLS callbacks, DllMain): no lock, no heap, no CRT, no game
		// function. Keeping the hook out: its TLS callbacks return at once and its entry point returns FALSE, so the loader
		// fails the load (ERROR_DLL_INIT_FAILED) and unmaps the DLL again.
		void CALLBACK OnDllLoaded(ULONG reason, const DllNotification* data, void*)
		{
			if (reason != 1 || !data || !data->base || !IsDiscordHook(data->baseName))
				return;
			if (const Game::dvar_s* allow = discordOverlay.load(); allow && allow->current.enabled)
			{
				discordLetIn++;
				return;
			}
			auto* image = static_cast<uint8_t*>(data->base);
			const uintptr_t begin = reinterpret_cast<uintptr_t>(image), end = begin + data->size;
			const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
			if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || static_cast<ULONG>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > data->size)
				return;
			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
			if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
				return;
			static const uint8_t tlsReturn[] = { 0xC2, 0x0C, 0x00 }; // ret 0Ch (VOID NTAPI callback(PVOID, DWORD, PVOID))
			static const uint8_t mainFails[] = { 0x33, 0xC0, 0xC2, 0x0C, 0x00 }; // xor eax, eax; ret 0Ch (DllMain: FALSE)
			const IMAGE_DATA_DIRECTORY& tlsDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
			if (tlsDir.VirtualAddress && tlsDir.Size >= sizeof(IMAGE_TLS_DIRECTORY32) && tlsDir.VirtualAddress + sizeof(IMAGE_TLS_DIRECTORY32) <= data->size)
			{
				const auto* tls = reinterpret_cast<const IMAGE_TLS_DIRECTORY32*>(image + tlsDir.VirtualAddress);
				for (auto cb = static_cast<uintptr_t>(tls->AddressOfCallBacks); cb >= begin && cb + 4 <= end; cb += 4)
				{
					const uintptr_t f = *reinterpret_cast<const uint32_t*>(cb);
					if (!f)
						break;
					if (f >= begin && f + sizeof(tlsReturn) <= end)
						PatchCode(reinterpret_cast<uint8_t*>(f), tlsReturn, sizeof(tlsReturn));
				}
			}
			const ULONG entry = nt->OptionalHeader.AddressOfEntryPoint;
			if (!entry || entry + sizeof(mainFails) > data->size)
				return;
			PatchCode(image + entry, mainFails, sizeof(mainFails));
			discordRefused++;
		}

		struct Module
		{
			uintptr_t base = 0, end = 0;
			char name[64]{};
		};
		Module modules[256];
		int moduleCount = 0;

		void ReadModules()
		{
			HMODULE handles[256];
			DWORD needed = 0;
			moduleCount = 0;
			if (!EnumProcessModules(GetCurrentProcess(), handles, sizeof(handles), &needed))
				return;
			const int n = static_cast<int>(std::min<DWORD>(needed / sizeof(HMODULE), 256));
			for (int i = 0; i < n; i++)
			{
				MODULEINFO mi{};
				if (!GetModuleInformation(GetCurrentProcess(), handles[i], &mi, sizeof(mi)))
					continue;
				Module& m = modules[moduleCount++];
				m.base = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
				m.end = m.base + mi.SizeOfImage;
				if (!GetModuleBaseNameA(GetCurrentProcess(), handles[i], m.name, sizeof(m.name)))
					strcpy_s(m.name, "?");
			}
		}

		const Module* ModuleOf(uintptr_t a)
		{
			for (int i = 0; i < moduleCount; i++)
				if (a >= modules[i].base && a < modules[i].end)
					return &modules[i];
			return nullptr;
		}

		// a call instruction ends right before a (call rel32, call [abs], call reg, call [reg], call [reg+disp], with or without SIB)
		bool AfterCall(uintptr_t a, const Module* m)
		{
			if (a < m->base + 8)
				return false;
			const auto* p = reinterpret_cast<const uint8_t*>(a);
			__try
			{
				if (p[-5] == 0xE8)
					return true;
				if (p[-6] == 0xFF && (p[-5] == 0x15 || (p[-5] & 0xF8) == 0x90))
					return true;
				if (p[-2] == 0xFF && ((p[-1] & 0xF8) == 0xD0 || ((p[-1] & 0xF8) == 0x10 && p[-1] != 0x14 && p[-1] != 0x15)))
					return true;
				if (p[-3] == 0xFF && ((p[-2] & 0xF8) == 0x50 || p[-2] == 0x14))
					return true;
				if (p[-4] == 0xFF && p[-3] == 0x54)
					return true;
				if (p[-7] == 0xFF && p[-6] == 0x94)
					return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
			}
			return false;
		}

		std::string Where(uintptr_t a)
		{
			const Module* m = ModuleOf(a);
			if (!m)
				return Utils::String::VA("%08x", static_cast<unsigned>(a));
			if (m->base == reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)))
				return Utils::String::VA("%08x", static_cast<unsigned>(a));
			return Utils::String::VA("%s+%x", m->name, static_cast<unsigned>(a - m->base));
		}

		std::string ThreadName(HANDLE t)
		{
			using GetDescription = HRESULT(WINAPI*)(HANDLE, PWSTR*);
			static const auto get = reinterpret_cast<GetDescription>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetThreadDescription"));
			if (!get)
				return {};
			PWSTR w = nullptr;
			std::string name;
			if (SUCCEEDED(get(t, &w)) && w)
			{
				for (const wchar_t* c = w; *c && name.size() < 40; c++)
					name += (*c >= 32 && *c < 127) ? static_cast<char>(*c) : '?';
				LocalFree(w);
			}
			return name;
		}

		// where a thread started (ThreadQuerySetWin32StartAddress): tells the game's threads from a driver's or an overlay's
		uintptr_t StartOf(HANDLE t)
		{
			using Query = LONG(WINAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
			static const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread"));
			uintptr_t start = 0;
			if (!query || query(t, 9, &start, sizeof(start), nullptr) != 0)
				return 0;
			return start;
		}

		std::string Who(DWORD tid, HANDLE t)
		{
			const char* role = tid == mainThreadId.load() ? " main" : "";
			const std::string name = ThreadName(t);
			const uintptr_t start = StartOf(t);
			return Utils::String::VA("thread %u%s%s%s%s%s%s", static_cast<unsigned>(tid), role, name.empty() ? "" : " \"", name.c_str(),
				name.empty() ? "" : "\"", start ? " from " : "", start ? Where(start).c_str() : "");
		}

		// the return addresses among a stack's words (a copy of a suspended thread's top, or the crashing thread's own)
		std::string Frames(const uint8_t* stack, size_t size, int max)
		{
			std::string out;
			int frames = 0;
			uintptr_t last = 0;
			for (size_t i = 0; i + 4 <= size && frames < max; i += 4)
			{
				const uintptr_t v = *reinterpret_cast<const uint32_t*>(stack + i);
				const Module* m = ModuleOf(v);
				if (!m || v == last || !AfterCall(v, m))
					continue;
				out += " " + Where(v);
				last = v;
				frames++;
			}
			return frames ? out : " (no return address found)";
		}

		// the copy of a stack's top: from esp to the end of its committed region
		size_t CopyStack(uintptr_t esp, uint8_t* to, size_t room)
		{
			MEMORY_BASIC_INFORMATION mbi{};
			if (!VirtualQuery(reinterpret_cast<void*>(esp), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
				return 0;
			const uintptr_t top = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
			const size_t n = std::min<size_t>(room, top - esp) & ~static_cast<size_t>(3);
			memcpy(to, reinterpret_cast<void*>(esp), n);
			return n;
		}

		uint8_t stackCopy[32 * 1024];
		std::timed_mutex reportLock; // stackCopy: the watchdog's reports and a crash's

		// one thread: suspended only for the context and the copy of its stack's top
		std::string ThreadLine(DWORD tid)
		{
			HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
			if (!t)
				return Utils::String::VA("thread %u: cannot open it (%lu)", static_cast<unsigned>(tid), GetLastError());
			CONTEXT ctx{};
			ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
			size_t copied = 0;
			bool ok = false;
			DWORD err = 0;
			if (SuspendThread(t) == static_cast<DWORD>(-1))
				err = GetLastError();
			else
			{
				if (!GetThreadContext(t, &ctx))
					err = GetLastError();
				else
				{
					ok = true;
					copied = CopyStack(ctx.Esp, stackCopy, sizeof(stackCopy));
				}
				ResumeThread(t);
			}
			std::string line = Utils::String::VA("thread %u: no context (%lu)", static_cast<unsigned>(tid), err);
			if (ok)
				line = Who(tid, t) + ": at " + Where(ctx.Eip) + ", stack" + Frames(stackCopy, copied, 28);
			CloseHandle(t);
			return line;
		}

		// every thread but this one and the watchdog (a thread cannot suspend itself to read its stack)
		void Report(const char* prefix, const char* why)
		{
			std::unique_lock<std::timed_mutex> lock(reportLock, std::defer_lock);
			if (!lock.try_lock_for(std::chrono::seconds(3)))
				return;
			ReadModules();
			DWORD tids[256];
			int n = 0;
			HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
			if (snap != INVALID_HANDLE_VALUE)
			{
				THREADENTRY32 te{ sizeof(te) };
				for (BOOL more = Thread32First(snap, &te); more && n < 256; more = Thread32Next(snap, &te))
					if (te.th32OwnerProcessID == GetCurrentProcessId() && te.th32ThreadID != watchdogThreadId && te.th32ThreadID != GetCurrentThreadId())
						tids[n++] = te.th32ThreadID;
				CloseHandle(snap);
			}
			std::string head = Utils::String::VA("%s: %s; %d thread(s); modules:", prefix, why, n);
			for (int i = 0; i < moduleCount; i++)
				if (_stricmp(modules[i].name, "game.dll") == 0 || _stricmp(modules[i].name, "d3d9.dll") == 0 || modules[i].base == reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)))
					head += Utils::String::VA(" %s %08x", modules[i].name, static_cast<unsigned>(modules[i].base));
			Coop::LogFileOnly(head.c_str());
			// the main thread first
			std::stable_partition(tids, tids + n, [](DWORD a) { return a == mainThreadId.load(); });
			for (int i = 0; i < n; i++)
			{
				const std::string line = ThreadLine(tids[i]);
				if (!line.empty())
					Coop::LogFileOnly(line.c_str());
			}
		}

		void Dump()
		{
			char name[MAX_PATH];
			SYSTEMTIME st;
			GetLocalTime(&st);
			CreateDirectoryA("iw3sp_data", nullptr);
			CreateDirectoryA("iw3sp_data\\minidumps", nullptr);
			sprintf_s(name, "iw3sp_data\\minidumps\\hang-%04d%02d%02d-%02d%02d%02d.dmp", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
			HANDLE f = CreateFileA(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (f == INVALID_HANDLE_VALUE)
			{
				Coop::LogFileOnly(Utils::String::VA("hang: cannot create %s (%lu)", name, GetLastError()));
				return;
			}
			const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithHandleData | MiniDumpWithUnloadedModules);
			const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, type, nullptr, nullptr, nullptr);
			const DWORD err = ok ? 0 : GetLastError();
			CloseHandle(f);
			Coop::LogFileOnly(ok ? Utils::String::VA("hang: minidump %s", name) : Utils::String::VA("hang: minidump %s failed (%lu)", name, err));
		}

		// The game's errors, into coop.log before the game handles them. A fatal one (Sys_Error) shows its dialog behind a
		// fullscreen game's last frame: the player sees a frozen game, and a key or Alt+F4 closes it, with no dump and no event.
		void LogError(const char* kind, int code, const char* fmt, va_list ap)
		{
			char buf[1024];
			vsnprintf(buf, sizeof(buf), fmt ? fmt : "(null)", ap);
			size_t n = strlen(buf);
			while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
				buf[--n] = 0;
			if (CoopSplit::Active() && n + 32 < sizeof(buf)) // whose frame it was: the split screen's live client context
				_snprintf_s(buf + n, sizeof(buf) - n, _TRUNCATE, " (split: context %d)", CoopSplit::Context());
			if (code >= 0)
				Coop::LogFileOnly(Utils::String::VA("error: %s %d: %s", kind, code, buf));
			else
				Coop::LogFileOnly(Utils::String::VA("error: %s: %s", kind, buf));
		}

		std::atomic<ULONGLONG> lastDrop{ 0 };
		std::atomic<bool> fatal{ false };

		void __cdecl LogComError(int code, const char* fmt, va_list ap)
		{
			if (code != 0 && code != 2 && code != 3) // not ERR_FATAL (Sys_Error follows), ERR_SERVERDISCONNECT, ERR_DISCONNECT
				lastDrop = GetTickCount64();
			LogError("Com_Error", code, fmt, ap);
			CoopSplit::OnComError();
		}

		void __cdecl LogSysError(const char* fmt, va_list ap)
		{
			fatal = true;
			LogError("Sys_Error (fatal)", -1, fmt, ap);
			CoopWatchdog::LowerFullscreenWindow("error");
		}

		// Com_Error(int code, const char* fmt, ...) 0x533580: push ebp; mov ebp, esp; and esp, -8 (6 bytes), then 0x533586
		__declspec(naked) void Com_Error_Stub()
		{
			static const DWORD back = 0x533586;
			__asm
			{
				pushad
				lea eax, [esp + 44]          // the varargs (return address at +32, code +36, fmt +40)
				push eax
				push dword ptr [esp + 44]    // fmt
				push dword ptr [esp + 44]    // code
				call LogComError
				add esp, 12
				popad
				push ebp
				mov ebp, esp
				and esp, 0xFFFFFFF8
				jmp back
			}
		}

		// Sys_Error(const char* fmt, ...) 0x5951C0: mov eax, 0x101C (5 bytes), then 0x5951C5 (call __chkstk)
		__declspec(naked) void Sys_Error_Stub()
		{
			static const DWORD back = 0x5951C5;
			__asm
			{
				pushad
				lea eax, [esp + 40]          // the varargs (return address at +32, fmt +36)
				push eax
				push dword ptr [esp + 40]    // fmt
				call LogSysError
				add esp, 8
				popad
				mov eax, 0x101C
				jmp back
			}
		}

		void Run()
		{
			watchdogThreadId = GetCurrentThreadId();
			unsigned lastMain = 0;
			ULONGLONG mainSince = GetTickCount64();
			int stage = 0, dumps = 0;
			while (!quitting.load())
			{
				Sleep(1000);
				const ULONGLONG now = GetTickCount64();
				const unsigned m = mainBeat.load();
				if (m != lastMain)
				{
					if (stage > 0)
						Coop::LogFileOnly(Utils::String::VA("hang: the main thread runs frames again after %llu s", (now - mainSince) / 1000));
					lastMain = m;
					mainSince = now;
					stage = 0;
					continue;
				}
				if (!m || quitting.load())
					continue;
				const ULONGLONG stall = now - mainSince;
				if (stage == 0 && stall >= 3000)
				{
					// the main thread alone, early (a player may close a frozen game long before 15 s; a level load gives one line)
					stage = 1;
					std::unique_lock<std::timed_mutex> lock(reportLock, std::defer_lock);
					if (lock.try_lock_for(std::chrono::seconds(3)))
					{
						ReadModules();
						const std::string line = ThreadLine(mainThreadId.load());
						Coop::LogFileOnly(Utils::String::VA("hang: the main thread has run no frame for %llu s: %s", stall / 1000, line.c_str()));
					}
				}
				if (stage == 1 && stall >= 15000)
				{
					stage = 2;
					Report("hang", Utils::String::VA("the main thread has run no frame for %llu s", stall / 1000));
				}
				if (stage == 2 && stall >= 30000)
				{
					stage = 3;
					if (dumps < 2)
					{
						dumps++;
						Dump();
					}
				}
				if (stage == 3 && stall >= 60000)
				{
					stage = 4;
					Report("hang", Utils::String::VA("the main thread has run no frame for %llu s", stall / 1000));
				}
			}
		}

		uint8_t crashStack[64 * 1024];
		std::atomic<bool> crashed{ false };

		std::string FileVersion(const char* module)
		{
			char path[MAX_PATH];
			const HMODULE h = GetModuleHandleA(module);
			if (!h || !GetModuleFileNameA(h, path, sizeof(path)))
				return {};
			DWORD ignored = 0;
			const DWORD size = GetFileVersionInfoSizeA(path, &ignored);
			if (!size)
				return {};
			std::vector<uint8_t> data(size);
			VS_FIXEDFILEINFO* fixed = nullptr;
			UINT len = 0;
			if (!GetFileVersionInfoA(path, 0, size, data.data()) || !VerQueryValueA(data.data(), "\\", reinterpret_cast<void**>(&fixed), &len) || !fixed)
				return {};
			return Utils::String::VA("%u.%u.%u.%u", HIWORD(fixed->dwFileVersionMS), LOWORD(fixed->dwFileVersionMS), HIWORD(fixed->dwFileVersionLS), LOWORD(fixed->dwFileVersionLS));
		}
	}

	ULONGLONG CoopWatchdog::LastDrop()
	{
		return lastDrop;
	}

	bool CoopWatchdog::Fatal()
	{
		return fatal;
	}

	void CoopWatchdog::LogLine(const char* text)
	{
		Coop::LogFileOnly(text);
	}

	// A crash, before the game's dialog: an owner's game crashed on 6 December in the NVIDIA driver on a thread of the driver,
	// about 4 s after a change of the screen settings, and its dialog came up behind the frozen fullscreen frame (the main thread
	// waits for the render thread, which waits in the driver); the watchdog's report at 15 s told nothing of the crashed thread
	// (its stack was all the dialog). Here: the exception, where (module+offset), the thread and where it started, the
	// registers, and the return addresses on its stack from the faulting esp.
	void CoopWatchdog::Crash(EXCEPTION_POINTERS* info)
	{
		if (crashed.exchange(true) || !info || !info->ExceptionRecord || !info->ContextRecord)
			return;
		std::unique_lock<std::timed_mutex> lock(reportLock, std::defer_lock);
		static_cast<void>(lock.try_lock_for(std::chrono::seconds(3))); // the module table is the watchdog's too; after 3 s without it
		ReadModules();
		const EXCEPTION_RECORD* r = info->ExceptionRecord;
		const CONTEXT* c = info->ContextRecord;
		const auto at = reinterpret_cast<uintptr_t>(r->ExceptionAddress);
		std::string access;
		if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
		{
			const auto kind = r->ExceptionInformation[0];
			access = Utils::String::VA(", %s %08x", kind == 0 ? "reading" : kind == 8 ? "executing" : "writing", static_cast<unsigned>(r->ExceptionInformation[1]));
		}
		const DWORD tid = GetCurrentThreadId();
		Coop::LogFileOnly(Utils::String::VA("crash: exception %08x at %s%s; %s", static_cast<unsigned>(r->ExceptionCode), Where(at).c_str(), access.c_str(), Who(tid, GetCurrentThread()).c_str()));
		if (const Module* m = ModuleOf(at))
		{
			const std::string version = FileVersion(m->name);
			Coop::LogFileOnly(Utils::String::VA("crash: in %s %s (at %08x, %x bytes)", m->name, version.empty() ? "(no version)" : version.c_str(), static_cast<unsigned>(m->base), static_cast<unsigned>(m->end - m->base)));
		}
		Coop::LogFileOnly(Utils::String::VA("crash: eax %08x ebx %08x ecx %08x edx %08x esi %08x edi %08x ebp %08x esp %08x", static_cast<unsigned>(c->Eax),
			static_cast<unsigned>(c->Ebx), static_cast<unsigned>(c->Ecx), static_cast<unsigned>(c->Edx), static_cast<unsigned>(c->Esi), static_cast<unsigned>(c->Edi),
			static_cast<unsigned>(c->Ebp), static_cast<unsigned>(c->Esp)));
		const size_t n = CopyStack(c->Esp, crashStack, sizeof(crashStack));
		Coop::LogFileOnly(("crash: stack" + Frames(crashStack, n, 48)).c_str());
		// (the scripts run on the main thread; on another thread's crash this is what the main thread was doing)
		const std::string script = CoopScriptStack::Running();
		if (!script.empty())
			Coop::LogFileOnly(("crash: a script was running: " + script).c_str());
	}

	// after the minidump: every other thread (what the main thread and the renderer wait on)
	void CoopWatchdog::CrashThreads()
	{
		Report("crash", "the other threads");
	}

	// fullscreen: the game's window down, so that the error's dialog is seen instead of a frozen frame
	void CoopWatchdog::LowerFullscreenWindow(const char* why)
	{
		const auto* fullscreen = Dvars::Functions::Dvar_FindVar("r_fullscreen");
		const HWND w = Window::GetWindow();
		if (!w || !IsWindow(w) || !fullscreen || !fullscreen->current.enabled)
			return;
		if (GetWindowThreadProcessId(w, nullptr) == GetCurrentThreadId())
		{
			ShowWindow(w, SW_MINIMIZE);
			Coop::LogFileOnly(Utils::String::VA("%s: the fullscreen game window minimized for the error's dialog", why));
		}
		else
		{
			// the window's thread (the main thread) may be the one that waits: only a request it takes when it runs again
			ShowWindowAsync(w, SW_MINIMIZE);
			Coop::LogFileOnly(Utils::String::VA("%s: asked the fullscreen game window to minimize for the error's dialog", why));
		}
	}

	void CoopWatchdog::ProcessEnds()
	{
		CoopStartGuard::Exit(quitting);
		char line[600] = "process: the game has ended (quit)";
		if (!quitting)
		{
			void* frames[32];
			const USHORT n = RtlCaptureStackBackTrace(0, 32, frames, nullptr);
			int len = _snprintf_s(line, _TRUNCATE, "process: ends without a quit%s, stack:", CoopWatchdog::Fatal() ? " after a fatal error" : "");
			for (USHORT i = 0; i < n && len >= 0 && len < 560; i++)
			{
				HMODULE mod = nullptr;
				char path[MAX_PATH] = "?";
				if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					static_cast<LPCSTR>(frames[i]), &mod))
					GetModuleFileNameA(mod, path, MAX_PATH);
				const char* slash = std::strrchr(path, '\\');
				len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " %s+%lx", mod == GetModuleHandleA(nullptr) ? "exe" : slash ? slash + 1 : path,
					static_cast<unsigned long>(static_cast<char*>(frames[i]) - reinterpret_cast<char*>(mod)));
			}
		}
		Coop::LogFileOnly(line);
	}

	void CoopWatchdog::Install()
	{
		Scheduler::Loop([]
		{
			mainThreadId = GetCurrentThreadId();
			mainBeat++;
			// Discord retries: the first refusal at once, then the count at most once a minute
			if (const unsigned refused = discordRefused.load(); refused != discordRefusedLogged && (!discordRefusedLogged || GetTickCount64() - discordLoggedAt >= 60000))
			{
				Coop::Log("discord: kept Discord's overlay hook (DiscordHook.dll) out of the game (%u time(s)); with it the game froze or crashed on a change of the screen settings; coop_discord_overlay 1 lets it in", refused);
				discordRefusedLogged = refused;
				discordLoggedAt = GetTickCount64();
			}
			if (const unsigned letIn = discordLetIn.load(); letIn != discordLetInLogged)
			{
				Coop::Log("discord: let Discord's overlay hook (DiscordHook.dll) into the game (coop_discord_overlay 1)");
				discordLetInLogged = letIn;
			}
			if (fpsUntil)
				FpsFrame();
		}, Scheduler::Pipeline::MAIN);
		Scheduler::OnGameShutdown([]
		{
			quitting = true;
		});
		Utils::Thread::CreateNamedThread("Hang Watchdog", Run).detach();

		// Discord's overlay hook froze or crashed the game on the owner's PC (NVIDIA driver 32.0.16.2140) on a change of the
		// screen settings (vid_restart) and once when it hooked in (about 35 s after the start, into games Discord knows;
		// switching the overlay off in Discord did not keep it out, quitting Discord did): its Present hook
		// (DiscordHook.dll+5d56, which also runs window messages and d3d9 calls in there) while the loader thread creates
		// textures for the new device, then a deadlock in d3d9's device lock, an access violation in an NVIDIA worker thread
		// (nvd3dum.dll+2099e8) or a failed LockRect (null write at 00649f7a on the loader thread). Test copy A registered in
		// Discord: 3 of 4 runs with three vid_restarts broke. The renderer's back end on the main thread (r_smp_backend 0)
		// is no cure: 3 clean runs with it from the start, then a run switched to it when the hook loaded crashed the same
		// way (Present on the main thread in the hook, LockRect on the loader thread), and it costs frames (The Bog,
		// 1280x720, uncapped: ~160 fps against ~250). So the hook stays out: the loader tells when DiscordHook.dll is
		// mapped, before any of its code runs (OnDllLoaded). Other overlays: not seen, not tested.
		Events::OnDvarInit([]
		{
			coop_discord_overlay = Dvars::Register::Dvar_RegisterBool("coop_discord_overlay", "Let Discord's overlay into the game (its hook froze or crashed the game on a change of the screen settings)", false, Game::saved);
			discordOverlay = coop_discord_overlay;
		});
		using Register = LONG(NTAPI*)(ULONG, decltype(&OnDllLoaded), void*, void**);
		static void* cookie = nullptr;
		const auto reg = reinterpret_cast<Register>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "LdrRegisterDllNotification"));
		const LONG status = reg ? reg(0, OnDllLoaded, nullptr, &cookie) : -1;
		if (status != 0)
			Coop::Log("discord: no DLL load notification (%08lx): Discord's overlay hook cannot be kept out", static_cast<unsigned long>(status));
		if (GetModuleHandleA("DiscordHook.dll"))
			Coop::Log("discord: Discord's overlay hook (DiscordHook.dll) was in the game before the co-op module");
		Utils::Hook(0x533580, Com_Error_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x5951C0, Sys_Error_Stub, HOOK_JUMP).install()->quick();

		Command::Add("coop_qa_hang", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || params->size() < 2)
				return;
			const int ms = std::clamp(std::atoi(params->get(1)), 0, 120000);
			Coop::Log("hang: QA: the main thread sleeps %d ms", ms);
			Sleep(static_cast<DWORD>(ms));
		});

		Command::Add("coop_qa_error", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || params->size() < 3)
				return;
			const int code = std::atoi(params->get(1));
			const std::string text = params->join(2);
			if (code < 0)
				reinterpret_cast<void(__cdecl*)(const char*, ...)>(0x5951C0)("%s", text.c_str());
			else
				Game::Com_Error(code, "%s", text.c_str());
		});

		// the frame rate over <ms> (a QA log line when it ends): what the render thread's setting costs
		Command::Add("coop_qa_fps", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || params->size() < 2)
				return;
			MeasureFps(std::clamp(std::atoi(params->get(1)), 100, 60000), true);
		});
		Command::Add("coop_fps", [](Command::Params* params)
		{
			const int seconds = params->size() > 1 ? std::clamp(std::atoi(params->get(1)), 1, 60) : 10;
			Coop::Log("fps: measuring for %d s, play on (close the console)", seconds);
			MeasureFps(seconds * 1000, false);
		});

		// Discord's overlay hook in a test copy (Discord injects it only into the owner's registered game): the newest
		// %LOCALAPPDATA%\Discord\app-*\modules\discord_hook-*\discord_hook\*\DiscordHook.dll, loaded as Discord would
		Command::Add("coop_qa_discordhook", [](Command::Params*)
		{
			char qa[8], local[MAX_PATH];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || !GetEnvironmentVariableA("LOCALAPPDATA", local, sizeof(local)))
				return;
			std::string found;
			std::filesystem::file_time_type newest{};
			std::error_code ec;
			const std::filesystem::path root = std::filesystem::path(local) / "Discord";
			for (const auto& app : std::filesystem::directory_iterator(root, ec))
			{
				if (app.path().filename().string().rfind("app-", 0) != 0)
					continue;
				for (const auto& f : std::filesystem::recursive_directory_iterator(app.path() / "modules", ec))
				{
					if (_stricmp(f.path().filename().string().c_str(), "DiscordHook.dll") != 0)
						continue;
					const auto t = std::filesystem::last_write_time(f.path(), ec);
					if (found.empty() || t > newest)
					{
						found = f.path().string();
						newest = t;
					}
				}
			}
			if (found.empty())
			{
				Coop::Log("qa: no DiscordHook.dll under %%LOCALAPPDATA%%\\Discord");
				return;
			}
			const HMODULE h = LoadLibraryA(found.c_str());
			const DWORD error = h ? 0 : GetLastError();
			Coop::Log("qa: DiscordHook.dll %s (%s; error %lu)", h ? "loaded" : "not loaded", std::filesystem::path(found).parent_path().filename().string().c_str(), error);
		});

		// an access violation on the main thread, or ("thread") on a thread of its own while the main thread waits, like the
		// owner's crash in the driver
		Command::Add("coop_qa_crash", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
				return;
			const bool other = params->size() >= 2 && std::strcmp(params->get(1), "thread") == 0;
			Coop::Log("crash: QA: an access violation on %s", other ? "a thread of its own" : "the main thread");
			if (!other)
			{
				*reinterpret_cast<volatile int*>(0x10) = 1;
				return;
			}
			const HANDLE t = CreateThread(nullptr, 0, [](LPVOID) -> DWORD
			{
				*reinterpret_cast<volatile int*>(0x10) = 1;
				return 0;
			}, nullptr, 0, nullptr);
			if (t)
			{
				WaitForSingleObject(t, 20000);
				CloseHandle(t);
			}
		});
	}
}
