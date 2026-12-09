#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include "CoopChat.hpp"

// The text chat of a network co-op level (MW2 Enhanced's src/chat.c, the owner's "a text chat, opened with T" there).
//
// T (coop_chat; bound once, on a PC whose config binds T to nothing else) opens a line at the left of the view while a network
// co-op level runs. Enter sends it, Esc closes it, Backspace takes back a letter (with Ctrl a word), Ctrl+V pastes. Both PCs show
// "<nick>: <text>" at the left of the view, over the markers' lines: a line stays 10 s and fades; while the line is open the
// last ones of the past 3 minutes stay.
// The engine's own chat field (messagemode, KEYCATCH_MESSAGE) is not in the SP exe ("chatmodepublic" is not there), so the line
// is this file's: while it is open, Window::MessageHandler gives it the window's WM_KEYDOWN and WM_CHAR first and the game gets
// neither (the key releases still reach the game, so a key held when the line opened is let go there too; the mouse stays the
// game's). The game window is an ANSI window: WM_CHAR holds the letter in the code page of the keyboard layout in use.
// Transport: the out-of-band message "coopChat <id> <seq> <name hex> <text hex>" (UTF-8, hex) on CoopNet's socket, sent three
// times; the receiver drops copies it has seen and a sixth line within 3 s. Nothing goes through the lockstep frames: the chat
// does not touch the simulation.
// The log holds no chat text (bug reports carry the log); the dvar coop_qa_chatlog 1 (QA) logs it and fills coop_chat_last.

namespace Components
{
	namespace
	{
		constexpr int LINE_MAX = 120; // UTF-16 units a line holds
		constexpr int NAME_MAX = 32;
		constexpr size_t HIST = 6;
		constexpr ULONGLONG SHOW_MS = 10000, FADE_MS = 1500, OPEN_SHOW_MS = 180000;
		constexpr float X = 14.0f, Y_LINE = 252.0f, ROW = 16.0f, SCALE = 0.3f, WRAP = 300.0f, TYPED_ROOM = 380.0f;

		struct Shown
		{
			std::vector<std::string> rows; // wrapped, in the game's code page, each with its colour
			ULONGLONG at = 0;
		};
		std::deque<Shown> hist;
		int shownCount = 0; // (QA: coop_chat_n)

		bool open = false;
		std::wstring line;
		ULONGLONG openedAt = 0;
		int openScan = -1; // the scan code of the key that opened the line: its WM_CHAR, when it comes after the open, is not typed
		int lastDownScan = 0;
		ULONGLONG lastDownAt = 0;

		std::uint32_t myId = 0;
		std::uint16_t seqOut = 0;
		std::pair<std::uint32_t, std::uint16_t> seen[32] = {};
		int seenNext = 0;
		ULONGLONG floodAt[6] = {};
		int floodNext = 0;

		bool LevelRunning()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			return running && running->current.enabled;
		}

		bool SessionOn()
		{
			return CoopNet::Active() && Coop::Players() >= 2 && LevelRunning() && Coop::GameClient(0);
		}

		bool MenuOpen()
		{
			return Game::Key_IsCatcherActive(Game::KEYCATCH_UI) || Game::Key_IsCatcherActive(Game::KEYCATCH_CONSOLE);
		}

		bool LogText()
		{
			const auto* d = Dvars::Functions::Dvar_FindVar("coop_qa_chatlog");
			return d && d->current.string && d->current.string[0] == '1';
		}

		UINT GameCodePage()
		{
			return CoopNet::GameRussian() ? 1251 : 1252;
		}

		Game::Font_s* Font()
		{
			return Game::R_RegisterFont("fonts/normalFont", sizeof("fonts/normalFont"));
		}

		float Width(const std::string& s)
		{
			return static_cast<float>(Game::UI_TextWidth(s.c_str(), 0, Font(), SCALE));
		}

