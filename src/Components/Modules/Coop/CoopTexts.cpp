#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopTexts.hpp"
#include <unordered_set>

// The mod's texts: cod4coop\localizedstrings\*.str (cod4coop.str: the menus, the scripts' hints and the lines the code writes;
// console.str: the developer console), as MW2 Enhanced reads mw2coop\localizedstrings (its localize.c, str_load_file and
// load_str_files): the files in alphabetical order, a later REFERENCE replacing only the languages it gives. Format of an entry:
//   REFERENCE           COOP_MENU_ONLINE
//   LANG_ENGLISH        "Two-player online"
//   LANG_RUSSIAN        "..."                        (the Russian text; "#same": the English one)
// with \n, \" and \\ in the quotes, // comment lines; other keywords (VERSION, CONFIG, FILENOTES, other languages) are skipped.
// A Russian text whose %-fields differ from its English one's is dropped (the English one is shown), and where the code fills
// fields (GameFormat, Utf8Format) a text that does not fit them is not used: a text cannot make printf read values not passed.

namespace Components
{
	namespace
	{
		struct Entry
		{
			std::string en, ru;
			bool hasEn = false, hasRu = false;
		};

		std::once_flag loaded;
		std::unordered_map<std::string, Entry> texts;
		std::vector<std::string> order; // names in the order the files gave them first (RegisterAll)

		bool Own(const std::string& name)
		{
			return !name.rfind("COOP_", 0) || !name.rfind("T_", 0) || !name.rfind("CON_", 0);
		}

		// the %-fields of a printf format, one letter each ('?' for one the code never passes), as MW2 Enhanced's ctexts.c
		std::string Fields(const char* f)
		{
			std::string out;
			for (; f && *f; ++f)
			{
				if (*f != '%')
					continue;
				if (f[1] == '%')
				{
					++f;
					continue;
				}
				++f;
				while (*f && std::strchr("-+ #0123456789.", *f))
					++f;
				bool sized = false;
				while (*f && std::strchr("lhLzjtI", *f))
					++f, sized = true;
				out += *f && !sized && std::strchr("sdiuxXcfg", *f) ? (*f == 'i' ? 'd' : *f) : '?';
				if (!*f)
					break;
			}
			return out;
		}

		// the quoted value at the start of s (after spaces): \n a line break, \x the character x; false without both quotes
		bool Quoted(const std::string& s, std::string& out)
		{
			size_t i = s.find_first_not_of(" \t");
			if (i == std::string::npos || s[i] != '"')
				return false;
			out.clear();
			for (++i; i < s.size(); ++i)
			{
				if (s[i] == '"')
					return true;
				if (s[i] == '\\' && i + 1 < s.size())
				{
					++i;
					out += s[i] == 'n' ? '\n' : s[i];
				}
				else
					out += s[i];
			}
			return false;
		}

		std::string Narrow(const std::wstring& w)
		{
			char buf[MAX_PATH * 2] = {};
			WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, buf, sizeof(buf) - 1, nullptr, nullptr);
			return buf;
		}

		void ReadFile(const std::wstring& path, const std::string& file, std::vector<std::string>& notes)
		{
			std::ifstream in(path, std::ios::binary);
			std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			if (!in.good() && !in.eof())
			{
				notes.push_back("texts: " + file + " could not be read");
				return;
			}
			if (data.size() >= 3 && !data.compare(0, 3, "\xEF\xBB\xBF"))
				data.erase(0, 3);
			std::string name, en, ru;
			bool hasEn = false, hasRu = false;
			int count = 0, bad = 0, line = 0;
			const auto flush = [&]
			{
				if (name.empty())
					return;
				auto it = texts.find(name);
				if (it == texts.end())
				{
					it = texts.emplace(name, Entry{}).first;
					order.push_back(name);
				}
				if (hasEn)
					it->second.en = en, it->second.hasEn = true;
				if (hasRu)
					it->second.ru = ru, it->second.hasRu = true;
				++count;
				name.clear();
				hasEn = hasRu = false;
			};
			size_t at = 0;
			while (at < data.size())
			{
				size_t end = data.find('\n', at);
				if (end == std::string::npos)
					end = data.size();
				std::string l = data.substr(at, end - at);
				at = end + 1;
				++line;
				while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t'))
					l.pop_back();
				const size_t b = l.find_first_not_of(" \t");
				if (b == std::string::npos || !l.compare(b, 2, "//"))
					continue;
				const size_t e = l.find_first_of(" \t", b);
				const std::string word = l.substr(b, e == std::string::npos ? std::string::npos : e - b);
				const std::string rest = e == std::string::npos ? "" : l.substr(e);
				if (word == "REFERENCE")
				{
					flush();
					std::string n = rest;
					n.erase(0, n.find_first_not_of(" \t\""));
					n.erase(n.find_last_not_of(" \t\"") + 1);
					name = n;
				}
				else if (word == "LANG_ENGLISH" && !name.empty())
				{
					hasEn = Quoted(rest, en);
					bad += !hasEn;
					if (!hasEn)
						notes.push_back(Utils::String::VA("texts: %s line %d: %s has no quoted English text", file.c_str(), line, name.c_str()));
				}
				else if (word == "LANG_RUSSIAN" && !name.empty())
				{
					if (rest.find("#same") != std::string::npos)
					{
						ru = en;
						hasRu = hasEn;
					}
					else
					{
						hasRu = Quoted(rest, ru);
						bad += !hasRu;
						if (!hasRu)
							notes.push_back(Utils::String::VA("texts: %s line %d: %s has no quoted Russian text", file.c_str(), line, name.c_str()));
					}
				}
			}
			flush();
			notes.push_back(Utils::String::VA("texts: %s: %d texts%s", file.c_str(), count, bad ? " (some lines skipped, above)" : ""));
		}

