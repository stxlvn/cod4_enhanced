#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopSplit.hpp"
#include "CoopPads.hpp"
#include "CoopRumble.hpp"

// The pads' vibration (asked 2026-12-10: "Все что можешь сам, то делай" after the list of MW2 Enhanced's split screen extras CoD4
// lacked: MW2 Enhanced's pads vibrate). See CoopRumble.hpp. Whose pad: this PC's player (player 1, or in a network session the
// player this PC plays) on the pad the game's gamepad input uses (Gamepad::ActivePort), and in split screen player 2 on his own
// pad (CoopSplit::Player2Device). Options: coop_rumble (this PC's player), coop_p2_rumble (split screen player 2). The motors stop
// in a menu, while paused, between levels, and when no frame has written them for 200 ms (a hang, the game closing).

namespace Components
{
	namespace
	{
		constexpr int ENT_INUSE = 0xA8;
		constexpr int ENT_ORIGIN = 0xE0;  // r.currentOrigin
		constexpr int ENT_CLIENT = 0x100;
		constexpr int MAX_ENTITY = 2048;

		struct Profile
		{
			const char* name;
			float low, high; // the heavy (left) and the light (right) motor, 0..1
			int ms;
			float range; // how far from the entity or the position players feel it (0: only the entity itself, when it is a player)
		};
		// approximations of the console's rumble graphs: MW2 Enhanced's values for the names both games use, the others alike
		constexpr Profile profiles[] = {
			{ "damage_heavy", 0.9f, 0.6f, 350, 0.0f },
			{ "damage_light", 0.45f, 0.35f, 200, 0.0f },
			{ "grenade_rumble", 1.0f, 0.8f, 500, 600.0f },
			{ "artillery_rumble", 1.0f, 0.9f, 800, 1500.0f },
			{ "tank_rumble", 0.35f, 0.15f, 500, 700.0f },
			{ "minigun_rumble", 0.35f, 0.6f, 300, 0.0f },
			{ "stinger_lock_rumble", 0.0f, 0.35f, 300, 0.0f },
			{ "crash_heli_rumble", 1.0f, 0.8f, 1200, 2000.0f },
			{ "crash_heli_rumble_rest", 0.6f, 0.4f, 800, 2000.0f },
			{ "jeepride_pillarblow", 0.9f, 0.7f, 900, 2500.0f },
			{ "jeepride_cliffblow", 1.0f, 0.8f, 1200, 3000.0f },
			{ "jeepride_bridgesink", 0.8f, 0.6f, 2000, 3000.0f },
			{ nullptr, 0.5f, 0.4f, 300, 800.0f }, // any other name
		};
		constexpr int PROFILES = static_cast<int>(sizeof(profiles) / sizeof(profiles[0]));

		struct Rumble
		{
			int profile;
			DWORD start;
			bool loop;
			int ent;      // the entity it plays on, or -1: at a position
			float pos[3]; // the position (ent -1)
			char name[40];
		};
		constexpr int MAX_RUMBLES = 16;
		Rumble rumbles[MAX_RUMBLES];
		int rumbleCount = 0;

		Game::dvar_s* coop_rumble = nullptr;
		Game::dvar_s* coop_p2_rumble = nullptr;
		Game::dvar_s* coop_rumble_log = nullptr;

		volatile LONG lastSet[2] = {};  // GetTickCount of each player's last motor write (the watchdog)
		volatile LONG motorsOn[4] = {}; // per XInput port: the last strengths written, packed (low << 16 | high)
		volatile LONG padOf[2] = { -1, -1 };
		bool feeling[2] = {};
		int feelLogs[2] = {};

		bool Logging()
		{
			return coop_rumble_log && coop_rumble_log->current.enabled;
		}

		int ProfileOf(const char* name)
		{
			for (int i = 0; i < PROFILES - 1; ++i)
			{
				if (name && !_stricmp(name, profiles[i].name))
					return i;
			}
			return PROFILES - 1;
		}

		const float* Origin(int ent)
		{
			return reinterpret_cast<const float*>(Coop::Entity(ent) + ENT_ORIGIN);
		}

		bool IsPlayer(int ent)
		{
			if (ent < 0 || ent > 1 || ent >= Coop::Players())
				return false;
			const auto* e = Coop::Entity(ent);
			return e[ENT_INUSE] && *reinterpret_cast<void* const*>(e + ENT_CLIENT);
		}

