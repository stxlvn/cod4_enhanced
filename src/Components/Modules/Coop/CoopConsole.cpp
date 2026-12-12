#include "STDInc.hpp"
#include "CoopConsole.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopSplit.hpp"
#include "DevConsole.h"
#include <deque>

// The developer console: MW2 Enhanced's console (DevConsole.c), in this game's place of the engine's own. This file is the game's
// side of it:
//   - the key left of 1 and every message of the game's window go to it first (Window::MessageHandler); the engine's own console
//     never sees that key. The game's option "Enable console" (dvar monkeytoy) switches it, as it did the engine's; retail's
//     default is off, so it is set on once, at the first start with this console.
//   - the engine's output: Com_PrintMessage 0x532CF0 gives each text to the engine's console at 0x532D11 (CL_ConsolePrint
//     0x43A500; the channel in ESI); the same text goes to the panel, for the channels the engine's console would show.
//   - the panel is drawn before the frame is presented (Coop.cpp's Present hook), so screenshots have it.
//   - the mouse: while the panel is open the game leaves it alone (RawMouse.cpp), as with the engine's console.
// Settings: cod4coop\console.ini. Texts: tools/console/console.str -> DevConsoleTexts.inc.

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t DVAR_HASH = 0x1334CA8;     // dvar_s* [256] (Dvar_FindVar 0x587B00; the hash 0x5862B0)
		constexpr std::uintptr_t CMD_FUNCTIONS = 0xF78A6C;  // cmd_function_s*: the list's head
		constexpr std::uintptr_t CON_CHANNELS = 0x8F6858;   // pcGlob.openChannels: 256 of { char name[32]; bool } (0x21 bytes)
		constexpr std::uintptr_t CON_FILTER = 0x8F8958;     // pcGlob.filters[CON_DEST_CONSOLE]: one bit per channel

		DWORD mainThread = 0;
		bool ready = false;
		bool cheatsWanted = false;
		volatile LONG exclusive = 0;
		int cursorCount = 0;
		bool cursorSaved = false;

		struct Text
		{
			const char* key;
			const char* en;
			const char* ru;
		};
		const Text texts[] =
		{
#include "DevConsoleTexts.inc"
		};

		// ---- the engine's output

		std::mutex outputLock;
		std::string outputPart;                // the last text's end without its line feed yet
		std::vector<std::string> outputEarly;  // before the console is ready

		bool ChannelShown(int channel, int flags)
		{
			if (channel < 0 || channel > 255)
				return true;
			if (!*reinterpret_cast<const char*>(CON_CHANNELS + channel * 0x21))
				return false;
			if (channel == 0)
				return true;
			if (reinterpret_cast<const unsigned*>(CON_FILTER)[channel >> 5] & (1u << (channel & 31)))
				return true;
			const int error = (flags >> 5) & 0x1F;
			return error == 2 || error == 3;
		}

		void Show(const std::string& line)
		{
			static constexpr char MOD[] = "^5coop^7: "; // Coop::Log's lines
			if (line.rfind(MOD, 0) == 0)
			{
				if (console_mod_messages_wanted())
					console_print(("^4coop: " + line.substr(sizeof(MOD) - 1)).c_str());
				return;
			}
			console_print(line.c_str());
		}

		void __cdecl EngineOutput(int channel, const char* text, int flags)
		{
			if (!text || !*text || !ChannelShown(channel, flags))
				return;
			std::vector<std::string> lines;
			{
				std::lock_guard<std::mutex> guard(outputLock);
				for (const char* p = text; *p;)
				{
					const char* e = p;
					while (*e && *e != '\n')
						e++;
					outputPart.append(p, e);
					if (!*e && outputPart.size() < 4000)
						break;
					if (ready)
						lines.push_back(outputPart);
					else if (outputEarly.size() < 1000)
						outputEarly.push_back(outputPart);
					outputPart.clear();
					p = *e ? e + 1 : e;
				}
			}
			for (const auto& line : lines)
				Show(line);
		}

		// replaces the call at 0x532D11 (arguments on the stack: 0, the text, 0, 0, the error flags; the channel in ESI)
		__declspec(naked) void EngineOutput_Stub()
		{
			__asm
			{
				pushad
				push dword ptr [esp + 0x34]
				push dword ptr [esp + 0x2C]
				push esi
				call EngineOutput
				add esp, 0xC
				popad
				push 0x43A500
				ret
			}
		}

		// ---- the console's own start

		void IniPath(char* path, size_t size)
		{
			GetModuleFileNameA(nullptr, path, static_cast<DWORD>(size));
			if (char* slash = std::strrchr(path, '\\'))
				*slash = 0;
			strncat_s(path, size, "\\cod4coop\\console.ini", _TRUNCATE);
		}

		void Start()
		{
			std::vector<std::string> early;
			console_ready();
			{
				std::lock_guard<std::mutex> guard(outputLock);
				early.swap(outputEarly);
				ready = true;
			}
			for (const auto& line : early)
				Show(line);
			console_banner();

			// retail's "Enable console: No" is a default nobody chose: on once, and then whatever the player sets in the options
			char ini[MAX_PATH];
			IniPath(ini, sizeof(ini));
			if (GetPrivateProfileIntA("console", "option_set", 0, ini) != 1 && WritePrivateProfileStringA("console", "option_set", "1", ini))
				Command::Execute("seta monkeytoy 0", false);
		}

		void QaKey(UINT vk)
		{
			const HWND h = Window::GetWindow();
			const LPARAM scan = static_cast<LPARAM>(vk == VK_OEM_3 ? 0x29 : MapVirtualKeyA(vk, MAPVK_VK_TO_VSC)) << 16;
			PostMessageA(h, WM_KEYDOWN, vk, 1 | scan);
			PostMessageA(h, WM_KEYUP, vk, 1 | scan | (3u << 30));
		}

		std::deque<char> qaKeys;

		void QaKeys()
		{
			// (the Shift of a symbol: in this thread's key state until its key is handled, the next frame)
			static int shift = 0;
			BYTE keys[256];
			if (shift && --shift == 0 && GetKeyboardState(keys))
			{
				keys[VK_SHIFT] = 0;
				SetKeyboardState(keys);
			}
			if (shift || qaKeys.empty())
				return;
			const char c = qaKeys.front();
			qaKeys.pop_front();
			if (c == '\r')
			{
				QaKey(VK_RETURN);
				return;
			}
			const SHORT key = VkKeyScanExA(c, LoadKeyboardLayoutA("00000409", KLF_NOTELLSHELL));
			if ((key & 0x100) && GetKeyboardState(keys))
			{
				keys[VK_SHIFT] = 0x80;
				SetKeyboardState(keys);
				shift = 3;
			}
			QaKey(key & 0xFF);
		}

		void Qa(Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || params->size() < 2)
				return;
			const std::string what = params->get(1);
			const std::string rest = params->size() > 2 ? params->join(2) : "";
			const HWND h = Window::GetWindow();
			if (what == "open" || what == "close")
				console_set_open(what == "open");
			else if (what == "key") // the key left of 1, or a virtual key code
				QaKey(rest.empty() ? VK_OEM_3 : std::strtoul(rest.c_str(), nullptr, 0));
			else if (what == "type" || what == "text") // the keys of a text (and its Enter), one a frame
			{
				for (const char c : rest)
					qaKeys.push_back(c);
				if (what == "type")
					qaKeys.push_back('\r');
			}
			else if (what == "line")
				console_type_line(rest.c_str());
			else if (what == "click" && params->size() > 3)
			{
				const LPARAM at = MAKELPARAM(std::atoi(params->get(2)), std::atoi(params->get(3)));
				PostMessageA(h, WM_MOUSEMOVE, 0, at);
				PostMessageA(h, WM_LBUTTONDOWN, MK_LBUTTON, at);
				PostMessageA(h, WM_LBUTTONUP, 0, at);
			}
			else if (what == "state")
			{
				std::vector<char> out(16384);
				console_read_output(out.data(), static_cast<int>(out.size()), rest.empty() ? 5 : std::atoi(rest.c_str()));
				const auto* cheats = Dvars::Functions::Dvar_FindVar("sv_cheats");
				const auto* paused = Dvars::Functions::Dvar_FindVar("cl_paused");
				CURSORINFO ci{ sizeof(ci) };
				GetCursorInfo(&ci);
				Coop::LogFileOnly(Utils::String::VA("qa console: %s, allowed %d, key catchers 0x%x, sv_cheats %d, cl_paused %d, pointer shown %d, exclusive %d",
					CoopConsole::Open() ? "open" : "closed", game_console_allowed(), Game::clientUIActive->keyCatchers, cheats ? cheats->current.enabled : -1,
					paused ? paused->current.integer : -1, (ci.flags & CURSOR_SHOWING) ? 1 : 0, static_cast<int>(exclusive)));
				for (char* line = std::strtok(out.data(), "\n"); line; line = std::strtok(nullptr, "\n"))
					Coop::LogFileOnly(Utils::String::VA("qa console:   %.400s", line));
			}
		}
	}

	bool CoopConsole::Open()
	{
		return console_open_now() != 0;
	}

	bool CoopConsole::WindowMessage(HWND h, UINT msg, WPARAM w, LPARAM l, LRESULT& result)
	{
		if (!ready || h != Window::GetWindow())
			return false;
		return console_window_message(h, msg, w, l, &result) != 0;
	}

	void CoopConsole::FreeMouse()
	{
		// (in exclusive full screen the panel draws its own pointer)
		const bool show = !exclusive;
		for (int i = 0, n = ShowCursor(show); i < 64 && n != (show ? 0 : -1); i++)
			n = ShowCursor(n < (show ? 0 : -1));
		Window::ShowNativeCursor();
	}

	void CoopConsole::Present(IDirect3DSwapChain9* swapChain)
	{
		if (!Open())
			return;
		D3DPRESENT_PARAMETERS pp{};
		if (swapChain && SUCCEEDED(swapChain->GetPresentParameters(&pp)))
			InterlockedExchange(&exclusive, pp.Windowed ? 0 : 1);
		console_present(Game::dx ? Game::dx->device : nullptr);
	}

	bool CoopConsole::Drawing()
	{
		return console_drawing() != 0;
	}

	void CoopConsole::DeviceGone()
	{
		console_device_gone();
	}

	bool CoopConsole::CheatsWanted()
	{
		return cheatsWanted;
	}

	void CoopConsole::SetCheats(bool on)
	{
		cheatsWanted = on;
		auto* d = Dvars::Functions::Dvar_FindVar("sv_cheats");
		if (!d)
			return;
		// (registered read only, for the game itself; never saved into the config)
		d->flags = static_cast<Game::dvar_flags>(d->flags & ~(Game::write_protected | Game::read_only | Game::saved));
		d->reset.enabled = on;
		d->latched.enabled = on;
		if (d->current.enabled != on)
			d->modified = true;
		d->current.enabled = on;
		Coop::Log("console: sv_cheats %d", on ? 1 : 0);
	}

	void CoopConsole::Install()
	{
		mainThread = GetCurrentThreadId();
		console_install();
		Utils::Hook(0x532D11, EngineOutput_Stub, HOOK_CALL).install()->quick();

		Command::Add("sv_cheats", [](Command::Params* params)
		{
			console_sv_cheats_command(params->size() > 1 ? params->get(1) : "", params->size() > 2 ? params->get(2) : "");
		});
		Command::Add("coop_dvar_verify", [](Command::Params*)
		{
			console_dvar_verify_command();
		});
		Command::Add("coop_qa_console", Qa);

		Scheduler::Loop([]
		{
			QaKeys();
			if (!ready && Game::dx && Game::dx->device && Dvars::Functions::Dvar_FindVar("monkeytoy"))
			{
				mainThread = GetCurrentThreadId();
				Start();
			}
			// cheats the host switched on before the session: the level is the same on both PCs, so is sv_cheats
			static int life = -1;
			const auto* cheats = Dvars::Functions::Dvar_FindVar("sv_cheats");
			if (!CoopNet::Active())
				life = -1;
			else if (CoopNet::Role() == CoopNet::ROLE_HOST && CoopNet::LevelLife() != life && *reinterpret_cast<int*>(0xE18E50) > 200)
			{
				life = CoopNet::LevelLife();
				if (cheats && cheats->current.enabled)
					Command::Execute("coopcheats 1", false); // (the frames run it on both PCs: CoopNet.cpp)
			}
		}, Scheduler::Pipeline::MAIN);
	}
}

