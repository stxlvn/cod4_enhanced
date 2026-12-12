#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopPads.hpp"
#include "../Gamepad.hpp"

// The gamepads, ported from MW2 Enhanced's pads.c (the same rules).
//
// Xbox pads (and anything that is an XInput pad: Steam Input's and DS4Windows' virtual pads, an 8BitDo in its X-input mode) are read
// through XInput as before, in their own ports. Every other pad is read by SDL 3 (SDL3.dll, the official release's, zlib license,
// loaded at run time from cod4coop\SDL3.dll; tools/sdl3.sh pins it). SDL runs only its HIDAPI drivers here (its XInput, Raw Input,
// Windows.Gaming.Input, GameInput, DirectInput and HIDAPI Xbox paths are off), so an Xbox pad is never seen twice. A pad SDL reads
// takes the first XInput port that has no XInput pad and leaves it when an XInput pad comes into that port; its buttons by position
// (south = A, east = B, west = X, north = Y; Share / Create and the touchpad's click = Back, Options = Start), the sticks with Y up,
// the triggers 0..255.
//
// Double pads: when Steam Input turns a PlayStation pad into a virtual Xbox pad, Steam tells SDL which physical pads to leave alone
// (SDL_GAMECONTROLLER_IGNORE_DEVICES in the game's environment), so SDL does not open it. DS4Windows or DSX without HidHide is not
// told: while an XInput pad is connected, a pad SDL reads is shown only after its presses are seen to differ from every XInput pad's
// (two presses), and a pad whose presses are the same as an XInput pad's (three presses, none different) is that pad's double and is
// left out. With no XInput pad connected it is shown at once.
//
// An empty XInput port is slow to ask: one that held no pad is asked again once a second, not every frame.
//
// QA (a QA run only): coop_qa_sdlpad on | off | <buttons hex> [lx ly rx ry lt rt] (-1..1, triggers 0..1) makes a virtual pad inside
// SDL (SDL_AttachVirtualJoystick) and sets what it holds: everything after the hardware is the real path, the rumble included.

namespace Components
{
	namespace
	{
		// SDL 3.4.20's include/SDL3, the parts used: SDL_init.h, SDL_gamepad.h (the button and axis enums), SDL_joystick.h (the
		// virtual joystick). SDLCALL is __cdecl, the default here.
		struct SDL_Gamepad;
		struct SDL_Joystick;
		using SDL_JoystickID = std::uint32_t;
		constexpr std::uint32_t SDL_INIT_GAMEPAD = 0x00002000u;
		enum { SB_SOUTH, SB_EAST, SB_WEST, SB_NORTH, SB_BACK, SB_GUIDE, SB_START, SB_LEFT_STICK, SB_RIGHT_STICK, SB_LEFT_SHOULDER,
			SB_RIGHT_SHOULDER, SB_DPAD_UP, SB_DPAD_DOWN, SB_DPAD_LEFT, SB_DPAD_RIGHT, SB_MISC1, SB_RIGHT_PADDLE1, SB_LEFT_PADDLE1,
			SB_RIGHT_PADDLE2, SB_LEFT_PADDLE2, SB_TOUCHPAD, SB_COUNT };
		enum { SA_LEFTX, SA_LEFTY, SA_RIGHTX, SA_RIGHTY, SA_LEFT_TRIGGER, SA_RIGHT_TRIGGER, SA_COUNT };

		struct SDL_VirtualJoystickDesc
		{
			std::uint32_t version;
			std::uint16_t type, padding, vendor_id, product_id, naxes, nbuttons, nballs, nhats, ntouchpads, nsensors, padding2[2];
			std::uint32_t button_mask, axis_mask;
			const char* name;
			const void* touchpads;
			const void* sensors;
			void* userdata;
			void(*Update)(void*);
			void(*SetPlayerIndex)(void*, int);
			bool(*Rumble)(void*, std::uint16_t low, std::uint16_t high);
			void* RumbleTriggers;
			void* SetLED;
			void* SendEffect;
			void* SetSensorsEnabled;
			void(*Cleanup)(void*);
		};
		static_assert(sizeof(SDL_VirtualJoystickDesc) == 84);

