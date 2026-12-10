#pragma once

namespace Components
{
	// Hang detector (see CoopWatchdog.cpp).
	struct CoopWatchdog
	{
		static void Install();
		// the crash handler (Exception::ExceptionFilter): the crash, its thread and stack to coop.log; then the other threads
		static void Crash(EXCEPTION_POINTERS* info);
		static void CrashThreads();
		static void LowerFullscreenWindow(const char* why);
		static void LogLine(const char* text);
		static ULONGLONG LastDrop(); // GetTickCount64 of the last game error that ends a level (ERR_DROP and the script ones), 0: none
		static bool Fatal();         // a fatal error (Sys_Error) came
	};
}
