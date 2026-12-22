#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLooks.hpp"
#include "CoopLooksZone.hpp"

// See CoopLooks.hpp. MW2 Enhanced's add-on loads the source zones with their registration filtered (no world, no scripts, the
// level's own assets kept) and writes each model into a small zone of its own. CoD4 cannot take a source zone's assets into its
// tables: the renderer sorts at most 2048 materials (sortedMaterials at 0x1621E00, an 11-bit index, no bound check), the
// technique sets' pool is 1024, and the world assets are singletons (their "pool" is the running level's own struct, which a
// link would overwrite). So nothing of a source zone is registered at all: DB_AddXAsset (0x45B5F0; EAX the type, [esp+4] the
// header, the header returned in EAX) gets a copy of the header in this module's memory back instead (the loader keeps it where
// it needed the asset: a header can be in TEMP, which the next asset reuses), and everything else stays in the zone's memory
// until the zone is unloaded. Images get no texture: the textures are made at a zone's end for the registered images only
// (0x45A990 enumerates the image pool and the copied entries).
//
// Zones: DB_LoadXAssets 0x45B990 (XZoneInfo {name, allocFlags, freeFlags}); the zone being loaded: g_zoneIndex 0x99B8FC into
// g_zones 0xAC3000 (0xA0 bytes each, the name first, flags +0x40). A source zone is loaded with alloc 0x80000040 (memory at the
// low end, freed with the 0x40 bit; the sign bit: a registered asset of it would never replace one of the level's) and unloaded
// with {NULL, 0, 0x40}. The database's work done: the event 0xFC6308 is set (the per-frame update, inlined at 0x535A30, then
// runs DB_PostLoadXZone by itself).
//
// A source zone gets nothing made for the renderer: r_loadForRenderer is off while it loads (KisakCOD: the shaders, vertex
// declarations, the zone's vertex and index buffers and the textures are made only with it on), and Load_Texture (its one call
// at 0x44C13E) is skipped for its images after their state was kept for the writer. With it on, one load of aftermath left
// 59 MB less address space after its unload (lb1, 2026-12-22): its shaders are never released (nothing of it is registered).
// Its sounds stay in its own memory too: the loader copies each loaded sound's data into the sound system's (Load_MssSound calls
// SND_SetData 0x593AE0 at 0x44AC72: MSS_Alloc and a copy, or a resampled copy), freed only when the registered asset is
// released; for a source zone's, never: 25-38 MB a source zone (lm2, 2026-12-22: the same 1.5-3.4 MB blocks in each zone's
// diff, its weapons' sounds). Skipped for a source zone (nothing plays them; the zone's memory has the data).
//
// QA (COD4COOP_QA): coop_looks_probe <zone> loads it, logs what it holds (the heads, bodies and view hands of the catalog with
// their bones, surfaces and materials), the zone memory before and after; coop_looks_probe_unload unloads it.
// coop_looks_build <zone>: writes that source zone's bundle (then unloads it). coop_looks_rebuild <zone>: loads the bundle as a
// source zone, writes it again as looks2_<zone>.ff and compares the two files (the writer's round trip).
//
// Bundles: one own zone for each source zone of the catalog, looks_<zone>.ff in cod4coop\looks\cache, with every catalog model
// that zone has (12 bundles, 103 models, 34.6 MB in all; each built in 360-690 ms, QA 2026-12-22). A model one source zone
// cannot write alone is left out of its bundle (the reason in coop.log). Beside each, looks_<zone>.txt: the catalog's models it
// was written from; a catalog with other models for that zone (the first-person hands came later) has it written again.
//
// The models worn: dvars coop_looks_body<player>, coop_looks_head<player>, coop_looks_hands<player> (a model of the catalog, or
// "" for the level's own look; the hands: the first-person ones, maps\_coop_looks.gsc hands_watch). As a level starts (Maps.cpp, IW3SP-MOD's level load, before its DB_LoadXAssets call): the bundles it needs are built
// first where missing (BuildNow: their source zones loaded and unloaded before the level's), then loaded with the level's zones
// (alloc 0x80000008: freed with the level): the chosen models' bundles, or with the fitting room (coop_looks_room "1") every
// bundle and the room's slots. G_InitGame (CoopMapCheck's hook) publishes the chosen models for the level script in
// coop_looks_wear_<kind><player> (maps\_coop_looks.gsc precaches them; maps\_coop.gsc body_follow dresses the bodies).
// Both PCs of a network game must choose the same before the level loads (the models' precache order is the level's state):
// the host's choice and its lobby row go to the partner with the session's start (SessionStart, below).
//
// The first-person hands need no slot: there are five, and the room registers the one a player looks at (cooplooksregister).
// cooplookshands() tells the level script what a player wears (maps\_coop_looks.gsc hands_watch gives each his own).
//
// The fitting room's slots: looks_slots.ff, eight copies of tag_origin named coop_look_<b|h><player index><a|b>, precached by
// the level script; cooplooksdress() makes one any catalog model while the level runs (Dress below), cooplooksregister()
// precaches a catalog model late (the room's final choice). The room itself: CoopLooksRoom.

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t ADD_XASSET = 0x45B5F0;
		constexpr std::uintptr_t ADD_XASSET_BACK = 0x45B5F7; // after SUB ESP,0x10 / MOV ECX,[ESP+0x14] (7 bytes)
		constexpr std::uintptr_t LOAD_TEXTURE_CALL = 0x44C13E; // in Load_GfxTextureLoad 0x44C0B0
		constexpr std::uintptr_t LOAD_TEXTURE = 0x600F90;
		constexpr std::uintptr_t SET_SOUND_DATA_CALL = 0x44AC72; // in Load_MssSound 0x44AB80: push data, push mssSound, call
		constexpr std::uintptr_t SND_SET_DATA = 0x593AE0;
		constexpr std::uintptr_t VAR_GFX_IMAGE = 0x8F8F10, VAR_TEXTURE_LOAD = 0x8F9060;
		constexpr std::uintptr_t ZONE_INDEX = 0x99B8FC;
		constexpr std::uintptr_t ZONES = 0xAC3000;
		constexpr std::uintptr_t ZONE_COUNT = 0x9438F4;
		constexpr std::size_t ZONE_SIZE = 0xA0;
		constexpr std::uintptr_t SIZE_HANDLERS = 0x6DF5F0; // int (*[33])(): DB_GetXAssetTypeSize's table
		constexpr std::uintptr_t DB_DONE_EVENT = 0xFC6308;
		constexpr std::uintptr_t MEM_LOW = 0x13C57D4, MEM_HIGH = 0x13C58E0; // g_mem's two ends: free = high - low
		constexpr int SOURCE_ALLOC = static_cast<int>(0x80000040u);
		constexpr int SOURCE_FREE = 0x40;
		// the own zones go with the level (unloaded by its free flag 8); the sign bit: an asset of theirs never replaces the
		// level's of the same name (DB_OverrideAsset compares the zones' flags as signed numbers), it is the same one
		constexpr int OWN_ALLOC = static_cast<int>(0x80000008u);
		constexpr int TYPES = 33;
		enum { T_PHYSPRESET = 1, T_XMODEL = 3, T_MATERIAL = 4, T_TECHSET = 5, T_IMAGE = 6 };

		volatile LONG sourcing = 0;    // a source zone is being loaded
		char sourceZone[64] = {};
		std::mutex copiesLock;
		std::vector<void*> copies;     // the headers given back instead of a registration
		int counts[TYPES] = {};
		std::unordered_map<std::string, void*> byName[TYPES]; // this source zone's assets by name (lower case)
		std::vector<std::string> buildModels; // what to write when the source zone is loaded (in that order)
		std::string buildBundle;	      // the source zone they come from: written as <buildPrefix><buildBundle>.ff
		std::string buildPrefix, compareWith;
		ULONGLONG sourceStart = 0;
		bool sourceWaiting = false, unloadAfter = false;

		// ---- A source zone's load ends at the last model the build wants from it (MW2 Enhanced's want_models / cut_rest, its
		// commit a1e0ece: the first build twice as fast). A zone file is one compressed stream, its assets in the order of its
		// asset list: the file's loader 0x449500 reads the list into g_varXAssetList 0x8F8CF4 {the script strings 8 bytes,
		// assetCount +8, assets +0xC}, then 0x449460 loads each 8-byte entry {type, header} in turn, the one being loaded in
		// varXAsset 0x8F8E48; an entry whose pointer is null reads nothing. An asset comes after everything it needs, and the
		// characters lie near a level file's start (its world, sounds and effects follow), so reading on to the end was most
		// of a bundle's build. When the last wanted model has registered, the entries after the one being loaded get a null
		// pointer: the loader goes through them reading nothing and ends the file its own way. Nothing is read after the list
		// either: no asset of the PC game puts data in the delayed blocks (KisakCOD: no DB_PushStreamPos(2) or (3)).
		// coop_looks_qa_fullread "1": every source zone read whole (the control). coop_looks_qa_depth "1": the log has how deep
		// each head, body and pair of hands lies in the zone's file.
		std::string Lower(const char* s); // (below)
		constexpr std::uintptr_t XASSET_LIST = 0x8F8CF4, VAR_XASSET = 0x8F8E48;
		constexpr std::uintptr_t LOAD_TOTAL_IN = 0x8F8D3C; // (the loader's z_stream 0x8F8D34: next_in, avail_in, total_in)
		std::vector<std::string> want; // the models wanted from the source zone (lower case), each until it has registered
		volatile LONG wantLeft = 0;    // (0: nothing is cut)
		volatile LONG cutAt = 0, cutOf = 0, cutBytes = 0; // the entry the load stopped after, of how many, that deep in the file
		bool depthLog = false;

		void WantModels()
		{
			want.clear();
			for (const auto& m : buildModels)
				want.push_back(Lower(m.c_str()));
			InterlockedExchange(&cutAt, 0);
			InterlockedExchange(&cutOf, 0);
			InterlockedExchange(&cutBytes, 0);
			const auto* whole = Dvars::Functions::Dvar_FindVar("coop_looks_qa_fullread");
			const auto* depth = Dvars::Functions::Dvar_FindVar("coop_looks_qa_depth");
			depthLog = depth && depth->current.string && depth->current.string[0] == '1';
			const bool all = whole && whole->current.string && whole->current.string[0] == '1';
			InterlockedExchange(&wantLeft, all ? 0 : static_cast<LONG>(want.size()));
		}

		// (the database thread, in the asset list's loop) the place in the list of the entry being loaded; false: not where it is known
		bool ListPlace(std::uint8_t*& assets, std::uint8_t*& cur, int& count)
		{
			count = *reinterpret_cast<const int*>(XASSET_LIST + 8);
			assets = *reinterpret_cast<std::uint8_t* const*>(XASSET_LIST + 0xC);
			cur = *reinterpret_cast<std::uint8_t* const*>(VAR_XASSET);
			return count > 0 && count < 4000000 && assets && cur >= assets && cur < assets + static_cast<std::size_t>(count) * 8 && !((cur - assets) % 8);
		}

		void CutRest()
		{
			std::uint8_t* assets = nullptr, * cur = nullptr;
			int count = 0;
			if (!ListPlace(assets, cur, count))
			{
				InterlockedExchange(&cutAt, -1);
				return;
			}
			for (std::uint8_t* p = cur + 8; p < assets + static_cast<std::size_t>(count) * 8; p += 8)
				std::memset(p + 4, 0, 4);
			InterlockedExchange(&cutOf, count);
			InterlockedExchange(&cutBytes, *reinterpret_cast<const LONG*>(LOAD_TOTAL_IN));
			InterlockedExchange(&cutAt, static_cast<LONG>((cur - assets) / 8) + 1);
		}

		// (FilterAdd, a model of the source zone registered, with everything it needs) the last wanted one ends the load
		void SourceModelIn(const char* name)
		{
			if (depthLog && (!std::strncmp(name, "body_", 5) || !std::strncmp(name, "head_", 5) || !std::strncmp(name, "view", 4)))
			{
				std::uint8_t* assets = nullptr, * cur = nullptr;
				int count = 0;
				const bool ok = ListPlace(assets, cur, count);
				Coop::Log("looks: depth: %s %s entry %d of %d, %d bytes into the file", sourceZone, name, ok ? static_cast<int>((cur - assets) / 8) + 1 : -1, count,
					static_cast<int>(*reinterpret_cast<const LONG*>(LOAD_TOTAL_IN)));
			}
			if (wantLeft <= 0)
				return;
			const std::string lower = Lower(name);
			for (auto& w : want)
				if (w == lower)
				{
					w.clear(); // (once)
					if (InterlockedDecrement(&wantLeft) == 0)
						CutRest();
					return;
				}
		}
		Game::dvar_s* loadForRenderer = nullptr;
		bool rendererWas = true;

		void RendererLoads(bool on)
		{
			if (!loadForRenderer)
				loadForRenderer = Dvars::Functions::Dvar_FindVar("r_loadForRenderer");
			if (!loadForRenderer)
				return;
			if (!on)
			{
				rendererWas = loadForRenderer->current.enabled;
				loadForRenderer->current.enabled = false;
			}
			else
				loadForRenderer->current.enabled = rendererWas;
		}

		const char* LoadingZone()
		{
			const int index = *reinterpret_cast<int*>(ZONE_INDEX);
			if (index <= 0 || index >= 33)
				return "";
			return reinterpret_cast<const char*>(ZONES + static_cast<std::size_t>(index) * ZONE_SIZE);
		}

		bool SourceLoading()
		{
			return sourcing && _stricmp(LoadingZone(), sourceZone) == 0;
		}

		int TypeSize(int type)
		{
			if (type < 0 || type >= TYPES)
				return 0;
			const auto handler = reinterpret_cast<int(__cdecl**)()>(SIZE_HANDLERS)[type];
			return handler ? handler() : 0;
		}

		const char* AssetName(int type, const void* h)
		{
			int at;
			switch (type)
			{
			case T_PHYSPRESET: case T_XMODEL: case T_MATERIAL: case T_TECHSET: at = 0; break;
			case T_IMAGE: at = 0x20; break;
			default: return nullptr;
			}
			return *reinterpret_cast<const char* const*>(static_cast<const std::uint8_t*>(h) + at);
		}

		std::string Lower(const char* s)
		{
			std::string r = s ? s : "";
			for (auto& c : r)
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return r;
		}

		unsigned MemFree()
		{
			return *reinterpret_cast<unsigned*>(MEM_HIGH) - *reinterpret_cast<unsigned*>(MEM_LOW);
		}

		unsigned AddressSpaceFree()
		{
			MEMORYSTATUSEX m = { sizeof(m) };
			return GlobalMemoryStatusEx(&m) ? static_cast<unsigned>(m.ullAvailVirtual >> 20) : 0;
		}

		// on the database thread, for every asset of every zone: 0 = register it as the game does, else the header to give back
		void* __cdecl FilterAdd(int type, void* header)
		{
			if (!header || !SourceLoading())
				return nullptr;
			if (type == Game::ASSET_TYPE_WEAPON && depthLog)
			{
				// (QA: every weapon of every mission's zone, for the fitting room's rule of which ones a player may take,
				// CoopLooksRoom.cpp's weapon rows)
				const auto* w = static_cast<const Game::WeaponDef_s*>(header);
				if (w->szInternalName && w->szInternalName[0] != ',')
					Coop::Log("looks: weapon: %s %s type %d class %d inventory %d view %d display \"%s\"", sourceZone, w->szInternalName, w->weapType, w->weapClass,
						w->inventoryType, w->gunXModel[0] ? 1 : 0, w->szDisplayName ? w->szDisplayName : "");
			}
			const char* name = AssetName(type, header);
			std::lock_guard<std::mutex> lock(copiesLock);
			// a reference of the zone to one of its own assets is that asset (the round trip of an own zone); one to another
			// zone's stays a reference (",mc/lambert1": the writer refers to it the same way)
			if (name && name[0] == ',')
			{
				const auto it = byName[type].find(Lower(name + 1));
				if (it != byName[type].end())
					return it->second;
			}
			const int size = TypeSize(type);
			void* copy = size > 0 ? std::malloc(static_cast<std::size_t>(size)) : nullptr;
			if (!copy)
				return header; // (not registered; its header stays where the loader had it)
			std::memcpy(copy, header, static_cast<std::size_t>(size));
			copies.push_back(copy);
			counts[type]++;
			if (name && name[0] && name[0] != ',')
			{
				byName[type][Lower(name)] = copy;
				if (type == T_XMODEL)
					SourceModelIn(name);
			}
			return copy;
		}

		__declspec(naked) void AddXAsset_Stub()
		{
			__asm
			{
				push eax                 // the type, kept
				push [esp + 8]           // the header
				push eax
				call FilterAdd
				add esp, 8
				test eax, eax
				jnz given
				pop eax
				sub esp, 0x10            // the original's first two instructions
				mov ecx, [esp + 0x14]
				push ADD_XASSET_BACK
				retn
			given:
				add esp, 4
				retn
			}
		}

		void __cdecl SetSoundData_Hook(void* mssSound, void* data)
		{
			if (SourceLoading())
				return; // (the sound keeps its data in the zone's memory, where the loader read it)
			reinterpret_cast<void(__cdecl*)(void*, void*)>(SND_SET_DATA)(mssSound, data);
		}

		void __cdecl LoadTexture_Hook()
		{
			void* image = *reinterpret_cast<void**>(VAR_GFX_IMAGE);
			void* load = *reinterpret_cast<void**>(VAR_TEXTURE_LOAD); // GfxTexture*: the image's texture field, the load definition in it
			const void* def = load ? *reinterpret_cast<void**>(load) : nullptr;
			if (CoopLooksZone::OnLoadTexture(image, def, SourceLoading()))
				return;
			reinterpret_cast<void(__cdecl*)()>(LOAD_TEXTURE)();
		}

		// a zone's slot (g_zones[1..32]: a loaded zone's has its name; the slots are taken in no order), 0 when not loaded
		int ZoneSlot(const std::string& zone)
		{
			for (int i = 1; i < 33; ++i)
				if (!_stricmp(reinterpret_cast<const char*>(ZONES + static_cast<std::size_t>(i) * ZONE_SIZE), zone.c_str()))
					return i;
			return 0;
		}

		void LogZones(const char* when)
		{
			const int count = *reinterpret_cast<int*>(ZONE_COUNT);
			std::string list;
			for (int i = 1; i < 33; ++i)
			{
				const char* z = reinterpret_cast<const char*>(ZONES + static_cast<std::size_t>(i) * ZONE_SIZE);
				if (!z[0])
					continue;
				const int flags = *reinterpret_cast<const int*>(ZONES + static_cast<std::size_t>(i) * ZONE_SIZE + 0x40);
				list += Utils::String::VA(" %s(0x%x)", z, flags);
			}
			Coop::Log("looks: %s: zone memory free %u MB, address space free %u MB, %d zones:%s", when, MemFree() >> 20, AddressSpaceFree(), count, list.c_str());
		}

		bool IsCatalogName(const char* n)
		{
			return n && (!std::strncmp(n, "body_", 5) || !std::strncmp(n, "head_", 5) || !std::strncmp(n, "viewhands_", 10));
		}

		void LogModels()
		{
			int shown = 0;
			for (const auto& k : byName[T_XMODEL])
			{
				const auto* m = static_cast<const std::uint8_t*>(k.second);
				const char* name = AssetName(T_XMODEL, m);
				if (!IsCatalogName(name))
					continue;
				const int surfs = m[6];
				const auto* mats = *reinterpret_cast<void* const* const*>(m + 0x24);
				std::string list;
				for (int s = 0; s < surfs && mats && s < 8; ++s)
					list += Utils::String::VA(" %s", mats[s] ? AssetName(T_MATERIAL, mats[s]) : "?");
				Coop::Log("looks: probe: %s: %d bones, %d surfaces, %d LODs; materials%s", name, m[4], surfs,
					static_cast<int>(*reinterpret_cast<const std::int16_t*>(m + 0xC4)), list.c_str());
				++shown;
			}
			Coop::Log("looks: probe: %d heads, bodies and view hands in it", shown);
		}

		// (QA) the process's allocations of address space, by allocation base: what a source zone's load and unload leave
		struct Region { std::size_t size = 0, committed = 0; DWORD type = 0; };
		std::map<std::uintptr_t, Region> regionsBefore;
		bool regionsTaken = false;

		std::map<std::uintptr_t, Region> Regions()
		{
			std::map<std::uintptr_t, Region> out;
			SYSTEM_INFO si{};
			GetSystemInfo(&si);
			auto a = reinterpret_cast<std::uintptr_t>(si.lpMinimumApplicationAddress);
			const auto end = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
			MEMORY_BASIC_INFORMATION mbi{};
			while (a < end && VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof(mbi)) == sizeof(mbi))
			{
				if (mbi.State != MEM_FREE)
				{
					Region& r = out[reinterpret_cast<std::uintptr_t>(mbi.AllocationBase)];
					r.size += mbi.RegionSize;
					if (mbi.State == MEM_COMMIT)
						r.committed += mbi.RegionSize;
					r.type = mbi.Type;
				}
				const auto next = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
				if (next <= a)
					break;
				a = next;
			}
			return out;
		}

		void RegionsDiff(const char* when)
		{
			if (!regionsTaken)
				return;
			const auto now = Regions();
			std::vector<std::pair<std::size_t, std::string>> grown;
			std::size_t total = 0, gone = 0;
			for (const auto& [base, r] : now)
			{
				const auto it = regionsBefore.find(base);
				const std::size_t was = it == regionsBefore.end() ? 0 : it->second.size;
				if (r.size > was)
				{
					total += r.size - was;
					const char* type = r.type == MEM_IMAGE ? "image" : r.type == MEM_MAPPED ? "mapped" : "private";
					grown.emplace_back(r.size - was, Utils::String::VA("0x%08x %s %u KB (committed %u KB)%s", static_cast<unsigned>(base), type,
						static_cast<unsigned>((r.size - was) >> 10), static_cast<unsigned>(r.committed >> 10), was ? " grown" : ""));
				}
			}
			for (const auto& [base, r] : regionsBefore)
				if (!now.count(base))
					gone += r.size;
			std::sort(grown.begin(), grown.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
			std::string list;
			for (std::size_t i = 0; i < grown.size() && i < 8; ++i)
				list += "; " + grown[i].second;
			Coop::Log("looks: address space %s: %u allocations new or larger, %u KB; %u KB let go%s", when, static_cast<unsigned>(grown.size()),
				static_cast<unsigned>(total >> 10), static_cast<unsigned>(gone >> 10), list.c_str());
		}

		void Unload()
		{
			const ULONGLONG t0 = GetTickCount64();
			Game::XZoneInfo info{ nullptr, 0, SOURCE_FREE };
			Game::DB_LoadXAssets(&info, 1, 0);
			WaitForSingleObject(*reinterpret_cast<HANDLE*>(DB_DONE_EVENT), 10000);
			std::lock_guard<std::mutex> lock(copiesLock);
			for (void* c : copies)
				std::free(c);
			const std::size_t n = copies.size();
			copies.clear();
			for (auto& m : byName)
				m.clear();
			CoopLooksZone::CaptureReset();
			Coop::Log("looks: %s unloaded in %llu ms, %u header copies let go", sourceZone, GetTickCount64() - t0, static_cast<unsigned>(n));
			LogZones("after the unload");
			RegionsDiff("after the unload, against before the load");
		}

		std::string ZoneList(const std::string& zone); // (with the catalog, below)
		std::string ListPath(const std::string& zone);

		void SourceDone()
		{
			std::string types;
			for (int t = 0; t < TYPES; ++t)
				if (counts[t])
					types += Utils::String::VA(" %d:%d", t, counts[t]);
			const std::string read = cutAt > 0 ? Utils::String::VA("read up to asset %ld of %ld, %.1f MB into the file", cutAt, cutOf, cutBytes / 1048576.0)
				: cutAt < 0 ? std::string("read whole: the asset list was not found") : std::string("read whole");
			InterlockedExchange(&wantLeft, 0);
			Coop::Log("looks: %s loaded in %llu ms, %s, nothing of it registered (type:count%s)", sourceZone, GetTickCount64() - sourceStart, read.c_str(), types.c_str());
			LogZones("after the source zone's load");
			RegionsDiff("after the load, against before it");
			if (buildModels.empty())
				LogModels();
			if (!buildBundle.empty())
			{
				std::vector<const void*> headers;
				for (const auto& model : buildModels)
				{
					void* h = nullptr;
					{
						std::lock_guard<std::mutex> lock(copiesLock);
						const auto it = byName[T_XMODEL].find(Lower(model.c_str()));
						if (it != byName[T_XMODEL].end())
							h = it->second;
					}
					if (h)
						headers.push_back(h);
					else
						Coop::Log("looks: build: %s is not in %s", model.c_str(), sourceZone);
				}
				const ULONGLONG t0 = GetTickCount64();
				const std::string zone = buildPrefix + buildBundle;
				std::string msg;
				std::vector<std::string> left;
				const long long size = headers.empty() ? 0 : CoopLooksZone::BuildMany(headers, zone, msg, left, &byName[T_TECHSET]);
				if (size)
					Coop::Log("looks: build: %s.ff written, %u of %u models, %lld bytes in %llu ms: %s", zone.c_str(), static_cast<unsigned>(headers.size() - left.size()),
						static_cast<unsigned>(buildModels.size()), size, GetTickCount64() - t0, msg.c_str());
				else
					Coop::Log("looks: build: %s NOT written: %s", zone.c_str(), headers.empty() ? "none of its models is in the source zone" : msg.c_str());
				for (const auto& l : left)
					Coop::Log("looks: build: left out of %s: %s", zone.c_str(), l.c_str());
				// (what it was written from: Built() asks for the bundle again when the catalog has other models for this zone)
				if (size && buildPrefix == CoopLooksZone::PREFIX)
					Utils::IO::WriteFile(ListPath(buildBundle), ZoneList(buildBundle));
				if (!compareWith.empty())
				{
					std::string same;
					const bool ok = CoopLooksZone::Same(CoopLooksZone::ZonePath(compareWith + buildBundle), CoopLooksZone::ZonePath(zone), same);
					Coop::Log("looks: round trip: %s%s.ff and %s.ff: %s%s", compareWith.c_str(), buildBundle.c_str(), zone.c_str(), same.c_str(), ok ? "" : " (DIFFERENT)");
				}
			}
			if (unloadAfter)
				Unload();
		}

		// the source zone is in: write, unload (Tick, or BuildNow's wait)
		void Finish()
		{
			sourceWaiting = false;
			InterlockedExchange(&sourcing, 0);
			CoopLooksZone::Capture(false);
			RendererLoads(true);
			SourceDone();
		}

		void Tick()
		{
			if (!sourceWaiting)
				return;
			if (WaitForSingleObject(*reinterpret_cast<HANDLE*>(DB_DONE_EVENT), 0) != WAIT_OBJECT_0)
				return;
			Finish();
		}

		// the main thread waits for the database (the level's load is held, its loading screen drawn by the render thread),
		// answering Windows meanwhile: nothing is taken from the queue (MW2 Enhanced looks.c wait_for_zones: a load of seconds
		// made Windows mark the window "not responding")
		bool WaitDatabase(DWORD ms)
		{
			const ULONGLONG t0 = GetTickCount64();
			const HANDLE done = *reinterpret_cast<HANDLE*>(DB_DONE_EVENT);
			while (WaitForSingleObject(done, 10) == WAIT_TIMEOUT)
			{
				MSG msg;
				PeekMessageA(&msg, nullptr, 0, 0, PM_NOREMOVE);
				if (GetTickCount64() - t0 > ms)
					return false;
			}
			return true;
		}

		bool Qa()
		{
			char v[8];
			return GetEnvironmentVariableA("COD4COOP_QA", v, sizeof(v)) > 0;
		}

		bool LoadSource(const char* zone, bool unload)
		{
			if (sourceWaiting || sourcing)
				return false;
			strncpy_s(sourceZone, zone, _TRUNCATE);
			if (!FastFiles::Exists(sourceZone))
			{
				Coop::Log("looks: no zone %s", sourceZone);
				return false;
			}
			LogZones("before the source zone");
			regionsTaken = GetEnvironmentVariableA("COD4COOP_QA", nullptr, 0) != 0;
			if (regionsTaken)
				regionsBefore = Regions();
			{
				std::lock_guard<std::mutex> lock(copiesLock);
				std::memset(counts, 0, sizeof(counts));
				for (auto& m : byName)
					m.clear();
			}
			CoopLooksZone::CaptureReset();
			CoopLooksZone::Capture(true);
			unloadAfter = unload;
			Game::XZoneInfo info{ sourceZone, SOURCE_ALLOC, 0 };
			sourceStart = GetTickCount64();
			WantModels();
			InterlockedExchange(&sourcing, 1);
			RendererLoads(false);
			Game::DB_LoadXAssets(&info, 1, 0);
			sourceWaiting = true;
			Coop::Log("looks: loading %s as a source zone (alloc 0x%x)", sourceZone, static_cast<unsigned>(SOURCE_ALLOC));
			return true;
		}

		// the models worn in this level: kind (body, head) and player
		constexpr int KIND_N = CoopLooks::KIND_COUNT;
		const char* const KINDS[KIND_N] = { "body", "head", "hands" };
		// (the game keeps a dvar's name pointer: literals, not a formatted buffer)
		const char* const DVAR_CHOICE[KIND_N][2] = { { "coop_looks_body0", "coop_looks_body1" }, { "coop_looks_head0", "coop_looks_head1" },
			{ "coop_looks_hands0", "coop_looks_hands1" } };
		const char* const DVAR_WEAR[KIND_N][2] = { { "coop_looks_wear_body0", "coop_looks_wear_body1" }, { "coop_looks_wear_head0", "coop_looks_wear_head1" },
			{ "coop_looks_wear_hands0", "coop_looks_wear_hands1" } };
		std::string wanted[KIND_N][2];
		bool wantedZone[KIND_N][2] = {};
		// the head that goes with a chosen body that has none in it, while no head is chosen (CoopLooks::HeadFor): its bundle
		// loads with the level's, and the level script wears it where the mission's own men have no head to keep
		const char* const DVAR_SPARE[2] = { "coop_looks_wear_spare0", "coop_looks_wear_spare1" };
		std::string spare[2];
		bool spareZone[2] = {};
		std::string zoneNames[24];
		Game::dvar_s* looksDvar[KIND_N][2] = {};
	}

	namespace
	{
		// The catalog (cod4coop\looks\catalog.txt, made by tools/make_looks_catalog.py): a line a model, kind (head / body / hands),
		// the model, the source zone it is built from, its English and Russian names, tab-separated.
		struct Entry
		{
			std::string kind, model, zone, en, ru;
		};
		std::vector<Entry> catalog;
		bool catalogRead = false;

		void ReadCatalog()
		{
			if (catalogRead)
				return;
			catalogRead = true;
			char exe[MAX_PATH] = {};
			GetModuleFileNameA(nullptr, exe, MAX_PATH);
			std::string path(exe);
			path = path.substr(0, path.find_last_of("\\/") + 1) + "cod4coop\\looks\\catalog.txt";
			std::ifstream in(path, std::ios::binary);
			std::string line;
			while (std::getline(in, line))
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				if (line.empty() || line[0] == '#')
					continue;
				std::vector<std::string> f;
				std::size_t at = 0;
				for (;;)
				{
					const std::size_t tab = line.find('\t', at);
					f.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
					if (tab == std::string::npos)
						break;
					at = tab + 1;
				}
				if (f.size() >= 5 && (f[0] == "head" || f[0] == "body" || f[0] == "hands"))
					catalog.push_back({ f[0], f[1], f[2], f[3], f[4] });
			}
			Coop::Log("looks: catalog %s: %u models", path.c_str(), static_cast<unsigned>(catalog.size()));
		}

		const Entry* InCatalog(const std::string& model)
		{
			ReadCatalog();
			for (const auto& e : catalog)
				if (!_stricmp(e.model.c_str(), model.c_str()))
					return &e;
			return nullptr;
		}

		int ZoneMemoryFreeMB()
		{
			return static_cast<int>(MemFree() >> 20);
		}

		// A source zone's models of the catalog are written into one own zone, looks_<source zone>.ff (12 files for the whole
		// catalog: the fitting room loads them all at once, and the game holds 32 zones in all, a level about eight).
		std::string BundleName(const std::string& zone)
		{
			return CoopLooksZone::PREFIX + zone;
		}

		// the catalog's models of a source zone, a line each, in the catalog's order: what its bundle is written from
		std::string ZoneList(const std::string& zone)
		{
			ReadCatalog();
			std::string list = Utils::String::VA("writer %d\n", CoopLooksZone::WRITER); // (and the writer that made it)
			for (const auto& e : catalog)
				if (!_stricmp(e.zone.c_str(), zone.c_str()))
					list += e.model + "\n";
			return list;
		}

		// (looks_<zone>.txt beside the bundle: the list it was written from)
		std::string ListPath(const std::string& zone)
		{
			std::string path = CoopLooksZone::ZonePath(BundleName(zone));
			const std::size_t dot = path.find_last_of('.');
			return (dot == std::string::npos ? path : path.substr(0, dot)) + ".txt";
		}

		// the bundle is there, written from the catalog's models of that zone as they are now
		bool Built(const std::string& zone)
		{
			if (!Utils::IO::FileExists(CoopLooksZone::ZonePath(BundleName(zone))))
				return false;
			const std::string list = ListPath(zone);
			return Utils::IO::FileExists(list) && Utils::IO::ReadFile(list) == ZoneList(zone);
		}

		// the catalog's models of a source zone, in the catalog's order, to be written (buildModels, buildBundle)
		void ZoneModels(const std::string& zone)
		{
			ReadCatalog();
			buildModels.clear();
			for (const auto& e : catalog)
				if (!_stricmp(e.zone.c_str(), zone.c_str()))
					buildModels.push_back(e.model);
			buildBundle = zone;
		}

		std::vector<std::string> CatalogZones()
		{
			ReadCatalog();
			std::vector<std::string> zones;
			for (const auto& e : catalog)
				if (std::find(zones.begin(), zones.end(), e.zone) == zones.end())
					zones.push_back(e.zone);
			return zones;
		}

		// A chosen model without its own zone is built as the level starts, before the level's zones (the level's load waits;
		// its loading screen stays up): its source zone is loaded, every catalog model of that zone without its own zone is
		// written, the zone is unloaded. The last level's zones are still in then (their unload is part of the level's
		// DB_LoadXAssets call): a source zone is loaded only with room for the largest one (icbm, 94 MB of zone memory).
		constexpr int SOURCE_ROOM_MB = 128;

		bool BuildNow(const std::string& zone)
		{
			if (sourceWaiting)
			{
				// (a QA build still loading: finished first, a level's load would unload its zone)
				if (!WaitDatabase(30000))
					return false;
				Finish();
			}
			if (ZoneMemoryFreeMB() < SOURCE_ROOM_MB)
			{
				Coop::Log("looks: %s not loaded to build from: zone memory free %d MB, %d needed", zone.c_str(), ZoneMemoryFreeMB(), SOURCE_ROOM_MB);
				return false;
			}
			ZoneModels(zone);
			buildPrefix = CoopLooksZone::PREFIX;
			compareWith.clear();
			const ULONGLONG t0 = GetTickCount64();
			if (!LoadSource(zone.c_str(), true))
				return false;
			if (!WaitDatabase(30000))
			{
				Coop::Log("looks: %s did not load in 30 s", zone.c_str());
				return false; // (Tick finishes it when it comes)
			}
			Finish();
			Coop::Log("looks: %s built as the level starts (%u catalog models), %llu ms", BundleName(zone).c_str(), static_cast<unsigned>(buildModels.size()), GetTickCount64() - t0);
			return Built(zone);
		}
	}

	namespace
	{
		// ---- The fitting room's slots (MW2 Enhanced transplant.c's looks copies, for CoD4): eight models of their own,
		// coop_look_<b|h><player><a|b>, written once from tag_origin into looks_slots.ff (BuildCopies: the model under each name,
		// its materials as references) and loaded with a level whose room opens, beside every bundle. The room's script precaches
		// them and puts them on a player's character; cooplooksdress() makes a slot a catalog model: the slot's XModel (its pool
		// entry) takes the model's whole header but the name, so it is that model, bones and all, drawn from its bundle's memory.
		// A slot is never dressed while an entity wears it: the room dresses the other of a pair (a, b) and then puts it on, and
		// setmodel / attach rebuild the entity's DObj on both sides (the server's at once, the client's at the next snapshot:
		// g_clientDirty, KisakCOD cg_snapshot.cpp), which read the bones then. The slots get their own header back as the game VM
		// shuts down, before the level's zones go (an unload marks the assets in use: Mark_XModel reads the bone names and the
		// materials, KisakCOD db_load.cpp), and are looked up again in the next level.
		const char* const SLOTS[8] = { "coop_look_b0a", "coop_look_b0b", "coop_look_h0a", "coop_look_h0b", "coop_look_b1a", "coop_look_b1b", "coop_look_h1a", "coop_look_h1b" };
		constexpr const char* SLOTS_ZONE = "looks_slots";
		constexpr std::size_t XMODEL_SIZE = 0xDC;
		struct Slot
		{
			std::uint8_t* model = nullptr;
			std::uint8_t own[XMODEL_SIZE] = {};
			std::string wears;
		};
		Slot slots[8];
		bool slotsQueued = false;
		Game::dvar_s* roomDvar = nullptr;

		// The models a player registers late (cooplooksregister, the room's choice as it closes): G_ModelIndex 0x4ECEA0 (the name
		// in EDI) takes a name not precached yet only while the level initializes (level.initializing 0xE18E40; else "model '%s'
		// not precached"): it is set for the call. Both PCs of a network game call it in the same frame: the same index.
		constexpr std::uintptr_t G_MODEL_INDEX = 0x4ECEA0, LEVEL_INITIALIZING = 0xE18E40;
		constexpr std::uintptr_t MODEL_STRINGS = 0x14B21E0; // the models' config strings (script strings), by model index
		constexpr int PS_VIEWMODEL = 0xE0;		    // gclient ps.viewmodelIndex (PlayerCmd_SetViewmodel 0x4A8850)

		int __declspec(naked) ModelIndex(const char* /*name*/)
		{
			__asm
			{
				push edi
				mov edi, [esp + 8]
				mov eax, G_MODEL_INDEX
				call eax
				pop edi
				ret
			}
		}

		int SlotIndex(const char* name)
		{
			for (int i = 0; name && i < 8; ++i)
				if (!_stricmp(name, SLOTS[i]))
					return i;
			return -1;
		}

		// a model that is in (its zone loaded): never ask for one that may not be (a lookup of a missing name makes a default entry)
		std::uint8_t* ModelIn(const char* name)
		{
			auto* h = static_cast<std::uint8_t*>(Game::DB_FindXAssetHeader(static_cast<Game::XAssetType>(T_XMODEL), name).data);
			if (!h || !*reinterpret_cast<const char* const*>(h) || _stricmp(*reinterpret_cast<const char* const*>(h), name))
				return nullptr;
			return h;
		}

		// a catalog model whose bundle is loaded or loading (with the level, or the room's)
		bool CatalogModelIn(const char* model, std::string& why)
		{
			const Entry* e = model && *model ? InCatalog(model) : nullptr;
			if (!e)
			{
				why = "not in the catalog";
				return false;
			}
			if (!ZoneSlot(BundleName(e->zone)))
			{
				why = BundleName(e->zone) + " is not loaded";
				return false;
			}
			return true;
		}

		bool BuildSlots()
		{
			if (Utils::IO::FileExists(CoopLooksZone::ZonePath(SLOTS_ZONE)))
				return true;
			// (the lookup first: DB_IsXAssetDefault is safe on a name in the table, a default entry included)
			void* t = Game::DB_FindXAssetHeader(static_cast<Game::XAssetType>(T_XMODEL), "tag_origin").data;
			if (!t || Game::DB_IsXAssetDefault(static_cast<Game::XAssetType>(T_XMODEL), "tag_origin"))
			{
				Coop::Log("looks: no slots: tag_origin is not loaded to copy");
				return false;
			}
			const std::vector<std::string> names(SLOTS, SLOTS + 8);
			std::string msg;
			const long long size = CoopLooksZone::BuildCopies(t, names, SLOTS_ZONE, msg);
			if (size)
				Coop::Log("looks: %s.ff written (eight copies of tag_origin), %lld bytes: %s", SLOTS_ZONE, size, msg.c_str());
			else
				Coop::Log("looks: %s NOT written: %s", SLOTS_ZONE, msg.c_str());
			return size != 0;
		}

		bool Dress(const char* slotName, const char* model, std::string& why)
		{
			const int i = SlotIndex(slotName);
			if (i < 0)
			{
				why = "not a slot";
				return false;
			}
			if (!ZoneSlot(SLOTS_ZONE))
			{
				why = "the slots' zone is not loaded";
				return false;
			}
			Slot& slot = slots[i];
			if (!slot.model)
			{
				slot.model = ModelIn(SLOTS[i]);
				if (!slot.model)
				{
					why = "the slot is not in";
					return false;
				}
				std::memcpy(slot.own, slot.model, XMODEL_SIZE);
			}
			if (!model || !*model)
			{
				std::memcpy(slot.model + 4, slot.own + 4, XMODEL_SIZE - 4);
				slot.wears.clear();
				return true;
			}
			if (!CatalogModelIn(model, why))
				return false;
			const std::uint8_t* donor = ModelIn(model);
			if (!donor)
			{
				why = "not found in its zone";
				return false;
			}
			std::memcpy(slot.model + 4, donor + 4, XMODEL_SIZE - 4); // (the name stays the slot's)
			slot.wears = model;
			return true;
		}

		void SlotsUndress(const char* when)
		{
			int n = 0;
			for (auto& slot : slots)
			{
				if (slot.model && !slot.wears.empty())
				{
					std::memcpy(slot.model + 4, slot.own + 4, XMODEL_SIZE - 4);
					++n;
				}
				slot.model = nullptr;
				slot.wears.clear();
			}
			if (n)
				Coop::Log("looks: %d slot(s) given their own back %s", n, when);
		}

		int Register(const char* model, std::string& why)
		{
			if (!CatalogModelIn(model, why))
				return 0;
			int& initializing = *reinterpret_cast<int*>(LEVEL_INITIALIZING);
			const int was = initializing;
			initializing = 1;
			const int index = ModelIndex(model);
			initializing = was;
			return index;
		}
	}

	namespace
	{
		const char* SessionState(); // (the session's coop_looks_session: below)
	}

	int CoopLooks::LevelZones(Game::XZoneInfo* info, int max, const char* level)
	{
		ReadCatalog();
		// a level loaded anew: its fitting room may open (maps\_coop_looks room: "coop_looks_opened" is the level whose room was)
		Dvars::Functions::Dvar_SetStringByName("coop_looks_opened", "");
		// the bundles: every one with a fitting room in this level, else the chosen models' (each built first when it is not yet:
		// its source zone loaded and unloaded before the level's zones)
		// (in a session its state; without one, a test's coop_looks_room "1")
		const char* session = SessionState();
		const bool off = !std::strcmp(session, "0");
		const bool sessionRoom = !std::strcmp(session, "1") || !std::strcmp(session, "2");
		// F.N.G. (MW2 Enhanced's S.S.D.D., asked for there: "no fitting room is needed at the training"): none in a session. The
		// players wear the choice kept from before, and a "once a session" game keeps its room for the next mission (its state
		// stays "1"). A test's coop_looks_room "1" still opens one there (set on both PCs of a pair).
		const bool test = roomDvar && roomDvar->current.string && !std::strcmp(roomDvar->current.string, "1");
		const bool trainer = sessionRoom && !test && level && !_stricmp(level, "killhouse");
		if (trainer)
			Coop::Log("looks: F.N.G. has no fitting room%s", !std::strcmp(session, "1") ? " (once a session: it opens at the next mission)" : "");
		const bool room = *session ? sessionRoom && !trainer : test;
		std::vector<std::string> zones;
		if (room)
			zones = CatalogZones();
		for (int k = 0; k < KIND_N; ++k)
			for (int p = 0; p < 2; ++p)
			{
				const char* chosen = looksDvar[k][p] && looksDvar[k][p]->current.string && !off ? looksDvar[k][p]->current.string : "";
				if (!chosen[0])
					continue;
				const Entry* e = InCatalog(chosen);
				if (!e)
				{
					Coop::Log("looks: %s is not in the catalog", chosen);
					continue;
				}
				if (std::find(zones.begin(), zones.end(), e->zone) == zones.end())
					zones.push_back(e->zone);
			}
		for (int p = 0; p < 2; ++p)
		{
			spare[p].clear();
			spareZone[p] = false;
			const char* body = looksDvar[BODY][p] && looksDvar[BODY][p]->current.string && !off ? looksDvar[BODY][p]->current.string : "";
			const char* head = looksDvar[HEAD][p] && looksDvar[HEAD][p]->current.string && !off ? looksDvar[HEAD][p]->current.string : "";
			const char* goes = *body && !*head ? HeadFor(body) : nullptr;
			const Entry* e = goes ? InCatalog(goes) : nullptr;
			if (!e)
				continue;
			spare[p] = e->model;
			if (std::find(zones.begin(), zones.end(), e->zone) == zones.end())
				zones.push_back(e->zone);
		}
		for (const auto& z : zones)
			if (!Built(z))
				BuildNow(z);
		int n = 0;
		long long bytes = 0;
		for (const auto& z : zones)
		{
			if (!Built(z))
				continue;
			if (n >= max || n >= 20)
			{
				Coop::Log("looks: no room in the level's zone list for %s", BundleName(z).c_str());
				break;
			}
			zoneNames[n] = BundleName(z);
			bytes += static_cast<long long>(Utils::IO::FileSize(CoopLooksZone::ZonePath(zoneNames[n])));
			info[n].name = zoneNames[n].c_str();
			info[n].allocFlags = OWN_ALLOC;
			info[n].freeFlags = 0;
			++n;
		}
		slotsQueued = false;
		if (room && n < max && BuildSlots())
		{
			zoneNames[n] = SLOTS_ZONE;
			info[n].name = zoneNames[n].c_str();
			info[n].allocFlags = OWN_ALLOC;
			info[n].freeFlags = 0;
			++n;
			slotsQueued = true;
		}
		for (int k = 0; k < KIND_N; ++k)
			for (int p = 0; p < 2; ++p)
			{
				wantedZone[k][p] = false;
				wanted[k][p] = looksDvar[k][p] && looksDvar[k][p]->current.string && !off ? looksDvar[k][p]->current.string : "";
				const Entry* e = wanted[k][p].empty() ? nullptr : InCatalog(wanted[k][p]);
				for (int i = 0; e && i < n; ++i)
					wantedZone[k][p] = wantedZone[k][p] || zoneNames[i] == BundleName(e->zone);
			}
		for (int p = 0; p < 2; ++p)
		{
			const Entry* e = spare[p].empty() ? nullptr : InCatalog(spare[p]);
			for (int i = 0; e && i < n; ++i)
				spareZone[p] = spareZone[p] || zoneNames[i] == BundleName(e->zone);
		}
		if (n)
			Coop::Log("looks: %d own zone(s) loaded with the level, %lld KB%s; zone memory free %d MB", n, bytes >> 10,
				room ? " (the fitting room's: every bundle and the slots)" : "", ZoneMemoryFreeMB());
		return n;
	}

	void CoopLooks::LevelStart()
	{
		for (int k = 0; k < KIND_N; ++k)
			for (int p = 0; p < 2; ++p)
			{
				// (its zone was queued with the level's: it may still be loading, as the level's own zone may be; the script's
				// precachemodel waits for the model then, as the game's own lookups wait for the level's assets. Not
				// DB_IsXAssetDefault to ask: on a name not in the table yet it returns with the table's read count still raised
				// (KisakCOD db_registry.cpp, its "unreachable" end), and the database thread then waited forever in its next
				// DB_AddXAsset, the level's load with it: QA 2026-12-22, lw2)
				const std::string wear = wantedZone[k][p] ? wanted[k][p] : std::string();
				if (!wear.empty())
					Coop::Log("looks: player %d wears the %s %s", p + 1, KINDS[k], wear.c_str());
				Dvars::Functions::Dvar_SetStringByName(DVAR_WEAR[k][p], wear.c_str());
			}
		for (int p = 0; p < 2; ++p)
		{
			const std::string wear = spareZone[p] ? spare[p] : std::string();
			if (!wear.empty())
				Coop::Log("looks: player %d's body has no head in it and none is chosen: %s goes with it where the mission's men have none", p + 1,
					wear.c_str());
			Dvars::Functions::Dvar_SetStringByName(DVAR_SPARE[p], wear.c_str());
		}
		for (auto& slot : slots)
			slot.model = nullptr, slot.wears.clear(); // (undressed as the last VM shut down; looked up again in this level)
		Dvars::Functions::Dvar_SetStringByName("coop_looks_slots", slotsQueued ? "1" : "");
		LogZones("the level's zones");
	}

	namespace
	{
		std::vector<const Entry*> KindList(int kind)
		{
			ReadCatalog();
			std::vector<const Entry*> list;
			for (const auto& e : catalog)
				if (kind >= 0 && kind < KIND_N && e.kind == KINDS[kind])
					list.push_back(&e);
			return list;
		}
	}

	int CoopLooks::Count(int kind)
	{
		return static_cast<int>(KindList(kind).size());
	}

	const char* CoopLooks::Model(int kind, int i)
	{
		const auto list = KindList(kind);
		return i >= 0 && i < static_cast<int>(list.size()) ? list[i]->model.c_str() : nullptr;
	}

	std::string CoopLooks::Title(int kind, int i, bool russian)
	{
		const auto list = KindList(kind);
		if (i < 0 || i >= static_cast<int>(list.size()))
			return "";
		return russian ? list[i]->ru : list[i]->en;
	}

	int CoopLooks::IndexOf(int kind, const char* model)
	{
		const auto list = KindList(kind);
		for (int i = 0; model && i < static_cast<int>(list.size()); ++i)
			if (!_stricmp(list[i]->model.c_str(), model))
				return i;
		return -1;
	}

	// The game's names tell which head is whose: head_sp_usmc_zach_zach_body and head_sp_opforce_gas_mask_body_f end with the
	// body's last word, head_sp_arab_regular_asad is the man of body_sp_arab_regular_asad (the Loyalists' bodies say "russian"
	// where their heads do not). The best head: the most words in common at the names' start (the man, else the army), then
	// one that names the body's last word, then one of the body's own source zone (its bundle is loaded with the body's), then
	// the first in the catalog.
	const char* CoopLooks::HeadFor(const char* body)
	{
		const Entry* b = body && *body ? InCatalog(body) : nullptr;
		if (!b || b->kind != "body" || b->model.find("body_complete") != std::string::npos || b->model.rfind("body_", 0) != 0)
			return nullptr;
		const auto words = [](const std::string& name)
		{
			std::vector<std::string> list;
			std::size_t at = 0;
			for (;;)
			{
				const std::size_t end = name.find('_', at);
				const std::string w = name.substr(at, end == std::string::npos ? std::string::npos : end - at);
				if (w != "russian")
					list.push_back(w);
				if (end == std::string::npos)
					break;
				at = end + 1;
			}
			return list;
		};
		const auto ends = [](const std::string& text, const std::string& tail)
		{
			return text.size() >= tail.size() && !text.compare(text.size() - tail.size(), tail.size(), tail);
		};
		const std::vector<std::string> name = words(b->model.substr(5));
		const std::string last = name.empty() ? "" : name.back();
		const Entry* best = nullptr;
		int bestScore = -1;
		for (const auto& e : catalog)
		{
			if (e.kind != "head" || e.model.rfind("head_", 0) != 0)
				continue;
			const std::vector<std::string> head = words(e.model.substr(5));
			int common = 0;
			while (common < static_cast<int>(name.size()) && common < static_cast<int>(head.size()) && name[common] == head[common])
				++common;
			const bool named = !last.empty() && (ends(e.model, "_body_" + last) || ends(e.model, "_" + last + "_body") || ends(e.model, "_" + last + "body"));
			const int score = common * 1000 + (named ? 10 : 0) + (e.zone == b->zone ? 1 : 0);
			if (score > bestScore)
			{
				best = &e;
				bestScore = score;
			}
		}
		return best ? best->model.c_str() : nullptr;
	}

	// ---- sessions: the lobby's "Change of looks" row and the kept choice (MW2 Enhanced's looks.c choice_*, access.c)
	// The host's row (coop_looks_mode, saved: its next games keep it) goes to the partner with the session's start (coopLaunch,
	// CoopNet), with the choice the session starts with: the host's last one. Both PCs start the session alike (SessionStart):
	// coop_looks_session, a dvar the level script may set ("" no session, "0" off: the mission's own models, no room; "1" once a
	// session: the room at its first mission, "3" once it was open (maps\_coop_looks.gsc), the choice worn after; "2" before each
	// mission) and the choice dvars. Within a session both PCs keep the room's choice in those dvars (the same frames give both
	// the same); the host also writes it to cache\choice_net.txt for its next session (a partner's own file would part the two
	// games), the split screen to cache\choice.txt. A session's end clears the dvars: the next one starts from the files.
	namespace
	{
		Game::dvar_s* modeDvar = nullptr;
		const char* const SESSION_DVAR = "coop_looks_session";
		const char* const CHOICE_SPLIT = "choice.txt";
		const char* const CHOICE_NET = "choice_net.txt";

		std::string CacheFile(const char* name)
		{
			char exe[MAX_PATH] = {};
			GetModuleFileNameA(nullptr, exe, MAX_PATH);
			const std::string path(exe);
			return path.substr(0, path.find_last_of("\\/") + 1) + CoopLooksZone::FOLDER + name;
		}

		// a choice's word for player p's kind k (0 body, 1 head, 2 hands): a model of the catalog of that kind, else "" (the
		// mission's own)
		std::string ChoiceWord(const std::string& word, int k)
		{
			if (word.empty() || word == "-")
				return "";
			const Entry* e = InCatalog(word);
			if (!e || e->kind != KINDS[k])
			{
				Coop::Log("looks: \"%s\" is no %s of the catalog: the mission's own instead", word.substr(0, 64).c_str(), KINDS[k]);
				return "";
			}
			return e->model;
		}

		const char* SessionState()
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(SESSION_DVAR);
			return d && d->current.string ? d->current.string : "";
		}
	}

	bool CoopLooks::Active()
	{
		ReadCatalog();
		return !catalog.empty();
	}

	std::string CoopLooks::Fingerprint()
	{
		if (!Active())
			return "-";
		// FNV-1a over the list itself (kind, model, zone): the menu's indexes and the bundles follow from it, not from the file's
		// line ends or names
		std::uint32_t h = 2166136261u;
		for (const auto& e : catalog)
			for (const std::string* f : { &e.kind, &e.model, &e.zone })
			{
				for (const char c : *f)
					h = (h ^ static_cast<std::uint8_t>(c)) * 16777619u;
				h = (h ^ 0x09u) * 16777619u;
			}
		return Utils::String::VA("%08x", h);
	}

	int CoopLooks::Mode()
	{
		return modeDvar ? (std::min)((std::max)(modeDvar->current.integer, 0), 2) : 2;
	}

	void CoopLooks::SetMode(int mode)
	{
		Command::Execute(Utils::String::VA("set coop_looks_mode %d", (std::min)((std::max)(mode, 0), 2)), true);
	}

	int CoopLooks::StartMode()
	{
		const char* test = roomDvar && roomDvar->current.string ? roomDvar->current.string : "";
		return !std::strcmp(test, "1") ? 2 : !std::strcmp(test, "0") ? 3 : Mode();
	}

	std::string CoopLooks::StartChoice(bool network)
	{
		std::string w[2 * KIND_N];
		bool any = false;
		for (int p = 0; p < 2; ++p)
			for (int k = 0; k < KIND_N; ++k)
			{
				w[p * KIND_N + k] = looksDvar[k][p] && looksDvar[k][p]->current.string ? looksDvar[k][p]->current.string : "";
				any = any || !w[p * KIND_N + k].empty();
			}
		const char* file = network ? CHOICE_NET : CHOICE_SPLIT;
		if (!any && Active())
		{
			// a line a player, "<body> <head> <hands>" (a line of two words, from before the hands: the mission's own hands)
			std::ifstream in(CacheFile(file));
			std::string line;
			for (int p = 0; p < 2 && std::getline(in, line); ++p)
			{
				std::istringstream words(line);
				for (int k = 0; k < KIND_N; ++k)
					words >> w[p * KIND_N + k];
			}
		}
		std::string out;
		for (int i = 0; i < 2 * KIND_N; ++i)
		{
			const std::string v = ChoiceWord(w[i], i % KIND_N);
			out += (i ? " " : "") + (v.empty() ? std::string("-") : v);
		}
		Coop::Log("looks: the session starts with \"%s\" (%s)", out.c_str(), any ? "this game's last choice" : file);
		return out;
	}

	void CoopLooks::SessionStart(int mode, const std::string& choice)
	{
		if (!Active())
		{
			Dvars::Functions::Dvar_SetStringByName(SESSION_DVAR, "");
			return;
		}
		mode = (std::min)((std::max)(mode, 0), 3);
		Dvars::Functions::Dvar_SetStringByName(SESSION_DVAR, Utils::String::VA("%d", mode));
		std::istringstream in(choice);
		std::string w[2 * KIND_N];
		for (auto& v : w)
			in >> v;
		for (int p = 0; p < 2; ++p)
			for (int k = 0; k < KIND_N; ++k)
				Dvars::Functions::Dvar_SetStringByName(DVAR_CHOICE[k][p], ChoiceWord(w[p * KIND_N + k], k).c_str());
		static const char* const MODES[] = { "off (the mission's own models)", "once a session", "before each mission",
			"once a session, the room was open" };
		for (auto& v : w)
			if (v.empty())
				v = "-";
		Coop::Log("looks: session: change of looks %s; player 1 body %s head %s hands %s, player 2 body %s head %s hands %s", MODES[mode],
			w[0].c_str(), w[1].c_str(), w[2].c_str(), w[3].c_str(), w[4].c_str(), w[5].c_str());
	}

	void CoopLooks::SessionEnd()
	{
		if (!*SessionState())
			return;
		Dvars::Functions::Dvar_SetStringByName(SESSION_DVAR, "");
		for (int p = 0; p < 2; ++p)
			for (int k = 0; k < KIND_N; ++k)
				Dvars::Functions::Dvar_SetStringByName(DVAR_CHOICE[k][p], "");
		Coop::Log("looks: session over: the next one starts from the kept choice");
	}

	void CoopLooks::KeepChoice(bool network, bool host)
	{
		if (network && !host)
			return;
		const std::string path = CacheFile(network ? CHOICE_NET : CHOICE_SPLIT);
		std::ofstream out(path, std::ios::trunc);
		for (int p = 0; p < 2 && out; ++p)
		{
			for (int k = 0; k < KIND_N; ++k)
			{
				const char* v = looksDvar[k][p] && looksDvar[k][p]->current.string ? looksDvar[k][p]->current.string : "";
				out << (k ? " " : "") << (*v ? v : "-");
			}
			out << "\n";
		}
		Coop::Log("looks: the choice is kept for this PC's next %s game%s", network ? "network" : "split screen", out ? "" : " (not written)");
	}

	void CoopLooks::Install()
	{
		Utils::Hook(ADD_XASSET, AddXAsset_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(LOAD_TEXTURE_CALL, LoadTexture_Hook, HOOK_CALL).install()->quick();
		Utils::Hook(SET_SOUND_DATA_CALL, SetSoundData_Hook, HOOK_CALL).install()->quick();
		FastFiles::AddZonePath(CoopLooksZone::FOLDER);
		Scheduler::Loop(Tick, Scheduler::Pipeline::MAIN);
		Events::OnDvarInit([]
		{
			for (int k = 0; k < KIND_N; ++k)
				for (int p = 0; p < 2; ++p)
				{
					looksDvar[k][p] = Dvars::Register::Dvar_RegisterString(DVAR_CHOICE[k][p],
						"The looks add-on: the model player <n> wears (its own zone loads with the next level)", "", Game::none);
					Dvars::Register::Dvar_RegisterString(DVAR_WEAR[k][p],
						"The looks add-on: the model player <n> wears in this level (\"\": the level's own)", "", Game::none);
				}
			roomDvar = Dvars::Register::Dvar_RegisterString("coop_looks_room",
				"The looks add-on: \"1\" loads the fitting room's zones (every bundle, the slots) with the next level", "", Game::none);
			Dvars::Register::Dvar_RegisterString("coop_looks_qa_fullread", "QA: \"1\" reads every source zone of the looks add-on whole", "", Game::none);
			Dvars::Register::Dvar_RegisterString("coop_looks_qa_depth", "QA: \"1\" logs how deep each character model lies in a source zone's file", "", Game::none);
			Dvars::Register::Dvar_RegisterString("coop_looks_slots", "The looks add-on: \"1\" when this level has the fitting room's slots", "", Game::none);
			modeDvar = Dvars::Register::Dvar_RegisterInt("coop_looks_mode", "The looks add-on: the host's lobby row Change of looks, 0 off, "
				"1 once a session, 2 before each mission (for both PCs; taken when the session starts)", 2, 0, 2, Game::saved);
		});
		Events::OnVMShutdown([]
		{
			SlotsUndress("as the game VM shuts down");
		});
		// cooplooksdress( slot, model ): the slot (coop_look_b0a ...) becomes the catalog model (its bundle loaded), or its own
		// again with "": 1 done, 0 not (the reason in coop.log). Both PCs' scripts call it alike; it changes no game state but the
		// slot's look (an entity wearing a slot: the bones read again when it is put on)
		GSC::AddFunction("cooplooksdress", []()
		{
			const char* slot = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetString(0) : nullptr;
			const char* model = Game::Scr_GetNumParam() > 1 ? Game::Scr_GetString(1) : "";
			std::string why;
			const bool ok = Dress(slot, model, why);
			if (!ok)
				Coop::Log("looks: %s not dressed as %s: %s", slot ? slot : "?", model && *model ? model : "its own", why.c_str());
			Game::Scr_AddInt(ok ? 1 : 0);
		}, false);
		// cooplooksheadfor( body ): the catalog head that goes with a catalog body that has no head in it (HeadFor), "" for any
		// other name. The catalog's list alone decides: the same on both PCs.
		GSC::AddFunction("cooplooksheadfor", []()
		{
			const char* head = HeadFor(Game::Scr_GetNumParam() > 0 ? Game::Scr_GetString(0) : nullptr);
			Game::Scr_AddString(head ? head : "");
		}, false);
		// cooplooksregister( model ): a catalog model (its bundle loaded) precached now, in a running level (the room's choice):
		// its model index, 0 when it cannot be
		GSC::AddFunction("cooplooksregister", []()
		{
			const char* model = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetString(0) : nullptr;
			std::string why;
			const int index = Register(model, why);
			if (!index)
				Coop::Log("looks: %s not registered: %s", model ? model : "?", why.c_str());
			Game::Scr_AddInt(index);
		}, false);
		// cooplookshands( player number ): the model of the first-person hands he wears, "" for none (the game's scripts can set a
		// player's view model, not ask for it): ps.viewmodelIndex, a model's index; its name is the script string of its config
		// string (G_ModelIndex 0x4ECEA0 looks the names up in that table)
		GSC::AddFunction("cooplookshands", []()
		{
			const int n = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetInt(0) : -1;
			const char* name = nullptr;
			const std::uint8_t* gc = n >= 0 && n < Coop::Players() ? Coop::GameClient(n) : nullptr;
			if (gc)
			{
				const int index = *reinterpret_cast<const int*>(gc + PS_VIEWMODEL);
				if (index > 0 && index < 0x200)
				{
					const unsigned id = reinterpret_cast<const std::uint16_t*>(MODEL_STRINGS)[index];
					name = id ? Game::SL_ConvertToString(id) : nullptr;
				}
			}
			Game::Scr_AddString(name ? name : "");
		}, false);
		Command::Add("coop_looks_probe", [](Command::Params* params)
		{
			if (!Qa() || params->size() < 2)
				return;
			buildModels.clear();
			buildBundle.clear();
			buildPrefix = CoopLooksZone::PREFIX;
			compareWith.clear();
			LoadSource(params->get(1), false);
		});
		Command::Add("coop_looks_probe_unload", [](Command::Params*)
		{
			if (!Qa() || sourceWaiting)
				return;
			Unload();
		});
		Command::Add("coop_looks_build", [](Command::Params* params)
		{
			if (!Qa() || params->size() < 2)
				return;
			ZoneModels(params->get(1));
			buildPrefix = CoopLooksZone::PREFIX;
			compareWith.clear();
			LoadSource(params->get(1), true);
		});
		Command::Add("coop_looks_rebuild", [](Command::Params* params)
		{
			if (!Qa() || params->size() < 2)
				return;
			ZoneModels(params->get(1));
			buildPrefix = "looks2_";
			compareWith = CoopLooksZone::PREFIX;
			LoadSource(BundleName(params->get(1)).c_str(), true);
		});
	}
}
