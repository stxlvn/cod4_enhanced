// Split screen, built the way MW2 Enhanced built its own (one process runs both players, each drawn in his own view, both
// views reach one present); plan: local/cod4/splitscreen/PLAN.md (not in the repo).
//
// Phase A, the renderer (QA only: coop_qa_split 1 in a single-player level): CoD4's PC renderer kept the console's
// multi-view path. R_BeginClientCmdList2D gives each view its own 2D list (viewInfo[viewInfoCount].cmds, GfxViewInfo
// +0x5688, stride 0x67B0); only R_EndFrame resets the view count; R_ToggleSmpFrame keeps the frame's views and command
// list; RB_Draw3D draws the view handed off last and the 2D/post pass (drawType bit 2) runs every view. drawType bit 1 is
// the backend's BeginScene. The exe's R_IssueRenderCommands (0x5DAED0) is specialised to drawType -1 (0x5DAF36), so a stub
// there lets the frame be handed off twice: after player 1's cgame draw with type 1 (BeginScene, his 3D), and at the end
// of the frame with type 2 (the second view's 3D, then the 2D and post of both views, Present). Each view is a whole
// cgame draw (CL_CGameRendering: its own scene, entities, 2D list), as in MW2.
// The QA test draws player 1's view twice: his cgame draw in the top half, then again in the bottom half. The second draw
// runs player 1's cgame frame again (input, effects clock): phase B gives it player 2's context instead.
// Measured (spa7, bog_a, 1280x720 windowed): about 10,000 split frames in 100 s, no crash, both halves with weapon, actors,
// effects and HUD; coop_qa_split 0 brings the full screen back.
#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopSplit.hpp"
#include "CoopNet.hpp"
#include <d3d9.h>

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t CL_CGAMERENDERING = 0x4476A0;    // returns nonzero when the cgame drew
		constexpr std::uintptr_t R_ISSUE_RENDER_COMMANDS = 0x5DAED0;
		constexpr std::uintptr_t REFDEF_VIEWORG = 0x720078 + 0x18; // cg.refdef.vieworg
		constexpr std::uintptr_t CGS = 0x6FA130;                  // cgs_t: viewX, viewY, viewWidth, viewHeight, viewAspect

		Game::dvar_s* coop_qa_split = nullptr;
		int issueType = -1;      // drawType of the next R_IssueRenderCommands
		bool splitFrame = false; // this frame handed player 1's view off with type 1
		int splitFrames = 0;

		void __declspec(naked) DrawType_Stub()
		{
			// replaces MOV DWORD PTR [ECX+0x11E770], -1 (ecx = frontEndDataOut)
			__asm
			{
				push eax
				mov eax, issueType
				mov dword ptr [ecx + 0x11E770], eax
				pop eax
				push 0x5DAF40
				retn
			}
		}

		// The backend's begin-frame (drawType bit 1, 0x5FF3B0) also copies the static models the frame's scene caches
		// (RB_PatchStaticModelCache 0x5FF1A0) and the model lighting patches (0x6160A0). The second view's hand-off has no bit 1
		// (it must not BeginScene again), so its static models were never copied and its sun shadow pass read empty cache
		// entries (crash 0x634D53 under 0x6390E0). A frame without bit 1 gets the two patches here.
		int secondViewPatches = 0;
		void __cdecl SecondViewPatch()
		{
			auto* data = *reinterpret_cast<std::uint8_t**>(0x18CB534); // backEndData
			Utils::Hook::Call<void()>(0x5FF1A0)();
			const int count = *reinterpret_cast<int*>(data + 0x118228);
			void* list = data + 0xF0228;
			__asm
			{
				mov eax, count
				push list
				mov edx, 0x6160A0
				call edx
				add esp, 4
			}
			secondViewPatches++;
		}

		void __declspec(naked) BackendBegin_Stub()
		{
			// replaces TEST BYTE PTR [ESI+0x11E770],1 / MOV ECX,ESI / MOV [backEndData],ECX / JE 0x5FF88D (esi = the frame's data)
			__asm
			{
				mov ecx, esi
				mov dword ptr ds:[0x18CB534], ecx
				test byte ptr [esi + 0x11E770], 1
				jz nobegin
				push 0x5FF882
				retn
			nobegin:
				pushad
				call SecondViewPatch
				popad
				mov ecx, dword ptr ds:[0x18CB534]
				push 0x5FF88D
				retn
			}
		}

		// The 3D pass clears its target after R_SetRenderTarget (R_ClearScreen: Clear(0, NULL, ...)), and D3D9's SetRenderTarget
		// resets the viewport to the whole target, so the second view's clear erased the first view's half (MW2's exp11clip).
		// While RB_Draw3D (0x62A9E0) draws a split hand-off (drawType 1 = the top view, 2 = the bottom view), a clear without
		// rectangles clears that view's half of the target only.
		volatile int clipType = -1;
		std::uintptr_t draw3dTarget = 0x62A9E0;
		using Clear_t = HRESULT(__stdcall*)(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD);
		Clear_t origClear = nullptr;

		HRESULT __stdcall Clear_Hook(IDirect3DDevice9* device, DWORD count, const D3DRECT* rects, DWORD flags, D3DCOLOR color, float z,
			DWORD stencil)
		{
			const int type = clipType;
			if (count == 0 && !rects && (type == 1 || type == 2))
			{
				IDirect3DSurface9* target = nullptr;
				if (SUCCEEDED(device->GetRenderTarget(0, &target)) && target)
				{
					D3DSURFACE_DESC desc{};
					target->GetDesc(&desc);
					target->Release();
					const LONG half = static_cast<LONG>(desc.Height / 2);
					const D3DRECT r = { 0, type == 1 ? 0 : half, static_cast<LONG>(desc.Width), type == 1 ? half : static_cast<LONG>(desc.Height) };
					return origClear(device, 1, &r, flags, color, z, stencil);
				}
			}
			return origClear(device, count, rects, flags, color, z, stencil);
		}

		void PatchClear(IDirect3DDevice9* device)
		{
			void** vtable = *reinterpret_cast<void***>(device);
			if (vtable[43] == reinterpret_cast<void*>(Clear_Hook))
				return;
			DWORD old = 0;
			if (!VirtualProtect(&vtable[43], sizeof(void*), PAGE_READWRITE, &old))
				return;
			origClear = reinterpret_cast<Clear_t>(vtable[43]);
			vtable[43] = reinterpret_cast<void*>(Clear_Hook);
			VirtualProtect(&vtable[43], sizeof(void*), old, &old);
			Coop::Log("split: the device's Clear is clipped to a view's half in split frames");
		}

		void __declspec(naked) Draw3D_Stub()
		{
			// replaces CALL 0x62A9E0 (RB_Draw3D's view draw, eax = the view) in RB_RenderCommandFrame; all registers kept
			__asm
			{
				push ecx
				mov ecx, dword ptr ds:[0x18CB534]
				mov ecx, dword ptr [ecx + 0x11E770]
				mov clipType, ecx
				pop ecx
				call dword ptr [draw3dTarget]
				mov clipType, -1
				retn
			}
		}

		// Phase B: player 2's client context. The PC exe runs the server frame and the snapshot hand-over on the main thread
		// (CG_ProcessSnapshots 0x42BF60 calls the server's post-frame 0x5C8270: SV_BuildAndSendClientSnapshot of svs.clients[0],
		// then CG_CreateNextSnap), so his client state can be swapped in and out around his cgame draw without a lock.
		// Swapped: cgs_t, cg_s, cg_entities, clients[0] (clientActive_t, without its configstrings: one game state for both),
		// clientConnections[0]. Kept once (shared): client DObjs, effects, sounds, renderer entity links, the weapon DObjs.
		struct Range
		{
			std::uintptr_t addr;
			std::size_t size;
		};
		constexpr Range RANGES[] = {
			{ 0x6FA130, 0x458 },               // cgsArray[0]
			{ 0x6FA590, 0x2EE68 },             // cgArray[0]
			{ 0x72B6E8, 0xCC000 },             // cg_entities (0x880 x 0x180)
			{ 0x85BD98, 0x867094 - 0x85BD98 }, // clients[0] (0x9AABC) up to its configstrings
			{ 0x868692, 0x8F6854 - 0x868692 }, // clients[0] after them (usercmd ring, snapshots, skeleton memory)
			{ 0x819670, 0x42420 },             // clientConnections[0]
		};
		std::vector<std::uint8_t> context1; // player 2's state while player 1's is live (and the other way round)
		bool context1Valid = false;         // taken from player 1's after CG_Init (0x43824C) of this level
		int context = 0;                    // whose client state is live: 0 player 1, 1 player 2
		int serverFrames = 0;               // server post-frames that gave player 1's cgame a snapshot
		int p2ServerFrame = 0;              // the last of them player 2's cgame got its own snapshot for
		int p2Snapshots = 0;
		int p2Frames = 0;

		void SwapBytes(std::uint8_t* a, std::uint8_t* b, std::size_t n)
		{
			std::size_t i = 0;
			for (; i + 4 <= n; i += 4)
			{
				std::uint32_t x, y;
				std::memcpy(&x, a + i, 4);
				std::memcpy(&y, b + i, 4);
				std::memcpy(a + i, &y, 4);
				std::memcpy(b + i, &x, 4);
			}
			for (; i < n; ++i)
				std::swap(a[i], b[i]);
		}

		void SwapContext()
		{
			std::size_t off = 0;
			for (const auto& r : RANGES)
			{
				SwapBytes(reinterpret_cast<std::uint8_t*>(r.addr), context1.data() + off, r.size);
				off += r.size;
			}
			context ^= 1;
		}

		constexpr std::uintptr_t CL_CMDS = 0x868734;
		constexpr std::uintptr_t CL_CMDNUMBER = 0x869534;
		constexpr std::uintptr_t CL_CMDACK = 0x869538;
		constexpr std::size_t USERCMD = 0x38;
		int p2Cmds = 0, p2CmdsRun = 0, p2RunSkipped = 0;
		bool p2Thinking = false;

		std::uint8_t* Context1Ptr(std::uintptr_t addr) // where a swapped variable of player 2's is while player 1's is live
		{
			std::size_t off = 0;
			for (const auto& r : RANGES)
			{
				if (addr >= r.addr && addr < r.addr + r.size)
					return context1.data() + off + (addr - r.addr);
				off += r.size;
			}
			return nullptr;
		}

		void InitContext1()
		{
			std::size_t total = 0;
			for (const auto& r : RANGES)
				total += r.size;
			context1.resize(total);
			std::size_t off = 0;
			for (const auto& r : RANGES)
			{
				std::memcpy(context1.data() + off, reinterpret_cast<const void*>(r.addr), r.size);
				off += r.size;
			}
			context1Valid = true;
			// player 1's usercmds not yet run by the server are not his
			*reinterpret_cast<int*>(Context1Ptr(CL_CMDACK)) = *reinterpret_cast<int*>(Context1Ptr(CL_CMDNUMBER));
			p2ServerFrame = serverFrames; // his first snapshot comes with the next server frame (a newer message number)
			Coop::Log("split: player 2's client context taken from player 1's (%u bytes); sv.gameClients %p size 0x%x, level.clients %p",
				static_cast<unsigned>(total), *reinterpret_cast<void**>(0x14BFB24), *reinterpret_cast<int*>(0x14BFB28),
				static_cast<void*>(Coop::GameClient(0)));
		}

		bool Player2Ready()
		{
			return Coop::Players() == 2 && *reinterpret_cast<std::uint32_t*>(Coop::ServerClient(1) + 0x2448) != 0 // client_t gentity
				&& *reinterpret_cast<int*>(Coop::GameClient(1) + 0xB2D8) == 2;                                      // pers.connected
		}

		void __cdecl OnCgInit()
		{
			context1Valid = false;
		}

		void __declspec(naked) CgInit_Stub()
		{
			// replaces CALL CG_Init 0x420C00 in CL_InitCGame (stack arguments, caller cleans)
			__asm
			{
				pushad
				call OnCgInit
				popad
				push 0x420C00
				retn
			}
		}

		// CG_ProcessSnapshots' call of the server post-frame (0x42BF78). Player 1: the stock one. Player 2 (context 1 live): once per
		// server frame his own snapshot, SV_BuildAndSendClientSnapshot of svs.clients[1] (CL_PacketEvent parses it into his
		// clients[0] and clientConnections[0]) and CG_CreateNextSnap into his cg_s; message numbers follow player 1's.
		int __cdecl PostFrame()
		{
			if (context == 1)
			{
				if (p2ServerFrame == serverFrames)
					return 0;
				p2ServerFrame = serverFrames;
				std::uint8_t* c0 = Coop::ServerClient(0);
				std::uint8_t* c1 = Coop::ServerClient(1);
				*reinterpret_cast<int*>(c1 + 0xD724) = *reinterpret_cast<int*>(c0 + 0xD724) - 1; // netchan.outgoingSequence
				CoopNet::BuildSnapshotFor(1);
				const float dt = static_cast<float>(*reinterpret_cast<int*>(0x14B1110)) * 0.001f; // partial frame time, as 0x5C82EC
				Utils::Hook::Call<void(int, float, int)>(0x42B1C0)(0, dt, 1);
				p2Snapshots++;
				return 1;
			}
			const int r = Utils::Hook::Call<int()>(0x5C8270)();
			if (r)
				serverFrames++;
			return r;
		}

		// Work done once per engine frame, skipped in player 2's cgame frame: DObj animation step (CG_UpdateEntInfo 0x42F140),
		// usercmds from this PC's keyboard and mouse (CL_CreateNewCommands 0x440370; his own input is phase D), the sound
		// listener (SND_SetListener 0x5CB0B0: player 1's for now), other entities' events (CG_EntityEvent 0x418950 from
		// CG_CheckEvents: player 1's cgame plays them; his own playerstate events, 0x42593E, still run).
		void __declspec(naked) UpdateEntInfo_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				push 0x42F140
				retn
			skip:
				retn
			}
		}

		// The SP server frame waits after each snapshot hand-over (post-frame 0x5C8326: pending 0x14C30AC = 1) and runs at the
		// next chance: the post-frame's start (0x5C82B1), Com_Frame's check (0x5C8230 -> 0x5C825B) or the command buffer
		// when it meets a command with the empty handler 0x445640 (0x5314EA), which can be inside player 2's cgame frame. With
		// his context live the server would run player 1's usercmd ring as his (CL_WritePacket 0x4403F0 reads clients[0]):
		// there it stays pending (flags put back) for the next chance with player 1's context.
		int deferredFrames = 0;

		void __declspec(naked) PendingServerFrame_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je defer
				push 0x5C8170
				retn
			defer:
				mov dword ptr ds:[0x14C30AC], 1
				mov dword ptr ds:[0x14B110C], 0
				inc deferredFrames
				xor eax, eax
				retn
			}
		}

		// G_RunFrame 0x4BAB40 is time-sliced: 0x5C873C resumes it with the time left over in a client frame (G_RunFrame(1,
		// budget)), which can be inside player 2's cgame frame; it resumes later with player 1's context (QA spc7: player 2's
		// think was reached with his context live by this path only).
		int slicesSkipped = 0;

		void __declspec(naked) ServerSlice_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				push 0x4BAB40
				retn
			skip:
				inc slicesSkipped
				xor eax, eax
				retn
			}
		}

		// Phase C: player 2's usercmds are made in his own client context (his clients[0].cmds ring 0x868734, cmdNumber 0x869534,
		// cmdNumberAcknowledge 0x869538: 64 x 0x38) by his cgame frame, as CL_CreateNewCommands does for player 1 (MW2: his own
		// client frame builds them in context 1's ring). The server runs them as client 1 (RunPlayer2, from G_RunFrame after
		// player 1's CL_WritePacket), so his prediction (CG_PredictPlayerState over the ring) and the server see the same moves.
		// Input: the test bot (coop_bot) until his own device (phase D).
		// Phase D: player 2's own device, as MW2 Enhanced (pads run in their player's context; the one keyboard and mouse stay
		// player 1's). An XInput pad: with gpad_enabled player 1 has the first connected one (Gamepad::GPad_RefreshAll), player
		// 2 the next; without it player 2 takes the first. coop_split_pad picks a port by hand. No pad: the test bot.
		// QA: coop_qa_pad2 "lx ly rx ry lt rt buttons" (sticks -1..1, triggers 0..1, XInput button bits in hex) stands in for it.
		Game::dvar_s* coop_split_pad = nullptr;
		Game::dvar_s* coop_qa_pad2 = nullptr;

		struct Pad
		{
			float lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
			unsigned buttons = 0;
		};

		struct PadPlayer
		{
			bool valid = false;           // yaw/pitch taken from his playerstate
			float yaw = 0, pitch = 0;     // his view, absolute (usercmd angles are relative to ps.delta_angles)
			float delta[3] = {};
			DWORD last = 0;
			unsigned prev = 0;            // buttons of the last usercmd (edges)
			DWORD bDown = 0;              // B held since (tap: crouch, hold: prone)
			bool crouch = false, prone = false, sprint = false;
			int weapon = 0;               // his selection (Y), else the server's
			int serverSelect = 0;         // the last server weapon select seen
			int device = -2;              // logged on change: -1 bot, 0..3 pad port, 4 QA pad
		} padPlayer;

		int padPort = -2;
		DWORD padChecked = 0;

		float StickAxis(SHORT v, float dead)
		{
			float f = static_cast<float>(v) / 32767.0f;
			if (f > 1.0f) f = 1.0f;
			if (f < -1.0f) f = -1.0f;
			const float a = std::fabs(f);
			if (a < dead)
				return 0.0f;
			return (f < 0 ? -1.0f : 1.0f) * (a - dead) / (1.0f - dead);
		}

		int ReadPad2(Pad& pad)
		{
			const char* qa = coop_qa_pad2 ? coop_qa_pad2->current.string : "";
			if (qa && *qa)
			{
				std::sscanf(qa, "%f %f %f %f %f %f %x", &pad.lx, &pad.ly, &pad.rx, &pad.ry, &pad.lt, &pad.rt, &pad.buttons);
				return 4;
			}
			int port = coop_split_pad ? coop_split_pad->current.integer : -1;
			if (port < 0)
			{
				const DWORD now = GetTickCount();
				if (padPort == -2 || now - padChecked > 2000) // XInputGetCapabilities stalls on empty ports: not every frame
				{
					padChecked = now;
					padPort = -1;
					int skip = (Dvars::gpad_enabled && Dvars::gpad_enabled->current.enabled) ? 1 : 0;
					for (int i = 0; i < XUSER_MAX_COUNT; ++i)
					{
						XINPUT_CAPABILITIES caps;
						if (XInputGetCapabilities(i, XINPUT_FLAG_GAMEPAD, &caps) != ERROR_SUCCESS)
							continue;
						if (skip-- > 0)
							continue;
						padPort = i;
						break;
					}
				}
				port = padPort;
			}
			XINPUT_STATE s;
			if (port < 0 || port > 3 || XInputGetState(port, &s) != ERROR_SUCCESS)
				return -1;
			pad.lx = StickAxis(s.Gamepad.sThumbLX, 0.24f);
			pad.ly = StickAxis(s.Gamepad.sThumbLY, 0.24f);
			pad.rx = StickAxis(s.Gamepad.sThumbRX, 0.26f);
			pad.ry = StickAxis(s.Gamepad.sThumbRY, 0.26f);
			pad.lt = s.Gamepad.bLeftTrigger / 255.0f;
			pad.rt = s.Gamepad.bRightTrigger / 255.0f;
			pad.buttons = s.Gamepad.wButtons;
			return port;
		}

		short AngleToShort(float a)
		{
			return static_cast<short>(static_cast<int>(a * 65536.0f / 360.0f) & 0xFFFF);
		}

		bool HasWeapon(const Game::playerState_s* ps, int w)
		{
			return w > 0 && w < 128 && ((ps->weapons[w >> 5] >> (w & 31)) & 1);
		}

		// his usercmd from the pad (the CoD4 console layout): left stick moves, right stick looks, RT fire, LT aim, A jump,
		// B crouch (hold: prone), X use/reload, Y next weapon, LS sprint, RS melee, RB frag, LB special grenade, d-pad left
		// night vision
		void PadCommand(std::uint8_t* cmd, const Pad& pad)
		{
			auto* ps = reinterpret_cast<Game::playerState_s*>(Coop::GameClient(1));
			auto& p = padPlayer;
			const DWORD now = GetTickCount();
			const float dt = p.last ? static_cast<float>(std::min<DWORD>(now - p.last, 200)) * 0.001f : 0.0f;
			p.last = now;
			bool deltaMoved = false;
			for (int k = 0; k < 3; ++k)
				deltaMoved |= std::fabs(ps->delta_angles[k] - p.delta[k]) > 0.01f;
			if (!p.valid || deltaMoved) // a script set his angles (setPlayerAngles moves delta_angles): start from there
			{
				p.yaw = ps->viewangles[1];
				p.pitch = ps->viewangles[0];
				std::memcpy(p.delta, ps->delta_angles, sizeof(p.delta));
				p.valid = true;
			}
			const float aim = pad.lt > 0.3f ? 0.45f : 1.0f;
			p.yaw -= pad.rx * std::fabs(pad.rx) * 200.0f * aim * dt;
			p.pitch -= pad.ry * std::fabs(pad.ry) * 140.0f * aim * dt;
			p.pitch = std::max(-85.0f, std::min(85.0f, p.pitch));
			p.yaw = std::fmod(p.yaw, 360.0f);

			const unsigned b = pad.buttons, pressed = b & ~p.prev;
			p.prev = b;
			int buttons = 0;
			if (pad.rt > 0.3f) buttons |= 0x1;        // attack
			if (pad.lt > 0.3f) buttons |= 0x800;      // ADS
			if (b & XINPUT_GAMEPAD_A)
			{
				buttons |= 0x400;                        // jump / stand up
				p.crouch = p.prone = false;
			}
			if (pressed & XINPUT_GAMEPAD_B)
				p.bDown = now;
			if ((b & XINPUT_GAMEPAD_B) && p.bDown && now - p.bDown >= 400)
			{
				p.prone = true;
				p.crouch = false;
				p.bDown = 0;
			}
			if (!(b & XINPUT_GAMEPAD_B) && p.bDown) // a tap
			{
				p.crouch = p.prone ? true : !p.crouch;
				p.prone = false;
				p.bDown = 0;
			}
			if (p.crouch) buttons |= 0x200;
			if (p.prone) buttons |= 0x100;
			if (b & XINPUT_GAMEPAD_X) buttons |= 0x20;               // use / reload
			if (pressed & XINPUT_GAMEPAD_LEFT_THUMB) p.sprint = true;
			if (pad.ly < 0.5f) p.sprint = false;
			if (p.sprint) buttons |= 0x2;
			if (b & XINPUT_GAMEPAD_RIGHT_THUMB) buttons |= 0x4;       // melee
			if (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) buttons |= 0x4000; // frag
			if (b & XINPUT_GAMEPAD_LEFT_SHOULDER) buttons |= 0x8000;  // special grenade
			if (b & XINPUT_GAMEPAD_DPAD_LEFT) buttons |= 0x40000;     // night vision

			// the weapon: a new server select (switchToWeapon) wins, Y steps to his next primary weapon
			const int select = Coop::BotWeaponSelect();
			if (select > 0 && select != p.serverSelect)
				p.weapon = select;
			p.serverSelect = select;
			if (!HasWeapon(ps, p.weapon))
				p.weapon = static_cast<int>(ps->weapon);
			if (pressed & XINPUT_GAMEPAD_Y)
			{
				for (int k = 1; k < 128; ++k)
				{
					const int w = (p.weapon + k) % 128;
					const auto* def = w ? Game::bg_weaponDefs[w] : nullptr;
					if (HasWeapon(ps, w) && def && def->inventoryType == Game::WEAPINVENTORY_PRIMARY)
					{
						p.weapon = w;
						break;
					}
				}
			}

			*reinterpret_cast<int*>(cmd + 0x4) = buttons;
			reinterpret_cast<int*>(cmd + 0x8)[0] = AngleToShort(p.pitch - ps->delta_angles[0]);
			reinterpret_cast<int*>(cmd + 0x8)[1] = AngleToShort(p.yaw - ps->delta_angles[1]);
			reinterpret_cast<int*>(cmd + 0x8)[2] = AngleToShort(0.0f - ps->delta_angles[2]);
			cmd[0x14] = static_cast<std::uint8_t>(p.weapon);
			cmd[0x15] = static_cast<std::uint8_t>(ps->offHandIndex);
			cmd[0x16] = static_cast<std::uint8_t>(static_cast<std::int8_t>(pad.ly * 127.0f));
			cmd[0x17] = static_cast<std::uint8_t>(static_cast<std::int8_t>(pad.lx * 127.0f));
		}

		void __cdecl Player2NewCommand()
		{
			std::uint8_t cmd[USERCMD] = {};
			*reinterpret_cast<int*>(cmd) = *reinterpret_cast<int*>(0x867090); // serverTime: his clients[0].serverTime (player 1's)
			Pad pad;
			const int device = ReadPad2(pad);
			if (device != padPlayer.device)
			{
				Coop::Log("split: player 2's input: %s", device < 0 ? "the test bot (no pad)" : device == 4 ? "the QA pad (coop_qa_pad2)" :
					Utils::String::VA("XInput pad %d", device));
				padPlayer.device = device;
				padPlayer.valid = false;
			}
			if (device >= 0)
				PadCommand(cmd, pad);
			else
				Coop::BotCmd(cmd);
			int& number = *reinterpret_cast<int*>(CL_CMDNUMBER);
			++number;
			std::memcpy(reinterpret_cast<std::uint8_t*>(CL_CMDS) + (number & 63) * USERCMD, cmd, USERCMD);
			p2Cmds++;
		}

		void __declspec(naked) CreateNewCommands_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je p2
				push 0x440370
				retn
			p2:
				pushad
				call Player2NewCommand
				popad
				retn
			}
		}

		void __declspec(naked) SetListener_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				push 0x5CB0B0
				retn
			skip:
				retn
			}
		}

		void __declspec(naked) EntityEvent_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				push 0x418950
				retn
			skip:
				retn
			}
		}

		// R_WaitFrontendWorkerCmds (as R_IssueRenderCommands 0x5DAF60: R_ProcessWorkerCmdsWithTimeout(0x60BCC0, 1)): the
		// workers still skin player 2's models from his poses and skeletons, which leave with his context.
		void WaitFrontendWorkers()
		{
			__asm
			{
				push esi
				mov esi, 0x60BCC0
				push 1
				mov eax, 0x60BA30
				call eax
				add esp, 4
				pop esi
			}
		}

		void IssueRenderCommands(int type)
		{
			issueType = type;
			Utils::Hook::Call<void()>(R_ISSUE_RENDER_COMMANDS)();
			issueType = -1;
		}

		int __cdecl CGameRendering()
		{
			const bool test = coop_qa_split && coop_qa_split->current.enabled;
			if (!test)
				return Utils::Hook::Call<int()>(CL_CGAMERENDERING)();

			auto* cgs = reinterpret_cast<int*>(CGS);
			auto* aspect = reinterpret_cast<float*>(CGS + 0x10);
			const int fullHeight = cgs[3];
			const float fullAspect = *aspect;
			const int half = fullHeight / 2;
			cgs[3] = half;
			*aspect = fullAspect * 2.0f;
			if (auto* device = Game::GetDevice())
				PatchClear(device);
			const int drew = Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
			if (drew)
			{
				IssueRenderCommands(1); // BeginScene and player 1's 3D
				// wait until the render thread has drawn it: the second scene's front end rewrites per-frame culling and cache
				// state player 1's 3D still reads (MW2's exp11rtwait); R_SyncRenderThread 0x5DAD30 takes the device back
				Utils::Hook::Call<void()>(0x5DAD30)();
				// the hand-off unlocked the skinned vertex cache (R_UnlockSkinnedCache) and only R_BeginFrame locks it again:
				// without it the second view skins no model (no weapon, no actors). R_LockSkinnedCache 0x5DC750 when
				// gfxBuf.skinCache (0x1D35F55) is on, as R_BeginFrame does.
				if (*reinterpret_cast<volatile bool*>(0x1D35F55))
					Utils::Hook::Call<void()>(0x5DC750)();
				// the second view builds its scene again (R_ClearScene, entities, R_RenderScene): the first scene's entities point
				// into the frame data handed off with it. The QA test runs player 1's cgame draw once more in the bottom half.
				if (Player2Ready())
				{
					// player 2's own cgame frame in the bottom half (phase B)
					if (!context1Valid)
						InitContext1();
					const int viewX = cgs[0], viewWidth = cgs[2];
					const int serverTime = *reinterpret_cast<int*>(0x867090); // clients[0].serverTime (CL_SetCGameTime 0x4384D0)
					SwapContext();
					// his clients[0].serverTime is set by nobody else: CL_CGameRendering hands it to CG_DrawActiveFrame as cg.time
					// (else his cgame time stays where his context was taken and his view stands still; MW2's p2time)
					*reinterpret_cast<int*>(0x867090) = serverTime;
					cgs[0] = viewX;
					cgs[1] = half;
					cgs[2] = viewWidth;
					cgs[3] = fullHeight - half;
					*aspect = fullAspect * 2.0f;
					Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
					WaitFrontendWorkers();
					float view[3];
					std::memcpy(view, reinterpret_cast<const void*>(REFDEF_VIEWORG), sizeof(view));
					SwapContext();
					if (padPlayer.device >= 0 && p2Frames % 120 == 0)
					{
						const auto* ps2 = reinterpret_cast<const Game::playerState_s*>(Coop::GameClient(1));
						Coop::Log("split: QA frame %d: player 2 at %.0f %.0f %.0f looks %.0f %.0f, weapon %u, pm_flags 0x%x, pad buttons 0x%x",
							p2Frames, ps2->origin[0], ps2->origin[1], ps2->origin[2], ps2->viewangles[0], ps2->viewangles[1], ps2->weapon,
							ps2->pm_flags, padPlayer.prev);
					}
					if (p2Frames++ % 600 == 0)
					{
						const float* server = reinterpret_cast<const float*>(Coop::GameClient(1) + 0x1C); // his ps.origin on the server
						Coop::Log("split: QA frame %d: player 2's view from %.0f %.0f %.0f (he is at %.0f %.0f %.0f), his snapshots %d of "
							"%d server frames, his usercmds made %d, run %d (think calls skipped %d, server frames deferred %d, slices %d)",
							p2Frames, view[0], view[1], view[2], server[0], server[1], server[2], p2Snapshots, serverFrames, p2Cmds,
							p2CmdsRun, p2RunSkipped, deferredFrames, slicesSkipped);
					}
				}
				else
				{
					cgs[1] = half;
					cgs[3] = fullHeight - half;
					Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
					cgs[1] = 0;
				}
				splitFrame = true;
				if (splitFrames++ % 600 == 0)
					Coop::Log("split: QA frame %d: two views (top %d px, bottom %d px), second view patches %d", splitFrames, half,
						fullHeight - half, secondViewPatches);
			}
			cgs[3] = fullHeight;
			*aspect = fullAspect;
			return drew;
		}

		void __cdecl FrameIssue()
		{
			if (splitFrame)
			{
				splitFrame = false;
				IssueRenderCommands(2); // the second view's 3D, the 2D and post of both views, Present
				return;
			}
			IssueRenderCommands(-1);
		}
	}

	bool CoopSplit::RunPlayer2()
	{
		if (!coop_qa_split || !coop_qa_split->current.enabled || !context1Valid || !Player2Ready())
			return false;
		if (context != 0 || p2Thinking) // his ring is in the buffer only while player 1's context is live; no nested think
		{
			p2RunSkipped++;
			if (p2RunSkipped <= 3)
			{
				Coop::Log("split: QA: player 2's think skipped (context %d, nested %d)", context, p2Thinking ? 1 : 0);
			}
			return true;
		}
		// as CL_WritePacket for player 1: at most 32 new usercmds, each through the client's think (Coop::Think: revive use);
		// acknowledged before they run
		const int number = *reinterpret_cast<int*>(Context1Ptr(CL_CMDNUMBER));
		int& ack = *reinterpret_cast<int*>(Context1Ptr(CL_CMDACK));
		int n = number - ack;
		if (n > 32)
			n = 32;
		ack = number;
		std::uint8_t cmds[32][USERCMD];
		for (int k = 0; k < n; ++k)
			std::memcpy(cmds[k], Context1Ptr(CL_CMDS) + ((number - n + 1 + k) & 63) * USERCMD, USERCMD);
		p2Thinking = true;
		for (int k = 0; k < n; ++k)
		{
			Coop::Think(1, cmds[k]);
			p2CmdsRun++;
		}
		p2Thinking = false;
		Coop::LogBot();
		return true;
	}

	int CoopSplit::Context()
	{
		return context;
	}

	void CoopSplit::Install()
	{
		Scheduler::Once([]
		{
			coop_qa_split = Dvars::Register::Dvar_RegisterBool("coop_qa_split", "QA: split screen test (player 1 in the top half; "
				"player 2's own view in the bottom half when he is in the level, else player 1's again)", false, Game::none);
			coop_split_pad = Dvars::Register::Dvar_RegisterInt("coop_split_pad", "Split screen: player 2's XInput pad port (-1: the "
				"first pad player 1 does not use)", -1, -1, 3, Game::saved);
			coop_qa_pad2 = Dvars::Register::Dvar_RegisterString("coop_qa_pad2", "QA: player 2's pad state on a split screen (\"lx ly "
				"rx ry lt rt buttons\", buttons in hex XInput bits; empty: the real pad)", "", Game::none);
		}, Scheduler::Pipeline::MAIN);
		Utils::Hook(0x5DAF36, DrawType_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x5FF871, BackendBegin_Stub, HOOK_JUMP).install()->quick(); // RB_RenderCommandFrame (render thread)
		Utils::Hook(0x5FF8A8, Draw3D_Stub, HOOK_CALL).install()->quick();       // its RB_Draw3D
		Utils::Hook(0x447852, CGameRendering, HOOK_CALL).install()->quick();  // SCR_UpdateFrame
		Utils::Hook(0x4478A2, FrameIssue, HOOK_CALL).install()->quick();       // SCR_UpdateFrame's R_IssueRenderCommands
		Utils::Hook(0x43824C, CgInit_Stub, HOOK_CALL).install()->quick();             // CL_InitCGame's CG_Init
		Utils::Hook(0x42BF78, PostFrame, HOOK_CALL).install()->quick();               // CG_ProcessSnapshots' server post-frame
		Utils::Hook(0x42F7E8, UpdateEntInfo_Stub, HOOK_CALL).install()->quick();      // CG_DrawActiveFrame
		Utils::Hook(0x5314EA, PendingServerFrame_Stub, HOOK_CALL).install()->quick(); // command buffer: pending server frame
		Utils::Hook(0x5C825B, PendingServerFrame_Stub, HOOK_CALL).install()->quick(); // Com_Frame's check
		Utils::Hook(0x5C847B, PendingServerFrame_Stub, HOOK_CALL).install()->quick(); // the server's frame driver
		Utils::Hook(0x5C873C, ServerSlice_Stub, HOOK_CALL).install()->quick();         // the server's spare-time slice
		Utils::Hook(0x42F89A, CreateNewCommands_Stub, HOOK_CALL).install()->quick();  // CG_DrawActiveFrame
		Utils::Hook(0x42F93E, SetListener_Stub, HOOK_CALL).install()->quick();        // CG_DrawActiveFrame
		Utils::Hook(0x41A33D, EntityEvent_Stub, HOOK_CALL).install()->quick();        // CG_CheckEvents
		Utils::Hook(0x41A3FF, EntityEvent_Stub, HOOK_CALL).install()->quick();        // CG_CheckEvents
	}
}
