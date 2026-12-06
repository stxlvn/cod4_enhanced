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
	};
}