		void Add(const char* name, bool loop, int ent, const float* pos)
		{
			if (!name || !*name || ent >= MAX_ENTITY)
				return;
			Rumble* r = nullptr;
			for (int i = 0; i < rumbleCount && !r; ++i) // the same rumble on the same thing starts again
			{
				if (rumbles[i].ent == ent && !_stricmp(rumbles[i].name, name) && (ent >= 0 || !std::memcmp(rumbles[i].pos, pos, sizeof(rumbles[i].pos))))
					r = &rumbles[i];
			}
			if (!r)
			{
				if (rumbleCount == MAX_RUMBLES) // the oldest goes
					std::memmove(rumbles, rumbles + 1, --rumbleCount * sizeof(rumbles[0]));
				r = &rumbles[rumbleCount++];
			}
			r->profile = ProfileOf(name);
			r->start = GetTickCount();
			r->loop = loop;
			r->ent = ent;
			if (pos)
				std::memcpy(r->pos, pos, sizeof(r->pos));
			strncpy_s(r->name, name, _TRUNCATE);
			if (Logging())
			{
				Coop::Log("rumble: %s%s on %s %d (%s)", loop ? "loop " : "", name, ent >= 0 ? "entity" : "position", ent >= 0 ? ent : static_cast<int>(pos[0]),
					r->profile == PROFILES - 1 ? "unknown name, the default" : "known");
			}
		}

		void Stop(const char* name, int ent) // ent -2: every entity and position
		{
			for (int i = 0; i < rumbleCount;)
			{
				if ((ent < -1 || rumbles[i].ent == ent) && (!name || !_stricmp(rumbles[i].name, name)))
					std::memmove(rumbles + i, rumbles + i + 1, (--rumbleCount - i) * sizeof(rumbles[0]));
				else
					++i;
			}
		}

		void ScriptVector(int index, float* vec)
		{
			__asm
			{
				mov ecx, vec
				mov eax, index
				mov edx, 0x558720 // Scr_GetVector( index in EAX, out in ECX )
				call edx
				ASM_CALL_LOSES_SSE
			}
		}

		void SetMotors(int port, float low, float high)
		{
			if (port < 0 || port > 3)
				return;
			XINPUT_VIBRATION v{};
			v.wLeftMotorSpeed = static_cast<WORD>(std::clamp(low, 0.0f, 1.0f) * 65535.0f);
			v.wRightMotorSpeed = static_cast<WORD>(std::clamp(high, 0.0f, 1.0f) * 65535.0f);
			const LONG packed = static_cast<LONG>((v.wLeftMotorSpeed >> 1) << 16 | (v.wRightMotorSpeed >> 1)); // (halved: a LONG keeps it positive)
			const LONG was = InterlockedExchange(&motorsOn[port], packed);
			if (was == packed)
				return;
			const DWORD r = CoopPads::SetState(port, &v);
			if (Logging() && (was != 0) != (packed != 0))
				Coop::Log("rumble: pad %d motors %s (%.2f %.2f, result %lu)", port, packed ? "on" : "off", low, high, static_cast<unsigned long>(r));
		}

		// one client frame for this PC's player n (0 / 1) on pad port (0..3, 4 the QA pad, -1 none)
		void PlayerFrame(int player, int port, bool on)
		{
			const LONG had = padOf[player];
			if (had >= 0 && had != port)
				SetMotors(had, 0.0f, 0.0f);
			InterlockedExchange(&padOf[player], port);
			InterlockedExchange(&lastSet[player], static_cast<LONG>(GetTickCount()));
			float low = 0.0f, high = 0.0f;
			const char* strongest = nullptr;
			const DWORD now = GetTickCount();
			for (int i = 0; i < rumbleCount;)
			{
				const Rumble& r = rumbles[i];
				const Profile& p = profiles[r.profile];
				const DWORD age = now - r.start;
				if (!r.loop && age >= static_cast<DWORD>(p.ms)) // over
				{
					std::memmove(rumbles + i, rumbles + i + 1, (--rumbleCount - i) * sizeof(rumbles[0]));
					continue;
				}
				++i;
				float scale;
				if (r.ent == player && IsPlayer(player))
					scale = 1.0f;
				else
				{
					if (p.range <= 0.0f || !IsPlayer(player))
						continue;
					const float* at = r.ent >= 0 ? Origin(r.ent) : r.pos;
					const float* me = Origin(player);
					const float d = std::sqrt((at[0] - me[0]) * (at[0] - me[0]) + (at[1] - me[1]) * (at[1] - me[1]) + (at[2] - me[2]) * (at[2] - me[2]));
					if (d >= p.range)
						continue;
					scale = 1.0f - d / p.range;
				}
				if (!r.loop && age > static_cast<DWORD>(p.ms) * 7 / 10) // the last 30% fade out
					scale *= static_cast<float>(p.ms - age) / (p.ms * 0.3f);
				if (p.low * scale > low || p.high * scale > high)
					strongest = r.name;
				low = std::max(low, p.low * scale);
				high = std::max(high, p.high * scale);
			}
			if (!on)
				low = high = 0.0f;
			const bool feels = low > 0.0f || high > 0.0f;
			if (feels && !feeling[player] && feelLogs[player] < 40)
			{
				++feelLogs[player];
				Coop::Log("rumble: player %d feels %s (%.2f %.2f) on %s", player + 1, strongest ? strongest : "?", low, high,
					port < 0 ? "no pad" : port == 4 ? "the QA pad" : Utils::String::VA("pad %d", port));
			}
			feeling[player] = feels;
			SetMotors(port, low, high);
		}