		std::string Hex(const std::string& s)
		{
			static const char digits[] = "0123456789abcdef";
			std::string out;
			out.reserve(s.size() * 2);
			for (const unsigned char c : s)
			{
				out += digits[c >> 4];
				out += digits[c & 15];
			}
			return out;
		}

		bool Unhex(const std::string& s, std::string& out, size_t max)
		{
			if (s.size() % 2 || s.size() / 2 > max)
				return false;
			out.clear();
			for (size_t i = 0; i < s.size(); i += 2)
			{
				int v = 0;
				for (int k = 0; k < 2; k++)
				{
					const char c = s[i + k];
					v <<= 4;
					if (c >= '0' && c <= '9')
						v |= c - '0';
					else if (c >= 'a' && c <= 'f')
						v |= c - 'a' + 10;
					else
						return false;
				}
				out += static_cast<char>(v);
			}
			return true;
		}

		// the game's code page, control characters and a '^' that does not start a colour (^0..^9) left out
		std::string Clean(const std::string& game, bool colours)
		{
			std::string out;
			for (size_t i = 0; i < game.size(); i++)
			{
				const unsigned char c = static_cast<unsigned char>(game[i]);
				if (c < 0x20 || c == 0x7f)
					continue;
				if (c == '^' && (!colours || i + 1 >= game.size() || game[i + 1] < '0' || game[i + 1] > '9'))
					continue;
				out += static_cast<char>(c);
			}
			return out;
		}

		// rows of at most WRAP units: at the last space that fits, else inside a long word; the colour in force carried over
		std::vector<std::string> Wrap(const std::string& text)
		{
			std::vector<std::string> rows;
			size_t from = 0;
			char colour = '7';
			while (from < text.size() && rows.size() < 4)
			{
				size_t end = text.size(), lastSpace = std::string::npos;
				const std::string lead = std::string("^") + colour;
				for (size_t i = from + 1; i <= text.size(); i++)
				{
					if (Width(lead + text.substr(from, i - from)) > WRAP)
					{
						end = lastSpace != std::string::npos && lastSpace > from ? lastSpace : std::max(i - 1, from + 1);
						break;
					}
					if (i < text.size() && text[i] == ' ')
						lastSpace = i;
				}
				rows.push_back(lead + text.substr(from, end - from));
				for (size_t i = from; i + 1 < end; i++)
					if (text[i] == '^' && text[i + 1] >= '0' && text[i + 1] <= '9')
						colour = text[i + 1];
				from = end;
				while (from < text.size() && text[from] == ' ')
					from++;
			}
			return rows;
		}

		void ShowLine(const std::string& nameUtf8, const std::string& textUtf8, bool own)
		{
			std::string name = Clean(CoopNet::TextForGame(nameUtf8), false);
			if (name.empty())
				name = own ? "1" : "2";
			const std::string text = Clean(CoopNet::TextForGame(textUtf8), true);
			const std::string shown = "^5" + name + ":^7 " + text;
			Shown s;
			s.rows = Wrap(shown);
			s.at = GetTickCount64();
			hist.push_back(s);
			while (hist.size() > HIST)
				hist.pop_front();
			shownCount++;
			Dvars::Functions::Dvar_SetStringByName("coop_chat_n", std::to_string(shownCount).c_str());
			if (LogText())
			{
				Coop::Log("chat: shown %s line: %s", own ? "own" : "the other player's", shown.c_str());
				Dvars::Functions::Dvar_SetStringByName("coop_chat_last", textUtf8.c_str());
			}
			else
				Coop::Log("chat: shown %s line (%d characters)", own ? "own" : "the other player's", static_cast<int>(text.size()));
		}

		void CloseLine(const char* why)
		{
			if (open)
				Coop::Log("chat: the line is closed (%s)", why);
			open = false;
			line.clear();
		}

