#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopScripts.hpp"
#include "CoopScriptStack.hpp"
#include <set>

// See CoopScriptStack.hpp. A runtime error of a script (an undefined variable used, a wrong argument) ends only the statement that
// made it: VM_Execute catches it, tells RuntimeError 0x54AE20, and the thread goes on with "undefined". Without the dvar developer
// that function returns at once, so a player's log never had one.
//
// RuntimeError(codePos, index, dialogMessage; the message in ESI) has three callers (0x555767 the VM's own catch, 0x556E23 a
// notify's comparison, 0x557932 too many calls inside each other): their CALLs are hooked, the original runs afterwards unchanged.
// Nothing here changes a script's course, so the two PCs of a session stay alike.
//
// The VM (scrVmPub 0x1287240): function_count +8, function_frame +0xC, function_frame_start +0x20 (0x18 bytes each, the saved code
// position first). The frames below the running one hold where each caller goes on; frame 0 holds where the thread was started. A
// builtin's call saves the running position in *function_frame first.
//
// Names: a script's top-level "name(" are its functions; Scr_GetFunctionHandle gives each one's start in the program buffer while
// the table of loaded scripts exists, that is until Scr_EndLoadScripts 0x549650 (called at 0x4C74DD). Functions are compiled one
// after another: a position belongs to the last function that starts at or below it.

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t END_LOAD_SCRIPTS = 0x549650;
		constexpr std::uintptr_t VM_FUNCTION_COUNT = 0x1287248;
		constexpr std::uintptr_t VM_FUNCTION_FRAME = 0x128724C;
		constexpr std::uintptr_t VM_FRAME_START = 0x1287260;
		constexpr int FRAME_SIZE = 0x18;
		constexpr int MAX_FRAMES = 32;
		constexpr int MAX_SHOWN = 8;

		struct Start
		{
			std::uint32_t at;
			std::string name;
		};

		std::unordered_map<std::string, std::vector<std::string>> functions; // "maps/bog_a" -> its functions, of every script seen
		std::set<std::string> compiled;  // the scripts read since the last load's end
		std::vector<Start> starts;       // the running level's functions by their place in the program buffer

		bool IsWord(char c)
		{
			return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
		}

		// the names in front of a '(' outside of all braces: a script has nothing else there but #include and #using_animtree
		std::vector<std::string> FunctionNames(const char* text, int len)
		{
			std::vector<std::string> names;
			int depth = 0;
			for (int i = 0; i < len && text[i]; i++)
			{
				const char c = text[i];
				const char next = i + 1 < len ? text[i + 1] : '\0';
				if ((c == '/' && next == '/') || (depth == 0 && c == '#'))
				{
					while (i < len && text[i] && text[i] != '\n')
						i++;
				}
				else if (c == '/' && next == '*')
				{
					for (i += 2; i + 1 < len && text[i] && !(text[i] == '*' && text[i + 1] == '/'); i++)
						;
					i++;
				}
				else if (c == '"')
				{
					for (i++; i < len && text[i] && text[i] != '"'; i++)
					{
						if (text[i] == '\\')
							i++;
					}
				}
				else if (c == '{')
					depth++;
				else if (c == '}')
					depth--;
				else if (depth == 0 && IsWord(c))
				{
					const int from = i;
					while (i < len && IsWord(text[i]))
						i++;
					const int to = i;
					while (i < len && std::isspace(static_cast<unsigned char>(text[i])))
						i++;
					if (i < len && text[i] == '(')
						names.push_back(Utils::String::ToLower(std::string(text + from, text + to)));
					i--;
				}
			}
			return names;
		}

		void BuildStarts()
		{
			// A savegame brings its compiled scripts along and the compiler reads none: the names come from the texts then, and a
			// script that is not in this level gives no handle. (Only the scripts of this load else: both PCs ask the same.)
			const bool fromSave = compiled.empty();
			if (fromSave)
				CoopScripts::EachSource(CoopScriptStack::NoteSource);
			starts.clear();
			for (const auto& script : compiled)
			{
				for (const auto& name : functions[script])
				{
					const int at = Game::Scr_GetFunctionHandle(script.c_str(), name.c_str());
					if (at > 0)
						starts.push_back({ static_cast<std::uint32_t>(at), script + "::" + name });
				}
			}
			std::sort(starts.begin(), starts.end(), [](const Start& a, const Start& b) { return a.at < b.at; });
			Coop::LogFileOnly(Utils::String::VA("script functions: %zu of %zu script(s)%s", starts.size(), compiled.size(), fromSave ? " looked for in a savegame" : ""));
			compiled.clear();
		}

		void __cdecl EndLoadScripts()
		{
			BuildStarts();
			reinterpret_cast<void(__cdecl*)()>(END_LOAD_SCRIPTS)();
		}

		std::string NameOf(const char* pos)
		{
			const char* program = Game::scrVarPub->programBuffer;
			if (!pos || !program || pos < program || starts.empty())
				return {};
			const auto at = static_cast<std::uint32_t>(pos - program);
			auto it = std::upper_bound(starts.begin(), starts.end(), at, [](std::uint32_t v, const Start& s) { return v < s.at; });
			if (it == starts.begin())
				return {};
			--it;
			// (past the end of the program: no code position, the engine's own end marks for one)
			if (it + 1 == starts.end() && at - it->at > 0x10000)
				return {};
			char off[16];
			snprintf(off, sizeof(off), " +0x%x", at - it->at);
			return it->name + off;
		}

		const char* FramePos(int i)
		{
			return *reinterpret_cast<const char* const*>(VM_FRAME_START + static_cast<std::uintptr_t>(i) * FRAME_SIZE);
		}

		std::string Chain(const char* pos)
		{
			std::string text = NameOf(pos);
			if (text.empty())
				text = "(unknown place)";
			const int count = *reinterpret_cast<const int*>(VM_FUNCTION_COUNT);
			if (count <= 0 || count > MAX_FRAMES)
				return text;
			for (int i = count - 1, shown = 0; i >= 1; i--)
			{
				if (++shown > MAX_SHOWN)
				{
					text += ", ...";
					break;
				}
				const std::string name = NameOf(FramePos(i));
				if (!name.empty())
					text += ", called from " + name;
			}
			const std::string first = NameOf(FramePos(0));
			if (!first.empty())
				text += ", started from " + first;
			return text;
		}

		// One place's errors: the first three, then the 10th, the 100th, ... (MW2: a level's own bug raised the same one 6700 times a
		// second, and its log grew by 175 MB in a quarter of an hour)
		std::unordered_map<std::uint32_t, std::uint32_t> hits;
		constexpr size_t MAX_PLACES = 200;

		bool ToLog(std::uint32_t n)
		{
			if (n <= 3)
				return true;
			while (n % 10 == 0)
				n /= 10;
			return n == 1;
		}

		void __cdecl NoteError(const char* message, const char* pos)
		{
			const auto place = reinterpret_cast<std::uint32_t>(pos);
			auto it = hits.find(place);
			if (it == hits.end())
			{
				if (hits.size() >= MAX_PLACES)
					return;
				it = hits.emplace(place, 0).first;
				if (hits.size() == MAX_PLACES)
					Coop::LogFileOnly("script error: errors at 200 places in this level, further places are not logged");
			}
			const std::uint32_t n = ++it->second;
			if (!ToLog(n))
				return;
			std::string text(message ? message : "?", message ? strnlen(message, 300) : 1);
			std::replace(text.begin(), text.end(), '\n', ' ');
			Coop::LogFileOnly(("script error" + (n > 1 ? " (time " + std::to_string(n) + " at this place)" : std::string()) + " at level time "
				+ std::to_string(*reinterpret_cast<const int*>(0xE18E50)) + ": " + text + " in " + Chain(pos)).c_str());
		}

		void __declspec(naked) RuntimeError_Stub()
		{
			__asm
			{
				pushad
				push dword ptr[esp + 0x24] // codePos
				push esi                   // the message
				call NoteError
				add esp, 8
				popad
				push 0x54AE20 // RuntimeError (a literal: a named constexpr is a memory operand here)
				ret
			}
		}
	}

	void CoopScriptStack::NoteSource(const char* name, const char* text, int len)
	{
		if (!name || !text || len <= 0)
			return;
		std::string script(name);
		if (!script.ends_with(".gsc"))
			return;
		script.resize(script.size() - 4);
		functions[script] = FunctionNames(text, len);
		compiled.insert(script);
	}

	std::string CoopScriptStack::Running()
	{
		const int count = *reinterpret_cast<const int*>(VM_FUNCTION_COUNT);
		const auto frame = *reinterpret_cast<const std::uintptr_t*>(VM_FUNCTION_FRAME);
		if (count <= 0 || count > MAX_FRAMES || frame < VM_FRAME_START || frame >= VM_FRAME_START + MAX_FRAMES * FRAME_SIZE)
			return {};
		return Chain(*reinterpret_cast<const char* const*>(frame));
	}

	void CoopScriptStack::Install()
	{
		Utils::Hook(0x4C74DD, EndLoadScripts, HOOK_CALL).install()->quick();
		for (const DWORD at : { 0x555767, 0x556E23, 0x557932 })
			Utils::Hook(at, RuntimeError_Stub, HOOK_CALL).install()->quick();
		// (another level has other code at the same place)
		Events::OnScriptsShutdown([](int clearScripts)
		{
			hits.clear();
			if (clearScripts)
				starts.clear();
		});
	}
}