		struct
		{
			bool(*Init)(std::uint32_t flags);
			bool(*SetHint)(const char* name, const char* value);
			SDL_JoystickID* (*GetGamepads)(int* count);
			void(*free)(void* mem);
			SDL_Gamepad* (*OpenGamepad)(SDL_JoystickID id);
			void(*CloseGamepad)(SDL_Gamepad* gp);
			bool(*GamepadConnected)(SDL_Gamepad* gp);
			void(*UpdateGamepads)();
			bool(*GetGamepadButton)(SDL_Gamepad* gp, int button);
			std::int16_t(*GetGamepadAxis)(SDL_Gamepad* gp, int axis);
			bool(*RumbleGamepad)(SDL_Gamepad* gp, std::uint16_t low, std::uint16_t high, std::uint32_t ms);
			const char* (*GetGamepadName)(SDL_Gamepad* gp);
			std::uint16_t(*GetGamepadVendor)(SDL_Gamepad* gp);
			std::uint16_t(*GetGamepadProduct)(SDL_Gamepad* gp);
			void(*SetGamepadEventsEnabled)(bool enabled);
			void(*SetJoystickEventsEnabled)(bool enabled);
			void(*FlushEvents)(std::uint32_t minType, std::uint32_t maxType);
			const char* (*GetError)();
			int(*GetVersion)();
			// QA: the virtual pad
			SDL_JoystickID(*AttachVirtualJoystick)(const SDL_VirtualJoystickDesc* desc);
			bool(*DetachVirtualJoystick)(SDL_JoystickID id);
			SDL_Joystick* (*GetGamepadJoystick)(SDL_Gamepad* gp);
			bool(*SetJoystickVirtualButton)(SDL_Joystick* j, int button, bool down);
			bool(*SetJoystickVirtualAxis)(SDL_Joystick* j, int axis, std::int16_t value);
		} S;

		constexpr int MAX_SDL = 8;
		struct SdlPad
		{
			bool used;
			SDL_JoystickID id;
			SDL_Gamepad* gp;
			char name[64];
			XINPUT_GAMEPAD st; // (under padLock)
			DWORD packet;
			// the double check
			bool dup, shownOk;
			int matches, mismatches, stable;
			WORD lastButtons, judgedButtons;
			// rumble: (low << 8) | high as the mod asked for it; what was sent and when
			volatile LONG want;
			LONG sent;
			DWORD sentAt;
		};
		SdlPad pads[MAX_SDL];
		volatile LONG portPad[4]; // XInput port -> 1 + the SDL pad shown there, 0 none
		CRITICAL_SECTION padLock;
		volatile LONG sdlOn = 0;
		bool started = false;
		Game::dvar_s* coop_sdl_pads = nullptr;

		// QA: the virtual pad's wanted state (under padLock)
		struct
		{
			bool on = false;
			unsigned buttons = 0;
			float axes[6] = {};
		} qaPad;
		SDL_JoystickID qaId = 0;

		// coop.log only: the SDL thread must not print to the game's console
		void PadLog(_Printf_format_string_ const char* fmt, ...)
		{
			char buf[512];
			va_list ap;
			va_start(ap, fmt);
			vsnprintf(buf, sizeof(buf), fmt, ap);
			va_end(ap);
			Coop::LogFileOnly(buf);
		}

