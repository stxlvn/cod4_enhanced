#include "STDInc.hpp"
#include "CoopWatchdog.hpp"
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
// Com_Error(code), or Sys_Error for code -1; coop_qa_crash [thread] makes an access violation.

namespace Components
{
	namespace
	{
		std::atomic<unsigned> mainBeat{ 0 };
		std::atomic<bool> quitting{ false };
		std::atomic<DWORD> mainThreadId{ 0 };
		DWORD watchdogThreadId = 0;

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
			if (code >= 0)
				Coop::LogFileOnly(Utils::String::VA("error: %s %d: %s", kind, code, buf));
			else
				Coop::LogFileOnly(Utils::String::VA("error: %s: %s", kind, buf));
		}

		void __cdecl LogComError(int code, const char* fmt, va_list ap)
		{
			LogError("Com_Error", code, fmt, ap);
		}

		void __cdecl LogSysError(const char* fmt, va_list ap)
		{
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

	void CoopWatchdog::Install()
	{
		Scheduler::Loop([]
		{
			mainThreadId = GetCurrentThreadId();
			mainBeat++;
		}, Scheduler::Pipeline::MAIN);
		Scheduler::OnGameShutdown([]
		{
			quitting = true;
		});
		Utils::Thread::CreateNamedThread("Hang Watchdog", Run).detach();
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
