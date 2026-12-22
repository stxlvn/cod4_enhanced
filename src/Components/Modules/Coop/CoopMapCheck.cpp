#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopMapCheck.hpp"
#include "CoopLooks.hpp"

// See CoopMapCheck.hpp. MW2 Enhanced's case (a player's report, 2026-12-10): two gates of a course were missing from one PC's
// copy of the mission, the games differed from the first frame, and the mod loaded the checkpoint over and over.
//
// The map's list of objects: the collision map's MapEnts (cm.mapEnts, a pointer at 0xF7896C: name "maps/<map>.d3dbsp" +0,
// entityString +4, numEntityChars +8; G_ResetEntityParsePoint, inlined at 0x5C65CA and 0x4EA933, reads it there). It is read when
// G_InitGame calls G_SpawnEntitiesFromString 0x4EA840 (at 0x4B9A55), every level life. A whole fastfile is not compared: each
// language has its own, of another size, with the same world in it.
//
// QA: COD4COOP_QA_DROPENT=<targetname>[+<targetname>...][@<part of the game folder's path>] takes the objects of that name out of
// the list before the game spawns them, in the copies whose folder has that part (the reported case: the files differ).
// COD4COOP_QA_DROPQUIET=1 takes them out after the list was hashed (the games differ from the start with files alike).

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t CM_MAPENTS = 0xF7896C;
		constexpr std::uintptr_t SPAWN_ENTITIES = 0x4EA840;

		struct Files
		{
			std::string map;
			std::uint32_t ents = 0;
			int count = 0, bytes = 0;
			std::uint32_t scripts = 0;
			int nscripts = 0;
		};

		Files own, partner;
		int told = -1;      // the Differs() the log has been told of for these two maps (-1: none)
		bool listed = false; // the log has this map's list of objects
		std::unordered_map<std::string, std::uint32_t> scriptHash; // the game's scripts by name ("maps/bog_a.gsc")

		constexpr std::uint32_t FNV_START = 2166136261u;

		std::uint32_t Fnv(std::uint32_t h, const char* p, size_t n)
		{
			for (size_t i = 0; i < n; i++)
				h = (h ^ static_cast<std::uint8_t>(p[i])) * 16777619u;
			return h;
		}

		// the running map's object list: its name and text, or false
		bool MapText(std::string& map, char*& text, int& len)
		{
			const auto* ents = *reinterpret_cast<const std::uint8_t* const*>(CM_MAPENTS);
			if (!ents)
				return false;
			const char* name = *reinterpret_cast<const char* const*>(ents);
			text = *reinterpret_cast<char* const*>(ents + 4);
			const int size = *reinterpret_cast<const int*>(ents + 8);
			if (!name || !text || size < 32 || size > 0x400000 || text[0] != '{')
				return false;
			len = static_cast<int>(strnlen(text, static_cast<size_t>(size)));
			// "maps/bog_a.d3dbsp" -> "bog_a"
			const char* b = name;
			for (const char* p = name; *p; p++)
				if (*p == '/' || *p == '\\')
					b = p + 1;
			map.clear();
			for (const char* p = b; *p && *p != '.'; p++)
				map += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
			return !map.empty();
		}

		// one object's block from `from` on: [start, end) up to and with its '}'
		bool NextBlock(const char* from, const char* stop, const char*& start, const char*& end)
		{
			const char* s = static_cast<const char*>(std::memchr(from, '{', static_cast<size_t>(stop - from)));
			if (!s)
				return false;
			const char* e = static_cast<const char*>(std::memchr(s, '}', static_cast<size_t>(stop - s))); // (no value of a map has a brace)
			if (!e)
				return false;
			start = s;
			end = e + 1;
			return true;
		}

		std::string ValueOf(const char* start, const char* end, const char* key)
		{
			const std::string quoted = std::string("\"") + key + "\" \"";
			for (const char* p = start; p + quoted.size() < end; p++)
			{
				if (*p != '"' || std::strncmp(p, quoted.c_str(), quoted.size()) != 0)
					continue;
				std::string out;
				for (p += quoted.size(); p < end && *p != '"'; p++)
					out += *p;
				return out;
			}
			return "";
		}

		void QaDrop(char* text, int len)
		{
			char want[256] = {};
			const DWORD w = GetEnvironmentVariableA("COD4COOP_QA_DROPENT", want, sizeof(want));
			if (!w || w >= sizeof(want))
				return;
			std::string names = want, where;
			const size_t at = names.find('@');
			if (at != std::string::npos)
			{
				where = names.substr(at + 1);
				names.resize(at);
				char dir[MAX_PATH] = {};
				GetModuleFileNameA(nullptr, dir, sizeof(dir));
				if (!std::strstr(dir, where.c_str()))
					return;
			}
			std::vector<std::string> list;
			std::istringstream parts(names);
			for (std::string part; std::getline(parts, part, '+');)
				if (!part.empty())
					list.push_back(part);
			int dropped = 0;
			const char *s, *e;
			for (const char* p = text; NextBlock(p, text + len, s, e); p = e)
			{
				const std::string name = ValueOf(s, e, "targetname");
				if (name.empty() || std::find(list.begin(), list.end(), name) == list.end())
					continue;
				std::memset(const_cast<char*>(s), ' ', static_cast<size_t>(e - s));
				dropped++;
			}
			Coop::Log("mapcheck: QA: %d object(s) named %s taken out of this PC's map", dropped, names.c_str());
		}

		void SumScripts(Files& f);

		// own.* from the running map's list of objects, and the sum of its scripts (summed again when a packet is made or comes)
		void ReadOwn()
		{
			std::string map;
			char* text = nullptr;
			int len = 0;
			if (!MapText(map, text, len))
			{
				static int said = 0;
				if (said++ < 3)
					Coop::Log("mapcheck: the map's list of objects was not found: the two PCs' files of it are not compared");
				return;
			}
			Files f;
			f.map = map;
			f.ents = Fnv(FNV_START, text, static_cast<size_t>(len));
			f.bytes = len;
			const char *s, *e;
			for (const char* p = text; NextBlock(p, text + len, s, e); p = e)
				f.count++;
			const bool changed = f.map != own.map || f.ents != own.ents;
			own.map = f.map;
			own.ents = f.ents;
			own.count = f.count;
			own.bytes = f.bytes;
			// (the scripts of this map, not the last one's: after a change of the map in a session the PC that loaded later
			// compared the new map's objects with the old map's scripts and logged "DIFFER (the mission's scripts)" for a
			// second, until its next packet. Pair QA 2026-12-22, looks_trainer_*)
			SumScripts(own);
			if (changed)
			{
				told = -1;
				listed = false;
				Coop::Log("mapcheck: %s: %d objects, %d bytes, hash %08x", f.map.c_str(), f.count, f.bytes, f.ents);
			}
		}

		void __cdecl SpawnEntities_Hook()
		{
			std::string map;
			char* text = nullptr;
			int len = 0;
			const bool quiet = GetEnvironmentVariableA("COD4COOP_QA_DROPQUIET", nullptr, 0) != 0;
			if (!quiet && MapText(map, text, len))
				QaDrop(text, len);
			ReadOwn();
			if (quiet && MapText(map, text, len))
				QaDrop(text, len);
			CoopLooks::LevelStart(); // (the looks add-on: which own zones came with the level, for its scripts)
			Utils::Hook::Call<void()>(SPAWN_ENTITIES)();
		}

		// the mission's own scripts by their exact names (a name that only begins alike may be another mission's: launchfacility_a,
		// launchfacility_b)
		void SumScripts(Files& f)
		{
			static const char* const forms[] = { "maps/%s.gsc", "maps/%s_fx.gsc", "maps/%s_anim.gsc", "maps/%s_amb.gsc", "maps/%s_code.gsc",
				"maps/createart/%s_art.gsc", "maps/createfx/%s_fx.gsc", "maps/createfx/%s_audio.gsc" };
			f.scripts = 0;
			f.nscripts = 0;
			for (const char* form : forms)
			{
				const auto it = scriptHash.find(Utils::String::VA(form, f.map.c_str()));
				if (it == scriptHash.end())
					continue;
				f.scripts += it->second;
				f.nscripts++;
			}
		}

		int Difference()
		{
			if (own.map.empty() || partner.map != own.map)
				return -1;
			int d = 0;
			if (own.ents != partner.ents || own.count != partner.count || own.bytes != partner.bytes)
				d |= 1;
			if (own.nscripts && partner.nscripts && (own.scripts != partner.scripts || own.nscripts != partner.nscripts))
				d |= 2;
			return d;
		}

		// the map's objects in the log, "class name *how many" in the order of their names: the two PCs' logs side by side name what
		// one of them lacks
		void LogObjects()
		{
			std::string map;
			char* text = nullptr;
			int len = 0;
			if (!MapText(map, text, len) || map != own.map)
				return;
			std::vector<std::string> items;
			const char *s, *e;
			for (const char* p = text; NextBlock(p, text + len, s, e); p = e)
			{
				std::string name = ValueOf(s, e, "targetname");
				if (name.empty())
					name = "-";
				items.push_back(ValueOf(s, e, "classname") + " " + name);
			}
			std::sort(items.begin(), items.end());
			std::string out;
			int lines = 0;
			for (size_t i = 0; i < items.size();)
			{
				size_t k = i;
				while (k < items.size() && items[k] == items[i])
					k++;
				const std::string one = items[i] + " *" + std::to_string(k - i);
				if (!out.empty() && out.size() + one.size() + 2 > 900)
				{
					Coop::Log("mapcheck: %s objects %d: %s", map.c_str(), ++lines, out.c_str());
					out.clear();
				}
				out += (out.empty() ? "" : ", ") + one;
				i = k;
			}
			if (!out.empty())
				Coop::Log("mapcheck: %s objects %d: %s", map.c_str(), ++lines, out.c_str());
		}
	}

	void CoopMapCheck::Script(const char* name, const char* text, int len)
	{
		if (!name || !text || len <= 0 || std::strncmp(name, "maps/", 5) != 0)
			return;
		std::uint32_t h = FNV_START;
		for (int i = 0; i < len && text[i]; i++)
			if (text[i] != '\r')
				h = (h ^ static_cast<std::uint8_t>(text[i])) * 16777619u;
		scriptHash[name] = h;
	}

	std::string CoopMapCheck::Packet()
	{
		std::string map;
		char* text = nullptr;
		int len = 0;
		if (!MapText(map, text, len))
			return "";
		if (map != own.map)
			ReadOwn();
		if (own.map != map)
			return "";
		SumScripts(own);
		return Utils::String::VA("coopMapFiles %s %08x %d %d %08x %d", own.map.c_str(), own.ents, own.count, own.bytes, own.scripts,
			own.nscripts);
	}

	void CoopMapCheck::OnPacket(const std::string& rest)
	{
		std::istringstream in(rest);
		Files f;
		std::string ents, scripts;
		if (!(in >> f.map >> ents >> f.count >> f.bytes >> scripts >> f.nscripts) || f.map.size() > 64)
			return;
		f.ents = static_cast<std::uint32_t>(std::strtoul(ents.c_str(), nullptr, 16));
		f.scripts = static_cast<std::uint32_t>(std::strtoul(scripts.c_str(), nullptr, 16));
		if (partner.map != f.map || partner.ents != f.ents)
			told = -1;
		partner = f;
		if (!own.map.empty())
			SumScripts(own);
		const int d = Difference();
		// (the same: said once both know the scripts too)
		if (d < 0 || d == told || (d == 0 && own.nscripts != f.nscripts))
			return;
		told = d;
		if (d == 0)
		{
			Coop::Log("mapcheck: %s: the partner's files of this mission are the same (%d objects, %d scripts)", own.map.c_str(), own.count,
				own.nscripts);
			return;
		}
		const auto scriptsOf = [](const Files& x)
		{
			return x.nscripts ? std::string(Utils::String::VA("scripts %08x (%d)", x.scripts, x.nscripts)) : std::string("scripts not read yet");
		};
		Coop::Log("mapcheck: %s: the two PCs' files of this mission DIFFER (%s): here %d objects, %d bytes, hash %08x, %s; "
			"the partner's %d objects, %d bytes, hash %08x, %s", own.map.c_str(),
			d == 1 ? "the map's objects" : d == 2 ? "the mission's scripts" : "the map's objects and the mission's scripts",
			own.count, own.bytes, own.ents, scriptsOf(own).c_str(), f.count, f.bytes, f.ents, scriptsOf(f).c_str());
		if ((d & 1) && !listed)
		{
			listed = true;
			LogObjects();
		}
	}

	int CoopMapCheck::Differs()
	{
		return Difference();
	}

	std::string CoopMapCheck::Map()
	{
		std::string map;
		char* text = nullptr;
		int len = 0;
		return MapText(map, text, len) ? map : "";
	}

	void CoopMapCheck::Reset()
	{
		partner = Files{};
		told = -1;
	}

	void CoopMapCheck::Install()
	{
		Utils::Hook(0x4B9A55, SpawnEntities_Hook, HOOK_CALL).install()->quick(); // G_InitGame: G_SpawnEntitiesFromString
	}
}