		bool LoadSdl()
		{
			wchar_t path[MAX_PATH]{};
			GetModuleFileNameW(nullptr, path, MAX_PATH);
			std::wstring p(path);
			p = p.substr(0, p.find_last_of(L"\\/") + 1) + L"cod4coop\\SDL3.dll";
			// (by its full path: never an SDL3.dll from elsewhere on the search path)
			const HMODULE m = LoadLibraryExW(p.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
			if (!m)
				return false;
			const struct { void* field; const char* name; } list[] = {
				{ &S.Init, "SDL_Init" }, { &S.SetHint, "SDL_SetHint" }, { &S.GetGamepads, "SDL_GetGamepads" }, { &S.free, "SDL_free" },
				{ &S.OpenGamepad, "SDL_OpenGamepad" }, { &S.CloseGamepad, "SDL_CloseGamepad" },
				{ &S.GamepadConnected, "SDL_GamepadConnected" }, { &S.UpdateGamepads, "SDL_UpdateGamepads" },
				{ &S.GetGamepadButton, "SDL_GetGamepadButton" }, { &S.GetGamepadAxis, "SDL_GetGamepadAxis" },
				{ &S.RumbleGamepad, "SDL_RumbleGamepad" }, { &S.GetGamepadName, "SDL_GetGamepadName" },
				{ &S.GetGamepadVendor, "SDL_GetGamepadVendor" }, { &S.GetGamepadProduct, "SDL_GetGamepadProduct" },
				{ &S.SetGamepadEventsEnabled, "SDL_SetGamepadEventsEnabled" },
				{ &S.SetJoystickEventsEnabled, "SDL_SetJoystickEventsEnabled" }, { &S.FlushEvents, "SDL_FlushEvents" },
				{ &S.GetError, "SDL_GetError" }, { &S.GetVersion, "SDL_GetVersion" },
				{ &S.AttachVirtualJoystick, "SDL_AttachVirtualJoystick" }, { &S.DetachVirtualJoystick, "SDL_DetachVirtualJoystick" },
				{ &S.GetGamepadJoystick, "SDL_GetGamepadJoystick" }, { &S.SetJoystickVirtualButton, "SDL_SetJoystickVirtualButton" },
				{ &S.SetJoystickVirtualAxis, "SDL_SetJoystickVirtualAxis" },
			};
			for (const auto& f : list)
			{
				*static_cast<FARPROC*>(f.field) = GetProcAddress(m, f.name);
				if (!*static_cast<FARPROC*>(f.field))
				{
					PadLog("pads: SDL3.dll has no %s: Xbox pads only", f.name);
					return false;
				}
			}
			return true;
		}

		SHORT Up(std::int16_t v) // SDL's Y grows downwards, XInput's upwards
		{
			return static_cast<SHORT>(-1 - static_cast<int>(v));
		}

		BYTE TriggerOf(std::int16_t v) // SDL: 0..32767
		{
			return v <= 0 ? 0 : static_cast<BYTE>(static_cast<int>(v) * 255 / 32767);
		}

		void ReadPad(SdlPad& p)
		{
			static constexpr struct { int button; WORD bit; } map[] = {
				{ SB_SOUTH, XINPUT_GAMEPAD_A }, { SB_EAST, XINPUT_GAMEPAD_B }, { SB_WEST, XINPUT_GAMEPAD_X }, { SB_NORTH, XINPUT_GAMEPAD_Y },
				{ SB_BACK, XINPUT_GAMEPAD_BACK }, { SB_START, XINPUT_GAMEPAD_START }, { SB_LEFT_STICK, XINPUT_GAMEPAD_LEFT_THUMB },
				{ SB_RIGHT_STICK, XINPUT_GAMEPAD_RIGHT_THUMB }, { SB_LEFT_SHOULDER, XINPUT_GAMEPAD_LEFT_SHOULDER },
				{ SB_RIGHT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER }, { SB_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP },
				{ SB_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN }, { SB_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT },
				{ SB_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT }, { SB_TOUCHPAD, XINPUT_GAMEPAD_BACK },
			};
			XINPUT_GAMEPAD g{};
			for (const auto& m : map)
				if (S.GetGamepadButton(p.gp, m.button))
					g.wButtons |= m.bit;
			g.sThumbLX = S.GetGamepadAxis(p.gp, SA_LEFTX);
			g.sThumbLY = Up(S.GetGamepadAxis(p.gp, SA_LEFTY));
			g.sThumbRX = S.GetGamepadAxis(p.gp, SA_RIGHTX);
			g.sThumbRY = Up(S.GetGamepadAxis(p.gp, SA_RIGHTY));
			g.bLeftTrigger = TriggerOf(S.GetGamepadAxis(p.gp, SA_LEFT_TRIGGER));
			g.bRightTrigger = TriggerOf(S.GetGamepadAxis(p.gp, SA_RIGHT_TRIGGER));
			EnterCriticalSection(&padLock);
			if (std::memcmp(&g, &p.st, sizeof(g)) != 0)
			{
				p.st = g;
				p.packet++;
			}
			LeaveCriticalSection(&padLock);
		}

		void ClosePad(int i)
		{
			for (auto& port : portPad)
				InterlockedCompareExchange(&port, 0, i + 1);
			EnterCriticalSection(&padLock); // (GetState copies under it)
			S.CloseGamepad(pads[i].gp);
			PadLog("pads: %s gone", pads[i].name);
			std::memset(&pads[i], 0, sizeof(pads[i]));
			LeaveCriticalSection(&padLock);
		}

		void Enumerate()
		{
			int n = 0;
			SDL_JoystickID* ids = S.GetGamepads(&n);
			for (int i = 0; i < MAX_SDL; i++) // gone: not listed any more, or not connected
			{
				if (!pads[i].used)
					continue;
				bool listed = false;
				for (int k = 0; ids && k < n; k++)
					listed = listed || ids[k] == pads[i].id;
				if (!listed || !S.GamepadConnected(pads[i].gp))
					ClosePad(i);
			}
			for (int k = 0; ids && k < n; k++) // new
			{
				bool known = false;
				int spare = -1;
				for (int i = 0; i < MAX_SDL; i++)
				{
					known = known || (pads[i].used && pads[i].id == ids[k]);
					if (!pads[i].used && spare < 0)
						spare = i;
				}
				if (known || spare < 0)
					continue;
				SDL_Gamepad* gp = S.OpenGamepad(ids[k]);
				if (!gp)
				{
					PadLog("pads: SDL could not open a gamepad: %s", S.GetError());
					continue;
				}
				SdlPad& p = pads[spare];
				std::memset(&p, 0, sizeof(p));
				p.used = true;
				p.id = ids[k];
				p.gp = gp;
				p.sent = -1;
				const char* name = S.GetGamepadName(gp);
				_snprintf_s(p.name, _TRUNCATE, "%s", name && *name ? name : "a gamepad");
				PadLog("pads: %s found through SDL (vendor %04x product %04x)", p.name, S.GetGamepadVendor(gp), S.GetGamepadProduct(gp));
			}
			if (ids)
				S.free(ids);
		}

		// is this pad an XInput pad's double?
		void Judge(SdlPad& p, int index, const XINPUT_STATE real[4], int realOn)
		{
			const WORD b = p.st.wButtons; // (this thread writes it)
			p.stable = b == p.lastButtons ? p.stable + 1 : 0;
			p.lastButtons = b;
			if (p.dup || !b || p.stable != 2 || b == p.judgedButtons) // a press held still for two looks (40 ms), each press once
				return;
			p.judgedButtons = b;
			if (!realOn)
				return;
			bool same = false;
			for (int s = 0; s < 4; s++)
				same = same || ((realOn & (1 << s)) && real[s].Gamepad.wButtons == b);
			if (same)
				p.matches++;
			else
				p.mismatches++;
			if (!p.shownOk && p.mismatches >= 2)
			{
				p.shownOk = true;
				PadLog("pads: %s is a pad of its own (its presses differ from the XInput pads'): shown", p.name);
			}
			if (p.matches >= 3 && !p.mismatches)
			{
				p.dup = true;
				for (auto& port : portPad)
					InterlockedCompareExchange(&port, 0, index + 1);
				PadLog("pads: %s is also an XInput pad (DS4Windows, DSX or Steam Input makes it one): left out, the XInput pad drives "
					"the player", p.name);
			}
			if (p.matches > 0 && p.mismatches > 0)
				p.matches = 0; // (a mix: not a double)
		}

		void Place(int realOn)
		{
			static int lastOn = -1;
			if (realOn != lastOn) // the set of XInput pads changed: who is a double is looked at again
			{
				for (auto& p : pads)
					if (p.used && !p.dup)
						p.matches = p.mismatches = 0;
				lastOn = realOn;
			}
			for (int s = 0; s < 4; s++) // an XInput pad came into a port an SDL pad had, or the pad may not be shown: it moves or goes
			{
				const LONG v = portPad[s];
				if (v && ((realOn & (1 << s)) || !pads[v - 1].used || pads[v - 1].dup || (realOn && !pads[v - 1].shownOk)))
					InterlockedExchange(&portPad[s], 0);
			}
			for (int i = 0; i < MAX_SDL; i++)
			{
				SdlPad& p = pads[i];
				if (!p.used || p.dup || (realOn && !p.shownOk))
					continue;
				bool has = false;
				for (const auto& port : portPad)
					has = has || port == i + 1;
				for (int s = 0; s < 4 && !has; s++)
					if (!(realOn & (1 << s)) && !portPad[s])
					{
						InterlockedExchange(&portPad[s], i + 1);
						has = true;
						PadLog("pads: %s is gamepad %d", p.name, s + 1);
					}
			}
		}

		void RumblePad(SdlPad& p, DWORD now)
		{
			const LONG want = p.want;
			if (want == p.sent && (!want || now - p.sentAt < 1000)) // a running rumble is renewed every second (SDL stops it after its time)
				return;
			S.RumbleGamepad(p.gp, static_cast<std::uint16_t>(((want >> 8) & 0xFF) * 257), static_cast<std::uint16_t>((want & 0xFF) * 257),
				want ? 2000 : 0);
			p.sent = want;
			p.sentAt = now;
		}

		bool QaRumble(void*, std::uint16_t low, std::uint16_t high)
		{
			static int logged = 0;
			if (++logged <= 40)
				PadLog("pads: QA pad rumble %u %u", low, high);
			return true;
		}

		// QA: the virtual pad comes, goes and takes its state (the SDL thread)
		void QaPadTick()
		{
			EnterCriticalSection(&padLock);
			const auto want = qaPad;
			LeaveCriticalSection(&padLock);
			if (want.on && !qaId)
			{
				SDL_VirtualJoystickDesc d{};
				d.version = sizeof(d);
				d.type = 1; // SDL_JOYSTICK_TYPE_GAMEPAD
				d.vendor_id = 0x054C; // a DualSense's numbers
				d.product_id = 0x0CE6;
				d.naxes = SA_COUNT;
				d.nbuttons = SB_COUNT;
				d.button_mask = (1u << SB_COUNT) - 1;
				d.axis_mask = (1u << SA_COUNT) - 1;
				d.name = "QA virtual pad";
				d.Rumble = QaRumble;
				qaId = S.AttachVirtualJoystick(&d);
				PadLog("pads: QA virtual pad %s%s", qaId ? "attached" : "not attached: ", qaId ? "" : S.GetError());
				if (!qaId)
				{
					EnterCriticalSection(&padLock);
					qaPad.on = false;
					LeaveCriticalSection(&padLock);
				}
			}
			else if (!want.on && qaId)
			{
				S.DetachVirtualJoystick(qaId);
				qaId = 0;
			}
			if (!qaId)
				return;
			for (auto& p : pads)
			{
				if (!p.used || p.id != qaId)
					continue;
				SDL_Joystick* j = S.GetGamepadJoystick(p.gp);
				for (int b = 0; b < SB_COUNT; b++)
					S.SetJoystickVirtualButton(j, b, (want.buttons >> b & 1) != 0);
				for (int a = 0; a < SA_COUNT; a++)
					S.SetJoystickVirtualAxis(j, a, static_cast<std::int16_t>(std::clamp(a >= SA_LEFT_TRIGGER ? want.axes[a] * 2.0f - 1.0f :
						want.axes[a], -1.0f, 1.0f) * 32767.0f));
			}
		}

		DWORD WINAPI SdlThread(LPVOID)
		{
			// SDL's HIDAPI drivers only: the Xbox pads stay with XInput, so none is seen twice
			for (const char* off : { "SDL_XINPUT_ENABLED", "SDL_JOYSTICK_RAWINPUT", "SDL_JOYSTICK_WGI", "SDL_JOYSTICK_GAMEINPUT",
				"SDL_JOYSTICK_DIRECTINPUT", "SDL_JOYSTICK_HIDAPI_XBOX", "SDL_JOYSTICK_HIDAPI_XBOX_360", "SDL_JOYSTICK_HIDAPI_XBOX_ONE" })
				S.SetHint(off, "0");
			S.SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1"); // (no SDL window: read whatever window is in front; the mod decides)
			S.SetHint("SDL_NO_SIGNAL_HANDLERS", "1");
			if (!S.Init(SDL_INIT_GAMEPAD))
			{
				PadLog("pads: SDL could not start its gamepads (%s): Xbox pads only", S.GetError());
				InterlockedExchange(&sdlOn, 0);
				return 0;
			}
			S.SetJoystickEventsEnabled(false); // (the state is read here, not through events)
			S.SetGamepadEventsEnabled(false);
			const int v = S.GetVersion();
			PadLog("pads: Xbox pads through XInput, other pads through SDL %d.%d.%d (coop_sdl_pads 0 turns that off)", v / 1000000,
				v / 1000 % 1000, v % 1000);
			char qa[8];
			const bool qaRun = GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) != 0;
			DWORD lastEnum = 0, lastLook = 0, lastFlush = 0;
			for (;;)
			{
				const DWORD now = GetTickCount();
				bool any = false;
				if (qaRun)
					QaPadTick();
				for (const auto& p : pads)
					any = any || p.used;
				if (!lastEnum || now - lastEnum >= 500)
				{
					if (!any) // (SDL needs an update now and then to notice a new device)
						S.UpdateGamepads();
					Enumerate();
					lastEnum = now;
					any = false;
					for (const auto& p : pads)
						any = any || p.used;
				}
				if (any)
				{
					S.UpdateGamepads();
					for (auto& p : pads)
						if (p.used)
							ReadPad(p);
				}
				if (any && now - lastLook >= 20)
				{
					XINPUT_STATE real[4]{};
					int realOn = 0;
					static bool empty[4];
					static DWORD emptyAt = 0;
					const bool probeEmpty = now - emptyAt >= 1000;
					if (probeEmpty)
						emptyAt = now;
					for (int s = 0; s < 4; s++)
					{
						if (empty[s] && !probeEmpty)
							continue;
						if (XInputGetState(s, &real[s]) == ERROR_SUCCESS)
							realOn |= 1 << s;
						empty[s] = !(realOn & (1 << s));
					}
					for (int i = 0; i < MAX_SDL; i++)
						if (pads[i].used)
						{
							Judge(pads[i], i, real, realOn);
							RumblePad(pads[i], now);
						}
					Place(realOn);
					lastLook = now;
				}
				if (now - lastFlush >= 1000) // (device added / removed events still queue up; nothing reads them)
				{
					S.FlushEvents(0, 0xFFFFFFFFu);
					lastFlush = now;
				}
				Sleep(any ? 4 : 100);
			}
		}

