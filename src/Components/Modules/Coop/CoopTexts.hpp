#pragma once

namespace Components
{
	// The mod's texts (CoopTexts.cpp): read from cod4coop\localizedstrings\*.str, the engine's .str format in UTF-8, at the game's
	// start. Those files are the only place their wording lives (MW2 Enhanced's localize.c, "Make .str files the sole localization
	// source"): no table of texts in the code.
	struct CoopTexts
	{
		// reads the files (once; a later call returns at once)
		static void Load();
		// a text in UTF-8 in that language; for the mod's own names (COOP_*, T_*, CON_*) the other language's when only that one
		// is given. nullptr when no file has it.
		static const char* Utf8(const char* name, bool russian);
		// the same as a printf format whose %-fields fit want ("s", "sd", ...; the last ones may be left out); nullptr when the
		// text does not fit them
		static const char* Utf8Format(const char* name, bool russian, const char* want);
		// in this game's language and its code page (1251 in the Russian game, 1252 otherwise); the name itself when unknown
		static std::string Game(const char* name);
		// Game() of a printf format that fits want: this game's language, else the other one, else the name (no %-fields)
		static std::string GameFormat(const char* name, const char* want);
		static bool FormatOk(const char* format, const char* want);
		// every text but the console's (CON_*) as a localized string of the game, in this game's language: the menus' "@NAME" and
		// the scripts' &"NAME"; a name of the game's own replaces its text in the language the files give
		static void RegisterAll();
	};
}