		// motors no frame has written for 200 ms stop (a level load, a hang, the game closing)
		DWORD WINAPI Watchdog(void*)
		{
			for (;;)
			{
				Sleep(100);
				for (int pl = 0; pl < 2; ++pl)
				{
					const LONG port = padOf[pl];
					if (port >= 0 && port <= 3 && motorsOn[port] && GetTickCount() - static_cast<DWORD>(lastSet[pl]) > 200)
						SetMotors(port, 0.0f, 0.0f);
				}
			}
		}

		void Frame()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			const bool level = running && running->current.enabled;
			if (!level)
				rumbleCount = 0;
			const auto* paused = *reinterpret_cast<Game::dvar_s**>(0xF8CE50); // cl_paused
			const bool play = level && !Game::Key_IsCatcherActive(Game::KEYCATCH_UI) && !(paused && paused->current.integer);
			// this PC's player: player 1, or the one this PC plays in a network session
			const int mine = CoopNet::Role() == CoopNet::ROLE_PARTNER ? 1 : 0;
			PlayerFrame(mine, Gamepad::ActivePort(), play && coop_rumble && coop_rumble->current.enabled);
			const int p2 = CoopSplit::Player2Device();
			if (p2 >= 0 && mine == 0)
				PlayerFrame(1, p2, play && coop_p2_rumble && coop_p2_rumble->current.enabled);
		}
	}

	void CoopRumble::Install()
	{
		Events::OnDvarInit([]
		{
			coop_rumble = Dvars::Register::Dvar_RegisterBool("coop_rumble", "Gamepad vibration (the console's rumbles: damage, explosions, "
				"tanks...)", true, Game::saved);
			coop_p2_rumble = Dvars::Register::Dvar_RegisterBool("coop_p2_rumble", "Split screen: player 2's gamepad vibration", true, Game::saved);
			coop_rumble_log = Dvars::Register::Dvar_RegisterBool("coop_rumble_log", "QA: log every rumble a script plays", false, Game::none);
		});

		// the builtins (the mod's own script functions are looked up before the game's: GSC's Player_GetMethod / Scr_GetFunction stubs)
		GSC::AddMethod("playrumbleonentity", [](Game::scr_entref_t entref)
		{
			if (entref.classnum == 0)
				Add(Game::Scr_GetString(0), false, entref.entnum, nullptr);
		}, false);
		GSC::AddMethod("playrumblelooponentity", [](Game::scr_entref_t entref)
		{
			if (entref.classnum == 0)
				Add(Game::Scr_GetString(0), true, entref.entnum, nullptr);
		}, false);
		GSC::AddMethod("stoprumble", [](Game::scr_entref_t entref)
		{
			if (entref.classnum == 0)
				Stop(Game::Scr_GetString(0), entref.entnum);
		}, false);
		GSC::AddFunction("playrumbleonposition", []
		{
			float pos[3] = {};
			const char* name = Game::Scr_GetString(0);
			ScriptVector(1, pos);
			Add(name, false, -1, pos);
		}, false);
		GSC::AddFunction("playrumblelooponposition", []
		{
			float pos[3] = {};
			const char* name = Game::Scr_GetString(0);
			ScriptVector(1, pos);
			Add(name, true, -1, pos);
		}, false);
		GSC::AddFunction("stopallrumbles", []
		{
			Stop(nullptr, -2);
		}, false);

		Scheduler::Loop(Frame, Scheduler::Pipeline::MAIN);
		CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
	}
}