		void Start()
		{
			if (started)
				return;
			started = true;
			if (coop_sdl_pads && !coop_sdl_pads->current.enabled)
			{
				PadLog("pads: Xbox pads only (coop_sdl_pads 0)");
				return;
			}
			if (!LoadSdl())
			{
				PadLog("pads: no cod4coop\\SDL3.dll: Xbox pads only (PlayStation and other pads through Steam Input or DS4Windows)");
				return;
			}
			sdlOn = 1;
			const HANDLE t = CreateThread(nullptr, 0, SdlThread, nullptr, 0, nullptr);
			if (t)
				CloseHandle(t);
			else
				sdlOn = 0;
		}
	}

	DWORD CoopPads::GetState(DWORD port, XINPUT_STATE* state)
	{
		if (port >= 4 || !state)
			return ERROR_BAD_ARGUMENTS;
		Start();
		static DWORD emptySince[4]; // (GetTickCount, 0: not known as empty)
		const DWORD now = GetTickCount() | 1;
		if (!emptySince[port] || now - emptySince[port] >= 1000)
		{
			if (XInputGetState(port, state) == ERROR_SUCCESS)
			{
				emptySince[port] = 0;
				return ERROR_SUCCESS;
			}
			emptySince[port] = now;
		}
		const LONG v = sdlOn ? portPad[port] : 0;
		if (!v)
			return ERROR_DEVICE_NOT_CONNECTED;
		DWORD rc = ERROR_DEVICE_NOT_CONNECTED;
		EnterCriticalSection(&padLock);
		const SdlPad& p = pads[v - 1];
		if (p.used)
		{
			state->dwPacketNumber = p.packet;
			state->Gamepad = p.st;
			rc = ERROR_SUCCESS;
		}
		LeaveCriticalSection(&padLock);
		return rc;
	}