		void SendLine()
		{
			size_t a = 0, b = line.size();
			while (a < b && (line[a] == L' ' || line[a] == L'\t'))
				a++;
			while (b > a && (line[b - 1] == L' ' || line[b - 1] == L'\t'))
				b--;
			if (b <= a)
				return;
			char utf8[LINE_MAX * 4 + 1];
			const int n = WideCharToMultiByte(CP_UTF8, 0, line.c_str() + a, static_cast<int>(b - a), utf8, sizeof(utf8) - 1, nullptr, nullptr);
			if (n <= 0)
				return;
			const std::string text(utf8, n);
			std::string name = CoopNet::OwnNickUtf8();
			if (name.size() > NAME_MAX)
				name.resize(NAME_MAX);
			const std::uint16_t seq = ++seqOut;
			const std::string payload = std::to_string(myId) + " " + std::to_string(seq) + " " + Hex(name) + " " + Hex(text);
			for (int i = 0; i < 3; i++)
				CoopNet::SendChat(payload);
			Coop::Log("chat: line %u sent (%d characters, 3 copies)", seq, static_cast<int>(b - a));
			ShowLine(name, text, true);
		}

		void AddChar(wchar_t c)
		{
			if (c < 0x20 || c == 0x7f || line.size() >= LINE_MAX)
				return;
			line += c;
		}

		UINT LayoutCodePage()
		{
			char buf[8];
			const LCID lcid = MAKELCID(LOWORD(reinterpret_cast<DWORD_PTR>(GetKeyboardLayout(0))), SORT_DEFAULT);
			if (GetLocaleInfoA(lcid, LOCALE_IDEFAULTANSICODEPAGE, buf, sizeof(buf)) > 0 && std::atoi(buf) > 0)
				return static_cast<UINT>(std::atoi(buf));
			return CP_ACP;
		}

		void Paste(HWND h)
		{
			if (!OpenClipboard(h))
				return;
			HANDLE data = GetClipboardData(CF_UNICODETEXT);
			const wchar_t* t = data ? static_cast<const wchar_t*>(GlobalLock(data)) : nullptr;
			if (t)
			{
				for (; *t && *t != L'\r' && *t != L'\n' && line.size() < LINE_MAX; t++)
					AddChar(*t == L'\t' ? L' ' : *t);
				GlobalUnlock(data);
			}
			CloseClipboard();
		}

		void OpenLine()
		{
			if (!SessionOn())
			{
				static bool said = false;
				if (!said)
					Coop::Log("chat: the chat key works in a network co-op level only");
				said = true;
				return;
			}
			if (MenuOpen())
				return;
			line.clear();
			openedAt = GetTickCount64();
			openScan = openedAt - lastDownAt < 500 ? lastDownScan : -1;
			if (!open)
				Coop::Log("chat: the line is open");
			open = true;
		}

