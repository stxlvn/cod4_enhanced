#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLooks.hpp"
#include "CoopLooksRoom.hpp"
#include "CoopNet.hpp"
#include "CoopSplit.hpp"
#include "CoopTexts.hpp"
#include "../Gamepad.hpp"

// See CoopLooksRoom.hpp. MW2 Enhanced's room, for CoD4:
// - The level script (maps\_coop_looks.gsc open_room) puts the players before their characters and sets coop_looks_hold "1";
//   from the end of that game frame the level is held until every player is ready:
//   - the script time stands: G_RunFrame 0x4BAB40 has Scr_IncTime inlined at its end (Scr_RunCurrentThreads 0x557BE0 at 0x4BB072,
//     Scr_FreeEntityList 0x550990 at 0x4BB077, then scrVarPub.time 0x1264994 + 1 and its top byte cleared). The call of
//     Scr_FreeEntityList is hooked: held, it takes one off the time, which the + 1 after it puts back. The threads of the time it
//     stands at run each frame (none waits on it after the first held frame), and a thread woken by a notify still runs;
//   - nothing but the players thinks: the think loop's call of G_RunFrameForEntity 0x4BA8A0 (0x4BB1C8) skips every other entity
//     (the call before it, 0x4BB160, for the entity a player is linked to, is left: the room's anchor);
//   - nothing but the players moves its animations on (no notetrack wakes a thread): G_RunFrame's two inlined
//     G_DObjUpdateServerTime call DObjUpdateServerInfo 0x59ED40 (the DObj in EDI) for the entity in ESI (0x4BAE42) and in EBP
//     (0x4BAF46); held, they answer 0 for any other entity, as the stock code does for an entity whose animation did not change.
//   The game frame and the level time go on (the players, their snapshots, the lockstep frames of a network game).
// - The choice is made here, at the end of each held frame, from the usercmd each player's last command gave the server
//   (gclient pers.cmd 0xB2DC: forwardmove +0x16 the row, rightmove +0x17 the choice, buttons +4 Use: ready, as MW2's), the same on
//   both PCs of a network game in the same frame. It is published at once (not through the console's buffer) in
//   coop_looks_p<n> "<head> <body> <row> <state> <hands> <primary> <secondary>" (an index 0 is the mission's own, i is the
//   catalog's i - 1, a weapon's the level's list's i - 1; state 1 choosing, 2 ready, 0 closed) and coop_looks_m<n> "<body model>
//   <head model> <hands model> <primary weapon> <secondary weapon> <the weapon his character holds> <low | aim: how it holds
//   it>" ("-" for the mission's own), and the player's entity is notified "coop_looks_room" (Scr_NotifyNum 0x5571D0): the script dresses his character
//   before him, puts the weapon in its hands and gives him the hands in that frame.
// - The first-person hands' row (MW2's, there where the level gave the players hands: the script's coop_looks_hands_row "1"):
//   while a player has it his weapon is up, so that he sees the hands as he will in the mission (the script's DisableWeapons
//   flag, ps.weapFlags 0x80 at gclient +0x10, is lifted for him, PlayerCmd_DisableWeapons 0x4ABDB0 sets it), and the commands
//   he thinks with in the room have no fire, melee, grenade, aim or reload button (ClientThink 0x4A3D30's call of
//   ClientThink_real 0x4A38D0 at 0x4A3D81: after it copied his command into pers.cmd).
// - The weapon rows (MW2's Primary weapon / Secondary weapon; the script's coop_looks_weapons_row "1": the level's weapons were
//   registered for the room and the players stand armed): the level's own player weapons (Weapons, below), the mission's own by
//   default. The script gives the chosen ones as the room closes (maps\_coop_looks weapons_give). A mission's choice only: not
//   kept, not sent with a session's start.
// - The camera (MW2's: "the head chosen, the focus on it, the camera glides close to it"): while a player has the head's row
//   his view glides close to his character's head and back on the other rows (Cam, below): the room's anchor, which he is
//   linked to, is moved at the end of the held game frames.
// - When all are ready: the choice goes into coop_looks_body<p> / coop_looks_head<p> / coop_looks_hands<p> (the next levels'
//   looks), coop_looks_hold
//   "0", and the script, whose wait from the frame it asked for the hold ends in the first frame after it, takes the players out.
// - The menu is drawn here over each player's own view (this PC's drawing only, no game state).

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t FREE_ENTITIES_CALL = 0x4BB077;
		constexpr std::uintptr_t FREE_ENTITIES = 0x550990;
		constexpr std::uintptr_t SCR_TIME = 0x1264994;
		constexpr std::uintptr_t RUN_ENTITY_CALL = 0x4BB1C8;
		constexpr std::uintptr_t RUN_ENTITY = 0x4BA8A0;
		constexpr std::uintptr_t ANIM_CALL_A = 0x4BAE42; // the entity in ESI
		constexpr std::uintptr_t ANIM_CALL_B = 0x4BAF46; // the entity in EBP
		constexpr std::uintptr_t UPDATE_SERVER_INFO = 0x59ED40;
		constexpr std::uintptr_t SCR_NOTIFY_NUM = 0x5571D0;
		constexpr int GC_CMD = 0xB2DC; // gclient pers.cmd (after pers.connected 0xB2D8)
		constexpr int CMD_BUTTONS = 0x4, CMD_FORWARD = 0x16, CMD_RIGHT = 0x17;
		constexpr int BUTTONS_USE = 0x28; // +activate 0x8, +usereload 0x20 (CoopSplit's)
		constexpr std::uintptr_t THINK_REAL_CALL = 0x4A3D81; // in ClientThink 0x4A3D30 (the entity pushed)
		constexpr std::uintptr_t THINK_REAL = 0x4A38D0;
		constexpr int PS_WEAPFLAGS = 0x10, WEAPONS_DISABLED = 0x80;
		// +attack 0x1, +melee 0x4, +reload 0x10, aim 0x800, +frag 0x4000, +smoke 0x8000, night vision 0x40000, the throw back 0x80000
		constexpr int BUTTONS_ROOM_OFF = 0x1 | 0x4 | 0x10 | 0x800 | 0x4000 | 0x8000 | 0x40000 | 0x80000;
		// (the menu's order; the hands' row only where there are hands, the weapons' only where the players may choose them)
		constexpr int ROW_HEAD = 0, ROW_BODY = 1, ROW_HANDS = 2, ROW_PRIM = 3, ROW_SEC = 4, ROWS = 5;
		const int ROW_KIND[3] = { CoopLooks::HEAD, CoopLooks::BODY, CoopLooks::HANDS };

		struct Chooser
		{
			int head = 0, body = 0, hands = 0, prim = 0, sec = 0, ready = 0;
			int row = 1; // (a place in rowIds: the body's)
			bool gunUp = false; // (his weapon is up: the hands' row)
			int fwdWas = 0, dirWas = 0, repeat = 0, useWas = 0;
			std::string shown;
		};
		Chooser chooser[2];
		int choosers = 0;
		int rows = 2;		 // this room's rows,
		int rowIds[ROWS] = { ROW_HEAD, ROW_BODY, ROW_HANDS, ROW_PRIM, ROW_SEC }; // and which they are
		int roomWeapons = 0; // the open room's weapon rows: the level's weapons, 0 without the rows
		volatile int heldFlag = 0;   // the level is held (read by the hooks)
		volatile int heldPlayers = 0; // entities below this number are the players
		int heldFrames = 0;
		ULONGLONG heldSince = 0;
		unsigned roomNotify = 0;

		const char* const DVAR_P[2] = { "coop_looks_p1", "coop_looks_p2" };
		const char* const DVAR_M[2] = { "coop_looks_m1", "coop_looks_m2" };
		const char* const DVAR_BODY[2] = { "coop_looks_body0", "coop_looks_body1" };
		const char* const DVAR_HEAD[2] = { "coop_looks_head0", "coop_looks_head1" };
		const char* const DVAR_HANDS[2] = { "coop_looks_hands0", "coop_looks_hands1" };

		const char* DvarString(const char* name)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(name);
			return d && d->type == Game::dvar_type::string && d->current.string ? d->current.string : "";
		}

		// ---- The room's weapon rows (MW2 Enhanced's weapons_publish, for CoD4)
		// The level's own player weapons: every weapon of the loaded zones that goes into a primary slot (not an offhand, an
		// item or an alternate mode), fires bullets or projectiles, is of a player's class (rifle, machine gun, SMG, shotgun,
		// pistol, launcher), has a view model and a name to show, and is not one only the level's scripts use (ScriptWeapon).
		// Other levels' weapons are not in the level. Sorted by the weapon's name: the same on both PCs of a network game (the
		// same zones: the join check; they are all in when the level's scripts start, Maps::DB_LoadLevelXAssets waits for the
		// database). maps\_coop_looks asks for the list at its precache (cooplooksweapons() / cooplooksweapon( i )) and
		// registers each: a weapon can be given later only if it was registered while the level starts. The game has room for
		// 128 registered weapons (bg_weaponDefs, KisakCOD bg_weapons.cpp); a registered weapon is one of the zones' weapons, so
		// the list is cut when the zones hold more than 119 of them, by as many (the level's own registrations always fit).
		constexpr int MAX_ROOM_WEAPONS = 72, WEAPONS_FIT = 119;
		struct RoomWeapon
		{
			std::string name, shown; // (shown: in the game's code page)
		};
		std::vector<RoomWeapon> levelWeapons;
		bool levelWeaponsRead = false;

		struct WeaponFound
		{
			std::string name;
			const char* display = nullptr; // (its localize reference: "WEAPON_RPG")
			const void* view = nullptr;	   // (its first view model)
			int hide = 0;				   // (its hide tags: parts of its models the game hides)
		};
		struct WeaponScan
		{
			std::vector<WeaponFound> found;
			int all = 0, other = 0;
			bool log = false;
		};

		// a weapon only the level's scripts use, with a player's class and slot (QA 2026-12-22, every mission's zone:
		// qa/looks_depth_one.txt's "looks: weapon:" lines)
		bool ScriptWeapon(const char* name)
		{
			// (of the 94 weapons of the 21 missions, 49 have a player's class and slot; these are the scenes' own among them: the
			// pistols that end Al-Asad and Zakhaev, the cargo ship's Desert Eagle, the Javelin's objective marker, the Mi-28's
			// rockets, the enemies' RPGs that fly straight or chase the jeep, the fast Stinger; and common.ff's camera_<n>fov, an
			// MP5's models with a camera's view)
			static const char* const parts[] = { "magicbullet", "nosound", "not_player", "dummy", "fake", "turret", "minigun", "ac130", "cobra", "hind",
				"mi28", "ffar", "straight", "missile", "killer", "scripted", "bmp", "t72", "m1a1", "bradley", "zpu", "seeker", "sidewinder", "20mm",
				"airstrike", "air_support", "mortar", "speedy", "jeepride", "cgoship", "objective", "dog_bite", "defaultweapon", "camera" };
			for (const char* part : parts)
				if (std::strstr(name, part))
					return true;
			return false;
		}

		void __cdecl WeaponScanOne(Game::XAssetHeader header, void* data)
		{
			auto* scan = static_cast<WeaponScan*>(data);
			const auto* w = static_cast<const Game::WeaponDef_s*>(header.data);
			++scan->all;
			const char* name = w ? w->szInternalName : nullptr;
			if (!name || !*name || std::strlen(name) >= 48)
			{
				++scan->other;
				return;
			}
			const int type = w->weapType, cls = w->weapClass, inv = w->inventoryType;
			const bool player = inv == Game::WEAPINVENTORY_PRIMARY && (type == Game::WEAPTYPE_BULLET || type == Game::WEAPTYPE_PROJECTILE)
				&& (cls == Game::WEAPCLASS_RIFLE || cls == Game::WEAPCLASS_MG || cls == Game::WEAPCLASS_SMG || cls == Game::WEAPCLASS_SPREAD
					|| cls == Game::WEAPCLASS_PISTOL || cls == Game::WEAPCLASS_ROCKETLAUNCHER)
				&& w->gunXModel[0] && w->szDisplayName && w->szDisplayName[0] && _stricmp(name, "none") && !ScriptWeapon(name);
			int hide = 0;
			for (const unsigned short tag : w->hideTags)
				hide += tag ? 1 : 0;
			if (scan->log)
				Coop::Log("looks: QA: weapon %s: type %d class %d inventory %d view %d hide tags %d display \"%.40s\" -> %s", name, type, cls, inv,
					w->gunXModel[0] ? 1 : 0, hide, w->szDisplayName ? w->szDisplayName : "", player ? "in" : "out");
			if (!player || scan->found.size() >= 200)
			{
				++scan->other;
				return;
			}
			WeaponFound f;
			f.name = name;
			f.display = w->szDisplayName;
			f.view = w->gunXModel[0];
			f.hide = hide;
			scan->found.push_back(f);
		}

		// a weapon's camouflage from its name (m14_scoped_woodland: woodland), as the menu shows it; "": none
		std::string CamoOf(const std::string& name)
		{
			const std::size_t at = name.find("_woodland"), n = sizeof("_woodland") - 1;
			if (at != std::string::npos && (at + n == name.size() || name[at + n] == '_'))
				return CoopTexts::Game("T_LOOKS_CAMO_WOODLAND");
			return "";
		}

		// what a weapon's name has more than its plain twin's (usp_silencer beside usp), as the menu shows it
		std::string ExtraOf(const std::string& more)
		{
			static const char* const words[][2] = { { "silencer", "T_LOOKS_W_SILENCER" }, { "reflex", "T_LOOKS_W_REFLEX" }, { "grenadier", "T_LOOKS_W_GRENADIER" },
				{ "player", "T_LOOKS_W_PLAYER" } };
			std::string out;
			std::size_t from = 0;
			while (from <= more.size())
			{
				std::size_t to = more.find('_', from);
				if (to == std::string::npos)
					to = more.size();
				std::string word = more.substr(from, to - from);
				for (const auto& w : words)
					if (word == w[0])
						word = CoopTexts::Game(w[1]);
				if (!word.empty())
					out += (out.empty() ? "" : ", ") + word;
				from = to + 1;
			}
			return out;
		}

		// (the level's script, at its precache) the level's weapons, once a level
		void WeaponsRead()
		{
			if (levelWeaponsRead)
				return;
			levelWeaponsRead = true;
			levelWeapons.clear();
			// (the level's load waits for its zones, Maps::DB_LoadLevelXAssets; the database is still at something for about a
			// millisecond at each level's script start, QA 2026-12-22: waited for as there, so that every PC lists whole zones)
			if (!Game::Sys_IsDatabaseReady())
			{
				const ULONGLONG from = GetTickCount64();
				Game::R_BeginRemoteScreenUpdate();
				WaitForSingleObject(Game::databaseCompletedEvent, 0xFFFFFFFF);
				Game::R_EndRemoteScreenUpdate();
				if (GetTickCount64() - from > 20)
					Coop::Log("looks: the room's weapons: waited %llu ms for the zones still loading", GetTickCount64() - from);
			}
			WeaponScan scan;
			const char* qa = DvarString("coop_looks_qa_weapons");
			scan.log = qa[0] == '1';
			Game::DB_EnumXAssets(Game::ASSET_TYPE_WEAPON, WeaponScanOne, &scan, false);
			std::sort(scan.found.begin(), scan.found.end(), [](const WeaponFound& a, const WeaponFound& b) { return a.name < b.name; });
			// a name once; of two that are the same weapon (the same display name and view model: rpg and rpg_player), the player's
			std::vector<WeaponFound> unique;
			for (const WeaponFound& f : scan.found)
			{
				int same = -1;
				for (std::size_t j = 0; j < unique.size() && same < 0; ++j)
					if (unique[j].name == f.name || (unique[j].view == f.view && !std::strcmp(unique[j].display, f.display)))
						same = static_cast<int>(j);
				if (same < 0)
					unique.push_back(f);
				else if (f.name.find("_player") != std::string::npos && unique[same].name.find("_player") == std::string::npos)
					unique[same] = f;
			}
			const int n = static_cast<int>(unique.size());
			int keep = (std::min)(n, MAX_ROOM_WEAPONS);
			if (scan.all > WEAPONS_FIT)
				keep = (std::max)(0, (std::min)(keep, WEAPONS_FIT - (scan.all - n)));
			std::string list, hidden;
			for (int i = 0; i < keep; ++i)
			{
				RoomWeapon w;
				w.name = unique[i].name;
				if (unique[i].hide)
					hidden += " " + w.name;
				const char* text = Game::UI_SafeTranslateString(unique[i].display);
				w.shown = text && text[0] && !std::strstr(text, "UNLOCALIZED") ? text : w.name;
				levelWeapons.push_back(w);
				list += (i ? " " : "") + w.name;
			}
			// two that show the same name: the M21 in woodland paint with its paint after it beside the plain one; the USP with
			// a silencer with what its name has more than the plain one's ("USP .45 (silencer)"); two that differ in something
			// else, each with its own name after it
			std::vector<std::string> sameAs;
			for (const RoomWeapon& w : levelWeapons)
				sameAs.push_back(w.shown);
			for (std::size_t i = 0; i < levelWeapons.size(); ++i)
			{
				const std::string& mine = levelWeapons[i].name;
				int twins = 0;
				bool plain = true; // (every twin is this one with something more)
				std::string base = mine; // (the twin with the shortest name)
				for (std::size_t j = 0; j < levelWeapons.size(); ++j)
					if (i != j && sameAs[i] == sameAs[j])
					{
						const std::string& other = levelWeapons[j].name;
						++twins;
						plain = plain && !other.rfind(mine + "_", 0);
						if (other.size() < base.size())
							base = other;
					}
				if (!twins || plain)
					continue;
				const std::string camo = CamoOf(mine);
				if (!camo.empty())
					levelWeapons[i].shown = sameAs[i] + ", " + camo;
				else if (!mine.rfind(base + "_", 0))
					levelWeapons[i].shown = sameAs[i] + " (" + ExtraOf(mine.substr(base.size() + 1)) + ")";
				else
					levelWeapons[i].shown = sameAs[i] + " (" + mine + ")";
			}
			Coop::Log("looks: the room's weapons here: %d of the zones' %d weapons (%d others)%s: %s", static_cast<int>(levelWeapons.size()), scan.all, scan.other,
				keep < n ? " (cut)" : "", list.c_str());
			if (!hidden.empty())
				Coop::Log("looks: the room's weapons with hide tags:%s", hidden.c_str());
		}

		// a row's choices (0: the mission's own)
		int RowCount(int id)
		{
			return id >= ROW_PRIM ? roomWeapons + 1 : CoopLooks::Count(ROW_KIND[id]) + 1;
		}

		int RowPlace(int id)
		{
			for (int i = 0; i < rows; ++i)
				if (rowIds[i] == id)
					return i;
			return -1;
		}

		const char* ChosenModel(int kind, int index)
		{
			return index > 0 ? CoopLooks::Model(kind, index - 1) : nullptr;
		}

		const char* ChosenWeapon(int index)
		{
			return index > 0 && index <= roomWeapons && index <= static_cast<int>(levelWeapons.size()) ? levelWeapons[index - 1].name.c_str() : nullptr;
		}

		// has player n's body its head in it (body_complete_*: the story's men; maps\_coop_looks whole)? The chosen body, or
		// with none chosen the mission's own, which the script names as the room opens (coop_looks_o<n>). Such a body wears no
		// other head: the menu says so on the head's row.
		bool WholeBody(int n)
		{
			static const char* const DVAR_O[2] = { "coop_looks_o1", "coop_looks_o2" };
			const char* body = ChosenModel(CoopLooks::BODY, chooser[n].body);
			if (!body)
				body = DvarString(DVAR_O[n]);
			return std::strstr(body, "body_complete") != nullptr;
		}

		// the head player n's character wears while he has chosen a body with no head in it and no head, on a mission whose own
		// men are one model (no head of theirs to keep): the one that goes with the body (CoopLooks::HeadFor; maps\_coop_looks
		// dress puts it on). nullptr: his choice, or the mission's own head.
		const char* SpareHead(int n)
		{
			static const char* const DVAR_O[2] = { "coop_looks_o1", "coop_looks_o2" };
			const char* body = ChosenModel(CoopLooks::BODY, chooser[n].body);
			if (!body || chooser[n].head > 0 || !std::strstr(DvarString(DVAR_O[n]), "body_complete"))
				return nullptr;
			return CoopLooks::HeadFor(body);
		}

		int& RowValue(Chooser& c, int id)
		{
			return id == ROW_HEAD ? c.head : id == ROW_BODY ? c.body : id == ROW_HANDS ? c.hands : id == ROW_PRIM ? c.prim : c.sec;
		}

		void NotifyPlayer(int n)
		{
			if (!roomNotify || n < 0 || n >= Coop::Players())
				return;
			const unsigned id = roomNotify;
			const int entnum = n;
			__asm
			{
				push id
				push 0
				push entnum
				xor eax, eax // no parameters
				mov ecx, SCR_NOTIFY_NUM
				call ecx
				add esp, 12
			}
		}

		// true when the published choice changed
		bool Publish(int n, int state)
		{
			Chooser& c = chooser[n];
			char p[96];
			snprintf(p, sizeof(p), "%d %d %d %d %d %d %d", c.head, c.body, rowIds[c.row], state, c.hands, c.prim, c.sec);
			const char* body = ChosenModel(CoopLooks::BODY, c.body);
			const char* head = ChosenModel(CoopLooks::HEAD, c.head);
			const char* hands = ChosenModel(CoopLooks::HANDS, c.hands);
			const char* prim = ChosenWeapon(c.prim);
			const char* sec = ChosenWeapon(c.sec);
			// the weapon his character holds (MW2's gun_show): the secondary on its row, else the primary; none chosen: his own
			const char* held = rowIds[c.row] == ROW_SEC && sec ? sec : prim ? prim : sec;
			// how it stands (MW2's characters stand at ease): the weapon lowered on the head's and the body's rows, where the look
			// is chosen (a raised rifle hides the face, and the view goes close to it on the head's row), aimed on the others
			const char* stance = rowIds[c.row] == ROW_HEAD || rowIds[c.row] == ROW_BODY ? "low" : "aim";
			const std::string m = std::string(body ? body : "-") + " " + (head ? head : "-") + " " + (hands ? hands : "-") + " " + (prim ? prim : "-") + " "
				+ (sec ? sec : "-") + " " + (held ? held : "-") + " " + stance;
			const std::string all = std::string(p) + "|" + m;
			if (all == c.shown)
				return false;
			const bool lookChanged = c.shown.empty() || c.shown.substr(c.shown.find('|')) != "|" + m;
			c.shown = all;
			Dvars::Functions::Dvar_SetStringByName(DVAR_P[n], p);
			Dvars::Functions::Dvar_SetStringByName(DVAR_M[n], m.c_str());
			return lookChanged;
		}

		void Step(Chooser& c, int d)
		{
			// (a body with its head in it: the head's row has nothing to step; the script's dvar is game state, the same on both PCs)
			if (rowIds[c.row] == ROW_HEAD && WholeBody(static_cast<int>(&c - chooser)))
				return;
			int& v = RowValue(c, rowIds[c.row]);
			const int count = RowCount(rowIds[c.row]);
			v = (v + d + count) % count;
		}

		void CmdOf(int n, int& forward, int& right, int& use)
		{
			const std::uint8_t* gc = Coop::GameClient(n);
			forward = right = use = 0;
			if (!gc)
				return;
			forward = static_cast<std::int8_t>(gc[GC_CMD + CMD_FORWARD]);
			right = static_cast<std::int8_t>(gc[GC_CMD + CMD_RIGHT]);
			use = (*reinterpret_cast<const int*>(gc + GC_CMD + CMD_BUTTONS) & BUTTONS_USE) ? 1 : 0;
		}

		// (QA) coop_looks_qa_room "<player> <head> <body> <ready> [<hands> [<row> [<primary> <secondary>]]]": a player's choice set
		// (the test bot has no keys); the row: 0 head, 1 body, 2 hands, 3 and 4 the weapons
		void QaChoice()
		{
			const char* q = DvarString("coop_looks_qa_room");
			if (!*q)
				return;
			int n = 0, head = 0, body = 0, ready = 0, hands = -1, row = -1, prim = -1, sec = -1;
			if (sscanf_s(q, "%d %d %d %d %d %d %d %d", &n, &head, &body, &ready, &hands, &row, &prim, &sec) >= 4 && n >= 1 && n <= choosers)
			{
				Chooser& c = chooser[n - 1];
				c.head = (std::max)(0, (std::min)(head, RowCount(ROW_HEAD) - 1));
				c.body = (std::max)(0, (std::min)(body, RowCount(ROW_BODY) - 1));
				if (hands >= 0 && RowPlace(ROW_HANDS) >= 0)
					c.hands = (std::min)(hands, RowCount(ROW_HANDS) - 1);
				if (row >= 0 && RowPlace(row) >= 0)
					c.row = RowPlace(row);
				if (prim >= 0 && sec >= 0 && roomWeapons)
				{
					c.prim = (std::min)(prim, roomWeapons);
					c.sec = (std::min)(sec, roomWeapons);
				}
				if (ready && !c.ready)
				{
					c.ready = 1;
					Coop::Log("looks: room: player %d is ready (QA) after %d frames", n, heldFrames);
				}
			}
			Dvars::Functions::Dvar_SetStringByName("coop_looks_qa_room", "");
		}

		// The camera (MW2 Enhanced's cam_*, asked for there: "a head chosen: the focus on it, and the camera glides close to it"): while
		// a player has the head's row his view glides close to his character's head, a little left of it (the menu is at the
		// left), and back on the other rows and once he is ready. His view is the room's anchor (maps\_coop_looks enter links
		// him to it with no room to turn), so the anchor moves: at the end of a held game frame, an eased step of a glide of
		// CAM_FRAMES frames, the same on both PCs of a network game. The script tells where the anchor and the head are
		// (coop_looks_c<n>: "<anchor> <x y z of the anchor> <pitch> <yaw> <his eye over the anchor> <x y z of the head's joint>");
		// the anchor is written where the game keeps an entity's place (its trajectories' bases and its current origin and
		// angles), each checked against the script's numbers first (else the camera stays).
		constexpr int CAM_FRAMES = 12;		// 0.6 s
		constexpr int CAM_DELAY = 10;		// (frames: as the room opens the whole character is seen first)
		constexpr float CAM_DIST = 36.0f;	// from the head's joint
		constexpr float CAM_SIDE = 9.0f;	// the head right of the middle by this (the menu takes the left of the view)
		constexpr float CAM_HEAD_UP = 2.0f; // the face's middle over the head's joint
		struct Cam
		{
			int ent = 0;
			bool ok = false;
			float base[3] = {}, pitch = 0.0f, yaw = 0.0f, eye = 0.0f, head[3] = {};
			int step = 0; // 0 .. CAM_FRAMES
		};
		Cam cam[2];
		const char* const DVAR_C[2] = { "coop_looks_c1", "coop_looks_c2" };

		bool Close3(const float* a, const float* b, float tol)
		{
			return std::fabs(a[0] - b[0]) < tol && std::fabs(a[1] - b[1]) < tol && std::fabs(a[2] - b[2]) < tol;
		}

		bool AngleClose(float a, float b)
		{
			const float d = std::fmod(std::fabs(a - b), 360.0f);
			return d < 0.5f || d > 359.5f;
		}

		// (first: as the room opens, the anchor checked; later: the head's place again, which moves a little with the stance)
		void CamRead(int n, bool first)
		{
			Cam& c = cam[n];
			Cam told;
			const char* v = DvarString(DVAR_C[n]);
			const bool parsed = std::sscanf(v, "%d %f %f %f %f %f %f %f %f %f", &told.ent, &told.base[0], &told.base[1], &told.base[2], &told.pitch, &told.yaw,
				&told.eye, &told.head[0], &told.head[1], &told.head[2]) == 10 && told.ent >= 2 && told.ent < 2176; // (the game's entities)
			if (!first)
			{
				if (parsed && c.ok && told.ent == c.ent)
				{
					c.eye = told.eye;
					std::memcpy(c.head, told.head, sizeof(c.head));
				}
				return;
			}
			c = Cam();
			if (!parsed)
			{
				Coop::Log("looks: room: player %d's camera stays (no anchor told: \"%.80s\")", n + 1, v);
				return;
			}
			const auto* e = reinterpret_cast<const Game::gentity_s*>(Coop::Entity(told.ent));
			const bool there = e && e->r.inuse && Close3(e->s.lerp.pos.trBase, told.base, 1.0f) && Close3(e->r.currentOrigin, told.base, 1.0f)
				&& AngleClose(e->s.lerp.apos.trBase[0], told.pitch) && AngleClose(e->s.lerp.apos.trBase[1], told.yaw)
				&& AngleClose(e->r.currentAngles[0], told.pitch) && AngleClose(e->r.currentAngles[1], told.yaw);
			if (!there)
			{
				if (e)
					Coop::Log("looks: room: player %d's camera stays: the anchor %d is not where the game keeps it (%.1f %.1f %.1f / %.1f %.1f %.1f, angles "
						"%.1f %.1f / %.1f %.1f; told %.1f %.1f %.1f, %.1f %.1f)", n + 1, told.ent, e->s.lerp.pos.trBase[0], e->s.lerp.pos.trBase[1],
						e->s.lerp.pos.trBase[2], e->r.currentOrigin[0], e->r.currentOrigin[1], e->r.currentOrigin[2], e->s.lerp.apos.trBase[0],
						e->s.lerp.apos.trBase[1], e->r.currentAngles[0], e->r.currentAngles[1], told.base[0], told.base[1], told.base[2], told.pitch, told.yaw);
				return;
			}
			c = told;
			std::memcpy(c.base, e->r.currentOrigin, sizeof(c.base)); // (the game's own numbers: the glide starts exactly where the anchor stands)
			c.pitch = e->r.currentAngles[0];
			c.yaw = e->r.currentAngles[1];
			c.ok = true;
			Coop::Log("looks: room: player %d's camera: the anchor %d at %.1f %.1f %.1f (pitch %.1f, yaw %.1f), his eye %.1f over it, the head at %.1f %.1f %.1f",
				n + 1, c.ent, c.base[0], c.base[1], c.base[2], c.pitch, c.yaw, c.eye, c.head[0], c.head[1], c.head[2]);
		}

		// the anchor where the glide has it (step 0: as the script placed it)
		void CamPut(int n)
		{
			const Cam& c = cam[n];
			auto* e = c.ok ? reinterpret_cast<Game::gentity_s*>(Coop::Entity(c.ent)) : nullptr;
			if (!e || !e->r.inuse)
				return;
			const float t = static_cast<float>(c.step) / CAM_FRAMES, ease = t * t * (3.0f - 2.0f * t);
			const float yaw = c.yaw * 3.14159265f / 180.0f;
			const float fwd[2] = { std::cos(yaw), std::sin(yaw) }, right[2] = { std::sin(yaw), -std::cos(yaw) };
			const float atHead[3] = { c.head[0] - fwd[0] * CAM_DIST - right[0] * CAM_SIDE, c.head[1] - fwd[1] * CAM_DIST - right[1] * CAM_SIDE,
				c.head[2] + CAM_HEAD_UP - c.eye };
			const float angles[3] = { c.pitch * (1.0f - ease), c.yaw, 0.0f };
			for (int i = 0; i < 3; ++i)
			{
				const float o = c.base[i] + (atHead[i] - c.base[i]) * ease;
				e->s.lerp.pos.trBase[i] = o;
				e->r.currentOrigin[i] = o;
				e->s.lerp.apos.trBase[i] = angles[i];
				e->r.currentAngles[i] = angles[i];
			}
		}

		void CamStep(int n, bool toHead)
		{
			Cam& c = cam[n];
			if (!c.ok)
				return;
			const int was = c.step;
			if (toHead && c.step < CAM_FRAMES)
			{
				CamRead(n, false); // (the head's place now: the character lowers its weapon as the row is taken, a frame after it)
				++c.step;
			}
			else if (!toHead && c.step > 0)
				--c.step;
			if (c.step != was)
			{
				CamPut(n);
				if (c.step == CAM_FRAMES || c.step == 0)
					Coop::Log("looks: room: player %d's camera %s (frame %d)", n + 1, c.step ? "is at the head" : "is back", heldFrames);
			}
		}

		// a player's weapon up (the hands' row) or down again, as the script's EnableWeapons / DisableWeapons
		void GunUp(int n, bool up)
		{
			Chooser& c = chooser[n];
			std::uint8_t* gc = Coop::GameClient(n);
			if (c.gunUp == up || !gc)
				return;
			c.gunUp = up;
			int& flags = *reinterpret_cast<int*>(gc + PS_WEAPFLAGS);
			flags = up ? flags & ~WEAPONS_DISABLED : flags | WEAPONS_DISABLED;
			Coop::Log("looks: room: player %d's weapon %s (the hands' row %s) in frame %d", n + 1, up ? "comes up" : "goes down", up ? "chosen" : "left", heldFrames);
		}

		// The game's own 2D (the compass, the ammunition, the scripts' HUD elements, the objective's and the subtitles' lines) is not
		// drawn while the room is open, the menu alone over the picture (MW2 Enhanced's view_2d; here asked 2026-12-22: a room
		// left for later opens in the middle of a mission, and the lines Price had just said stood over the character): cg_draw2D
		// off, on again as the room closes or the level ends while held. The lines are the client's, on its own clock: the
		// level's scripts stand while the room is open (the hold). This PC's drawing alone, no game state. Not when the
		// player's config keeps the dvar (a game closed in the room would keep it off). The room's menu, the chat and the
		// network notices are drawn outside the game's 2D pass (Branding's SCR_UpdateFrame hook, the split screen's view list).
		bool view2dOff = false;

		void View2d(bool room)
		{
			auto* d = Dvars::Functions::Dvar_FindVar("cg_draw2D");
			if (!d || d->type != Game::dvar_type::boolean)
			{
				static bool said = false;
				if (room && !said)
				{
					said = true;
					Coop::Log("looks: room: no cg_draw2D here: the game's own 2D stays while the room is open");
				}
				return;
			}
			if (room)
			{
				if (d->current.enabled && !(d->flags & Game::saved))
				{
					d->current.enabled = false;
					view2dOff = true;
				}
				Coop::Log("looks: room: the game's own 2D is %s while the room is open", view2dOff ? "not drawn" : "left as it is (off already, or kept in the config)");
				return;
			}
			if (view2dOff)
			{
				d->current.enabled = true;
				Coop::Log("looks: room: the game's own 2D is drawn again");
			}
			view2dOff = false;
		}

		void Close()
		{
			for (int n = 0; n < choosers; ++n)
			{
				Chooser& c = chooser[n];
				const char* body = ChosenModel(CoopLooks::BODY, c.body);
				const char* head = ChosenModel(CoopLooks::HEAD, c.head);
				const char* hands = ChosenModel(CoopLooks::HANDS, c.hands);
				Dvars::Functions::Dvar_SetStringByName(DVAR_BODY[n], body ? body : "");
				Dvars::Functions::Dvar_SetStringByName(DVAR_HEAD[n], head ? head : "");
				Dvars::Functions::Dvar_SetStringByName(DVAR_HANDS[n], hands ? hands : "");
				Publish(n, 0);
				GunUp(n, false);
				Coop::Log("looks: room: player %d leaves with the body %s, the head %s and the hands %s", n + 1, body ? body : "of the mission",
					head ? head : "of the mission", hands ? hands : "of the mission");
				if (roomWeapons)
				{
					const char* prim = ChosenWeapon(c.prim);
					const char* sec = ChosenWeapon(c.sec);
					Coop::Log("looks: room: player %d's weapons: the primary %s, the secondary %s", n + 1, prim ? prim : "of the mission", sec ? sec : "of the mission");
				}
			}
			heldFlag = 0;
			View2d(false);
			Dvars::Functions::Dvar_SetStringByName("coop_looks_hold", "0");
			Coop::Log("looks: room: all ready: the level goes on after %d held frames, %llu ms", heldFrames, GetTickCount64() - heldSince);
			// (this PC's next game of that kind starts from it: the host's network game, or the split screen's)
			CoopLooks::KeepChoice(CoopNet::Active(), CoopNet::Role() == CoopNet::ROLE_HOST);
		}

		// (the end of each held game frame) the players' choice from their last commands
		void Tick()
		{
			++heldFrames;
			QaChoice();
			bool all = true;
			for (int n = 0; n < choosers; ++n)
			{
				Chooser& c = chooser[n];
				int forward, right, use;
				CmdOf(n, forward, right, use);
				if (!c.ready)
				{
					const int v = forward > 40 ? 1 : forward < -40 ? -1 : 0; // forward / back: the row above / below
					if (v && v != c.fwdWas)
						c.row = (c.row - v + rows) % rows;
					c.fwdWas = v;
					const int d = right > 40 ? 1 : right < -40 ? -1 : 0; // right / left: the next or the last; held: on after 0.4 s every 0.1 s
					if (!d)
						c.repeat = 0;
					else if (d != c.dirWas)
					{
						Step(c, d);
						c.repeat = 8;
					}
					else if (--c.repeat <= 0)
					{
						Step(c, d);
						c.repeat = 2;
					}
					c.dirWas = d;
					if (use && !c.useWas) // Use: done (MW2's ready key; the level's triggers are out of the way, no weapon lies near)
					{
						c.ready = 1;
						Coop::Log("looks: room: player %d is ready (head %d, body %d, hands %d, weapons %d %d) after %d frames", n + 1, c.head, c.body, c.hands,
							c.prim, c.sec, heldFrames);
					}
					c.useWas = use;
				}
				all = all && c.ready;
				GunUp(n, !c.ready && rowIds[c.row] == ROW_HANDS);
				CamStep(n, !c.ready && rowIds[c.row] == ROW_HEAD && heldFrames > CAM_DELAY);
				if (Publish(n, c.ready ? 2 : 1))
				{
					Coop::Log("looks: room: player %d's character to dress as %s (frame %d, notify %u \"%s\", script time %u)", n + 1,
						DvarString(DVAR_M[n]), heldFrames, roomNotify, roomNotify ? Game::SL_ConvertToString(roomNotify) : "",
						*reinterpret_cast<unsigned*>(SCR_TIME) & 0xFFFFFF);
					NotifyPlayer(n);
				}
			}
			if (all)
				Close();
		}

		// (the end of a game frame that was not held) the script asks for the hold
		void HoldCheck()
		{
			if (std::strcmp(DvarString("coop_looks_hold"), "1"))
				return;
			choosers = (std::min)(Coop::Players(), 2);
			if (choosers <= 0)
			{
				Dvars::Functions::Dvar_SetStringByName("coop_looks_hold", "0");
				return;
			}
			// (the hands' row: the catalog has hands and the level gave the players some; the weapons': the level's were registered
			// for the room and the players stand armed: maps\_coop_looks open_room)
			const bool handsRow = CoopLooks::Count(CoopLooks::HANDS) > 0 && !std::strcmp(DvarString("coop_looks_hands_row"), "1");
			roomWeapons = !std::strcmp(DvarString("coop_looks_weapons_row"), "1") ? static_cast<int>(levelWeapons.size()) : 0;
			rows = 0;
			rowIds[rows++] = ROW_HEAD;
			rowIds[rows++] = ROW_BODY;
			if (handsRow)
				rowIds[rows++] = ROW_HANDS;
			if (roomWeapons)
				rowIds[rows++] = ROW_PRIM, rowIds[rows++] = ROW_SEC;
			for (int n = 0; n < choosers; ++n)
			{
				Chooser& c = chooser[n];
				c = Chooser();
				c.body = CoopLooks::IndexOf(CoopLooks::BODY, DvarString(DVAR_BODY[n])) + 1;
				c.head = CoopLooks::IndexOf(CoopLooks::HEAD, DvarString(DVAR_HEAD[n])) + 1;
				c.hands = handsRow ? CoopLooks::IndexOf(CoopLooks::HANDS, DvarString(DVAR_HANDS[n])) + 1 : 0;
				int forward, right, use;
				CmdOf(n, forward, right, use);
				// (a key held as the room opens does nothing until it is let go)
				c.fwdWas = forward > 40 ? 1 : forward < -40 ? -1 : 0;
				c.dirWas = right > 40 ? 1 : right < -40 ? -1 : 0;
				c.repeat = 1000;
				c.useWas = use;
				CamRead(n, true);
				// (published, and his character told, in the first held frame: a thread woken in this frame would go into the
				// list of a script time already run here, and wait there for good, deaf to the room's later notifies: QA lr5)
			}
			// (the script's own string: its waittill made it, so this only finds it; looked up in each level, whose scripts make
			// their strings anew)
			roomNotify = Game::SL_GetStringOfSize("coop_looks_room", 0, sizeof("coop_looks_room")); // (the length with its end, as CoopHud's)
			heldPlayers = Coop::Players();
			heldFrames = 0;
			heldSince = GetTickCount64();
			heldFlag = 1;
			View2d(true);
			if (DvarString("coop_looks_qa_bones")[0] == '1') // (QA: every catalog model's bones; a character may have 128 in all)
				for (int k = 0; k < CoopLooks::KIND_COUNT; ++k)
				{
					std::string line;
					for (int i = 0; i < CoopLooks::Count(k); ++i)
					{
						const char* name = CoopLooks::Model(k, i);
						const auto* m = static_cast<const std::uint8_t*>(Game::DB_FindXAssetHeader(Game::ASSET_TYPE_XMODEL, name).data);
						line += Utils::String::VA(" %s:%d", name, m ? m[4] : -1);
						if (i % 8 == 7 || i + 1 == CoopLooks::Count(k))
						{
							Coop::Log("looks: QA: bones, kind %d:%s", k, line.c_str());
							line.clear();
						}
					}
				}
			Coop::Log("looks: room: the level is held at script time %u (%d player%s choosing, %d rows, %d weapons)", *reinterpret_cast<unsigned*>(SCR_TIME) & 0xFFFFFF,
				choosers, choosers == 1 ? "" : "s", rows, roomWeapons);
		}

		void __cdecl FreeEntities_Hook()
		{
			reinterpret_cast<void(__cdecl*)()>(FREE_ENTITIES)();
			if (heldFlag)
			{
				// the tick first: a thread its notify wakes goes into the list of the script time now (VM_Notify, KisakCOD
				// scr_vm.cpp), which the next frame runs, as the time stands at it. Taken off first, it was a time already gone
				// (QA lr3: the characters were dressed only as the room closed)
				Tick();
				--*reinterpret_cast<int*>(SCR_TIME); // (the + 1 after this call puts it back: the time stands)
				return;
			}
			HoldCheck();
		}

		// a player in the room thinks with a command that fires nothing (his weapon is up on the hands' row); the row, the choice
		// and Use are read from it after, as it is
		void __cdecl Think_Hook(std::uint8_t* ent)
		{
			if (heldFlag && ent)
			{
				const int n = *reinterpret_cast<std::uint16_t*>(ent);
				std::uint8_t* gc = n < choosers ? Coop::GameClient(n) : nullptr;
				if (gc)
					*reinterpret_cast<int*>(gc + GC_CMD + CMD_BUTTONS) &= ~BUTTONS_ROOM_OFF;
			}
			reinterpret_cast<void(__cdecl*)(std::uint8_t*)>(THINK_REAL)(ent);
		}

		void __cdecl RunEntity_Hook(std::uint8_t* ent)
		{
			if (heldFlag && ent && *reinterpret_cast<std::uint16_t*>(ent) >= heldPlayers)
				return;
			reinterpret_cast<void(__cdecl*)(std::uint8_t*)>(RUN_ENTITY)(ent);
		}

		void __declspec(naked) AnimA_Hook()
		{
			__asm
			{
				cmp heldFlag, 0
				je original
				movzx eax, word ptr [esi]
				cmp eax, heldPlayers
				jl original
				xor eax, eax
				ret
			original:
				mov eax, UPDATE_SERVER_INFO
				jmp eax
			}
		}

		void __declspec(naked) AnimB_Hook()
		{
			__asm
			{
				cmp heldFlag, 0
				je original
				movzx eax, word ptr [ebp]
				cmp eax, heldPlayers
				jl original
				xor eax, eax
				ret
			original:
				mov eax, UPDATE_SERVER_INFO
				jmp eax
			}
		}

		// ---- the menu (MW2 Enhanced's looks_menu.c): a panel at the left of the player's view with the title and his number, a row
		// for the head, the body and (where the level has them) the first-person hands, the chosen row lit with its arrows, the place in the list, the partner's state, and the keys.
		// Sizes in units of a 720 rows high view (the split screen's half: larger); drawn in the view's virtual coordinates (its
		// placement), left and top aligned.
		const float ACC[3] = { 1.0f, 0.76f, 0.26f }; // the accent: a warm amber (the game's own yellow, softer)
		const float OK[3] = { 0.45f, 0.86f, 0.42f }; // ready: green

		struct MenuView
		{
			ULONGLONG openAt = 0, lastAt = 0, nudgeAt = 0, readyAt = 0;
			float hlY = -1.0f;
			int nudgeDir = 0, nudgeRow = 0, stateWas = 0, indexWas[ROWS] = {}; // (by the row's place)
		};
		MenuView views[2];
		float alphaAll = 1.0f;
		Game::ScreenPlacement* menuPlace = nullptr;

		Game::Material* MaterialNamed(const char* name)
		{
			auto* m = Game::DB_FindXAssetHeader(Game::ASSET_TYPE_MATERIAL, name).material;
			return m && m->info.name && !_stricmp(m->info.name, name) ? m : nullptr;
		}

		Game::Material* White()
		{
			static Game::Material* m = nullptr;
			if (!m)
				m = MaterialNamed("white");
			return m;
		}

		Game::Material* Fade()
		{
			static Game::Material* m = nullptr;
			static bool looked = false;
			if (!looked)
			{
				m = MaterialNamed("gradient_fadein");
				looked = true;
			}
			return m;
		}

		void Rect(float x, float y, float w, float h, float r, float g, float b, float a)
		{
			Game::Material* m = White();
			if (!m || a <= 0.0f || w <= 0.0f || h <= 0.0f)
				return;
			const float c[4] = { r, g, b, a * alphaAll };
			Game::UI_DrawHandlePic(c, menuPlace, x, y, w, h, 1, 1, m);
		}

		// a band that fades out to the right ("gradient_fadein" is clear at its left and full at its right: drawn mirrored, a
		// negative width flips its texture in UI_DrawHandlePic, the place stays: KisakCOD ui_atoms.cpp; drawn from x + w it went
		// past the panel, QA lr7); plain where there is none
		void Band(float x, float y, float w, float h, float r, float g, float b, float a)
		{
			Game::Material* m = Fade();
			if (!m)
			{
				Rect(x, y, w, h, r, g, b, a * 0.6f);
				return;
			}
			if (a <= 0.0f || w <= 0.0f || h <= 0.0f)
				return;
			const float c[4] = { r, g, b, a * alphaAll };
			Game::UI_DrawHandlePic(c, menuPlace, x, y, -w, h, 1, 1, m);
		}

		Game::Font_s* Font(int kind) // 0 the title, 1 bold, 2 normal
		{
			if (kind == 0)
				return Game::R_RegisterFont("fonts/objectiveFont", sizeof("fonts/objectiveFont"));
			if (kind == 1)
				return Game::R_RegisterFont("fonts/boldFont", sizeof("fonts/boldFont"));
			return Game::R_RegisterFont("fonts/normalFont", sizeof("fonts/normalFont"));
		}

		// px: the letters' height in the view's units (UI text: 48 units high at scale 1)
		float Width(int font, const std::string& s, float px)
		{
			return static_cast<float>(Game::UI_TextWidth(s.c_str(), 0, Font(font), px / 48.0f));
		}

		void Text(int font, const std::string& s, float x, float y, float px, float r, float g, float b, float a)
		{
			if (s.empty() || a <= 0.0f)
				return;
			const float c[4] = { r, g, b, a * alphaAll };
			const float glow[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			Game::UI_DrawTextWithGlow(1, 1, menuPlace, s.c_str(), Font(font), x, y, px / 48.0f, c, 3, glow, 0, 0);
		}

		// a text cut to room, "..." at its end when it was longer
		std::string Fit(int font, std::string s, float px, float room)
		{
			if (Width(font, s, px) <= room)
				return s;
			while (!s.empty() && Width(font, s + "...", px) > room)
				s.pop_back();
			while (!s.empty() && s.back() == ' ')
				s.pop_back();
			return s + "...";
		}

		bool Russian()
		{
			const auto* loc = Dvars::Functions::Dvar_FindVar("loc_language");
			const char* name = loc ? Game::SEH_GetLanguageName(loc->current.integer) : nullptr;
			return name && !_stricmp(name, "russian");
		}

		// capitals in the game's code page (Windows-1251 in the Russian game, 1252 in the others)
		std::string Upper(std::string s)
		{
			const bool ru = Russian();
			for (char& ch : s)
			{
				const unsigned char c = static_cast<unsigned char>(ch);
				if (c >= 'a' && c <= 'z')
					ch = static_cast<char>(c - 32);
				else if (c >= 0xE0 && (ru || (c != 0xF7 && c != 0xFF)))
					ch = static_cast<char>(c - 32);
				else if (ru && c == 0xB8) // (ё)
					ch = static_cast<char>(0xA8);
			}
			return s;
		}

		// UTF-8 to the game font's code page
		std::string ToGame(const std::string& u8)
		{
			wchar_t wide[256] = {};
			if (MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, wide, 256) <= 0)
				return u8;
			char out[512] = {};
			if (WideCharToMultiByte(Russian() ? 1251 : 1252, 0, wide, -1, out, sizeof(out), "?", nullptr) <= 0)
				return u8;
			return out;
		}

		std::string Choice(int kind, int index, bool russian)
		{
			if (index <= 0)
				return CoopTexts::Game("T_LOOKS_OWN");
			return ToGame(CoopLooks::Title(kind, index - 1, russian));
		}

		// the key bound to a command as the game's hints show it (UI_GetKeyBindingLocalizedString: a letter, or a pad button's
		// picture, "^..."; in the split screen player 2's view is drawn with his context live, his pad's)
		std::string KeyOf(const char* cmd)
		{
			char key[256] = {};
			if (!Game::UI_GetKeyBindingLocalizedString(0, cmd, key, 1))
				return "";
			std::string k = key;
			if (!k.empty() && k[0] != '^' && k.size() <= 2)
				k = Upper(k);
			return k;
		}

		// the view of a player on a gamepad (the game's own hints go by gpad_in_use: this PC's player's device; CoopSplit sets it
		// to player 2's while his view is drawn)
		bool PadView()
		{
			return Dvars::gpad_in_use && Dvars::gpad_in_use->current.enabled;
		}

		// a pad player's key for a pair of the room's commands: his stick's picture for the moves (a stick is an axis, bound to
		// no key: the game's lookup gives nothing for it, or the keyboard's letters), the button's for Use
		std::string PadKeyOf(int pair)
		{
			if (pair < 2)
			{
				const char* stick = Gamepad::MoveStickPicture(pair == 1);
				return stick ? stick : "";
			}
			return KeyOf("+activate");
		}

		// a pad button's picture in a text ("^\x01" width height name's length name, Gamepad.cpp): its width as the game draws
		// it at this size (TextRenderer.cpp: the font's height * (width - 16) / 32). The game's UI_TextWidth knows no pictures:
		// it counts the bytes as letters.
		constexpr float PICTURE_SIZE = 1.5f, PICTURE_DOWN = 0.36f; // (among the key caps: about as high as a cap's plate)
		float PictureWidth(const std::string& key, float px)
		{
			const auto* font = Font(1);
			if (key.size() < 4 || !font)
				return 0.0f;
			const int w = static_cast<std::uint8_t>(key[2]);
			return static_cast<float>((font->pixelHeight * (w - 16) + 16) >> 5) * px / 48.0f;
		}

		// a key cap: a plain key's name on a small plate, a pad button's picture as it is. Returns its width.
		float KeyCap(const std::string& key, float x, float baseY, float px)
		{
			if (key.empty())
				return 0.0f;
			if (key[0] == '^')
			{
				Text(1, key, x, baseY + px * PICTURE_DOWN, px * PICTURE_SIZE, 1.0f, 1.0f, 1.0f, 1.0f);
				return PictureWidth(key, px * PICTURE_SIZE);
			}
			const float tw = Width(1, key, px * 0.82f), h = px * 1.45f;
			const float w = (std::max)(tw + px * 0.9f, h);
			const float top = baseY - px * 1.12f;
			Rect(x, top, w, h, 1.0f, 1.0f, 1.0f, 0.16f);
			Rect(x, top + h - px * 0.1f, w, px * 0.1f, 1.0f, 1.0f, 1.0f, 0.28f);
			Text(1, key, x + (w - tw) * 0.5f, baseY - px * 0.04f, px * 0.82f, 1.0f, 1.0f, 1.0f, 1.0f);
			return w;
		}
	}

	namespace
	{
		// ---- The hands' row shows the hands with no weapon in them (MW2 Enhanced's view_gun_hide, for CoD4). A weapon in the view
		// is one DObj, cg_weaponsArray[weapon].viewModelDObj: the player's hands (its first model), the gun on their tag_weapon and
		// what else the weapon bolts on (CG_RegisterWeapon, ChangeViewmodelDobj; KisakCOD cg_weapons.cpp). The parts of a DObj go
		// model after model, so every part after the hands' is the weapon's: while a player of this PC has the hands' row they are
		// hidden as the weapon's own hide tags are (the DObj's hidePartBits, which the game sets only when it makes the view
		// model), in every weapon's view model each frame (one made anew is hidden again), and the parts this hid are shown again
		// after. The view is also moved a little (cg_gun_x / _y / _z: forward, sideways, up) so that the arms show. Drawing only,
		// this PC's views: no game state.
		struct Hid
		{
			Game::DObj_s* d = nullptr;
			unsigned add[4] = {};
		};
		std::vector<Hid> viewHid[2];
		int viewOwnDiffer = 0; // (view models whose hidden parts were not the weapon's own as the game keeps them: weaponInfo_s.partBits)
		bool viewUp[2] = {};
		const char* const GUN_DVARS[3] = { "cg_gun_x", "cg_gun_y", "cg_gun_z" };
		const float GUN_BY[3] = { 8.0f, 0.0f, 3.0f }; // (QA 2026-12-22, blackout's M4: both arms and gloves in the view, their open ends out of it)
		float gunWas[3] = {}, gunBy[3] = {};
		bool gunMoved = false;

		int ModelBones(const Game::XModel* m)
		{
			return reinterpret_cast<const std::uint8_t*>(m)[4]; // XModel numBones
		}

		void ViewGunShow(int h)
		{
			int shown = 0;
			for (const Hid& r : viewHid[h])
				for (int w = 1; w < 128; ++w)
					if (Game::cg_weaponsArray[w].viewModelDObj == r.d) // (only in a view model that is still there)
					{
						// the weapon's own hidden parts again, as the game keeps them for it (a view model made anew while the
						// row was chosen may stand where another weapon's stood); else what this added, taken off
						for (int i = 0; i < 4; ++i)
							r.d->hidePartBits[i] = viewOwnDiffer ? r.d->hidePartBits[i] & ~r.add[i] : static_cast<unsigned>(Game::cg_weaponsArray[w].partBits[i]);
						++shown;
						break;
					}
			if (!viewHid[h].empty())
				Coop::Log("looks: room: the view's weapons shown again (%d view models; %d differed from the weapon's own hidden parts)", shown, viewOwnDiffer);
			viewHid[h].clear();
		}

		void ViewGunHide(int h)
		{
			for (int w = 1; w < 128; ++w)
			{
				Game::DObj_s* d = Game::cg_weaponsArray[w].viewModelDObj;
				if (!d || !d->models)
					continue;
				const int models = static_cast<unsigned char>(d->numModels), parts = static_cast<unsigned char>(d->numBones);
				if (models < 2 || !d->models[0])
					continue;
				int first = parts; // the first part of the models after the hands
				bool ok = true;
				for (int m = models - 1; m >= 1 && ok; --m)
				{
					ok = d->models[m] != nullptr;
					if (ok)
						first -= ModelBones(d->models[m]);
				}
				if (!ok || first <= 0 || first != ModelBones(d->models[0]))
					continue; // (not the view model's make-up: the hands' parts first)
				unsigned add[4] = {};
				int added = 0;
				for (int p = first; p < parts && p < 128; ++p)
				{
					const unsigned bit = 0x80000000u >> (p & 31);
					if (!(d->hidePartBits[p >> 5] & bit))
						add[p >> 5] |= bit, ++added;
				}
				if (!added)
					continue;
				Hid* r = nullptr;
				for (Hid& k : viewHid[h])
					if (k.d == d)
						r = &k;
				if (!r)
				{
					if (std::memcmp(d->hidePartBits, Game::cg_weaponsArray[w].partBits, sizeof(d->hidePartBits)))
						++viewOwnDiffer;
					viewHid[h].push_back(Hid{ d, {} });
					r = &viewHid[h].back();
					if (viewHid[h].size() <= 3)
						Coop::Log("looks: room: view %d: weapon %d hidden on the hands' row: %d parts of %d models after the hands' %d (%s, the gun %s)", h + 1, w, added,
							models - 1, first, d->models[0]->name ? d->models[0]->name : "?", d->models[1]->name ? d->models[1]->name : "?");
				}
				for (int i = 0; i < 4; ++i)
				{
					d->hidePartBits[i] |= add[i];
					r->add[i] |= add[i];
				}
			}
		}

		void ViewGunMove(bool on)
		{
			float want[3] = { GUN_BY[0], GUN_BY[1], GUN_BY[2] };
			const char* q = DvarString("coop_looks_qa_gun"); // (QA: "<forward> <sideways> <up>")
			if (*q)
				sscanf_s(q, "%f %f %f", &want[0], &want[1], &want[2]);
			if (on ? gunMoved && !std::memcmp(want, gunBy, sizeof(want)) : !gunMoved)
				return;
			for (int i = 0; i < 3; ++i)
			{
				auto* d = Dvars::Functions::Dvar_FindVar(GUN_DVARS[i]);
				if (!d || d->type != Game::dvar_type::value)
					continue;
				if (!gunMoved)
					gunWas[i] = d->current.value;
				d->current.value = on ? gunWas[i] + want[i] : gunWas[i];
			}
			gunMoved = on;
			std::memcpy(gunBy, want, sizeof(gunBy));
			if (on)
				Coop::Log("looks: room: the view's weapon moved %.1f %.1f %.1f (the hands' row)", want[0], want[1], want[2]);
			else
				Coop::Log("looks: room: the view's weapon back in its place");
		}

		// (each frame, for each view of this PC) player h's view: the hands alone while his weapon is up on the hands' row
		void ViewHands(int h, bool on)
		{
			if (on)
				ViewGunHide(h);
			else if (viewUp[h])
				ViewGunShow(h);
			viewUp[h] = on;
			ViewGunMove(viewUp[0] || viewUp[1]);
		}
	}

	bool CoopLooksRoom::Open()
	{
		return heldFlag != 0;
	}

	void CoopLooksRoom::Draw(int player, Game::ScreenPlacement* place)
	{
		if (player >= 0 && player < 2)
			ViewHands(player, heldFlag && player < choosers && chooser[player].gunUp);
		if (!heldFlag || player < 0 || player >= choosers || player > 1)
		{
			if (player >= 0 && player < 2)
				views[player].openAt = 0;
			return;
		}
		// (QA: how this PC's view follows the camera's glide: in every drawn frame by a little, not once a game frame by a lot;
		// a network game's or one copy's own player, whose view the cgame's refdef is)
		{
			static float viewWas[3] = {}, viewBiggest = 0.0f;
			static int viewMoves = 0, camStepWas = 0;
			const int mine = CoopNet::Active() && CoopNet::Role() != CoopNet::ROLE_HOST ? 1 : 0;
			if (player == mine && Game::cgs)
			{
				const float* v = Game::cgs->refdef.vieworg;
				const float d = std::sqrt((v[0] - viewWas[0]) * (v[0] - viewWas[0]) + (v[1] - viewWas[1]) * (v[1] - viewWas[1])
					+ (v[2] - viewWas[2]) * (v[2] - viewWas[2]));
				const int step = cam[mine].step;
				if (step > 0 && step <= CAM_FRAMES && d > 0.0005f && d < 100.0f)
				{
					++viewMoves;
					viewBiggest = (std::max)(viewBiggest, d);
				}
				if (step != camStepWas && (step == 0 || step == CAM_FRAMES))
				{
					Coop::Log("looks: room: this PC's view moved in %d drawn frames of the glide, at most %.2f units in one", viewMoves, viewBiggest);
					viewMoves = 0;
					viewBiggest = 0.0f;
				}
				camStepWas = step;
				std::memcpy(viewWas, v, sizeof(viewWas));
			}
		}
		MenuView& st = views[player];
		const ULONGLONG now = GetTickCount64();
		if (Game::Key_IsCatcherActive(0x10)) // (the game's menu is up: the room's waits under it)
		{
			st.lastAt = now;
			return;
		}
		menuPlace = place ? place : Game::ScrPlace_GetUnsafeFullPlacement();
		const float vw = menuPlace->virtualViewableMax[0] - menuPlace->virtualViewableMin[0];
		const float vh = menuPlace->virtualViewableMax[1] - menuPlace->virtualViewableMin[1];
		if (vw < 100.0f || vh < 100.0f)
			return;
		const Chooser& c = chooser[player];
		const int state = c.ready ? 2 : 1;
		const int partner = choosers > 1 ? (chooser[1 - player].ready ? 2 : 1) : 0;
		int index[ROWS] = {}, count[ROWS] = {}; // (by the row's place)
		for (int r = 0; r < rows; ++r)
		{
			const int id = rowIds[r];
			index[r] = id == ROW_HEAD ? c.head : id == ROW_BODY ? c.body : id == ROW_HANDS ? c.hands : id == ROW_PRIM ? c.prim : c.sec;
			count[r] = RowCount(id) - 1;
		}
		if (!st.openAt || now - st.lastAt > 1000) // (a room just opened: the menu fades in, the light on its row)
		{
			st = MenuView();
			st.openAt = now;
			st.stateWas = state;
			for (int r = 0; r < ROWS; ++r)
				st.indexWas[r] = index[r];
		}
		const float dt = static_cast<float>(now - (st.lastAt ? st.lastAt : now)) / 1000.0f;
		st.lastAt = now;
		const float tOpen = static_cast<float>(now - st.openAt) / 220.0f;
		alphaAll = tOpen >= 1.0f ? 1.0f : tOpen * tOpen * (3.0f - 2.0f * tOpen);
		// a changed value: its arrow nudges that way
		for (int r = 0; r < rows; ++r)
			if (index[r] != st.indexWas[r])
			{
				const int n = count[r] + 1, d = ((index[r] - st.indexWas[r]) % n + n) % n;
				st.nudgeDir = d <= n / 2 ? 1 : -1;
				st.nudgeRow = r;
				st.nudgeAt = now;
				st.indexWas[r] = index[r];
			}
		if (state == 2 && st.stateWas != 2)
			st.readyAt = now;
		st.stateWas = state;

		// (a placement of its own: one of the split screen's two views. CoopSplit::TwoViews() is not it: in a frame it is true only
		// from player 2's view on, so player 1's half had the whole screen's smaller menu, QA 2026-12-22)
		const bool split = place != nullptr;
		const float u = vh / 720.0f * (split ? 1.4f : 1.0f);
		const float pw = (std::min)(vw * (split ? 0.42f : 0.36f), 540.0f * u);
		const float x0 = (std::max)(vw * 0.035f, 30.0f * u);
		const float headH = 48.0f * u, pad = 10.0f * u, rowH = 58.0f * u, statusH = 40.0f * u, footH = state == 1 ? 46.0f * u : 0.0f;
		const float total = headH + pad + rows * rowH + pad + statusH + footH + pad;
		const float y0 = (vh - total) * 0.46f;
		const float tx = x0 + 32.0f * u, right = x0 + pw - 22.0f * u;
		const bool russian = Russian();

		// the panel: a dark header, a lighter body, a frame of shadow
		Rect(x0 - 2.0f * u, y0 - 2.0f * u, pw + 4.0f * u, total + 4.0f * u, 0.0f, 0.0f, 0.0f, 0.28f);
		Rect(x0, y0, pw, headH, 0.015f, 0.017f, 0.02f, 0.9f);
		Rect(x0, y0 + headH, pw, total - headH, 0.03f, 0.035f, 0.04f, 0.74f);
		Rect(x0, y0, 5.0f * u, headH, ACC[0], ACC[1], ACC[2], 1.0f);
		Band(x0, y0 + headH - 2.0f * u, pw, 2.0f * u, ACC[0], ACC[1], ACC[2], 0.9f);
		Text(0, Upper(CoopTexts::Game("T_LOOKS_TITLE")), tx, y0 + headH * 0.5f + 9.0f * u, 25.0f * u, 1.0f, 1.0f, 1.0f, 1.0f);
		const std::string who = Upper(Utils::String::VA(CoopTexts::GameFormat("T_PLAYER_N", "d").c_str(), player + 1));
		Text(1, who, right - Width(1, who, 14.0f * u), y0 + headH * 0.5f + 5.0f * u, 14.0f * u, ACC[0], ACC[1], ACC[2], 1.0f);

		// the rows: a label in capitals with the place in its list, the value under it; the chosen row lit, with its arrows
		const char* const labels[ROWS] = { "T_LOOKS_HEAD", "T_LOOKS_BODY", "T_LOOKS_HANDS", "T_LOOKS_PRIMARY", "T_LOOKS_SECONDARY" };
		const float rowsY = y0 + headH + pad;
		const bool choosing = state == 1;
		const float target = rowsY + c.row * rowH;
		if (st.hlY < 0.0f)
			st.hlY = target;
		st.hlY += (target - st.hlY) * (std::min)(dt * 22.0f, 1.0f); // (a change of the row: the light slides there)
		if (choosing)
		{
			Band(x0, st.hlY + 2.0f * u, pw, rowH - 4.0f * u, ACC[0], ACC[1], ACC[2], 0.30f);
			Rect(x0, st.hlY + 2.0f * u, 5.0f * u, rowH - 4.0f * u, ACC[0], ACC[1], ACC[2], 1.0f);
		}
		for (int r = 0; r < rows; ++r)
		{
			const float top = rowsY + r * rowH;
			const bool on = r == c.row && choosing;
			const float dim = state == 2 ? 0.5f : 1.0f;
			const int id = rowIds[r];
			const std::string label = Upper(CoopTexts::Game(labels[id]));
			if (on)
				Text(1, label, tx, top + 21.0f * u, 13.0f * u, ACC[0], ACC[1], ACC[2], 1.0f);
			else
				Text(1, label, tx, top + 21.0f * u, 13.0f * u, 0.62f, 0.64f, 0.66f, dim);
			const std::string place_ = index[r] > 0 ? Utils::String::VA("%d / %d", index[r], count[r]) : Utils::String::VA("- / %d", count[r]);
			Text(2, place_, right - Width(2, place_, 13.0f * u), top + 21.0f * u, 13.0f * u, 0.6f, 0.62f, 0.64f, dim);
			const bool noHead = id == ROW_HEAD && WholeBody(player); // (the body has its own: no other goes on it)
			// (no head chosen for a body without one, where the mission's men have none either: the one that goes with the body)
			const char* spareHead = id == ROW_HEAD && !noHead ? SpareHead(player) : nullptr;
			const std::string chosen = noHead ? CoopTexts::Game("T_LOOKS_HEAD_WHOLE") : spareHead ? Choice(CoopLooks::HEAD,
				CoopLooks::IndexOf(CoopLooks::HEAD, spareHead) + 1, russian) : id < ROW_PRIM ? Choice(ROW_KIND[id], index[r], russian)
				: index[r] > 0 && index[r] <= static_cast<int>(levelWeapons.size()) ? levelWeapons[index[r] - 1].shown : CoopTexts::Game("T_LOOKS_OWN");
			const std::string value = Fit(1, chosen, 20.0f * u, right - tx - 10.0f * u);
			if (noHead)
				Text(1, value, tx, top + 46.0f * u, 20.0f * u, 0.6f, 0.62f, 0.64f, dim);
			else
				Text(1, value, tx, top + 46.0f * u, 20.0f * u, on ? 1.0f : 0.88f, on ? 1.0f : 0.89f, on ? 1.0f : 0.9f, dim);
			if (on && !noHead) // the arrows, the one of the last step nudged its way for 160 ms
			{
				float nl = 0.0f, nr = 0.0f;
				const ULONGLONG since = now - st.nudgeAt;
				if (st.nudgeAt && st.nudgeRow == r && since < 160)
				{
					const float k = (1.0f - static_cast<float>(since) / 160.0f) * 5.0f * u;
					if (st.nudgeDir < 0)
						nl = -k;
					else
						nr = k;
				}
				Text(1, "<", x0 + 13.0f * u + nl, top + 46.0f * u, 20.0f * u, ACC[0], ACC[1], ACC[2], 1.0f);
				Text(1, ">", right + 6.0f * u + nr, top + 46.0f * u, 20.0f * u, ACC[0], ACC[1], ACC[2], 1.0f);
			}
		}

		// the state: ready (a green band), or the partner's
		const float sy = rowsY + rows * rowH + pad;
		const float pulse = 0.55f + 0.45f * static_cast<float>(std::sin(static_cast<double>(now % 100000) / 1000.0 * 4.0));
		if (state == 2)
		{
			const float t = st.readyAt ? static_cast<float>(now - st.readyAt) / 250.0f : 1.0f, in = (std::min)(t, 1.0f);
			Band(x0, sy, pw, statusH, OK[0], OK[1], OK[2], 0.32f * in);
			Rect(x0, sy, 5.0f * u, statusH, OK[0], OK[1], OK[2], in);
			const std::string ready = Upper(CoopTexts::Game("T_LOOKS_READY"));
			Text(1, ready, tx, sy + statusH * 0.5f + 6.0f * u, 17.0f * u, OK[0], OK[1], OK[2], in);
			if (partner == 1)
				Text(2, CoopTexts::Game("T_LOOKS_WAITING") + "...", tx + Width(1, ready, 17.0f * u) + 14.0f * u, sy + statusH * 0.5f + 6.0f * u, 16.0f * u,
					0.86f, 0.88f, 0.9f, in * (0.7f + 0.3f * pulse));
		}
		else if (partner)
		{
			const bool ok = partner == 2;
			const float d = 9.0f * u;
			Rect(tx, sy + (statusH - d) * 0.5f, d, d, ok ? OK[0] : ACC[0], ok ? OK[1] : ACC[1], ok ? OK[2] : ACC[2], ok ? 1.0f : pulse);
			Text(2, CoopTexts::Game(ok ? "T_LOOKS_PARTNER_READY" : "T_LOOKS_PARTNER_CHOOSING"), tx + d + 12.0f * u, sy + statusH * 0.5f + 6.0f * u, 16.0f * u,
				0.8f, 0.82f, 0.85f, 1.0f);
		}

		// the keys: the row, the choice, ready
		if (state == 1)
		{
			const float fy = sy + statusH, kb = fy + footH * 0.5f + 9.0f * u, kp = 15.0f * u;
			Rect(x0 + 18.0f * u, fy + 2.0f * u, pw - 36.0f * u, (std::max)(1.0f * u, 0.7f), 1.0f, 1.0f, 1.0f, 0.12f);
			const char* const pairs[3][2] = { { "+forward", "+back" }, { "+moveleft", "+moveright" }, { "+activate", nullptr } };
			const char* const words[3] = { "T_LOOKS_KEY_ROW", "T_LOOKS_KEY_CHANGE", "T_LOOKS_KEY_READY" };
			float x = tx;
			const bool onPad = PadView();
			for (int i = 0; i < 3; ++i)
			{
				// a pad player: his stick's picture for the row and for the choice (one picture and "Row / Change" when one
				// stick does both, as in the default layout), his button's for Use
				std::string k1 = onPad ? PadKeyOf(i) : "", k2;
				const bool stick = !k1.empty() && i < 2;
				if (stick && i == 1 && k1 == PadKeyOf(0))
					continue; // (said with the row's)
				if (!stick && k1.empty())
				{
					k1 = KeyOf(pairs[i][0]);
					k2 = pairs[i][1] ? KeyOf(pairs[i][1]) : "";
				}
				if (k1.empty() && k2.empty())
					continue;
				x += KeyCap(k1, x, kb, kp);
				if (!k2.empty() && k2 != k1)
					x += 4.0f * u + KeyCap(k2, x + 4.0f * u, kb, kp);
				std::string w = CoopTexts::Game(words[i]);
				if (stick && i == 0 && k1 == PadKeyOf(1))
					w += " / " + CoopTexts::Game(words[1]);
				Text(2, w, x + 8.0f * u, kb, 15.0f * u, 0.82f, 0.84f, 0.86f, 1.0f);
				x += 8.0f * u + Width(2, w, 15.0f * u) + 26.0f * u;
			}
			// (QA) once for each kind of view: whose keys the hints show
			static bool keysLogged[2][2];
			if (!keysLogged[player][onPad])
			{
				keysLogged[player][onPad] = true;
				Coop::Log("looks: menu: player %d's hints are %s", player + 1, !onPad ? "the keyboard's" : PadKeyOf(0).empty() ?
					"a pad's (no stick moves him: the keys bound)" : PadKeyOf(0) == PadKeyOf(1) ? "a pad's: one stick for the row and the choice" :
					"a pad's: a stick for the row, the other for the choice");
			}
		}
		static bool logged[2][2];
		if (!logged[player][split])
		{
			logged[player][split] = true;
			Coop::Log("looks: menu: player %d's drawn in a view of %.0fx%.0f units (%s), the panel %.0fx%.0f at %.0f %.0f; fades %s", player + 1, vw, vh,
				split ? "the split screen" : "this PC's", pw, total, x0, y0, Fade() ? "with \"gradient_fadein\"" : "plain");
		}
	}

	void CoopLooksRoom::Install()
	{
		static_assert(sizeof(Game::gentity_s) == 0x274, "gentity_s");
		// cooplinked( entnum ): 1 while the entity is linked to another (playerlinkto, linkto: its tagInfo), as IW4's IsLinked()
		GSC::AddFunction("cooplinked", []()
		{
			const int num = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetInt(0) : -1;
			int linked = 0;
			if (num >= 0 && num < 1024)
				linked = reinterpret_cast<Game::gentity_s*>(Coop::Entity(num))->tagInfo ? 1 : 0;
			Game::Scr_AddInt(linked);
		}, false);
		// cooplooksweapons(): how many weapons of this level the fitting room offers; cooplooksweapon( i ): the i-th one's name
		// (maps\_coop_looks precaches them: the same list in the same order on both PCs)
		// cooplooksbones( model ): the bones of a model the level has (a character's model, one attached to it, a weapon's, a slot's:
		// the model it wears). The game ends the level with an error when an entity's models have more than 128 together
		// (DObjCreate, KisakCOD xanim/dobj.cpp: "dobj for xmodel ... has more than 128 bones"), so the scripts count before they
		// attach (maps\_coop_looks bones_fit). 0: no name
		GSC::AddFunction("cooplooksbones", []()
		{
			const char* name = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetString(0) : nullptr;
			const auto* m = name && *name ? static_cast<const std::uint8_t*>(Game::DB_FindXAssetHeader(Game::ASSET_TYPE_XMODEL, name).data) : nullptr;
			Game::Scr_AddInt(m ? m[4] : 0); // (XModel numBones, as ModelBones)
		}, false);
		// cooplookshasbone( model, bone ): has a model the level has a bone of that name (a body's or a head's "j_head")? The
		// scripts ask before they link to a bone or read its place: either ends the level with a script error on a model
		// without the bone (maps\_coop_looks has_bone)
		GSC::AddFunction("cooplookshasbone", []()
		{
			const char* name = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetString(0) : nullptr;
			const char* bone = Game::Scr_GetNumParam() > 1 ? Game::Scr_GetString(1) : nullptr;
			const auto* m = name && *name ? static_cast<const Game::XModel*>(Game::DB_FindXAssetHeader(Game::ASSET_TYPE_XMODEL, name).data) : nullptr;
			int has = 0;
			for (int i = 0; m && bone && m->boneNames && i < static_cast<unsigned char>(m->numBones) && !has; ++i)
			{
				const char* have = Game::SL_ConvertToString(m->boneNames[i]);
				has = have && !_stricmp(have, bone) ? 1 : 0;
			}
			Game::Scr_AddInt(has);
		}, false);
		GSC::AddFunction("cooplooksweapons", []()
		{
			WeaponsRead();
			Game::Scr_AddInt(static_cast<int>(levelWeapons.size()));
		}, false);
		GSC::AddFunction("cooplooksweapon", []()
		{
			WeaponsRead();
			const int i = Game::Scr_GetNumParam() > 0 ? Game::Scr_GetInt(0) : -1;
			Game::Scr_AddString(i >= 0 && i < static_cast<int>(levelWeapons.size()) ? levelWeapons[i].name.c_str() : "");
		}, false);
		Utils::Hook(FREE_ENTITIES_CALL, FreeEntities_Hook, HOOK_CALL).install()->quick();
		Utils::Hook(RUN_ENTITY_CALL, RunEntity_Hook, HOOK_CALL).install()->quick();
		Utils::Hook(ANIM_CALL_A, AnimA_Hook, HOOK_CALL).install()->quick();
		Utils::Hook(ANIM_CALL_B, AnimB_Hook, HOOK_CALL).install()->quick();
		Utils::Hook(THINK_REAL_CALL, Think_Hook, HOOK_CALL).install()->quick();
		// (coop_looks_hold and coop_looks_opened are the script's: made by its setdvar, as a dvar registered here is one a script
		// may not set, "Internal Dvars cannot be changed by script")
		Events::OnDvarInit([]
		{
			for (int n = 0; n < 2; ++n)
			{
				Dvars::Register::Dvar_RegisterString(DVAR_P[n], "The looks add-on's room: player <n>'s \"<head> <body> <row> <state> <hands>\"", "", Game::none);
				Dvars::Register::Dvar_RegisterString(DVAR_M[n], "The looks add-on's room: player <n>'s \"<body model> <head model> <hands model>\" (\"-\": the mission's own)", "", Game::none);
			}
			Dvars::Register::Dvar_RegisterString("coop_looks_qa_gun", "QA: \"<forward> <sideways> <up>\" moves the view's weapon on the room's hands row", "", Game::none);
			Dvars::Register::Dvar_RegisterString("coop_looks_qa_room", "QA: \"<player> <head> <body> <ready> [<hands> [<row> [<primary> <secondary>]]]\" sets a player's choice in the room", "", Game::none);
			Dvars::Register::Dvar_RegisterString("coop_looks_qa_weapons", "QA: \"1\" logs every weapon of the level and whether the fitting room offers it", "", Game::none);
		});
		Events::OnVMShutdown([]
		{
			if (heldFlag)
				Coop::Log("looks: room: the level ended while held");
			heldFlag = 0;
			View2d(false);
			Dvars::Functions::Dvar_SetStringByName("coop_looks_hold", "0");
			levelWeaponsRead = false; // (the next level's own)
			levelWeapons.clear();
			roomWeapons = 0;
		});
	}
}