	bool CoopPads::Connected(DWORD port)
	{
		XINPUT_STATE s;
		return GetState(port, &s) == ERROR_SUCCESS;
	}

	DWORD CoopPads::SetState(DWORD port, XINPUT_VIBRATION* vibration)
	{
		if (port >= 4 || !vibration)
			return ERROR_BAD_ARGUMENTS;
		Start();
		const LONG v = sdlOn ? portPad[port] : 0;
		if (!v || !pads[v - 1].used)
			return XInputSetState(port, vibration);
		InterlockedExchange(&pads[v - 1].want, (vibration->wLeftMotorSpeed >> 8) << 8 | vibration->wRightMotorSpeed >> 8);
		return ERROR_SUCCESS;
	}

	void CoopPads::Install()
	{
		InitializeCriticalSection(&padLock);
		Events::OnDvarInit([]
		{
			coop_sdl_pads = Dvars::Register::Dvar_RegisterBool("coop_sdl_pads", "Gamepads that are not Xbox pads (PlayStation, Switch, "
				"8BitDo and others) through SDL 3 (next start)", true, Game::saved);
		});
		Scheduler::Loop([]
		{
			if (qaPad.on && !*reinterpret_cast<const int*>(0x13E06EC)) // (the game's window is not the active one)
				Gamepad::QaMove();
		}, Scheduler::Pipeline::MAIN);
		Command::Add("coop_qa_sdlpad", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) || params->size() < 2)
				return;
			const std::string a = params->get(1);
			EnterCriticalSection(&padLock);
			qaPad.on = a != "off";
			qaPad.buttons = a == "on" || a == "off" ? 0 : std::strtoul(a.c_str(), nullptr, 16);
			for (int i = 0; i < 6; i++)
				qaPad.axes[i] = params->size() > i + 2 ? static_cast<float>(std::atof(params->get(i + 2))) : 0.0f;
			LeaveCriticalSection(&padLock);
		});
	}
}