		void DrawText(const std::string& text, float x, float y, float alpha)
		{
			auto* const placement = Game::ScrPlace_GetUnsafeFullPlacement();
			const float color[4] = { 1.0f, 1.0f, 1.0f, alpha };
			const float glow[4] = { 0.0f, 0.0f, 0.0f, alpha * 0.7f };
			Game::UI_DrawTextWithGlow(1, 1, placement, text.c_str(), Font(), x, y, SCALE, color, 3, glow, 0, 0);
		}
	}

	bool CoopChat::WindowMessage(HWND h, UINT msg, WPARAM w, LPARAM l)
	{
		if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)
		{
			lastDownScan = static_cast<int>((l >> 16) & 0xff);
			lastDownAt = GetTickCount64();
		}
		if (!open)
			return false;
		if (!SessionOn() || MenuOpen())
		{
			CloseLine(SessionOn() ? "a menu opened" : "the level ended");
			return false;
		}
		switch (msg)
		{
		case WM_KEYDOWN:
		{
			const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
			if (w == VK_RETURN)
			{
				SendLine();
				CloseLine("sent");
			}
			else if (w == VK_ESCAPE)
				CloseLine("Esc");
			else if (w == VK_BACK)
			{
				if (ctrl)
				{
					while (!line.empty() && line.back() == L' ')
						line.pop_back();
					while (!line.empty() && line.back() != L' ')
						line.pop_back();
				}
				else if (!line.empty())
					line.pop_back();
			}
			else if (ctrl && w == 'V')
				Paste(h);
			return true;
		}
		case WM_CHAR:
		{
			const int scan = static_cast<int>((l >> 16) & 0xff);
			if (openScan >= 0 && scan == openScan && GetTickCount64() - openedAt < 500)
			{
				openScan = -1; // the letter of the key that opened the line
				return true;
			}
			openScan = -1;
			// (Ctrl+letter gives control codes; AltGr is Ctrl+Alt and types letters)
			if (!(GetKeyState(VK_CONTROL) & 0x8000) || (GetKeyState(VK_MENU) & 0x8000))
			{
				const char c = static_cast<char>(static_cast<unsigned char>(w));
				wchar_t wide[2];
				if (MultiByteToWideChar(LayoutCodePage(), 0, &c, 1, wide, 2) == 1)
					AddChar(wide[0]);
			}
			return true;
		}
		case WM_DEADCHAR:
			return true;
		default:
			return false;
		}
	}

	void CoopChat::LocalLine(const std::string& gameText)
	{
		Shown s;
		s.rows = Wrap("^3" + gameText);
		s.at = GetTickCount64();
		hist.push_back(s);
		while (hist.size() > HIST)
			hist.pop_front();
	}

	void CoopChat::OnPacket(const std::string& rest)
	{
		std::istringstream in(rest);
		std::uint32_t id = 0;
		unsigned seqIn = 0;
		std::string nameHex, textHex, name, text;
		in >> id >> seqIn >> nameHex >> textHex;
		if (!id || seqIn > 0xffff || !Unhex(nameHex, name, NAME_MAX) || !Unhex(textHex, text, LINE_MAX * 4) || text.empty())
			return;
		const auto key = std::make_pair(id, static_cast<std::uint16_t>(seqIn));
		for (const auto& s : seen)
			if (s == key)
				return; // a copy already taken
		seen[seenNext] = key;
		seenNext = (seenNext + 1) % 32;
		const ULONGLONG now = GetTickCount64();
		if (floodAt[floodNext] && now - floodAt[floodNext] < 3000)
		{
			Coop::Log("chat: a line from the other player dropped (more than 5 in 3 s)");
			return;
		}
		floodAt[floodNext] = now;
		floodNext = (floodNext + 1) % 6;
		ShowLine(name, text, false);
	}

	// the lines at the left of the view, the newest at the bottom, over the open line (and over the markers' lines, CoopPing)
	void CoopChat::Draw()
	{
		if (!open && hist.empty())
			return;
		if (MenuOpen() || !SessionOn())
		{
			if (open)
				CloseLine(SessionOn() ? "a menu opened" : "the level ended");
			return;
		}
		const ULONGLONG now = GetTickCount64();
		if (!open && now - hist.back().at >= SHOW_MS)
			return;
		float y = Y_LINE - ROW;
		int rowsLeft = 8;
		for (auto it = hist.rbegin(); it != hist.rend() && rowsLeft > 0; ++it)
		{
			const ULONGLONG age = now - it->at;
			if (age >= (open ? OPEN_SHOW_MS : SHOW_MS))
				break;
			const float alpha = !open && age > SHOW_MS - FADE_MS ? static_cast<float>(SHOW_MS - age) / FADE_MS : 1.0f;
			for (auto r = it->rows.rbegin(); r != it->rows.rend() && rowsLeft > 0; ++r, rowsLeft--)
			{
				DrawText(*r, X, y, alpha);
				y -= ROW;
			}
		}
		if (!open)
			return;
		// the open line: the prompt, the typed text's tail that fits, the caret (blinking)
		const std::string head = "^5" + CoopLobby::Tr("T_CHAT_PROMPT") + "^7 ";
		char typed[LINE_MAX * 2 + 1];
		const int n = WideCharToMultiByte(GameCodePage(), 0, line.c_str(), static_cast<int>(line.size()), typed, sizeof(typed) - 1, "?", nullptr);
		std::string t = n > 0 ? std::string(typed, n) : std::string();
		for (char& c : t)
			if (static_cast<unsigned char>(c) < 0x20 || c == '^')
				c = ' ';
		size_t from = 0;
		while (from < t.size() && Width(t.substr(from)) > TYPED_ROOM)
			from++;
		const bool caret = ((now - openedAt) / 500) % 2 == 0;
		DrawText(head + t.substr(from) + (caret ? "_" : " "), X, Y_LINE, 1.0f);
	}

	void CoopChat::Install()
	{
		LARGE_INTEGER t;
		QueryPerformanceCounter(&t);
		myId = (static_cast<std::uint32_t>(t.LowPart) ^ (GetCurrentProcessId() << 16) ^ GetTickCount()) | 1u;

		Command::Add("coop_chat", [](Command::Params*) { OpenLine(); });
		// QA: coop_chat_qa_type <text> (UTF-8): the text into the open line, as if typed (letters this PC's layout may not have)
		Command::Add("coop_chat_qa_type", [](Command::Params* params)
		{
			if (!open)
				return;
			std::string utf8;
			for (int i = 1; i < static_cast<int>(params->size()); i++)
			{
				if (i > 1)
					utf8 += ' ';
				utf8 += params->get(i);
			}
			wchar_t wide[LINE_MAX + 1];
			const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide, LINE_MAX + 1);
			for (int i = 0; i + 1 < n; i++)
				AddChar(wide[i]);
			Coop::Log("chat: QA: %d characters put into the line", n > 0 ? n - 1 : 0);
		});
		// QA: coop_chat_qa_post <ascii>: the letters as WM_CHAR, then Enter as WM_KEYDOWN, posted to the game window (the window
		// procedure's path, as a keyboard would)
		Command::Add("coop_chat_qa_post", [](Command::Params* params)
		{
			HWND h = Window::GetWindow();
			if (!h)
				return;
			const std::string s = params->size() > 1 ? params->get(1) : "";
			for (const char c : s)
				PostMessageA(h, WM_CHAR, static_cast<WPARAM>(static_cast<unsigned char>(c)), 1);
			PostMessageA(h, WM_KEYDOWN, VK_RETURN, 1 | (0x1c << 16));
			PostMessageA(h, WM_KEYUP, VK_RETURN, 1 | (0x1c << 16) | (3u << 30));
			Coop::Log("chat: QA: %d letters and Enter posted", static_cast<int>(s.size()));
		});

		// T for the chat, once: where this PC's config binds T to nothing (coop_chat_bound remembers it was done)
		Events::OnDvarInit([]
		{
			Dvars::Register::Dvar_RegisterBool("coop_chat_bound", "Co-op: the chat key (T) was bound once", false, Game::saved);
		});
		Scheduler::Loop([]
		{
			static bool done = false;
			if (done)
				return;
			const auto* bound = Dvars::Functions::Dvar_FindVar("coop_chat_bound");
			if (!bound)
				return;
			done = true;
			if (bound->current.enabled)
				return;
			const Game::KeyState& k = Game::playerKeys[0].keys['t'];
			const bool free = !k.binding || !*k.binding;
			if (free)
				Command::Execute("bind t coop_chat", false);
			Command::Execute("seta coop_chat_bound 1", false);
			Coop::Log("chat: T %s", free ? "bound to coop_chat" : "already bound: left as it is");
		}, Scheduler::Pipeline::MAIN, 2000ms);
	}
}
