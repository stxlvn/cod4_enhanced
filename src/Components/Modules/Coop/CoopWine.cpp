#include "STDInc.hpp"
#include "CoopWine.hpp"

// The game under Wine or Steam's Proton, after MW2 Enhanced's src/wine.c. The mod is the same game.dll there: IW3SP-MOD's exe loads
// it by itself, only Steam has to start iw3sp_mod.exe in place of iw3sp.exe (tools/release/cod4coop-linux.sh). What the mod does
// otherwise under Wine: the Windows Firewall is not asked (CoopFirewall.cpp), the log and a report name Wine and the kernel, and a
// report leaves out the Linux home folder (CoopReport.cpp).

namespace Components
{
	namespace
	{
		template <typename T>
		T NtdllExport(const char* name)
		{
			return reinterpret_cast<T>(GetProcAddress(GetModuleHandleA("ntdll.dll"), name));
		}

		// the player's Linux home out of one variable; empty if it does not say. inside: only what lies in a home
		std::string HomeFrom(const char* variable, bool inside)
		{
			char value[MAX_PATH];
			const DWORD n = GetEnvironmentVariableA(variable, value, sizeof(value));
			if (!n || n >= sizeof(value))
				return {};
			std::string v = value;
			std::replace(v.begin(), v.end(), '/', '\\');
			if (!v.compare(0, 4, "\\??\\"))
				v.erase(0, 4);
			if (!_strnicmp(v.c_str(), "unix\\", 5))
				v.erase(0, 4);
			else if (v.size() > 1 && v[1] == ':')
				v.erase(0, 2);
			if (!v.compare(0, 10, "\\var\\home\\"))
				v.erase(0, 4);
			const bool inHome = !v.compare(0, 6, "\\home\\");
			if (v.empty() || v[0] != '\\' || (inside && !inHome))
				return {};
			// \home\name\.var\app\... (Steam from Flatpak has a home of its own inside the player's): the player's part of it
			if (inHome)
			{
				const size_t end = v.find('\\', 6);
				if (end != std::string::npos)
					v.resize(end);
			}
			while (v.size() > 1 && v.back() == '\\')
				v.pop_back();
			return v.size() >= (inHome ? 7u : 4u) ? v : std::string();
		}
	}

	std::string CoopWine::Describe()
	{
		// (ntdll exports it under Wine only: Wine's own documented way to be told from Windows)
		const auto version = NtdllExport<const char*(__cdecl*)()>("wine_get_version");
		if (!version)
			return {};
		const char* system = nullptr;
		const char* release = nullptr;
		if (const auto host = NtdllExport<void(__cdecl*)(const char**, const char**)>("wine_get_host_version"))
			host(&system, &release);
		return std::string("Wine ") + version() + " on " + (system ? system : "an unknown system") + (release ? std::string(" ") + release : "");
	}

	void CoopWine::Home(std::string& home, std::string& name)
	{
		// Wine gives it to every program as an NT path: \??\unix\home\name, or \??\Z:\home\name. Proton 11 (Wine 11) leaves that one
		// out and has the shell's own HOME under another name. After those, the folders Steam names to Proton, when they lie in a home.
		static constexpr struct
		{
			const char* variable;
			bool inside;
		} FROM[] = { { "WINEHOMEDIR", false }, { "WINE_HOST_HOME", false }, { "STEAM_COMPAT_CLIENT_INSTALL_PATH", true },
			{ "STEAM_COMPAT_DATA_PATH", true }, { "WINEPREFIX", true } };
		home.clear();
		name.clear();
		if (!Utils::IsWineEnvironment())
			return;
		for (const auto& from : FROM)
		{
			home = HomeFrom(from.variable, from.inside);
			if (!home.empty())
				break;
		}
		if (!home.empty())
			name = home.substr(home.find_last_of('\\') + 1);
	}
}
