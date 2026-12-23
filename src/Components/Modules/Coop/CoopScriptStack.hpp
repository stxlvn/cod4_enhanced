#pragma once

namespace Components
{
	// Which script function runs, and who called it (MW2 Enhanced's scrdebug.c and scrdebug_stack.c): every runtime error of the
	// level's scripts goes to coop.log with its call chain, and the line about a failed mission and a crash name the script function.
	struct CoopScriptStack
	{
		static void Install();
		// CoopScripts: a script's text as the compiler gets it ("maps/bog_a.gsc"): the names of its functions
		static void NoteSource(const char* name, const char* text, int len);
		// "maps/a::f +0x12, called from maps/b::g +0x40, started from maps/c::main +0x8" for the script that runs now, "" when none does
		static std::string Running();
	};
}