// ---------------------------------------------------------------- what DevConsole.c asks of the game

using namespace Components;

void log_printf(_Printf_format_string_ const char* fmt, ...)
{
	char text[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(text, sizeof(text), fmt, ap);
	va_end(ap);
	if (GetCurrentThreadId() == mainThread)
		Coop::Log("%s", text);
	else
		Coop::LogFileOnly(text);
}

const char* ctexts_get(const char* name, int russian)
{
	static const auto* table = []
	{
		auto* t = new std::unordered_map<std::string_view, const Text*>;
		for (const Text& x : texts)
			t->emplace(x.key, &x);
		return t;
	}();
	const auto it = table->find(name);
	return it == table->end() ? name : russian ? it->second->ru : it->second->en;
}

int game_is_russian(void)
{
	return CoopNet::GameRussian() ? 1 : 0;
}

void game_cbuf_addtext(const char* text)
{
	Game::Cbuf_AddText(0, text);
}

dvar_t* game_find_dvar(const char* name)
{
	return name && *name ? reinterpret_cast<dvar_t*>(Dvars::Functions::Dvar_FindVar(name)) : nullptr;
}

void game_dvar_value_text(const dvar_t* d, const dvar_value_t* v, char* buf, int size)
{
	const auto* f = v->vector;
	switch (d->type)
	{
	case DVAR_TYPE_BOOL:
		snprintf(buf, size, "%d", v->enabled);
		break;
	case DVAR_TYPE_INT:
		snprintf(buf, size, "%d", v->integer);
		break;
	case DVAR_TYPE_ENUM:
	{
		const int count = *reinterpret_cast<const int*>(d->domain);
		const char* const* names = *reinterpret_cast<const char* const* const*>(d->domain + 4);
		if (names && v->integer >= 0 && v->integer < count && names[v->integer])
			snprintf(buf, size, "%s", names[v->integer]);
		else
			snprintf(buf, size, "%d", v->integer);
		break;
	}
	case DVAR_TYPE_FLOAT:
		snprintf(buf, size, "%g", f[0]);
		break;
	case DVAR_TYPE_FLOAT_2:
		snprintf(buf, size, "%g %g", f[0], f[1]);
		break;
	case DVAR_TYPE_FLOAT_3:
		snprintf(buf, size, "%g %g %g", f[0], f[1], f[2]);
		break;
	case DVAR_TYPE_FLOAT_4:
		snprintf(buf, size, "%g %g %g %g", f[0], f[1], f[2], f[3]);
		break;
	case DVAR_TYPE_COLOR: // four bytes
		snprintf(buf, size, "%.3g %.3g %.3g %.3g", v->color[0] / 255.0, v->color[1] / 255.0, v->color[2] / 255.0, v->color[3] / 255.0);
		break;
	case DVAR_TYPE_STRING:
		snprintf(buf, size, "%s", v->string ? v->string : "");
		break;
	default:
		snprintf(buf, size, "<type %d>", d->type);
	}
}

const char* game_dvar_string(const char* name, char* buf, int size)
{
	const dvar_t* d = game_find_dvar(name);
	if (!d)
		snprintf(buf, size, "<missing>");
	else if (d->type == DVAR_TYPE_STRING)
		snprintf(buf, size, "\"%s\"", d->current.string ? d->current.string : "");
	else
		game_dvar_value_text(d, &d->current, buf, size);
	return buf;
}

void game_for_each_dvar(int (*fn)(dvar_t* dvar, void* ctx), void* ctx)
{
	auto** table = reinterpret_cast<dvar_t**>(DVAR_HASH);
	for (int i = 0; i < 256; i++)
		for (dvar_t* d = table[i]; d; d = d->hash_next)
			if (d->name && fn(d, ctx))
				return;
}

void game_for_each_command(int (*fn)(const char* name, void* ctx), void* ctx)
{
	for (auto* c = *reinterpret_cast<Game::cmd_function_s**>(CMD_FUNCTIONS); c; c = c->next)
		if (c->name && fn(c->name, ctx))
			return;
}

int game_command_exists(const char* name)
{
	for (auto* c = *reinterpret_cast<Game::cmd_function_s**>(CMD_FUNCTIONS); c; c = c->next)
		if (c->name && !_stricmp(c->name, name))
			return 1;
	return 0;
}

int game_cmd_argc(void)
{
	return Game::cmd_args->argc[Game::cmd_args->nesting];
}

const char* game_cmd_argv(int index)
{
	return index >= 0 && index < game_cmd_argc() ? Game::cmd_args->argv[Game::cmd_args->nesting][index] : "";
}

int game_set_cheats(int on)
{
	// a network session's level runs on both PCs: the host's word, at one tick on both (CoopNet.cpp)
	if (CoopNet::Active())
	{
		if (CoopNet::Role() != CoopNet::ROLE_HOST)
			return GAME_CHEATS_HOST_ONLY;
		Command::Execute(on ? "coopcheats 1" : "coopcheats 0", false);
		return GAME_CHEATS_SET;
	}
	CoopConsole::SetCheats(on != 0);
	const auto* d = Dvars::Functions::Dvar_FindVar("sv_cheats");
	return d && d->current.enabled == (on != 0) ? GAME_CHEATS_SET : GAME_CHEATS_REJECTED;
}

int game_coop_session(void)
{
	return CoopNet::Active() || CoopSplit::Active() ? 1 : 0;
}

void game_set_paused(int paused)
{
	auto* d = Dvars::Functions::Dvar_FindVar("cl_paused");
	if (!d)
		return;
	Game::DvarValue v = d->current;
	v.integer = paused ? 1 : 0;
	Game::Dvar_SetVariant(d, v, Game::DVAR_SOURCE_INTERNAL);
}

int game_console_allowed(void)
{
	const auto* d = game_find_dvar("monkeytoy");
	return !d || (d->type == DVAR_TYPE_BOOL ? !d->current.enabled : d->type == DVAR_TYPE_FLOAT ? d->current.value == 0.0f : d->current.integer == 0);
}

void game_console_opened(int open)
{
	// the system's pointer: as it was before the panel
	if (open)
	{
		cursorCount = ShowCursor(TRUE) - 1;
		ShowCursor(FALSE);
		cursorSaved = true;
	}
	else if (cursorSaved)
	{
		cursorSaved = false;
		for (int i = 0, n = ShowCursor(FALSE); i < 64 && n != cursorCount; i++)
			n = ShowCursor(n < cursorCount);
	}
}

int game_exclusive_full_screen(void)
{
	return static_cast<int>(exclusive);
}