		void ReadAll(std::vector<std::string>& notes)
		{
			wchar_t exe[MAX_PATH] = {};
			GetModuleFileNameW(nullptr, exe, MAX_PATH);
			std::wstring dir = exe;
			dir.resize(dir.find_last_of(L"\\/") + 1);
			dir += L"cod4coop\\localizedstrings\\";
			std::vector<std::wstring> files;
			WIN32_FIND_DATAW fd;
			const HANDLE find = FindFirstFileW((dir + L"*.str").c_str(), &fd);
			if (find != INVALID_HANDLE_VALUE)
			{
				do
				{
					if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
						files.emplace_back(fd.cFileName);
				} while (FindNextFileW(find, &fd));
				FindClose(find);
			}
			if (files.empty())
			{
				notes.push_back("texts: no .str files in cod4coop\\localizedstrings: the menus and lines show the texts' names");
				return;
			}
			std::sort(files.begin(), files.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
			for (const std::wstring& f : files)
				ReadFile(dir + f, Narrow(f), notes);
			// (a '%' that is no field, as in "Reset Zoom (100%)", only has to be in both languages: where the code fills fields,
			// FormatOk refuses it)
			for (auto& [name, t] : texts)
			{
				if (t.hasRu && t.hasEn && Fields(t.ru.c_str()) != Fields(t.en.c_str()))
				{
					notes.push_back("texts: " + name + ": the Russian text's %-fields differ from the English one's: the English one is used");
					t.hasRu = false;
				}
			}
		}

		std::mutex unfitLock;
		std::unordered_set<std::string> unfit; // names already logged as not fitting their code
	}

	void CoopTexts::Load()
	{
		// (the lines go to the log after call_once: Coop::Log prints to the game's console, whose window asks for its texts here)
		std::vector<std::string> notes;
		std::call_once(loaded, [&notes] { ReadAll(notes); });
		for (const std::string& n : notes)
			Coop::Log("%s", n.c_str());
	}

	const char* CoopTexts::Utf8(const char* name, bool russian)
	{
		Load();
		if (!name)
			return nullptr;
		const auto it = texts.find(name);
		if (it == texts.end())
			return nullptr;
		const Entry& t = it->second;
		if (russian ? t.hasRu : t.hasEn)
			return russian ? t.ru.c_str() : t.en.c_str();
		if (!Own(it->first))
			return nullptr; // a text of the game's own keeps its wording in the language not given
		if (russian ? t.hasEn : t.hasRu)
			return russian ? t.en.c_str() : t.ru.c_str();
		return nullptr;
	}

	bool CoopTexts::FormatOk(const char* format, const char* want)
	{
		const std::string have = Fields(format);
		const size_t n = std::strlen(want);
		return have.find('?') == std::string::npos && have.size() <= n && !have.compare(0, have.size(), want, have.size());
	}

	const char* CoopTexts::Utf8Format(const char* name, bool russian, const char* want)
	{
		const char* f = Utf8(name, russian);
		if (f && FormatOk(f, want))
			return f;
		if (f)
		{
			std::lock_guard _(unfitLock);
			if (unfit.insert(name).second)
				Coop::Log("texts: %s does not fit the code's values (%%%s...): not shown", name, want);
		}
		return nullptr;
	}

	std::string CoopTexts::Game(const char* name)
	{
		const char* t = Utf8(name, CoopNet::GameRussian());
		return t ? CoopNet::TextForGame(t) : std::string(name ? name : "");
	}

	std::string CoopTexts::GameFormat(const char* name, const char* want)
	{
		const bool russian = CoopNet::GameRussian();
		const char* f = Utf8Format(name, russian, want);
		if (!f)
			f = Utf8Format(name, !russian, want);
		return f ? CoopNet::TextForGame(f) : std::string(name ? name : "");
	}

	void CoopTexts::RegisterAll()
	{
		Load();
		const bool russian = CoopNet::GameRussian();
		int set = 0;
		for (const std::string& name : order)
		{
			if (!name.rfind("CON_", 0))
				continue;
			if (const char* t = Utf8(name.c_str(), russian))
			{
				LocalizedStrings::Set(name, CoopNet::TextForGame(t));
				++set;
			}
		}
		Coop::Log("texts: %d set as the game's localized strings (%s)", set, russian ? "Russian" : "English");
	}
}
