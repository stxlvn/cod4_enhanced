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
#include "CoopDisplay.hpp"
#include "CoopInput.hpp"
#include "CoopFlash.hpp"
#include "CoopNet.hpp"
#include "CoopPads.hpp"
#include "CoopPing.hpp"
#include <d3d9.h>
#include <string_view>

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t CL_CGAMERENDERING = 0x4476A0;    // returns nonzero when the cgame drew
		constexpr std::uintptr_t R_ISSUE_RENDER_COMMANDS = 0x5DAED0;
		constexpr std::uintptr_t REFDEF_VIEWORG = 0x720078 + 0x18; // cg.refdef.vieworg
		constexpr std::uintptr_t CGS = 0x6FA130;                  // cgs_t: viewX, viewY, viewWidth, viewHeight, viewAspect

		Game::dvar_s* coop_qa_split = nullptr;
		Game::dvar_s* coop_split = nullptr; // the split screen lobby's mode (phase F): two players on this PC, player 2 on his pad

		bool SplitOn()
		{
			return (coop_qa_split && coop_qa_split->current.enabled) || (coop_split && coop_split->current.enabled);
		}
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

		// Where each player's view lies in a picture of w x h pixels (x, y, width, height). The top and the bottom half, or, with
		// coop_split_boxes, the console's two boxes (MW2 Enhanced's viewlayout, exp11_pixels: the Xbox 360's cg_coopSplitscreenView1X
		// 0.2, ViewWidth 0.8, ViewHeight 0.49): one top left, one bottom right, black between and around them.
		Game::dvar_s* coop_split_boxes = nullptr;
		volatile bool boxes = false; // this frame's, taken over by CGameRendering

		void ViewRect(int view, int w, int h, int (&r)[4])
		{
			if (!boxes)
			{
				r[0] = 0;
				r[1] = view ? h / 2 : 0;
				r[2] = w;
				r[3] = view ? h - h / 2 : h / 2;
				return;
			}
			const auto part = [](float f, int size) { return static_cast<int>(f * static_cast<float>(size) + 0.5f); };
			r[0] = view ? part(0.2f, w) : 0;
			r[1] = view ? part(0.51f, h) : 0;
			r[2] = (std::min)(part(0.8f, w), w - r[0]);
			r[3] = (std::min)(part(0.49f, h), h - r[1]);
		}

		// The 3D pass clears its target after R_SetRenderTarget (R_ClearScreen: Clear(0, NULL, ...)), and D3D9's SetRenderTarget
		// resets the viewport to the whole target, so the second view's clear erased the first view's half (MW2's exp11clip).
		// While RB_Draw3D (0x62A9E0) draws a split hand-off (drawType 1 = the top view, 2 = the bottom view), a clear without
		// rectangles clears that view's half of the target only.
		volatile int clipType = -1;
		volatile int clearViewportFixed = 0; // QA: split clears that needed the half's viewport
		volatile int clearsWhole = 0;        // QA: split clears of a target that is not the picture (a shadow map)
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
					// The shadow maps are drawn in here too (the sun's two partitions one under the other in a 1024 x 2048 target, each
					// spot light's, the shadow cookies): clipped to a "half" of those, each view's clear left the near or the far
					// partition as the other view had drawn it, and a half's shadows turned with the other player's look (0.1.0-beta).
					// Only a target of the picture's size has halves.
					const auto* vid = reinterpret_cast<const UINT*>(0x85BC9C); // cls.vidConfig: scene width, height, display width, height
					if ((desc.Width != vid[0] || desc.Height != vid[1]) && (desc.Width != vid[2] || desc.Height != vid[3]))
					{
						clearsWhole++;
						return origClear(device, count, rects, flags, color, z, stencil);
					}
					int view[4];
					ViewRect(type - 1, static_cast<int>(desc.Width), static_cast<int>(desc.Height), view);
					const D3DRECT r = { view[0], view[1], view[0] + view[2], view[1] + view[3] };
					// D3D9 clips a clear's rectangles to the current viewport, and the engine's R_SetRenderTarget skips SetRenderTarget
					// (which would reset the viewport) when the target is already bound: the bottom view's clear then ran inside the
					// top view's viewport and cleared nothing, so the half kept the last frame's colour and depth, the 3D failed the
					// stale depth where the view moved, and the film was applied to the same pixels again each frame (player 2's half
					// turned black and white in bog_b and the killhouse). The clear gets the half's viewport, then the old one back.
					D3DVIEWPORT9 old{};
					const bool haveOld = SUCCEEDED(device->GetViewport(&old));
					if (type == 1 && boxes) // the first view's: what lies outside the boxes black (the glow's blur reads it)
					{
						const D3DVIEWPORT9 whole = { 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
						device->SetViewport(&whole);
						origClear(device, 0, nullptr, flags, 0, z, stencil);
						if (haveOld)
							device->SetViewport(&old);
					}
					if (haveOld && (static_cast<LONG>(old.X) <= r.x1 && static_cast<LONG>(old.Y) <= r.y1
						&& static_cast<LONG>(old.X + old.Width) >= r.x2 && static_cast<LONG>(old.Y + old.Height) >= r.y2))
						return origClear(device, 1, &r, flags, color, z, stencil);
					const D3DVIEWPORT9 vp = { static_cast<DWORD>(r.x1), static_cast<DWORD>(r.y1), static_cast<DWORD>(r.x2 - r.x1),
						static_cast<DWORD>(r.y2 - r.y1), 0.0f, 1.0f };
					device->SetViewport(&vp);
					const HRESULT hr = origClear(device, 1, &r, flags, color, z, stencil);
					if (haveOld)
						device->SetViewport(&old);
					clearViewportFixed++;
					return hr;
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

		// The sun's flare, blind and glare state (sunFlareArray 0x1D9E258, four of 0x28 bytes by the view's local client) and its
		// two occlusion queries, taken in turn by the parity of the back end's frame count, which one split frame raises once: with
		// local client 0 in both hand-offs each half read the other's query and faded its sun by the other's view. The bottom view
		// uses the array's second entry (IW4 keeps its state per player too, and its queries fall to the players by themselves: it
		// raises its count per view; MW2 Enhanced, sunrt). The engine makes queries for entry 0 only (gfxCfg.maxClientViews); the
		// ones made here it releases with its own (RB_FreeSunSpriteQueries 0x61B920 goes through all four entries).
		std::uint8_t* const SUN_SECOND = reinterpret_cast<std::uint8_t*>(0x1D9E258 + 0x28);
		void __cdecl SecondSunQueries()
		{
			auto* const device = *reinterpret_cast<IDirect3DDevice9**>(0x1623F88);
			auto** const first = reinterpret_cast<IDirect3DQuery9**>(SUN_SECOND - 0x28 + 0x1C);
			auto** const query = reinterpret_cast<IDirect3DQuery9**>(SUN_SECOND + 0x1C);
			for (int i = 0; device && i < 2; ++i)
			{
				if (query[i] || !first[i])
					continue;
				if (FAILED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &query[i])))
					query[i] = nullptr; // (the engine draws the sun without a query then)
				SUN_SECOND[0x19 + i] = 0; // not issued yet
			}
		}

		void __declspec(naked) DrawSun_Stub()
		{
			// replaces CALL 0x61B7F0 (RB_DrawSun, eax = the local client)
			__asm
			{
				cmp clipType, 2
				jne go
				pushad
				call SecondSunQueries
				popad
				mov eax, 1
			go:
				mov edx, 0x61B7F0
				jmp edx
			}
		}

		void __declspec(naked) SunPostEffects_Stub()
		{
			// replaces CALL 0x61B840 (RB_DrawSunPostEffects, eax = the local client, esi = the view) in the pass after the 3D
			// (0x62A5D0), which runs once a frame, in the bottom view's hand-off, over both views (their array +0x11E6C8)
			__asm
			{
				mov edx, dword ptr ds:[0x18CB534]
				cmp dword ptr [edx + 0x11E770], 2
				jne go
				cmp dword ptr [edx + 0x11E6C4], 2
				jb second
				cmp esi, dword ptr [edx + 0x11E6C8]
				je go
			second:
				mov eax, 1
			go:
				mov edx, 0x61B840
				jmp edx
			}
		}

		// Phase B: player 2's client context. The PC exe runs the server frame and the snapshot hand-over on the main thread
		// (CG_ProcessSnapshots 0x42BF60 calls the server's post-frame 0x5C8270: SV_BuildAndSendClientSnapshot of svs.clients[0],
		// then CG_CreateNextSnap), so his client state can be swapped in and out around his cgame draw without a lock.
		// Swapped: cgs_t, cg_s, cg_entities, clients[0] (clientActive_t, without its configstrings: one game state for both),
		// clientConnections[0]; the first-person weapons apart (SwapWeapons). Kept once (shared): the other client DObjs, effects,
		// sounds, renderer entity links.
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
			{ 0x6E1788, 0xE34 },               // aaGlobArray[0]: the aim assist's targets on each view's screen (CG_DrawActiveFrame
			                                   // 0x42F610 fills them, AimAssist_UpdateScreenTargets 0x4022E0)
			{ 0x6E4338, 4 },                   // s_cameraShakeSet[0].phase: rolled anew by each draw without a shake (CG_ShakeCamera
			                                   // 0x40A4A0): with one for both, a shake only one player felt jumped every frame
			{ 0x1628FE0, 0x48 },               // s_shadowHistory[0]: the spot lights a view picked for shadows (R_ChooseShadowedLights
			                                   // 0x5DD8C0 skips the second view of the same time)
		};
		std::vector<std::uint8_t> context1; // player 2's state while player 1's is live (and the other way round)
		// player 2's server commands (see DeliverPlayer2Commands)
		struct ServerCommands
		{
			int rover;
			int sequence;
			int sent;
			char buf[0x2000];
			int commands[256];
		};
		ServerCommands p2Ring{};
		std::vector<std::string> p2Commands;
		int p2CommandsTaken = 0, p2CommandsDelivered = 0, p2CommandsDropped = 0;
		bool context1Valid = false;         // taken from player 1's after CG_Init (0x43824C) of this level
		int context = 0;                    // whose client state is live: 0 player 1, 1 player 2
		bool splitDrawing = false;
		long long splitMicros = 0;          // when this client frame's drawing began (QueryPerformanceCounter)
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

		// The first-person weapons: cg_weaponsArray[0] (128 x weaponInfo_s: each weapon's view model, its animation tree and the
		// animation it last started, iPrevAnim) and their client DObj handles (0x880 + weapon). With one set for both, each player's
		// draw started his own animation in the same tree: one player sprinting put both into the sprint pose, and neither blended
		// (a restarted animation every draw). Player 2 has a set of his own (MW2 Enhanced sets his view model up as a local client of
		// his own): empty at first, so the game builds his models, and swapped with his context but never copied from player 1's.
		constexpr std::uintptr_t WEAPONS = 0x6F7C88;          // cg_weaponsArray[0]
		constexpr std::size_t WEAPON_INFO = 0x48;             // sizeof(weaponInfo_s)
		constexpr int MAX_WEAPONS = 128;
		constexpr std::uintptr_t WEAPON_HANDLES = 0xFC3D30;   // clientObjMap[0x880] (int16 a handle)
		std::uint8_t otherWeapons[MAX_WEAPONS * WEAPON_INFO]{};
		std::uint8_t otherHandles[MAX_WEAPONS * 2]{};
		struct AnimTree // XAnimTree_s as the exe has it (8 bytes)
		{
			void* anims;
			std::uint16_t children;
			std::uint16_t pad;
		};
		AnimTree p2Trees[MAX_WEAPONS]{};
		int p2WeaponsMade = 0; // QA

		void SwapWeapons()
		{
			SwapBytes(reinterpret_cast<std::uint8_t*>(WEAPONS), otherWeapons, sizeof(otherWeapons));
			SwapBytes(reinterpret_cast<std::uint8_t*>(WEAPON_HANDLES), otherHandles, sizeof(otherHandles));
		}

		// CG_CreateWeaponViewModelXAnim (0x430EA0: XAnimCreateAnims and a tree, both from the level's hunk). Player 2's tree is of
		// the same animations as player 1's, and not from the hunk: the level is running when his is made.
		void* __cdecl CreateWeaponTree(const void* weapDef)
		{
			if (context == 1)
			{
				for (int i = 1; i < MAX_WEAPONS; i++)
				{
					if (reinterpret_cast<const void**>(0x14227A8)[i] != weapDef) // bg_weaponDefs
						continue;
					const auto* tree = *reinterpret_cast<AnimTree**>(otherWeapons + i * WEAPON_INFO + 0x30);
					if (!tree)
						break;
					p2WeaponsMade++;
					p2Trees[i] = { tree->anims, 0, 0 };
					return &p2Trees[i];
				}
			}
			return Utils::Hook::Call<void*(const void*)>(0x430EA0)(weapDef);
		}

		// CG_FreeWeapons (0x4211D0: frees the view models, clears their trees, empties the table): the other player's too
		void __cdecl FreeWeapons()
		{
			SwapWeapons();
			Utils::Hook::Call<void()>(0x4211D0)();
			SwapWeapons();
			Utils::Hook::Call<void()>(0x4211D0)();
		}

		// The weapons player 1 has view models of (CG_Init registers the level's, later ones as they are first drawn): player 2's,
		// before his cgame frame looks at them (CG_SetNextSnap changes a view model's model without registering its weapon). A weapon
		// gets its view model with the hands (his snapshot's viewmodelIndex, CG_UpdateHandViewmodels): until his first snapshot has
		// them, player 1's, or the weapon's draw reads a null model (0x430A28).
		void RegisterPlayer2Weapons()
		{
			void* hands = nullptr;
			for (int i = 1; i < MAX_WEAPONS; i++)
			{
				const auto* p1 = reinterpret_cast<void* const*>(otherWeapons + i * WEAPON_INFO); // viewModelDObj, handModel
				const auto* p2 = reinterpret_cast<void* const*>(WEAPONS + i * WEAPON_INFO);
				if (p1[0x34 / 4] && !p2[0x34 / 4]) // weaponInfo_s::registered
					Utils::Hook::Call<void(int)>(0x430FF0)(i); // CG_RegisterWeapon
				if (p1[0] && !p2[0])
					hands = p1[1];
			}
			if (hands)
				Utils::Hook::Call<void(void*)>(0x431700)(hands); // CG_UpdateHandViewmodels
		}

		// An effect's pieces are born only where the last camera that drew effects sees them (fx_cull_elem_spawn: FX_CullElemForSpawn
		// 0x471510 with FxSystem::cameraPrev 0xC21630), and the effects are stepped in player 1's frame: the last camera is player
		// 2's, so player 1 lost the dust, sparks and smoke of everything player 2 did not see. A piece is left out only when
		// neither view has it.
		constexpr std::uintptr_t FX_CAMERA_PREV = 0xC21630;
		std::uint8_t fxCameras[2][0xB0]{};
		const std::uint8_t* otherFxCamera = nullptr; // the live player's camera of his last draw

		void __declspec(naked) CullElem_Stub()
		{
			// replaces CALL 0x471510 at 0x472E1B (the origin in EAX, the element in ECX, the camera on the stack; caller cleans)
			__asm
			{
				push ebx
				push esi
				mov ebx, eax
				mov esi, ecx
				push dword ptr [esp + 12]
				mov edx, 0x471510
				call edx
				add esp, 4
				test al, al
				jz done
				mov edx, dword ptr [otherFxCamera]
				test edx, edx
				jz done
				push edx
				mov eax, ebx
				mov ecx, esi
				mov edx, 0x471510
				call edx
				add esp, 4
			done:
				pop esi
				pop ebx
				retn
			}
		}

		void SwapContext()
		{
			std::size_t off = 0;
			for (const auto& r : RANGES)
			{
				SwapBytes(reinterpret_cast<std::uint8_t*>(r.addr), context1.data() + off, r.size);
				off += r.size;
			}
			SwapWeapons();
			std::memcpy(fxCameras[context], reinterpret_cast<const void*>(FX_CAMERA_PREV), sizeof(fxCameras[0]));
			context ^= 1;
			otherFxCamera = *reinterpret_cast<const int*>(fxCameras[context] + 0xC) ? fxCameras[context] : nullptr;
			if (context == 1)
				RegisterPlayer2Weapons();
		}

		constexpr std::uintptr_t CL_CMDS = 0x868734;
		constexpr std::uintptr_t CL_CMDNUMBER = 0x869534;
		constexpr std::uintptr_t CL_CMDACK = 0x869538;
		constexpr std::uintptr_t CL_SNAP_TIME = 0x8E9564; // clients[0].snap.serverTime (CL_GetSnapshot 0x437210)
		constexpr std::size_t USERCMD = 0x38;
		constexpr std::uintptr_t WEAPON_SELECT = 0x7241FC;    // cg_s::weaponSelect
		constexpr std::uintptr_t EQUIPPED_OFFHAND = 0x72420C; // cg_s::equippedOffHand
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
			for (int i = 0; i < MAX_WEAPONS; i++)
				*reinterpret_cast<int*>(otherWeapons + i * WEAPON_INFO + 0x28) = -1; // iPrevAnim: his weapons' animations start anew
			{
				// his selected weapon and grenade, not player 1's
				const auto* ps = reinterpret_cast<const Game::playerState_s*>(Coop::GameClient(1));
				if (ps->weapon)
					*reinterpret_cast<int*>(Context1Ptr(WEAPON_SELECT)) = static_cast<int>(ps->weapon);
				if (ps->offHandIndex)
					*reinterpret_cast<int*>(Context1Ptr(EQUIPPED_OFFHAND)) = static_cast<int>(ps->offHandIndex);
			}
			// A ragdoll's handle counts as a reference, and an object of the physics has one owner: the copies would be let go twice
			// (CG_ShutdownEntity 0x42ACF0: cent +8 ragdollHandle, +0xC physObjId). His cgame takes its own when it next draws them.
			for (int i = 0; i < 0x880; i++)
			{
				std::uint8_t* cent = reinterpret_cast<std::uint8_t*>(Context1Ptr(0x72B6E8)) + i * 0x180;
				*reinterpret_cast<int*>(cent + 8) = 0;
				if (*reinterpret_cast<int*>(cent + 0xC) != -1)
					*reinterpret_cast<int*>(cent + 0xC) = 0;
			}
			p2Commands.clear(); // his context has player 1's commands up to now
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
			otherFxCamera = nullptr;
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

		// A level restart without a map load (SV_MapRestart 0x5C4B20: the reload after a death or a failed mission, loadgame_continue;
		// a checkpoint or save loaded in the level) resets the live client state only, player 1's (CL_Restart 0x4373C0, called at
		// 0x5C4BE3: CG_MapInit(1), then SV_InitSnapshot / CL_FirstSnapshot number the snapshots from the start again). Player 2's
		// context kept the old level's cg_s, and his first frame after it stopped the game: "CG_ProcessSnapshots: n <
		// cgameGlob->latestSnapshotNum" (run dlr2, a failure in split: Com_Error in context 1). His context is taken again from
		// player 1's fresh one before his next frame, as after CG_Init.
		int restarts = 0; // QA

		void __cdecl ClRestart()
		{
			Utils::Hook::Call<void()>(0x4373C0)();
			if (context1Valid)
				Coop::Log("split: level restart (SV_MapRestart) with context %d live: player 2's client context is taken again", context);
			context1Valid = false;
			restarts++;
		}

		// Player 2's server commands. SP hands the server's reliable commands of client 0 to the local client each server frame
		// (SV_SendClientMessages, inlined at 0x5C82CB: CL_ParseCommandString 0x447360, ESI = svs.clients[0].reliableCommands, runs
		// the client's pending commands and takes the new ones), and CoopNet drops the targeted ones of client 1 (on two PCs his
		// own PC sends them). Player 2's cgame got none: his vision sets (configstrings: "cs" -> CG_ConfigStringModified into his
		// cg_s), the objectives on his compass ("cs" too), script blur and fades (scr_blur, clear_blur, scr_fade) and his weapon
		// selects (sw, offhand) stayed as they were when his context was taken. Copies of those (CoopSplit::ServerCommand) go into
		// a ring of his own that his own CL_ParseCommandString takes before his snapshot is built, so the snapshot carries the new
		// command number to his cgame as player 1's does. Everything else (music, level sounds, objective texts, center prints,
		// menus, client dvars, time scale, fog) runs once, in player 1's cgame (MW2 runs an allow-list in context 1 too).
		void DeliverPlayer2Commands()
		{
			if (p2Commands.empty())
				return;
			const int sequence = *reinterpret_cast<int*>(0x859688); // his clientConnections[0].serverCommands.header.sequence
			p2Ring.rover = 0;
			p2Ring.sequence = sequence;
			p2Ring.sent = sequence;
			std::size_t used = 0;
			for (; used < p2Commands.size() && p2Ring.sequence - sequence < 128; ++used)
			{
				const std::string& text = p2Commands[used];
				const int len = static_cast<int>(text.size());
				if (len + 1 > static_cast<int>(sizeof(p2Ring.buf)))
				{
					p2CommandsDropped++;
					continue;
				}
				if (p2Ring.rover + len + 1 > static_cast<int>(sizeof(p2Ring.buf)))
					break; // the rest next server frame
				p2Ring.sequence++;
				p2Ring.commands[p2Ring.sequence & 0xFF] = p2Ring.rover;
				for (const char c : text)
					p2Ring.buf[p2Ring.rover++] = c == '%' ? '.' : c; // as SV_AddReliableCommand
				p2Ring.buf[p2Ring.rover++] = 0;
			}
			p2Commands.erase(p2Commands.begin(), p2Commands.begin() + used);
			if (p2Ring.sequence == sequence)
				return;
			p2CommandsDelivered += p2Ring.sequence - sequence;
			void* ring = &p2Ring;
			__asm
			{
				pushad
				mov esi, ring
				mov eax, 0x447360
				call eax
				popad
			}
		}

		// QA: how smooth each view is (coop_qa_jitlog 1: cod4coop/jitlog.csv, test copies only). "F,us,view,cg.time,x,y,z,yaw,pitch,
		// snap time,next snap time,interpolation": a view's camera after its cgame draw; "A,entity,x,y,z,anim": each character's
		// (and co-op body's, dvars coop_body0/1) drawn place in it (cg_entities pose: eType
		// +2, 14 an actor; origin +0x14). "S,us,server frame,changed,of": the server's entities that moved between player 1's
		// snapshot and player 2's of the same server frame (entityState_s.lerp.pos.trBase +0x18).
		Game::dvar_s* coop_qa_jitlog = nullptr;
		std::FILE* jitFile = nullptr;
		std::vector<float> jitServer;

		long long Micros()
		{
			LARGE_INTEGER now, freq;
			QueryPerformanceCounter(&now);
			QueryPerformanceFrequency(&freq);
			return now.QuadPart * 1000000 / freq.QuadPart;
		}

		bool JitOn()
		{
			char qa[8];
			static const bool test = GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) != 0;
			const bool on = test && coop_qa_jitlog && coop_qa_jitlog->current.enabled;
			if (on && !jitFile)
			{
				if (fopen_s(&jitFile, "cod4coop\\jitlog.csv", "w") || !jitFile)
					jitFile = nullptr;
				else
					std::setvbuf(jitFile, nullptr, _IOFBF, 1 << 20);
			}
			else if (!on && jitFile)
			{
				std::fclose(jitFile);
				jitFile = nullptr;
			}
			return jitFile != nullptr;
		}

		float LeafTime(const std::uint8_t* dobj);

		void JitView(int view)
		{
			if (!JitOn())
				return;
			const float* o = reinterpret_cast<const float*>(REFDEF_VIEWORG);
			const float* axis = o + 3;
			std::fprintf(jitFile, "F,%lld,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%.4f\n", Micros(), view, *reinterpret_cast<const int*>(0x714B9C),
				o[0], o[1], o[2], std::atan2(axis[1], axis[0]) * 57.29578f, std::atan2(-axis[2], std::sqrt(axis[0] * axis[0] +
				axis[1] * axis[1])) * 57.29578f, (*reinterpret_cast<const int* const*>(0x6FA5B4))[1],
				(*reinterpret_cast<const int* const*>(0x6FA5B8))[1], *reinterpret_cast<const float*>(0x714B90));
			int body[2] = { -1, -1 };
			for (int n = 0; n < 2; ++n)
			{
				const auto* d = Dvars::Functions::Dvar_FindVar(n ? "coop_body1" : "coop_body0");
				if (d && d->type == Game::dvar_type::string && d->current.string)
					body[n] = std::atoi(d->current.string);
			}
			for (int i = 0; i < 0x880; ++i)
			{
				const auto* cent = reinterpret_cast<const std::uint8_t*>(0x72B6E8 + i * 0x180);
				const bool isBody = i > 1 && (i == body[0] || i == body[1]);
				if (cent[2] != 14 && i > 1 && !isBody)
					continue;
				const float* p = reinterpret_cast<const float*>(cent + 0x14);
				const int dobj = reinterpret_cast<const std::int16_t*>(0xFC2C30)[i];
				std::fprintf(jitFile, "%s,%d,%.4f,%.4f,%.4f,%.4f,%d,%d\n", isBody || i < 2 ? "B" : "A", i, p[0], p[1], p[2],
					dobj ? LeafTime(reinterpret_cast<const std::uint8_t*>(0xF8F918 + dobj * 100)) : -2.0f, cent[2], cent[0xC8]);
			}
		}

		void JitServer(bool take)
		{
			if (!JitOn())
				return;
			if (take)
				jitServer.assign(0x880 * 3, 0.0f);
			else if (jitServer.empty())
				return;
			int moved = 0, used = 0;
			for (int i = 0; i < 0x880; ++i)
			{
				const std::uint8_t* e = Coop::Entity(i);
				if (!e[0xA8])
					continue;
				++used;
				if (take)
					std::memcpy(&jitServer[i * 3], e + 0x18, 12);
				else if (std::memcmp(&jitServer[i * 3], e + 0x18, 12) != 0)
					++moved;
			}
			if (!take)
				std::fprintf(jitFile, "S,%lld,%d,%d,%d\n", Micros(), serverFrames, moved, used);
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
				JitServer(false);
				std::uint8_t* c0 = Coop::ServerClient(0);
				std::uint8_t* c1 = Coop::ServerClient(1);
				*reinterpret_cast<int*>(c1 + 0xD724) = *reinterpret_cast<int*>(c0 + 0xD724) - 1; // netchan.outgoingSequence
				DeliverPlayer2Commands();
				CoopNet::BuildSnapshotFor(1);
				// Its time (clients[0].snap.serverTime) is player 1's snapshot's: the post-frame (0x5C8270) sends his and then
				// already moves the server on to the next frame (SV_PreFrame 0x5C8090), so this one, made after it, came out
				// 50 ms late with the same state. Between a snapshot that is not due yet and the one after it there is nothing
				// to interpolate (CG_SetFrameInterpolation 0x4164E0: 0): in player 2's half every character, body and mover stood
				// still for a whole server frame and jumped, 20 steps a second.
				*reinterpret_cast<int*>(CL_SNAP_TIME) = *reinterpret_cast<int*>(Context1Ptr(CL_SNAP_TIME));
				const float dt = static_cast<float>(*reinterpret_cast<int*>(0x14B1110)) * 0.001f; // partial frame time, as 0x5C82EC
				Utils::Hook::Call<void(int, float, int)>(0x42B1C0)(0, dt, 1);
				p2Snapshots++;
				return 1;
			}
			const int r = Utils::Hook::Call<int()>(0x5C8270)();
			if (r)
			{
				serverFrames++;
				JitServer(true);
			}
			return r;
		}

		// Animations of the characters (NPCs, the bodies) set back at each snapshot (seen as jerky soldiers in both halves; MW2
		// Enhanced's "animations at their own speed", native.c animonce). CG_CreateNextSnap (0x42B1C0) hands the server's
		// animation state to each entity's client model: DObjTransfer (0x59EBC0, client DObj in EDI, called at 0x42B66C with the
		// entity in ESI) steps the client tree by the partial frame time, then copies the server's old time into it. The client
		// DObjs are one table for both cgames, so player 2's snapshot (built after player 1's frame has stepped every animation,
		// CG_UpdateEntInfo) copied the same server state again and threw that frame's step away: 20 times a second every
		// character lost a frame. An entity whose model player 1's snapshot took over in this server frame is left alone in
		// player 2's (coop_split_animonce 0: as before).
		Game::dvar_s* coop_split_animonce = nullptr;
		int transferFrame[0x880];             // serverFrames of the snapshot that last handed the entity's animation over (player 1)
		int transfersSkipped = 0, transfersP2 = 0, transfersSetBack = 0;
		float transfersSetBackSum = 0.0f;     // QA: how far player 2's transfers set the animations back (in anim cycles)

		// QA: the time of a client tree's first leaf animation, in cycles (g_xAnimInfo 0x13E45F8, stride 0x38: children +0xC,
		// currentAnimTime +0x18, cycleCount +0x20); -1 without one
		float LeafTime(const std::uint8_t* dobj)
		{
			const auto* tree = *reinterpret_cast<const std::uint8_t* const*>(dobj);
			if (!tree)
				return -1.0f;
			unsigned index = *reinterpret_cast<const std::uint16_t*>(tree + 4);
			for (int depth = 0; index && depth < 16; depth++)
			{
				const auto* info = reinterpret_cast<const std::uint8_t*>(0x13E45F8 + index * 0x38);
				const unsigned child = *reinterpret_cast<const std::uint16_t*>(info + 0xC);
				if (!child)
					return static_cast<float>(*reinterpret_cast<const std::int16_t*>(info + 0x20))
						+ *reinterpret_cast<const float*>(info + 0x18);
				index = child;
			}
			return -1.0f;
		}

		float transferBefore = -1.0f;

		bool __cdecl SkipTransfer(int entnum, const std::uint8_t* dobj)
		{
			transferBefore = -1.0f;
			if (entnum < 0 || entnum >= 0x880)
				return false;
			if (context != 1)
			{
				transferFrame[entnum] = serverFrames + 1; // (PostFrame counts the server frame after its snapshot is made)
				return false;
			}
			if (transferFrame[entnum] != serverFrames)
				return false;
			if (!coop_split_animonce || coop_split_animonce->current.enabled)
			{
				transfersSkipped++;
				return true;
			}
			transfersP2++;
			transferBefore = LeafTime(dobj);
			return false;
		}

		void __cdecl AfterTransfer(const std::uint8_t* dobj)
		{
			if (transferBefore < 0.0f)
				return;
			const float after = LeafTime(dobj);
			if (after >= 0.0f && after < transferBefore - 0.0001f)
			{
				transfersSetBack++;
				transfersSetBackSum += transferBefore - after;
			}
		}

		void __declspec(naked) Transfer_Stub()
		{
			// replaces CALL DObjTransfer at 0x42B66C (EDI the client DObj, ESI the entity; [esp+4] the server DObj, [esp+8] dtime)
			__asm
			{
				pushad
				push edi
				push esi
				call SkipTransfer
				add esp, 8
				test al, al
				popad
				jnz skip
				push dword ptr [esp + 8]
				push dword ptr [esp + 8]
				mov eax, 0x59EBC0
				call eax
				add esp, 8
				pushad
				push edi
				call AfterTransfer
				add esp, 4
				popad
			skip:
				retn
			}
		}

		// The animations of what only player 2's snapshot has (player 1's body, left out of his own): CG_UpdateEntInfo steps the
		// client models of cg.nextSnap's entities, and player 1's has none of these, so they moved on with the server's state
		// alone, 20 times a second, and lost every frame in between (seen as player 1's body that jerks in the bottom half; the
		// engine's rule, which MW2 Enhanced restores with animonce, is one step of each model per client frame).
		int ownAnimSteps = 0;

		void __declspec(noinline) StepModel(const std::uint8_t* dobj, float dtime)
		{
			__asm
			{
				push 0
				push dtime
				mov edi, dobj
				mov eax, 0x59ECC0 // DObjUpdateClientInfo (DObj in EDI, dtime, notify)
				call eax
				add esp, 8
			}
		}

		void __cdecl StepOwnAnimations()
		{
			std::uint32_t seen[0x880 / 32] = {};
			const auto* theirs = *reinterpret_cast<const std::uintptr_t*>(Context1Ptr(0x6FA5B8)) // player 1's cg.nextSnap
				? Context1Ptr(*reinterpret_cast<const std::uintptr_t*>(Context1Ptr(0x6FA5B8))) : nullptr;
			const auto* mine = *reinterpret_cast<const std::uint8_t* const*>(0x6FA5B8);
			if (!theirs || !mine)
				return;
			const auto mark = [&](const std::uint8_t* snap, auto&& each) // numEntities +0xB2E0, entityNums +0xB2E4
			{
				const int n = std::min(*reinterpret_cast<const int*>(snap + 0xB2E0), 0x800);
				for (int i = 0; i < n; ++i)
				{
					const int e = reinterpret_cast<const int*>(snap + 0xB2E4)[i];
					if (e >= 0 && e < 0x880)
						each(e);
				}
			};
			mark(theirs, [&](int e) { seen[e >> 5] |= 1u << (e & 31); });
			const float dtime = static_cast<float>(*reinterpret_cast<const int*>(0x714B98)) * 0.001f; // cg.animFrametime
			mark(mine, [&](int e)
			{
				const int handle = reinterpret_cast<const std::int16_t*>(0xFC2C30)[e];
				if (!handle || (seen[e >> 5] >> (e & 31) & 1))
					return;
				StepModel(reinterpret_cast<const std::uint8_t*>(0xF8F918 + handle * 100), dtime);
				++ownAnimSteps;
			});
		}

		// Work done once per engine frame, skipped in player 2's cgame frame: DObj animation step (CG_UpdateEntInfo 0x42F140),
		// usercmds from this PC's keyboard and mouse (CL_CreateNewCommands 0x440370: his own come from Player2NewCommand), other
		// entities' events (CG_EntityEvent 0x418950 from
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
				pushad
				call StepOwnAnimations
				popad
				retn
			}
		}

		// The SP server frame waits after each snapshot hand-over (post-frame 0x5C8326: pending 0x14C30AC = 1) and runs at the
		// next chance: the post-frame's start (0x5C82B1), Com_Frame's check (0x5C8230 -> 0x5C825B) or the command buffer
		// when it meets a command with the empty handler 0x445640 (0x5314EA), which can be inside player 2's cgame frame. With
		// his context live the server would run player 1's usercmd ring as his (CL_WritePacket 0x4403F0 reads clients[0]):
		// there it stays pending (flags put back) for the next chance with player 1's context. Nor in a network session where
		// this PC may not run it yet (CoopNet::HoldPendingFrame: the caller has set the two flags, asked as they were).
		int deferredFrames = 0;

		bool __cdecl SessionHoldsFrame()
		{
			auto& prepared = *reinterpret_cast<int*>(0x14C30AC);
			auto& ran = *reinterpret_cast<int*>(0x14B110C);
			const int p = prepared, r = ran;
			prepared = 1;
			ran = 0;
			const bool hold = CoopNet::HoldPendingFrame();
			prepared = p;
			ran = r;
			return hold;
		}

		void __declspec(naked) PendingServerFrame_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je defer
				pushad
				call SessionHoldsFrame
				test al, al
				popad
				jnz defer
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

		// Nor between the two players' snapshots of one server frame (seen as characters that jerk in player 2's half): SP's
		// CG_CreateNextSnap copies every entity's state straight from the server's (SV_GetEntityState is the gentity's), and
		// CG_DrawActiveFrame calls the slice (0x42F858) after it took the snapshot (0x42F697). So player 1's draw went on with
		// the next server frame, as far as its time budget let it, and player 2's draw after it took characters that had moved
		// on or not, for the same snapshot time: one step of theirs missing, the next double. The slice waits until player 2
		// has his snapshot too, the next client frame's (coop_split_snaphold 0: as before).
		Game::dvar_s* coop_split_snaphold = nullptr;
		int slicesHeld = 0;

		bool __cdecl HoldSlice()
		{
			if (context == 1)
				return true;
			if (!splitDrawing || !context1Valid || p2ServerFrame == serverFrames || !Player2Ready())
				return false;
			if (!coop_split_snaphold || !coop_split_snaphold->current.enabled)
				return false;
			slicesHeld++;
			return true;
		}

		void __declspec(naked) ServerSlice_Stub()
		{
			__asm
			{
				pushad
				call HoldSlice
				test al, al
				popad
				jnz skip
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
		Game::dvar_s* coop_p2_aimassist = nullptr;
		Game::dvar_s* coop_p2_sensitivity = nullptr;
		Game::dvar_s* coop_p2_invert = nullptr;
		Game::dvar_s* coop_p2_southpaw = nullptr;
		Game::dvar_s* coop_p2_tactical = nullptr;
		Game::dvar_s* coop_split_soundonce = nullptr;
		int aimLogs = 0, aimLastLock = -1, aimLastAuto = -1;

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
			long long last = 0;           // splitMicros of his last usercmd
			unsigned prev = 0;            // buttons of the last usercmd (edges)
			DWORD bDown = 0;              // B held since (tap: crouch, hold: prone)
			bool crouch = false, prone = false;
			int device = -2;              // logged on change: -1 bot, 0..3 pad port, 4 QA pad
			unsigned prevTriggers = 0;    // bit 0 right trigger, bit 1 left trigger down (edges)
		} padPlayer;

		// Key command notifications for player 2 (script notifyOnCommand: the helicopter jumps at the end of cargoship and
		// blackout, the AC-130's gun and thermal switches, the training hints). The engine raises them only for a command this PC
		// executes, and only on entity 0 (Cmd_CheckNotify 0x531300: the table at 0xF82408, { command, notify } string ids, count at
		// 0xF7FBCC -> G_AddCommandNotify). His pad runs no commands, so his button presses become the commands the console's
		// layout binds to them, and every notify registered for such a command goes to his entity in his think (RunPlayer2, as
		// CoopNet's ExecuteInputs does for the partner's keys).
		std::vector<const char*> p2Commands2;
		int p2Notified = 0; // QA

		void Player2KeyCommand(const char* command)
		{
			if (p2Commands2.size() < 16 && !Game::Key_IsCatcherActive(Game::KEYCATCH_UI))
				p2Commands2.push_back(command);
		}

		std::vector<std::string> p2ClientCommands; // his client commands ("mr -1 ...", the markers), run in his think as well

		void DeliverPlayer2KeyCommands()
		{
			if (!p2ClientCommands.empty())
			{
				std::vector<std::string> texts;
				texts.swap(p2ClientCommands);
				for (const std::string& text : texts)
				{
					Coop::Log("split: player 2's command: %s", text.c_str());
					CoopNet::RunClientCommand(1, text);
				}
			}
			if (p2Commands2.empty())
				return;
			std::vector<const char*> list;
			list.swap(p2Commands2);
			const int count = *reinterpret_cast<int*>(0xF7FBCC);
			for (const char* command : list)
			{
				for (int i = 0; i < count && i < 64; i++)
				{
					const auto* entry = reinterpret_cast<const std::uint16_t*>(0xF82408 + i * 4);
					const char* c = entry[0] ? Game::SL_ConvertToString(entry[0]) : nullptr;
					const char* n = entry[1] ? Game::SL_ConvertToString(entry[1]) : nullptr;
					if (!c || !n || _stricmp(c, command))
						continue;
					Coop::CommandNotify(1, n);
					if (++p2Notified <= 20)
						Coop::Log("split: player 2's %s -> notify \"%s\"", command, n);
				}
			}
		}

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

		constexpr int KBM = 5; // player 2's device: his own keyboard and mouse (CoopInput)

		int ReadPad2(Pad& pad)
		{
			if (CoopInput::Player2Kbm())
				return KBM;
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
				if (padPort == -2 || now - padChecked > 2000) // (the ports do not change often)
				{
					padChecked = now;
					padPort = -1;
					int skip = (Dvars::gpad_enabled && Dvars::gpad_enabled->current.enabled) ? 1 : 0;
					for (int i = 0; i < XUSER_MAX_COUNT; ++i)
					{
						if (!CoopPads::Connected(i))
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
			if (port < 0 || port > 3 || CoopPads::GetState(port, &s) != ERROR_SUCCESS)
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

		// His layout, as MW2 Enhanced's options for player 2 (padopts.c, pad_frame_player): "southpaw" swaps the sticks, "tactical"
		// swaps B and the right stick's click (crouch on the stick, the knife on B). Player2PadKey names the same buttons.
		void ApplyLayout(Pad& pad)
		{
			if (coop_p2_southpaw && coop_p2_southpaw->current.enabled)
			{
				std::swap(pad.lx, pad.rx);
				std::swap(pad.ly, pad.ry);
			}
			constexpr unsigned B = XINPUT_GAMEPAD_B, STICK = XINPUT_GAMEPAD_RIGHT_THUMB;
			if (coop_p2_tactical && coop_p2_tactical->current.enabled && ((pad.buttons & B) != 0) != ((pad.buttons & STICK) != 0))
				pad.buttons ^= B | STICK;
		}

		// A script froze him (freezeControls: pm_flags 0x800): the server takes his moves and buttons away and still turns his view
		// (PM_UpdateViewAngles), and player 1 is held on his own PC (CL_MouseMove, CL_GamepadMove). Shell shock limits how fast a
		// view turns (CL_CapTurnRate), for the mouse and the pad alike.
		bool Frozen(const Game::playerState_s* ps)
		{
			return (ps->pm_flags & Game::PMF_FROZEN) != 0;
		}

		float CapTurn(float degrees, float maxSpeed, float dt)
		{
			const float most = maxSpeed * dt;
			return maxSpeed > 0.0f ? std::max(-most, std::min(most, degrees)) : degrees;
		}

		short AngleToShort(float a)
		{
			return static_cast<short>(static_cast<int>(a * 65536.0f / 360.0f) & 0xFFFF);
		}

		bool HasWeapon(const Game::playerState_s* ps, int w)
		{
			return w > 0 && w < 128 && ((ps->weapons[w >> 5] >> (w & 31)) & 1);
		}

		// His weapon is his own cgame's choice, as MW2 Enhanced has it: Y, the d-pad and the keys run the game's own commands
		// (CG_NextWeapon_f 0x433E20, CG_PrevWeapon_f 0x433EF0, CG_ActionSlotDown_f 0x4343A0) in his context, the server's "sw"
		// reaches his cgame with his other server commands, and an empty weapon changes by itself (CG_OutOfAmmoChange); his usercmd
		// and his HUD both take cg.weaponSelect. Before, the choice was kept here, beside the cgame: after a change or a pickup his
		// ammo, icon and action slots went on showing the weapon selected when his context was taken (player 1's).
		int p2Slot = -1; // the action slot he pressed, for the command's argument (ActionParms 0x434330)

		int __cdecl ActionParms(int* slot)
		{
			if (p2Slot < 0)
				return Utils::Hook::Call<int(int*)>(0x434330)(slot);
			*slot = p2Slot;
			return 1;
		}

		void SelectWeapon(int weapon)
		{
			__asm
			{
				pushad
				mov eax, weapon
				mov ecx, 0x435520 // CG_SelectWeaponIndex (the weapon in EAX)
				call ecx
				popad
			}
		}

		void NextWeapon(bool forward)
		{
			Utils::Hook::Call<void()>(forward ? 0x433E20 : 0x433EF0)();
		}

		void ActionSlot(int slot)
		{
			const int was = *reinterpret_cast<int*>(WEAPON_SELECT);
			p2Slot = slot;
			Utils::Hook::Call<void()>(0x4343A0)();
			p2Slot = -1;
			const int now = *reinterpret_cast<int*>(WEAPON_SELECT);
			static int logged = 0;
			if (now != was && logged++ < 12)
				Coop::Log("split: player 2's action slot %d: weapon %d, was %d", slot + 1, was, now);
		}

		// The rest of his usercmd from his cgame, as CL_CreateCmd (0x43FFxx) adds it for player 1 (CL_SetUserCmdWeapons 0x4111D0):
		// the weapon and the grenade he selected, the buttons his cgame asks for (night vision, off a turret), and where his weapon
		// points (gunPitch, gunYaw, its offset: CalcMuzzlePoints fires along them, not along his view).
		void CgameCommand(std::uint8_t* cmd)
		{
			const auto* ps = reinterpret_cast<const Game::playerState_s*>(Coop::GameClient(1));
			const int weapon = *reinterpret_cast<int*>(WEAPON_SELECT);
			if (!HasWeapon(ps, weapon) && HasWeapon(ps, static_cast<int>(ps->weapon)))
				SelectWeapon(static_cast<int>(ps->weapon)); // it was taken from him
			cmd[0x14] = *reinterpret_cast<std::uint8_t*>(WEAPON_SELECT);
			cmd[0x15] = *reinterpret_cast<std::uint8_t*>(EQUIPPED_OFFHAND);
			int& extra = *reinterpret_cast<int*>(0x868724); // clients[0].cgameExtraButtons
			*reinterpret_cast<int*>(cmd + 0x4) |= extra;
			extra = 0;
			std::memcpy(cmd + 0x1C, reinterpret_cast<const void*>(0x868704), 0x14); // cgameUserCmdGunPitch .. GunZOfs
		}

		// his usercmd from the pad (the CoD4 console layout): left stick moves, right stick looks, RT fire, LT aim, A jump,
		// B crouch (hold: prone), X use/reload, Y next weapon, LS sprint, RS melee, RB frag, LB special grenade, the d-pad the
		// action slots (up night vision, left the grenade launcher, right / down the level's C4, claymores, air support)
		void PadCommand(std::uint8_t* cmd, Pad pad)
		{
			ApplyLayout(pad);
			// Back: the markers, as in MW2 Enhanced; while the wheel is open the look stick picks in it and his view stays
			CoopPing::PadButton(1, (pad.buttons & XINPUT_GAMEPAD_BACK) != 0);
			if (CoopPing::PadStick(1, pad.rx, pad.ry))
				pad.rx = pad.ry = 0.0f;
			auto* ps = reinterpret_cast<Game::playerState_s*>(Coop::GameClient(1));
			auto& p = padPlayer;
			const DWORD now = GetTickCount();
			// (GetTickCount moves every 15.6 ms only: at 60 frames a second and more the view turned in one frame and not in
			// the next)
			const float dt = p.last ? static_cast<float>(std::min(splitMicros - p.last, 200000LL)) * 0.000001f : 0.0f;
			p.last = splitMicros;
			bool deltaMoved = false;
			for (int k = 0; k < 3; ++k)
				deltaMoved |= std::fabs(ps->delta_angles[k] - p.delta[k]) > 0.01f;
			if (!p.valid || deltaMoved) // a script set his angles (setPlayerAngles moves delta_angles): start from there
			{
				p.yaw = ps->viewangles[1];
				p.pitch = ps->viewangles[0];
				if (p.pitch > 180.0f) // the angles come as 0..360: looking up is 270..360, not a pitch to clamp to 85 (down)
					p.pitch -= 360.0f;
				std::memcpy(p.delta, ps->delta_angles, sizeof(p.delta));
				p.valid = true;
			}
			const float ry = coop_p2_invert && coop_p2_invert->current.enabled ? -pad.ry : pad.ry;
			// (a scope turns by its zoom, cgameFOVSensitivityScale, as player 1's)
			const float zoom = Game::clients->cgameFOVSensitivityScale > 0.0f ? Game::clients->cgameFOVSensitivityScale : 1.0f;
			// (on a turret, eFlags 0x300, no trigger is held for the sights: the rifle on its stand in One Shot, One Kill)
			const float hip = (ps->eFlags & 0x300) ? std::min(1.0f, zoom) : 1.0f;
			const float aim = (pad.lt > 0.3f ? std::min(0.45f, zoom) : hip) * (coop_p2_sensitivity ? coop_p2_sensitivity->current.value : 1.0f);
			const bool frozen = Frozen(ps);
			// the aim assist (MW2 Enhanced's split screen has it for player 2): the game's, as player 1's pad gets it, on his
			// view's targets (aaGlobArray[0] is swapped with his client state, so this runs while it is his)
			Game::AimInput in{};
			Game::AimOutput assist{};
			float slowPitch = 1.0f, slowYaw = 1.0f;
			const bool assisting = coop_p2_aimassist && coop_p2_aimassist->current.enabled && context == 1 && dt > 0.0f && !frozen;
			if (assisting)
			{
				in.deltaTime = dt;
				in.pitch = p.pitch;
				in.yaw = p.yaw;
				in.pitchAxis = -ry;
				in.yawAxis = -pad.rx;
				in.forwardAxis = pad.ly;
				in.rightAxis = pad.lx;
				in.buttons = (pad.lt > 0.3f ? Game::CMD_BUTTON_ADS : 0) | (pad.buttons & XINPUT_GAMEPAD_RIGHT_THUMB ? Game::CMD_BUTTON_MELEE : 0);
				in.localClientNum = 0;
				in.ps = ps;
				Gamepad::AimAssistOther(&in, &assist, &slowPitch, &slowYaw);
			}
			if (!frozen)
			{
				p.yaw -= CapTurn(pad.rx * std::fabs(pad.rx) * 200.0f * aim * slowYaw * dt, Game::clients->cgameMaxYawSpeed, dt);
				p.pitch -= CapTurn(ry * std::fabs(ry) * 140.0f * aim * slowPitch * dt, Game::clients->cgameMaxPitchSpeed, dt);
			}
			if (assisting)
			{
				p.pitch += assist.pitch - in.pitch;
				p.yaw += assist.yaw - in.yaw;
				reinterpret_cast<Game::usercmd_s*>(cmd)->meleeChargeYaw = assist.meleeChargeYaw; // the knife's lunge
				reinterpret_cast<Game::usercmd_s*>(cmd)->meleeChargeDist = static_cast<char>(assist.meleeChargeDist);
				static int lunges = 0;
				if (assist.meleeChargeDist && lunges++ < 10)
					Coop::Log("split: player 2's knife lunges: yaw %.0f, %d units", assist.meleeChargeYaw, static_cast<int>(assist.meleeChargeDist));
				const auto& aa = Game::aaGlobArray[0];
				static int rangesWeapon = -1;
				if (ps->weapon != rangesWeapon && ps->weapon > 0 && aimLogs < 60)
				{
					rangesWeapon = ps->weapon;
					const auto* def = Game::bg_weaponDefs[ps->weapon];
					Coop::Log("split: player 2's aim assist with weapon %d: range %.0f, ADS %.0f, ADS snap %.0f; regions slowdown %.2f x %.2f, "
						"lock-on %.2f x %.2f, ADS snap %.2f x %.2f", ps->weapon, def->aimAssistRange, def->aimAssistRangeAds, def->autoAimRange,
						aa.tweakables.slowdownRegionWidth, aa.tweakables.slowdownRegionHeight, aa.tweakables.lockOnRegionWidth,
						aa.tweakables.lockOnRegionHeight, aa.tweakables.autoAimRegionWidth, aa.tweakables.autoAimRegionHeight);
				}
				const int autoAim = aa.autoAimActive ? aa.autoAimTargetEnt : -1;
				if ((aa.lockOnTargetEnt != aimLastLock || autoAim != aimLastAuto) && aimLogs < 60)
				{
					++aimLogs;
					Coop::Log("split: player 2's aim assist: targets on his screen %d, lock-on %d, ADS snap %d, slowdown %.2f %.2f",
						aa.screenTargetCount, aa.lockOnTargetEnt, autoAim, slowPitch, slowYaw);
				}
				aimLastLock = aa.lockOnTargetEnt;
				aimLastAuto = autoAim;
			}
			p.pitch = std::max(-85.0f, std::min(85.0f, p.pitch));
			p.yaw = std::fmod(p.yaw, 360.0f);

			const unsigned b = pad.buttons, pressed = b & ~p.prev, released = p.prev & ~b;
			p.prev = b;
			const unsigned triggers = (pad.rt > 0.3f ? 1u : 0u) | (pad.lt > 0.3f ? 2u : 0u), triggered = triggers & ~p.prevTriggers;
			p.prevTriggers = triggers;
			if (triggered & 1) Player2KeyCommand("+attack");
			if (triggered & 2) Player2KeyCommand("+speed_throw");
			if (pressed & XINPUT_GAMEPAD_A) Player2KeyCommand("+gostand");
			if (pressed & XINPUT_GAMEPAD_B) Player2KeyCommand("+stance");
			if (pressed & XINPUT_GAMEPAD_X) Player2KeyCommand("+usereload");
			if (pressed & XINPUT_GAMEPAD_Y) Player2KeyCommand("weapnext");
			if (pressed & XINPUT_GAMEPAD_RIGHT_THUMB) Player2KeyCommand("+melee");
			if (pressed & XINPUT_GAMEPAD_LEFT_THUMB) Player2KeyCommand("+breath_sprint");
			if (pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER) Player2KeyCommand("+frag");
			if (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER) Player2KeyCommand("+smoke");
			if (released & XINPUT_GAMEPAD_LEFT_SHOULDER) Player2KeyCommand("-smoke");
			int buttons = 0;
			if (pad.rt > 0.3f) buttons |= 0x1;        // attack
			// ADS and throw, as the console's LT (+speed_throw: KEY_SPEED and KEY_THROW, KisakCOD IN_Speed_Throw_Down): a weapon
			// with a detonator (C4) is thrown with BUTTON_THROW and set off with attack (PM_GetWeaponFireButton,
			// PM_Weapon_CheckForDetonation); with ADS alone his C4 only clicked the detonator (dlx)
			if (pad.lt > 0.3f) buttons |= 0x800 | 0x80000;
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
			// The sprint button only while he holds it: a click starts a sprint and the game keeps it on (PM_UpdateSprint ends
			// it when the stick goes back, at a shot, the sights, a jump ...). Held on for as long as he ran, as before, the
			// game started the sprint again in the frame after each of those ended it, and starting one takes the sights down
			// (PM_StartSprint -> PM_ExitAimDownSight; the PC's PM_SprintStartInterferingButtons lacks the console's check of
			// the sights): no aiming out of a sprint (Blaze's report). With a trigger down the stick's click is the held
			// breath alone.
			if (pressed & XINPUT_GAMEPAD_LEFT_THUMB && pad.ly >= 0.5f)
				p.crouch = p.prone = false; // a sprint out of a crouch, as the console's
			if ((b & XINPUT_GAMEPAD_LEFT_THUMB) && pad.lt <= 0.3f && pad.rt <= 0.3f) buttons |= 0x2;
			if (b & XINPUT_GAMEPAD_LEFT_THUMB) buttons |= 0x2000;     // hold breath (+breath_sprint does both)
			if (b & XINPUT_GAMEPAD_RIGHT_THUMB) buttons |= 0x4;       // melee
			if (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) buttons |= 0x4000; // frag
			if (b & XINPUT_GAMEPAD_LEFT_SHOULDER) buttons |= 0x8000;  // special grenade

			if (pressed & XINPUT_GAMEPAD_Y)
				NextWeapon(true);
			static constexpr unsigned dpad[4] = { XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT,
				XINPUT_GAMEPAD_DPAD_RIGHT };
			static constexpr const char* slotCommand[4] = { "+actionslot 1", "+actionslot 2", "+actionslot 3", "+actionslot 4" };
			for (int slot = 0; slot < 4; ++slot)
			{
				if (!(pressed & dpad[slot]))
					continue;
				Player2KeyCommand(slotCommand[slot]);
				ActionSlot(slot);
			}

			*reinterpret_cast<int*>(cmd + 0x4) = buttons;
			reinterpret_cast<int*>(cmd + 0x8)[0] = AngleToShort(p.pitch - ps->delta_angles[0]);
			reinterpret_cast<int*>(cmd + 0x8)[1] = AngleToShort(p.yaw - ps->delta_angles[1]);
			reinterpret_cast<int*>(cmd + 0x8)[2] = AngleToShort(0.0f - ps->delta_angles[2]);
			cmd[0x16] = static_cast<std::uint8_t>(static_cast<std::int8_t>(pad.ly * 127.0f));
			cmd[0x17] = static_cast<std::uint8_t>(static_cast<std::int8_t>(pad.lx * 127.0f));
		}

		// Player 2 on his own keyboard and mouse (CoopInput: the split screen lobby gave him a second keyboard and mouse, or the
		// only ones while player 1 plays on a pad). His usercmd from the keys he holds, through the game's binds (player 1's,
		// config.cfg: the PC has one bind table), as CL_KeyMove / the +commands make player 1's (KisakCOD cl_input.cpp: KEY_SPEED
		// and KEY_THROW for +speed_throw, +toggleads_throw toggles ADS, +breath_sprint both sprint and hold breath, the stance
		// toggles); his mouse turns him as CL_MouseMove turns player 1: counts x sensitivity x his view's ADS zoom scale
		// (cgameFOVSensitivityScale of his client state, live while this runs in his context) x m_yaw / m_pitch, then
		// coop_p2_sensitivity and coop_p2_invert. No aim assist (the PC's mouse has none). A menu, the console or a chat line
		// with the keys: he stands still.
		struct
		{
			bool ads = false;        // +toggleads_throw's toggle
			int logs = 0;
		} kbm;

		template <typename F>
		void ForEachCommand(const char* binding, F f)
		{
			if (!binding)
				return;
			std::string_view b(binding);
			while (!b.empty())
			{
				const std::size_t semi = b.find(';');
				std::string_view c = b.substr(0, semi);
				while (!c.empty() && (c.front() == ' ' || c.front() == '\t'))
					c.remove_prefix(1);
				while (!c.empty() && (c.back() == ' ' || c.back() == '\t'))
					c.remove_suffix(1);
				if (!c.empty())
					f(c);
				if (semi == std::string_view::npos)
					break;
				b.remove_prefix(semi + 1);
			}
		}

		bool Is(std::string_view a, const char* b)
		{
			return a.size() == std::strlen(b) && !_strnicmp(a.data(), b, a.size());
		}

		void KbmCommand(std::uint8_t* cmd)
		{
			auto* ps = reinterpret_cast<Game::playerState_s*>(Coop::GameClient(1));
			auto& p = padPlayer;
			const DWORD now = GetTickCount();
			const float dt = p.last ? static_cast<float>(std::min(splitMicros - p.last, 200000LL)) * 0.000001f : 0.0f;
			p.last = splitMicros;
			bool deltaMoved = false;
			for (int k = 0; k < 3; ++k)
				deltaMoved |= std::fabs(ps->delta_angles[k] - p.delta[k]) > 0.01f;
			if (!p.valid || deltaMoved) // a script set his angles (as PadCommand)
			{
				p.yaw = ps->viewangles[1];
				p.pitch = ps->viewangles[0];
				if (p.pitch > 180.0f)
					p.pitch -= 360.0f;
				std::memcpy(p.delta, ps->delta_angles, sizeof(p.delta));
				p.valid = true;
			}
			CoopInput::Player2Input in;
			CoopInput::TakePlayer2(in);
			if (Game::clientUIActive->keyCatchers != 0)
			{
				std::memset(in.down, 0, sizeof(in.down));
				in.pressedCount = in.releasedCount = 0;
				in.dx = in.dy = 0;
			}
			if (CoopPing::WheelMouse(in.dx, in.dy, 1)) // (the open markers' wheel takes his mouse)
				in.dx = in.dy = 0;

			// the mouse
			const auto* sensitivity = Dvars::Functions::Dvar_FindVar("sensitivity");
			const auto* mYaw = Dvars::Functions::Dvar_FindVar("m_yaw");
			const auto* mPitch = Dvars::Functions::Dvar_FindVar("m_pitch");
			const float zoom = Game::clients->cgameFOVSensitivityScale > 0.0f ? Game::clients->cgameFOVSensitivityScale : 1.0f;
			const float sens = (sensitivity ? sensitivity->current.value : 5.0f) * zoom *
				(coop_p2_sensitivity ? coop_p2_sensitivity->current.value : 1.0f);
			const float invert = coop_p2_invert && coop_p2_invert->current.enabled ? -1.0f : 1.0f;
			if (!Frozen(ps))
			{
				p.yaw -= CapTurn(static_cast<float>(in.dx) * sens * (mYaw ? mYaw->current.value : 0.022f), Game::clients->cgameMaxYawSpeed, dt);
				p.pitch += CapTurn(static_cast<float>(in.dy) * sens * (mPitch ? mPitch->current.value : 0.022f) * invert,
					Game::clients->cgameMaxPitchSpeed, dt);
			}
			p.pitch = std::max(-85.0f, std::min(85.0f, p.pitch));
			p.yaw = std::fmod(p.yaw, 360.0f);

			// the keys he holds
			int buttons = 0;
			float forward = 0.0f, right = 0.0f;
			bool aim = false, sprint = false, breath = false, throwing = false;
			const auto& keys = Game::playerKeys[0].keys;
			for (int k = 1; k < 256; ++k)
			{
				if (!in.down[k])
					continue;
				ForEachCommand(keys[k].binding, [&](std::string_view c)
				{
					if (Is(c, "+forward")) forward += 1.0f;
					else if (Is(c, "+back")) forward -= 1.0f;
					else if (Is(c, "+moveleft")) right -= 1.0f;
					else if (Is(c, "+moveright")) right += 1.0f;
					else if (Is(c, "+attack")) buttons |= 0x1;
					else if (Is(c, "+speed_throw")) aim = throwing = true;
					else if (Is(c, "+speed")) aim = true;
					else if (Is(c, "+toggleads_throw") || Is(c, "+throw")) throwing = true;
					else if (Is(c, "+gostand") || Is(c, "+moveup")) buttons |= 0x400;
					else if (Is(c, "+movedown")) buttons |= 0x200 | 0x1000;
					else if (Is(c, "+prone")) buttons |= 0x100 | 0x1000;
					else if (Is(c, "+activate")) buttons |= 0x8;
					else if (Is(c, "+reload")) buttons |= 0x10;
					else if (Is(c, "+usereload")) buttons |= 0x20;
					else if (Is(c, "+melee")) buttons |= 0x4;
					else if (Is(c, "+melee_breath")) { buttons |= 0x4; breath = true; }
					else if (Is(c, "+breath_sprint")) sprint = breath = true;
					else if (Is(c, "+sprint")) sprint = true;
					else if (Is(c, "+holdbreath")) breath = true;
					else if (Is(c, "+frag")) buttons |= 0x4000;
					else if (Is(c, "+smoke")) buttons |= 0x8000;
					else if (Is(c, "+leanleft")) buttons |= 0x40;
					else if (Is(c, "+leanright")) buttons |= 0x80;
					else if (Is(c, "+nightvision")) buttons |= 0x40000;
				});
			}

			// the keys he pressed: the one-shot commands, and the scripts' key notifications (Player2KeyCommand)
			for (int i = 0; i < in.pressedCount; ++i)
			{
				const int k = in.pressed[i];
				ForEachCommand(keys[k].binding, [&](std::string_view c)
				{
					char name[64] = {};
					std::memcpy(name, c.data(), std::min<std::size_t>(c.size(), sizeof(name) - 1));
					static constexpr const char* known[] = { "+attack", "+speed_throw", "+toggleads_throw", "+gostand", "+stance",
						"+usereload", "+activate", "+reload", "weapnext", "weapprev", "+melee", "+breath_sprint", "+frag", "+smoke",
						"+actionslot 1", "+actionslot 2", "+actionslot 3", "+actionslot 4", "+nightvision" };
					for (const char* n : known)
						if (!_stricmp(name, n))
							Player2KeyCommand(n);
					if (kbm.logs < 24)
					{
						++kbm.logs;
						Coop::Log("split: player 2's keyboard: %s (key %d)", name, k);
					}
					if (Is(c, "+coop_ping"))
						CoopPing::Key(1, true);
					else if (Is(c, "+toggleads_throw") || Is(c, "toggleads"))
						kbm.ads = !kbm.ads;
					else if (Is(c, "leaveads"))
						kbm.ads = false;
					else if (Is(c, "togglecrouch") || Is(c, "+stance"))
					{
						p.crouch = !p.crouch;
						p.prone = false;
					}
					else if (Is(c, "toggleprone"))
					{
						p.prone = !p.prone;
						p.crouch = false;
					}
					else if (Is(c, "gocrouch"))
					{
						p.crouch = true;
						p.prone = false;
					}
					else if (Is(c, "goprone"))
					{
						p.prone = true;
						p.crouch = false;
					}
					else if (Is(c, "lowerstance"))
					{
						if (p.crouch)
						{
							p.crouch = false;
							p.prone = true;
						}
						else if (!p.prone)
							p.crouch = true;
					}
					else if (Is(c, "raisestance"))
					{
						if (p.prone)
						{
							p.prone = false;
							p.crouch = true;
						}
						else
							p.crouch = false;
					}
					else if (Is(c, "+gostand") || Is(c, "+moveup"))
						p.crouch = p.prone = false;
					else if (Is(c, "weapnext") || Is(c, "weapprev"))
						NextWeapon(Is(c, "weapnext"));
					else if (c.size() == 13 && !_strnicmp(c.data(), "+actionslot ", 12) && c[12] >= '1' && c[12] <= '4')
						ActionSlot(c[12] - '1');
				});
			}
			for (int i = 0; i < in.releasedCount; ++i)
				ForEachCommand(keys[in.released[i]].binding, [&](std::string_view c)
				{
					if (Is(c, "+smoke"))
						Player2KeyCommand("-smoke");
					else if (Is(c, "+coop_ping"))
						CoopPing::Key(1, false);
				});
			if (aim != kbm.ads) // (as CL_KeyMove: KEY_SPEED held flips the toggle's state)
				buttons |= 0x800;
			if (throwing)
				buttons |= 0x80000;
			if (sprint && forward > 0.0f)
				buttons |= 0x2;
			if (breath)
				buttons |= 0x2000;
			if (p.crouch)
				buttons |= 0x200;
			if (p.prone)
				buttons |= 0x100;
			if (buttons & 0x400)
				p.crouch = p.prone = false;

			const float f = std::max(-1.0f, std::min(1.0f, forward)), r = std::max(-1.0f, std::min(1.0f, right));
			*reinterpret_cast<int*>(cmd + 0x4) = buttons;
			reinterpret_cast<int*>(cmd + 0x8)[0] = AngleToShort(p.pitch - ps->delta_angles[0]);
			reinterpret_cast<int*>(cmd + 0x8)[1] = AngleToShort(p.yaw - ps->delta_angles[1]);
			reinterpret_cast<int*>(cmd + 0x8)[2] = AngleToShort(0.0f - ps->delta_angles[2]);
			cmd[0x16] = static_cast<std::uint8_t>(static_cast<std::int8_t>(f * 127.0f));
			cmd[0x17] = static_cast<std::uint8_t>(static_cast<std::int8_t>(r * 127.0f));
		}

		// Player 2's pad works the game's menus (MW2 Enhanced: "Start pauses; player 2's pad works the menus"): his Start is the
		// game's Escape (the pause menu in a level, and out of it again), and while a menu has the keys (KEYCATCH_UI) his d-pad
		// and left stick are the arrow keys, A Enter, B Escape. They go through CL_KeyEvent (0x443D60) as the keyboard's keys, so
		// the game's own menu logic runs; player 1's pad keeps IW3SP-MOD's own handling. Only in the lobby's split screen.
		struct
		{
			unsigned buttons = 0;
			int stick = 0;
			DWORD next = 0;
		} padMenu;

		void PadKey(int key)
		{
			const unsigned t = GetTickCount();
			Utils::Hook::Call<void(int, int, int, unsigned)>(0x443D60)(0, key, 1, t);
			Utils::Hook::Call<void(int, int, int, unsigned)>(0x443D60)(0, key, 0, t);
		}

		void PadMenu()
		{
			if (!coop_split || !coop_split->current.enabled)
			{
				padMenu.buttons = 0;
				padMenu.stick = 0;
				return;
			}
			Pad pad;
			const int device = ReadPad2(pad);
			if (device < 0 || device == KBM) // (his keyboard's Escape: CoopInput; in a menu his keys are the game's)
			{
				padMenu.buttons = 0;
				padMenu.stick = 0;
				return;
			}
			const unsigned pressed = pad.buttons & ~padMenu.buttons;
			padMenu.buttons = pad.buttons;
			if (pressed & XINPUT_GAMEPAD_START)
			{
				Coop::Log("split: player 2's Start: %s", Game::Key_IsCatcherActive(Game::KEYCATCH_UI) ? "out of the menu" : "the pause menu");
				PadKey(Game::K_ESCAPE);
				return;
			}
			if (!Game::Key_IsCatcherActive(Game::KEYCATCH_UI))
			{
				padMenu.stick = 0;
				return;
			}
			if (pressed & XINPUT_GAMEPAD_DPAD_UP)
				PadKey(Game::K_UPARROW);
			if (pressed & XINPUT_GAMEPAD_DPAD_DOWN)
				PadKey(Game::K_DOWNARROW);
			if (pressed & XINPUT_GAMEPAD_DPAD_LEFT)
				PadKey(Game::K_LEFTARROW);
			if (pressed & XINPUT_GAMEPAD_DPAD_RIGHT)
				PadKey(Game::K_RIGHTARROW);
			if (pressed & XINPUT_GAMEPAD_A)
				PadKey(Game::K_ENTER);
			if (pressed & XINPUT_GAMEPAD_B)
				PadKey(Game::K_ESCAPE);
			// the left stick up and down as the arrows, repeating while it is held
			const int dir = pad.ly > 0.6f ? 1 : pad.ly < -0.6f ? -1 : 0;
			const DWORD now = GetTickCount();
			if (dir != padMenu.stick)
			{
				padMenu.stick = dir;
				padMenu.next = now + 400;
				if (dir)
					PadKey(dir > 0 ? Game::K_UPARROW : Game::K_DOWNARROW);
			}
			else if (dir && static_cast<int>(now - padMenu.next) >= 0)
			{
				padMenu.next = now + 150;
				PadKey(dir > 0 ? Game::K_UPARROW : Game::K_DOWNARROW);
			}
		}

		// player 2 plays with a pad: his own (the lobby's split screen gives him one) or the QA pad
		bool Player2OnPad()
		{
			if (CoopInput::Player2Kbm())
				return false;
			return padPlayer.device >= 0 || (coop_split && coop_split->current.enabled);
		}

		void __cdecl Player2NewCommand()
		{
			std::uint8_t cmd[USERCMD] = {};
			*reinterpret_cast<int*>(cmd) = *reinterpret_cast<int*>(0x867090); // serverTime: his clients[0].serverTime (player 1's)
			Pad pad;
			const int device = ReadPad2(pad);
			const bool real = coop_split && coop_split->current.enabled; // the lobby's split screen: no test bot
			if (device != padPlayer.device)
			{
				Coop::Log("split: player 2's input: %s", device == KBM ? "his keyboard and mouse" : device >= 0 ? (device == 4 ?
					"the QA pad (coop_qa_pad2)" : Utils::String::VA("XInput pad %d", device)) : real ? "none (his pad is not connected)" :
					"the test bot (no pad)");
				padPlayer.device = device;
				padPlayer.valid = false;
			}
			if (device == KBM)
				KbmCommand(cmd);
			else if (device >= 0)
				PadCommand(cmd, pad);
			else if (real)
				PadCommand(cmd, Pad{}); // he stands where he is, looking where he looked
			else
				Coop::BotCmd(cmd);
			if (device >= 0 || real)
				CgameCommand(cmd);
			else
				std::memcpy(cmd + 0x1C, reinterpret_cast<const void*>(0x868704), 0x14); // (the test bot picks its own weapon)
			int& number = *reinterpret_cast<int*>(CL_CMDNUMBER);
			++number;
			std::memcpy(reinterpret_cast<std::uint8_t*>(CL_CMDS) + (number & 63) * USERCMD, cmd, USERCMD);
			p2Cmds++;
		}

		const std::uintptr_t CL_CreateNewCommands = 0x440370;

		void __declspec(naked) CreateNewCommands_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je p2
				call dword ptr [CL_CreateNewCommands]
				pushad
				call CoopNet::NewCommand
				popad
				retn
			p2:
				pushad
				call Player2NewCommand
				popad
				retn
			}
		}

		// Phase E: per-player state (MW2: listener 1, FOV scale, texts once, ...).
		// Sound: SP has two listeners (g_snd.listeners[2] at 0x14C8140, 0x38 each: origin, axis, clientNum +0x30, active +0x34)
		// and plays each sound for the nearest one; player 2's frame sets listener 1 (SND_SetListener 0x5CB0B0: localClientNum
		// in ESI, axis ECX, origin EDX, clientNum on the stack). Listener 1 is switched off when he is not drawn.
		constexpr std::uintptr_t SND_LISTENER1_ACTIVE = 0x14C8140 + 0x38 + 0x34;

		void __declspec(naked) SetListener_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je p2
				push 0x5CB0B0
				retn
			p2:
				push esi
				mov esi, 1
				push dword ptr [esp + 8] // clientNum
				mov eax, 0x5CB0B0
				call eax
				add esp, 4
				pop esi
				retn
			}
		}

		// Texts once (MW2: notices and subtitles in context 0): the game message windows 0 (gamenotify, obituary: objective
		// notices, iprintln) and 2 (subtitles) are drawn in player 1's half only; 1 (iprintlnbold) in both. The console's
		// message buffer is one for both. Con_DrawGameMessageWindow 0x43C710 (window index in EAX, from the UI ownerdraw at
		// 0x57084F; stack arguments, caller cleans).
		void __declspec(naked) GameMessageWindow_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				jne draw
				cmp eax, 0
				je skip
				cmp eax, 2
				je skip
			draw:
				push 0x43C710
				retn
			skip:
				retn
			}
		}

		// Field of view: each half is twice as wide as high, and CG_CalcFov 0x42E1D0 widens the horizontal FOV with the aspect;
		// both players' FOV are scaled by coop_split_fovscale while the split screen draws (MW2 holds cg_fovScale 0.75):
		// CoopSplit::FovScale() in Renderer::CG_GetViewFov (the mod's hook of CG_GetViewFov at 0x42E1D1; ADS and turret FOV
		// included).
		Game::dvar_s* coop_split_fovscale = nullptr;
		float fovScale = 1.0f;

		// Each player's own difficulty: player 2's damage and the time he cannot die after the last hit are the difficulty's dvars
		// (player 1's: player_damageMultiplier 0xC21578, player_deathInvulnerableTime 0xDD0744) times his own ratio
		// (maps\_coop.gsc skills_apply). G_Damage 0x4AE5E0: the hit entity in EBP; 0x4AE264: its client in ESI.
		float p2Ratio = 1.0f;

		void __cdecl Player2Ratio(const void* who, const char* dvar)
		{
			p2Ratio = 1.0f;
			if (!SplitOn() || Coop::Players() != 2 || (who != Coop::Entity(1) && who != Coop::GameClient(1)))
				return;
			int own[2];
			const auto* d = Dvars::Functions::Dvar_FindVar(dvar);
			if (!CoopSplit::Skills(own) || !d || d->type != Game::dvar_type::string || !d->current.string)
				return;
			const float r = static_cast<float>(std::atof(d->current.string));
			if (r > 0.005f && r < 200.0f) // (Recruit and Veteran: 4.5 times the health, 40 times the protection)
				p2Ratio = r;
		}

		const char* const P2_DAMAGE = "coop_p2_damage";
		const char* const P2_SHIELD = "coop_p2_shield";

		void __declspec(naked) DamageScale_Stub()
		{
			__asm
			{
				pushad
				push P2_DAMAGE
				push ebp
				call Player2Ratio
				add esp, 8
				popad
				mov ecx, dword ptr ds:[0xC21578]
				fld dword ptr [ecx + 0xC]
				fmul dword ptr [p2Ratio]
				push 0x4AE6E4
				retn
			}
		}

		void __declspec(naked) DeathShield_Stub()
		{
			__asm
			{
				pushad
				push P2_SHIELD
				push esi
				call Player2Ratio
				add esp, 8
				popad
				push dword ptr [edx + 0xC]
				fild dword ptr [esp]
				fmul dword ptr [p2Ratio]
				fistp dword ptr [esp]
				pop eax
				add eax, dword ptr ds:[0xE18E50] // level.time
				push 0x4AE27A
				retn
			}
		}

		// Sounds once: player 2 hears his own events from his cgame (first person: his "_plr" weapon and step sounds, his
		// local-only clicks); player 1's cgame plays the same events of his entity in third person, muted here (MW2 keeps
		// each event's sound once). Which entity's events are playing (CG_EntityEvent 0x418950(localClientNum, cent)) when a sound starts
		// (SND_PlaySoundAlias_Internal 0x5CC3B0, every one-shot and loop start; 11 stack arguments, pChannel the 7th).
		// QA counts: sounds started in each context, from player 2's entity events in player 1's cgame and from his own
		// playerstate events (CG_CheckPlayerstateEvents' call at 0x42593E) in his.
		constexpr std::uintptr_t CG_ENTITIES = 0x72B6E8;
		constexpr std::size_t CENTITY = 0x180; // 0x880 (MAX_GENTITIES, ENTITYNUM_NONE 0x87F) of them
		// CG_EntityEvent takes the event in EAX
		const std::uintptr_t CG_EntityEvent = 0x418950;
		static_assert(CG_ENTITIES + CENTITY == 0x72B868, "player 2's centity");
		int shotsShown = 0;  // player 1's own shots his client has shown (the status line of a network session)
		int eventSource = 0; // 0 none, 1 player 2's entity events in context 0, 2 his playerstate events in context 1
		int soundStarts[2] = {}, soundsFromP2Entity = 0, soundsFromP2Playerstate = 0, soundsMuted = 0;

		void __declspec(naked) EntityEvent_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				cmp dword ptr [esp + 8], 0x72B868 // cent: CG_ENTITIES + CENTITY, player 2
				jne play
				mov dword ptr [eventSource], 1
				push dword ptr [esp + 8]
				push dword ptr [esp + 8]
				call dword ptr [CG_EntityEvent]
				add esp, 8
				mov dword ptr [eventSource], 0
				retn
			play:
				push 0x418950
				retn
			skip:
				retn
			}
		}

		void __declspec(naked) PlayerstateEvent_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				jne play
				mov dword ptr [eventSource], 2
				push dword ptr [esp + 8]
				push dword ptr [esp + 8]
				call dword ptr [CG_EntityEvent]
				add esp, 8
				mov dword ptr [eventSource], 0
				retn
			play:
				cmp eax, 0x1A // EV_FIRE_WEAPON
				je shot
				cmp eax, 0x1B // EV_FIRE_WEAPON_LASTSHOT
				jne other
			shot:
				inc dword ptr [shotsShown]
			other:
				push 0x418950
				retn
			}
		}

		int soundLoops[2] = {};
		const char* soundNames[24] = {};
		int soundNameCount = 0;
		Game::dvar_s* coop_qa_soundlog = nullptr;

		// QA (coop_qa_soundlog 1): each ambient sound (the levels' random ambient events, aliases elm_*) this PC starts, where it
		// plays and how far from this PC's own player (cg.predictedPlayerState 0x714BA8)
		void LogAmbientSound(const Game::snd_alias_t* alias, unsigned int sndEnt, const float* org)
		{
			if (!coop_qa_soundlog || !coop_qa_soundlog->current.enabled || !alias || !alias->aliasName
				|| std::strncmp(alias->aliasName, "elm_", 4))
				return;
			const auto* ps = reinterpret_cast<const Game::playerState_s*>(0x714BA8);
			if (!org)
			{
				Coop::Log("sound: QA: ambient %s (entity %u) without a place, this PC's player %d", alias->aliasName, sndEnt, ps->clientNum);
				return;
			}
			const float dx = org[0] - ps->origin[0], dy = org[1] - ps->origin[1], dz = org[2] - ps->origin[2];
			Coop::Log("sound: QA: ambient %s (entity %u) at (%.0f %.0f %.0f), %.0f from this PC's player %d", alias->aliasName, sndEnt,
				org[0], org[1], org[2], std::sqrt(dx * dx + dy * dy + dz * dz), ps->clientNum);
		}

		void __cdecl CountSound(const Game::snd_alias_t* alias, unsigned int sndEnt, const float* org)
		{
			LogAmbientSound(alias, sndEnt, org);
			soundStarts[context & 1]++;
			const bool loop = alias && (alias->flags & 1);
			if (loop)
				soundLoops[context & 1]++;
			if (context == 1 && alias && alias->aliasName && soundNameCount < 24)
			{
				bool seen = false;
				for (int k = 0; k < soundNameCount; ++k)
					seen |= soundNames[k] == alias->aliasName;
				if (!seen)
				{
					soundNames[soundNameCount++] = alias->aliasName;
					Coop::LogQuiet("split: QA: player 2's cgame starts sound %s (loop %d, events %d)", alias->aliasName, loop ? 1 : 0, eventSource);
				}
			}
			if (eventSource == 1)
				soundsFromP2Entity++;
			else if (eventSource == 2)
				soundsFromP2Playerstate++;
		}

		void __declspec(naked) PlaySound_Stub()
		{
			__asm
			{
				pushad
				push dword ptr [esp + 56] // org
				push dword ptr [esp + 56] // sndEnt
				push dword ptr [esp + 44] // alias0
				call CountSound
				add esp, 12
				popad
				cmp dword ptr [eventSource], 1
				je mute
				push ebp
				mov ebp, esp
				and esp, -8
				push 0x5CC3B6
				retn
			mute:
				inc dword ptr [soundsMuted]
				mov ecx, [esp + 0x1C] // pChannel
				test ecx, ecx
				jz none
				mov dword ptr [ecx], -1
			none:
				or eax, -1
				retn
			}
		}

		// Effects once (MW2: one effects system with its clock stepped once): the effects of effect entities (CG_Fx 0x417410,
		// CG_LoopFx 0x417460, from CG_AddCEntity at 0x41829A and 0x4182A3) live in the one effects system and are drawn in both
		// views, but each context has its own cg_entities table with its own effect handle and repeat clock: player 2's cgame
		// started every fire and smoke a second time and both views ran out of code mesh (QA spe10: 24576 of 24576 indices
		// in both views, 15 GFX_CODE_MESH warnings; none without the split). Only player 1's cgame starts, repeats and ends
		// them (FX_ThroughWithEffect 0x4721F0, ESI = effect, at 0x418144 on an entity type change and 0x42AD0E on a
		// snapshot entity reset, are skipped in context 1 too: his handles are copies from the context split).
		int fxSkipped = 0;

		void __declspec(naked) EntityFx_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				push 0x417410
				retn
			skip:
				inc dword ptr [fxSkipped]
				retn
			}
		}

		void __declspec(naked) EntityLoopFx_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				push 0x417460
				retn
			skip:
				inc dword ptr [fxSkipped]
				retn
			}
		}

		void __declspec(naked) FxThrough_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je skip
				push 0x4721F0
				retn
			skip:
				retn
			}
		}

		// The same for every other effect player 2's cgame would start from the world (FX_SpawnEffect 0x471AD0, the effect
		// definition in EAX, its name first): a missile's trail and ignition (CG_Missile: the entity's bTrailMade is per
		// table, so each rocket got a second smoke_geotrail_rpg). His cgame starts only his own: from his playerstate events
		// (shells) and those bolted to his view weapon (the view muzzle flash, played when CG_AddPlayerWeapon draws it: DObj
		// handle weaponNum + MAX_GENTITIES 0x880; FX_SpawnEffect's 5th stack argument, 0xFFF for none).
		int fxStarts[2] = {}, fxMuted = 0;
		const char* fxNames[24] = {};
		int fxNameCount = 0;

		int geotrails = 0; // QA: smoke trails started (rockets)

		// QA (coop_qa_fxlog): the effects started in 5 s, the most frequent ones by name, and how full the pools are
		Game::dvar_s* coop_qa_fxlog = nullptr;

		void FxLog(const char* name)
		{
			static struct { const char* name; int count; } seen[256] = {};
			static int kinds = 0, total = 0;
			static DWORD from = 0;
			const DWORD now = GetTickCount();
			++total;
			int k = 0;
			while (k < kinds && seen[k].name != name)
				++k;
			if (k < kinds)
				++seen[k].count;
			else if (kinds < static_cast<int>(std::size(seen)))
				seen[kinds++] = { name, 1 };
			if (now - from < 5000)
				return;
			std::sort(seen, seen + kinds, [](const auto& a, const auto& b) { return a.count > b.count; });
			std::string names;
			for (int i = 0; i < kinds && i < 12; ++i)
				names += std::format(" {} {}", seen[i].count, seen[i].name);
			const auto* system = reinterpret_cast<const volatile long*>(0xC21580);
			Coop::Log("effects: QA: %d started in %lu ms, %ld pieces, %ld of trails, %ld trails, %ld effects;%s", total, now - from,
				system[0x194 / 4], system[0x198 / 4], system[0x19C / 4], system[0x1B4 / 4] - system[0x1B0 / 4], names.c_str());
			kinds = total = 0;
			from = now;
		}

		bool __cdecl SpawnFx(const char* const* def, unsigned int dobjHandle)
		{
			fxStarts[context & 1]++;
			if (coop_qa_fxlog && coop_qa_fxlog->current.enabled && def && *def && !(context == 1 && eventSource != 2))
				FxLog(*def);
			if (context == 0 && def && *def && std::strstr(*def, "geotrail"))
				geotrails++;
			const bool viewWeapon = dobjHandle >= 0x880 && dobjHandle < 0xFFF;
			const bool mute = context == 1 && eventSource != 2 && !viewWeapon && !CoopFlash::Starting();
			if (mute)
				fxMuted++;
			if (context == 1 && def && *def && fxNameCount < 24)
			{
				bool seen = false;
				for (int k = 0; k < fxNameCount; ++k)
					seen |= fxNames[k] == *def;
				if (!seen)
				{
					fxNames[fxNameCount++] = *def;
					Coop::LogQuiet("split: QA: player 2's cgame %s effect %s", mute ? "leaves player 1's cgame the" : "starts his", *def);
				}
			}
			return mute;
		}

		// An effect on a view weapon (the muzzle flash, the barrel's smoke) is bolted to the DObj handle 0x880 + weapon and placed
		// anew as the effects are stepped, in player 1's frame: at player 1's weapon, as if he had fired. Those of player 2 are
		// spawned on the handle 0x900 + weapon, which no model has, and placed by his own weapon and view weapon pose (MW2 Enhanced's
		// weaponfov.c, fx_owner_bone: "an effect on player 2's view model is placed with his view while player 1's runs").
		int ownFxPlaced = 0; // QA

		bool __cdecl Player2WeaponBone(int handle, int bone, float* orient)
		{
			const int weapon = handle - 0x900;
			const bool live = context == 1;
			if (bone < 0 || (!live && !context1Valid))
				return false;
			constexpr std::uintptr_t VIEWMODEL_POSE = 0x728E44; // cg_s::viewModelPose
			std::uintptr_t place = VIEWMODEL_POSE;
			short object;
			if (handle == CoopFlash::BODY_HANDLE) // player 1's muzzle flash for player 2's half: at his body, as player 2's cgame has it
			{
				const int body = CoopFlash::BodyOf(0);
				if (body < 0)
					return false;
				place = CG_ENTITIES + body * CENTITY;
				object = reinterpret_cast<const short*>(0xFC2C30)[body];
			}
			else
				object = (live ? reinterpret_cast<const short*>(WEAPON_HANDLES) : reinterpret_cast<const short*>(otherHandles))[weapon];
			if (!object)
				return false;
			const auto* dobj = reinterpret_cast<const std::uint8_t*>(0xF8F918) + object * 0x64;
			if (bone >= dobj[0xA])
				return false;
			const void* pose = live ? reinterpret_cast<const void*>(place) : Context1Ptr(place);
			ownFxPlaced++;
			int placed = 0;
			__asm // CG_DObjGetWorldBoneMatrix 0x416880: the pose in EAX, the bone in ECX, the axis in ESI; dobj, origin
			{
				push esi
				mov eax, pose
				mov ecx, bone
				mov edx, dobj
				mov esi, orient
				push esi
				add esi, 12
				push edx
				mov ebx, 0x416880
				call ebx
				add esp, 8
				mov placed, eax
				pop esi
			}
			return placed != 0;
		}

		void __declspec(naked) WeaponBone_Stub()
		{
			// FX_GetBoneOrientation 0x475420: the handle in EAX, the bone in ECX; the local client and the orientation on the stack
			__asm
			{
				cmp eax, 0x900
				jl theirs
				cmp eax, 0x980 // CoopFlash::BODY_HANDLE
				jg theirs
				push dword ptr [esp + 8]
				push ecx
				push eax
				call Player2WeaponBone
				add esp, 12
				retn
			theirs:
				push 0x475420
				retn
			}
		}

		void __declspec(naked) SpawnFx_Stub()
		{
			__asm
			{
				pushad
				push dword ptr [esp + 32 + 0x14] // dobjHandle
				push eax
				call SpawnFx
				add esp, 8
				test al, al
				popad
				jz spawn
				xor eax, eax
				retn
			spawn:
				cmp dword ptr [context], 1
				jne go
				cmp dword ptr [esp + 0x14], 0x880
				jl go
				cmp dword ptr [esp + 0x14], 0x900
				jge go
				add dword ptr [esp + 0x14], 0x80
			go:
				sub esp, 0x10
				push ebx
				mov ebx, [esp + 0x18]
				push 0x471AD8
				retn
			}
		}

		// The effects clock once per engine frame (MW2: "effects shared and its clock stepped once"): every effect is updated
		// when the system's frameCount moved on (FX_ShouldProcessEffect), and CG_DrawActiveFrame's inlined
		// FX_SetNextUpdateTime (0x42F6F9: camera.isValid 0xC2158C, msecDraw 0xC21F54, msecNow 0xC21F50, frameCount
		// 0xC21F58) stepped it in both cgames. In player 2's each effect was updated a second time with his poses: a rocket's
		// bolted trail jumped between the two players' interpolated rocket positions and spawned its trail by that distance
		// (QA spe10..13: 24576 of 24576 code mesh indices from the first RPG on, for 25 s). His frame keeps the time and
		// camera (his view draws the effects from his place) but not the step.
		int fxClockKept = 0;

		void __declspec(naked) FxClock_Stub()
		{
			__asm
			{
				mov eax, ds:[0xC21F58] // frameCount
				cmp dword ptr [context], 1
				je keep
				push 0x42F71A
				retn
			keep:
				mov ds:[0xC21F50], esi // msecNow = cg.time
				inc dword ptr [fxClockKept]
				push 0x42F731
				retn
			}
		}

		// The pulse text's typing and delete clicks (CL_PlayTextFXPulseSounds: SND_PlayLocalSoundAliasByName 0x5CCD90, name in
		// EAX, at 0x43CFC9 and 0x43CFF6) once: both cgames draw the same objective and title texts, each with its own sound
		// clock (MW2: title clicks muted in context 1). Player 2's own sounds (his playerstate events, his weapon's notetracks)
		// and the loops he keeps going stay; QA spe7: player 1's cgame plays no sound of player 2's entity events.
		void __declspec(naked) PulseSound_Stub()
		{
			__asm
			{
				cmp dword ptr [context], 1
				je mute
				push 0x5CCD90
				retn
			mute:
				inc dword ptr [soundsMuted]
				xor eax, eax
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

		// QA: the code mesh (effect sprites, tracers: frontEndData +0xB0000; indexCount +0, vb.used +0xC bytes) filled by each
		// view, the most in 600 frames
		std::uint32_t meshMax[2][2] = {};

		// QA: the effects system's live elements (FxSystem 0xC21580: activeElemCount +0x194, activeTrailElemCount +0x198,
		// firstActiveEffect +0x1B0, firstNewEffect +0x1B4), the most in 600 frames
		int fxMax[3] = {};

		void FxFill()
		{
			const auto* system = reinterpret_cast<const volatile long*>(0xC21580);
			fxMax[0] = (std::max)(fxMax[0], static_cast<int>(system[0x194 / 4]));
			fxMax[1] = (std::max)(fxMax[1], static_cast<int>(system[0x198 / 4]));
			fxMax[2] = (std::max)(fxMax[2], static_cast<int>(system[0x1B4 / 4] - system[0x1B0 / 4]));
		}

		void MeshFill(const std::uint8_t* data, int view)
		{
			FxFill();
			if (!data)
				return;
			const std::uint32_t indices = *reinterpret_cast<const std::uint32_t*>(data + 0xB0000);
			const std::uint32_t bytes = *reinterpret_cast<const std::uint32_t*>(data + 0xB000C);
			meshMax[view][0] = (std::max)(meshMax[view][0], indices);
			meshMax[view][1] = (std::max)(meshMax[view][1], bytes);
		}

		// HUD placement per half (MW2: "2D placement per draw"): the HUD menus, hud elements and game messages are placed
		// by scrPlaceView[0] (0x8F8C20), set to the whole screen once (CL_InitRenderer: ScrPlace_SetupFloatViewport 0x448B70
		// (scrPlace, x, y, width, height)), but each view's 2D list is drawn in its own half: the compass, ammo and stance at
		// the bottom of the screen fell outside both halves. Each view's cgame draw gets the placement of its half (2D
		// coordinates are relative to the view), the whole screen after them.
		constexpr std::uintptr_t SCR_PLACE_VIEW = 0x8F8C20;
		Game::dvar_s* coop_split_hudscale = nullptr;

		// The 2D of a half one and a half times as large (MW2 Enhanced's hudsplitscale 150, from the Xbox 360's
		// cg_hudLegacySplitscreenScale 1.5, "Screen scale for hud elements in splitscreen"): the placement scales by the viewport's
		// height / 480, so in a half every HUD element was half the size of single player's. After ScrPlace_SetupFloatViewport the
		// virtual-to-real scales are multiplied by the factor, the real-to-virtual ones and the virtual viewable rectangle divided,
		// and the 4:3 area is centred again (subScreenLeft): every element grows from its own anchor (the HUD menus are anchored to
		// the half's edges and centre). The full-screen alignment (virtualToFull: 640 x 480 virtual units over the whole half) is
		// left alone, so full-screen overlays still cover the half exactly. As in MW2 Enhanced the scripted HUD elements (timers,
		// the AC-130's HUD, hint lines) keep the half's own scale: they were made for one picture and grew out of the half.
		// CoD4's ScreenPlacement (KisakCOD ui_shared.h): 17 floats.
		struct Placement
		{
			float virtualToReal[2], virtualToFull[2], realToVirtual[2], virtualViewableMin[2], virtualViewableMax[2];
			float realViewportSize[2], realViewableMin[2], realViewableMax[2], subScreenLeft;
		};
		static_assert(sizeof(Placement) == 0x44, "ScreenPlacement");

		// the half's placement without the HUD scale and with it (SetViewPlacement keeps both): the scripted HUD elements are
		// drawn with the plain one (DrawHudElem)
		Placement plainPlacement, scaledPlacement;
		bool placementScaled = false;
		float viewSize[2] = {}; // the half's size in pixels, as SetViewPlacement got it

		void SetViewPlacement(float width, float height, float scale = 1.0f)
		{
			Utils::Hook::Call<void(void*, float, float, float, float)>(0x448B70)(reinterpret_cast<void*>(SCR_PLACE_VIEW), 0.0f, 0.0f,
				width, height);
			placementScaled = scale > 1.0f;
			viewSize[0] = width;
			viewSize[1] = height;
			std::memcpy(&plainPlacement, reinterpret_cast<void*>(SCR_PLACE_VIEW), sizeof(Placement));
			if (scale > 1.0f)
			{
				auto* p = reinterpret_cast<Placement*>(SCR_PLACE_VIEW);
				for (int i = 0; i < 2; ++i)
				{
					p->virtualToReal[i] *= scale;
					p->realToVirtual[i] /= scale;
					p->virtualViewableMin[i] /= scale;
					p->virtualViewableMax[i] /= scale;
				}
				p->subScreenLeft = (std::max)(0.0f, (p->realViewportSize[0] - 640.0f * p->virtualToReal[0]) * 0.5f);
				std::memcpy(&scaledPlacement, p, sizeof(Placement));
			}
		}

		float HudScale()
		{
			return coop_split_hudscale ? coop_split_hudscale->current.value : 1.5f;
		}

		// Skeleton cache stamps (seen as stretched palm trees, tanks and wreckage in player 1's half of bog_b, sb1..sb5): a DObj
		// keeps the bones the last draw computed for it with that draw's stamp (clients[0].skelTimeStamp 0x86954C, raised by
		// CL_ResetSkeletonCache 0x42F41x / 0x4382E5 per cgame draw) and a pointer into clients[0].skelMemory (0x869554, 512 KB),
		// and reuses them while the stamp matches (CL_DObjCreateSkelForBones). Both live in clients[0], which the context swap
		// swaps, so each player had his own stamp counter and his own bone memory at the same address: a stamp player 2's draw
		// had set could come up again in player 1's next draw, which then took bones from player 1's memory at an offset player
		// 2 had filled. One sequence for both draws: player 2's draw continues from the stamp player 1's draw used, player 1's
		// next draw from player 2's.
		constexpr std::uintptr_t SKEL_TIME_STAMP = 0x86954C;
		int skelStampP1 = 0, skelStampP2Own = 0, skelStampP2 = 0;

		// The stamp also moves on at each swap (seen as a soldier stretched across player 1's half in bog_a): CG_UpdateViewOffset
		// raises it only after CG_ProcessSnapshots, and Ragdoll_Update (Com_Frame, after SCR_UpdateScreen) runs after both
		// draws. With the stamp of the other player's draw a model that draw had skinned still counted as up to date there,
		// but its bones are in the other player's skelMemory (the same address now holds this player's) and relative to the
		// other player's view offset: a soldier dying in player 2's view got the first pose and speed of his ragdoll from
		// other models' bones and flew apart. coop_split_skelfresh 0: as before.
		Game::dvar_s* coop_split_skelfresh = nullptr;

		void SetSkelStamp(int stamp)
		{
			if (coop_split_skelfresh && coop_split_skelfresh->current.enabled && !++stamp) // (0: no skeleton)
				stamp = 1;
			*reinterpret_cast<int*>(SKEL_TIME_STAMP) = stamp;
		}

		// QA: ragdolls whose bones lie far apart. ragdollBodies 0xFC6398: 32 x 0x9D4; references +0, dobj (entity) +8, state
		// +0x24 (3: its pose and speed are taken), numBones +0x34, curOrientationBuffer +0x2F0, boneOrientations +0x2F4: 2 x 23 x
		// 0x20, the origin first.
		std::uint32_t ragdollsSeen = 0;  // bit: that body has been counted
		std::uint32_t ragdollsApart = 0; // bit: and its bones were more than 150 units apart
		int ragdollCount = 0, ragdollApartCount = 0;

		void CheckRagdolls()
		{
			for (int i = 0; i < 32; ++i)
			{
				const auto* body = reinterpret_cast<const std::uint8_t*>(0xFC6398 + i * 0x9D4);
				const std::uint32_t bit = 1u << i;
				const int state = *reinterpret_cast<const int*>(body + 0x24);
				if (*reinterpret_cast<const int*>(body) <= 0 || state < 3)
				{
					ragdollsSeen &= ~bit;
					ragdollsApart &= ~bit;
					continue;
				}
				if (!(ragdollsSeen & bit))
				{
					ragdollsSeen |= bit;
					++ragdollCount;
				}
				const int bones = *reinterpret_cast<const int*>(body + 0x34);
				const int buffer = *reinterpret_cast<const int*>(body + 0x2F0) & 1;
				const auto origin = [&](int bone) { return reinterpret_cast<const float*>(body + 0x2F4 + (buffer * 23 + bone) * 0x20); };
				float apart = 0.0f;
				bool torn = false;
				for (int b = 1; b < bones && b < 23; ++b)
				{
					const float* o = origin(b);
					const float* root = origin(0);
					const float d = std::sqrt((o[0] - root[0]) * (o[0] - root[0]) + (o[1] - root[1]) * (o[1] - root[1]) +
						(o[2] - root[2]) * (o[2] - root[2]));
					apart = (std::max)(apart, d);
					torn |= !(d <= 150.0f); // (a NaN too)
				}
				if (torn && !(ragdollsApart & bit))
				{
					ragdollsApart |= bit;
					if (ragdollApartCount++ < 16)
						Coop::Log("split: the ragdoll of entity %d is torn apart: its bones %.0f units apart (state %d, first bone at %.0f "
							"%.0f %.0f)", *reinterpret_cast<const int*>(body + 8), apart, state, origin(0)[0], origin(0)[1], origin(0)[2]);
				}
			}
		}

		// Entity models both cgames share (seen as player 2's body drawn as a long thin streak in player 1's half, and gone
		// from his view after the split, sb8/sb10): the client DObjs (clientObjMap 0xFC2C30) are one table for both cgames,
		// cloned from the server's when the server's changes (CG_SetNextSnap; no clone else). CG_TransitionSnapshot frees the
		// DObj and its anim tree of every entity that left the snapshot (0x42BADC..0x42BCAB, entity in EBX). Player 2's
		// cgame never gets his own body (left out of his snapshots) and started from player 1's context, so his first
		// snapshot freed the body player 1 sees, and nothing cloned it again. While the split draws, an entity that left one
		// player's snapshot but is still in use on the server keeps its DObj (the other player may draw it); a freed entity
		// is freed as before.
		int dobjFreesKept = 0;
		bool modelsOld = false; // QA: "coop_qa_cells oldmodels", with the models lost at each new entity

		bool __cdecl KeepSharedDObj(int entnum)
		{
			if (!splitDrawing || entnum < 0 || entnum >= 0x880 || !Coop::Entity(entnum)[0xA8])
				return false;
			if (!*reinterpret_cast<const std::uint16_t*>(0xFC2C30 + entnum * 2))
				return false;
			if (dobjFreesKept++ < 8)
				Coop::Log("split: entity %d left player %d's snapshot but is in use: its model is kept for the other view", entnum,
					context + 1);
			return true;
		}

		void __declspec(naked) LeftSnapshotFree_Stub()
		{
			// replaces MOV EAX,[EBP+8] / LEA EAX,[EAX+EAX*8] / SHL EAX,8 (the clientObjMap index of localClientNum, EBX)
			__asm
			{
				pushad
				push ebx
				call KeepSharedDObj
				add esp, 4
				test al, al
				popad
				jnz keep
				mov eax, dword ptr [ebp + 8]
				lea eax, [eax + eax * 8]
				shl eax, 8
				push 0x42BAE5
				retn
			keep:
				push 0x42BCAB
				retn
			}
		}

		// Models lost at each new entity (0.1.0-beta: enemies nobody could see, late in a level; a level restart brought them
		// back): CG_CreateNextSnap clones the server's model of every entity its snapshot sees for the first time (0x42B67D; the
		// clone waits in clientObjMapBuffered 0xFC1920 until CG_SetNextSnap takes it). Both players' snapshots see each new entity
		// once, so player 2's cloned it a second time over player 1's clone, and the model and its animation tree stayed taken
		// for good. The engine has 112 trees for actors and corpses (G_AllocAnimClientTree 0x477910): once they were gone, a
		// new actor got no client model at all. Now an entity whose client model is up to date (serverDObjDirty 0xFC2B20) is not
		// cloned again, and a model that is written over is freed first.
		int clonesSpared = 0, staleModelsFreed = 0;

		void FreeModel(std::uint16_t* slot)
		{
			const int index = *slot;
			if (index <= 0 || index >= 2048)
				return;
			const std::uint32_t dobj = 0xF8F918 + index * 100;
			const std::uint32_t tree = *reinterpret_cast<const std::uint32_t*>(dobj);
			*slot = 0;
			++*reinterpret_cast<int*>(0xFC1918); // objFreeCount
			*reinterpret_cast<std::uint8_t*>(0xF8F118 + index) = 0;
			const auto* trees = reinterpret_cast<const std::uint32_t*>(0xE3AA40);
			const bool actors = std::find(trees, trees + 112, tree) != trees + 112;
			++staleModelsFreed;
			__asm
			{
				pushad
				mov esi, dobj
				mov eax, 0x598E80 // DObjFree
				call eax
				popad
			}
			if (!tree)
				return;
			if (actors)
			{
				__asm
				{
					pushad
					mov esi, tree
					mov eax, 0x477970 // G_FreeAnimClientTree
					call eax
					popad
				}
			}
			else
			{
				__asm
				{
					pushad
					mov eax, tree
					mov ecx, 0x535D90 // Com_XAnimFreeSmallTree
					call ecx
					popad
				}
			}
		}

		bool __cdecl SpareClone(const std::uint8_t* cent, int newEntity)
		{
			const int entnum = *reinterpret_cast<const std::uint16_t*>(cent + 0x13E);
			if (entnum >= 0x880)
				return false;
			auto* buffered = reinterpret_cast<std::uint16_t*>(0xFC1920) + entnum;
			const bool dirty = *reinterpret_cast<const std::uint8_t*>(0xFC2B20 + (entnum >> 3)) & (1 << (entnum & 7));
			if (newEntity && context1Valid && !dirty && !modelsOld &&
				(*buffered || *reinterpret_cast<const std::uint16_t*>(0xFC2C30 + entnum * 2)))
			{
				++clonesSpared;
				return true;
			}
			if (!modelsOld)
				FreeModel(buffered);
			return false;
		}

		// CG_CreateNextSnap's two calls of CG_DObjCloneToBuffer 0x42B0C0 (EAX the server's animation tree, [esp+4] the local client,
		// [esp+8] the centity; 1 when cloned)
		void __declspec(naked) CloneChanged_Stub()
		{
			__asm
			{
				pushad
				push 0
				push dword ptr [esp + 0x2C]
				call SpareClone
				add esp, 8
				popad
				push 0x42B0C0
				retn
			}
		}

		void __declspec(naked) CloneNew_Stub()
		{
			__asm
			{
				pushad
				push 1
				push dword ptr [esp + 0x2C]
				call SpareClone
				add esp, 8
				test al, al
				popad
				jnz spare
				push 0x42B0C0
				retn
			spare:
				xor eax, eax
				retn
			}
		}

		void __cdecl FreeStaleModel(int entnum)
		{
			if (entnum >= 0 && entnum < 0x900 && !modelsOld)
				FreeModel(reinterpret_cast<std::uint16_t*>(0xFC2C30) + entnum);
		}

		void __declspec(naked) TakeNewModel_Stub()
		{
			// replaces MOV [ESI*2 + clientObjMap],AX (a new entity's model out of the buffer, CG_SetNextSnap)
			__asm
			{
				pushad
				push esi
				call FreeStaleModel
				add esp, 4
				popad
				mov word ptr [esi * 2 + 0xFC2C30], ax
				retn
			}
		}

		// The renderer's list of the map cells each entity stands in (GfxWorld +0xFC, one bit per entity and cell; R_LinkDObjEntity)
		// is one for both cgames, and the list decides what a view draws. CG_ProcessNextSnap (0x42BCD0) takes the entities that
		// left the snapshot out of it, and an entity goes back in only when it moves 16 units (CG_SetCEntityPose's origin array,
		// one for both as well): a man who stands still (a machine gunner in his window) and left one player's snapshot was
		// invisible to the other from then on (0.1.0-beta: shots from nobody). While the split draws, an entity in the other
		// player's snapshot stays in: a view that has no such entity in its own snapshot draws nothing for it anyway, and when it
		// leaves the other one's too it is taken out then.
		int cellLinksKept = 0;
		bool cellLinksOld = false; // QA: "coop_qa_cells old", without the fix

		// the snapshot of the player whose client state is not live (cg.nextSnap, in the memory the context swap swaps)
		const std::uint8_t* OtherSnapshot()
		{
			const auto* held = Context1Ptr(0x6FA5B8);
			const auto at = held ? *reinterpret_cast<const std::uintptr_t*>(held) : 0;
			if (!at)
				return nullptr;
			const auto* snap = Context1Ptr(at);
			return snap ? snap : reinterpret_cast<const std::uint8_t*>(at);
		}

		bool __cdecl KeepCellLinks(int entnum)
		{
			if (!splitDrawing || !context1Valid || cellLinksOld)
				return false;
			const auto* snap = OtherSnapshot();
			if (!snap)
				return false;
			const int count = std::min(*reinterpret_cast<const int*>(snap + 0xB2E0), 0x800);
			const auto* nums = reinterpret_cast<const int*>(snap + 0xB2E4);
			for (int i = 0; i < count; ++i)
			{
				if (nums[i] != entnum)
					continue;
				++cellLinksKept;
				return true;
			}
			return false;
		}

		void __declspec(naked) CellUnlink_Stub()
		{
			// replaces CALL 0x5EAA60 (the cells' list, EAX = the local client, ECX = ESI = the entity); the two calls after it take the
			// entity out of the lights' lists and of the collision world
			__asm
			{
				pushad
				push esi
				call KeepCellLinks
				add esp, 4
				test al, al
				popad
				jnz keep
				push 0x5EAA60
				retn
			keep:
				add esp, 4
				push 0x42BD00
				retn
			}
		}

		// QA: the actors of each player's snapshot that stand in no cell of the map (no view draws them)
		void CellsStatus()
		{
			const auto* world = *reinterpret_cast<std::uint8_t* const*>(0x1623EA0);
			if (!world)
				return;
			const int cells = *reinterpret_cast<const int*>(world + 0xF0);
			const auto* bits = *reinterpret_cast<const std::uint8_t* const*>(world + 0xFC);
			for (int player = 0; player < 2; ++player)
			{
				if (player == 1 && !context1Valid)
					break;
				const bool other = player != context;
				const auto* snap = other ? OtherSnapshot() : *reinterpret_cast<const std::uint8_t* const*>(0x6FA5B8);
				if (!snap)
					continue;
				const int count = *reinterpret_cast<const int*>(snap + 0xB2E0);
				int actors = 0, nowhere = 0, first = -1;
				for (int i = 0; i < count && i < 0x800; ++i)
				{
					const int ent = *reinterpret_cast<const int*>(snap + 0xB2E4 + 4 * i);
					if (ent < 0 || ent >= 0x880 || !Coop::Entity(ent)[0xA8])
						continue;
					const auto* cent = (other ? Context1Ptr(0x72B6E8) : reinterpret_cast<const std::uint8_t*>(0x72B6E8)) + ent * 0x180;
					if (cent[0x16F] != 14) // ET_ACTOR
						continue;
					++actors;
					bool linked = false;
					for (int c = 0; c < cells && !linked; ++c)
						linked = (*reinterpret_cast<const std::uint32_t*>(bits + c * 0x200 + (ent >> 5) * 4) & (0x80000000u >> (ent & 31))) != 0;
					if (!linked && nowhere++ == 0)
						first = ent;
				}
				Coop::Log("cells: player %d's snapshot has %d actors, %d of them in no cell (first %d); links kept %d", player + 1, actors, nowhere,
					first, cellLinksKept);
			}
			// the client's 112 animation trees of actors (G_AllocAnimClientTree 0x477910) and the models' table: what no entity's
			// client model uses is lost
			int trees = 0, models = 0, lostTrees = 0, lostModels = 0, waiting = 0, without = 0;
			std::vector<bool> used(2048);
			const auto use = [&](std::uintptr_t map, int size)
			{
				for (int e = 0; e < size; ++e)
					used[reinterpret_cast<const std::uint16_t*>(map)[e] & 2047] = true;
			};
			use(0xF8E018, 0x880); // the server's, the client's, the client's that wait for their snapshot
			use(0xFC2C30, 0x900);
			use(0xFC1920, 0x900);
			for (int i = 0; i < 112; ++i)
			{
				if (!*reinterpret_cast<const std::uint8_t*>(0xE3AC00 + i))
					continue;
				++trees;
				const auto tree = reinterpret_cast<const std::uint32_t*>(0xE3AA40)[i];
				bool found = false;
				for (int m = 1; m < 2048 && !found; ++m)
					found = used[m] && *reinterpret_cast<const std::uint32_t*>(0xF8F918 + m * 100) == tree;
				lostTrees += !found;
			}
			for (int i = 1; i < 2048; ++i)
			{
				const bool taken = *reinterpret_cast<const std::uint8_t*>(0xF8F118 + i) != 0;
				models += taken;
				lostModels += taken && !used[i];
			}
			for (int e = 0; e < 0x900; ++e)
				waiting += *reinterpret_cast<const std::uint16_t*>(0xFC1920 + e * 2) != 0;
			const auto* snap = *reinterpret_cast<const std::uint8_t* const*>(0x6FA5B8);
			for (int i = 0; snap && i < *reinterpret_cast<const int*>(snap + 0xB2E0); ++i)
			{
				const int ent = *reinterpret_cast<const int*>(snap + 0xB2E4 + 4 * i);
				const int type = *reinterpret_cast<const std::uint8_t*>(0x72B6E8 + ent * 0x180 + 0xC8);
				if ((type == 14 || type == 16) && !*reinterpret_cast<const std::uint16_t*>(0xFC2C30 + ent * 2))
					++without;
			}
			Coop::Log("cells: %d of 112 actors' animation trees in use (%d lost), %d models (%d lost, %d waiting); actors and corpses without a "
				"model: %d; second clones spared %d, overwritten models freed %d", trees, lostTrees, models, lostModels, waiting, without,
				clonesSpared, staleModelsFreed);
		}

		int drawView = 0; // the view being drawn in the split screen: 0 top, 1 bottom

		// Overlay per view (the other player's nickname over his head, the downed and revive texts): CoopNet draws them once over the
		// whole screen (Branding's version text hook), from player 1's side and with the whole screen's placement (the nickname
		// fell below player 2's head in the top half, none over player 1's in the bottom half). In a split frame each view's cgame
		// draw adds them to its own 2D list for its own player, with its half's placement: CL_CGameRendering's call of
		// R_AddCmdEndOfList (0x447715 -> 0x5DB090) closes that list.
		bool twoViewsDrawn = false; // this frame drew player 2's own view (the whole-screen overlay leaves those texts out)

		// RC_SET_VIEWPORT into the view's 2D list (R_AddCmdSetViewportValues, which this exe has inlined; the list as
		// R_AddCmdEndOfList 0x5DB090 writes it: commands, used, used by the critical ones, the last one)
		bool AddViewportCommand(int x, int y, int w, int h)
		{
			constexpr int SIZE = 20;
			auto* list = *reinterpret_cast<int**>(0x1621DFC);
			if (!list || *reinterpret_cast<const int*>(0x1621DF4) - list[1] < SIZE)
				return false;
			auto* cmd = reinterpret_cast<int*>(list[0] + list[1]);
			list[1] += SIZE;
			list[2] += SIZE;
			list[3] = reinterpret_cast<int>(cmd);
			cmd[0] = 5 | (SIZE << 16);
			cmd[1] = x;
			cmd[2] = y;
			cmd[3] = w;
			cmd[4] = h;
			return true;
		}

		// the picture outside the two boxes black, after both views (the last thing in the second one's 2D list)
		void BlackAroundBoxes()
		{
			const int w = *reinterpret_cast<const int*>(0x85BCA4), h = *reinterpret_cast<const int*>(0x85BCA8); // cls.vidConfig display size
			auto* const white = Game::cgMedia->whiteMaterial;
			int top[4], bottom[4];
			ViewRect(0, w, h, top);
			ViewRect(1, w, h, bottom);
			if (!white || !AddViewportCommand(0, 0, w, h))
				return;
			float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
			const auto fill = [&](int x0, int y0, int x1, int y1)
			{
				if (x1 > x0 && y1 > y0)
					Game::R_AddCmdDrawStretchPic(white, static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1 - x0),
						static_cast<float>(y1 - y0), 0.0f, 0.0f, 1.0f, 1.0f, black);
			};
			fill(top[0] + top[2], 0, w, top[1] + top[3]);       // right of the top box
			fill(0, top[1] + top[3], w, bottom[1]);             // between them
			fill(0, bottom[1], bottom[0], h);                   // left of the bottom box
			fill(bottom[0], bottom[1] + bottom[3], w, h);       // (a row the rounding left)
		}

		void __cdecl ViewOverlay()
		{
			if (splitDrawing && Player2Ready())
			{
				// the name tag and the downed texts map the world to this half with realViewportSize; it was 0 here (dl7: the tag
				// at the half's top left corner, "place size 0 0"), so it is set from the half's own size first
				auto* p = reinterpret_cast<Placement*>(SCR_PLACE_VIEW);
				static bool logged = false;
				if (!logged && (p->realViewportSize[0] != viewSize[0] || p->realViewportSize[1] != viewSize[1]))
				{
					logged = true;
					Coop::Log("split: the view placement's viewport size was %g x %g at the overlay; %g x %g", p->realViewportSize[0],
						p->realViewportSize[1], viewSize[0], viewSize[1]);
				}
				p->realViewportSize[0] = viewSize[0];
				p->realViewportSize[1] = viewSize[1];
				// the downed / revive texts (100 units under the centre, top-aligned) with the half's own scale, as the scripted HUD
				// elements: with the HUD's 1.5x they fell below the half (dls: not seen; dls2: drawn, all conditions met)
				Placement plain = plainPlacement;
				plain.realViewportSize[0] = viewSize[0];
				plain.realViewportSize[1] = viewSize[1];
				CoopNet::DrawViewOverlay(context, reinterpret_cast<Game::ScreenPlacement*>(SCR_PLACE_VIEW),
					placementScaled ? reinterpret_cast<Game::ScreenPlacement*>(&plain) : nullptr);
			}
			if (splitDrawing && boxes && drawView == 1)
				BlackAroundBoxes();
		}

		void __declspec(naked) EndOfList_Stub()
		{
			__asm
			{
				pushad
				call ViewOverlay
				popad
				push 0x5DB090
				retn
			}
		}

		// The menus (the pause menu, the objectives, the options) once over the whole picture. CL_CGameRendering (0x4476A0) draws
		// them itself when a menu has the keys (KEYCATCH_UI: UI_Refresh 0x565360, called at 0x447710, into the view's 2D list),
		// so with two views each half had the pause menu at half size, its map cut. In a split frame the views leave it out, and
		// SCR_UpdateFrame's screen field (0x447730, called at 0x447872 with "the cgame drew") is told nothing drew: it calls
		// UI_Refresh itself, as on the main menu, into the frame's shared 2D list over the whole screen.
		bool uiLeftOut = false;

		void __cdecl ViewUiRefresh()
		{
			if (splitDrawing)
			{
				uiLeftOut = true;
				return;
			}
			Utils::Hook::Call<void()>(0x565360)();
		}

		// The cgame paints its own menu context too (CG_Draw2D: Menu_PaintAll 0x5716A0 with ESI = cgDC 0x6F65E0, called at
		// 0x411107), and while the pause menu is open that context paints it as well: in single player both copies sit on the
		// same spot (the menu's darkening twice: shot 0745), in a split frame each half got one more copy with its own half's
		// placement (smaller, under the real menu: the squeezed copies of the pause menu, shot 0736). While a menu has the keys,
		// the halves leave the cgame's menus out, and the screen field paints them once over the whole screen right before its
		// UI_Refresh (calls at 0x4477E1 and 0x44780D), as single player has them.
		int cgMenusLeftOut = 0;
		bool cgMenusSkipped = false; // this frame's halves left the cgame's menus out
		bool cgMenusOnce = false;    // the screen field paints them once

		// Full-screen overlays of the cgame's menus, the gas mask (hud.menu's FacemaskOverlay: an item 854 x 480 virtual units
		// centred on the 640-wide screen, so it covers a 16:9 screen): in a half four times as wide as high its 854 units covered
		// only the middle of the half (tour shot 0572). While the halves draw, an item wider than the 640-unit screen and as high
		// as it gets the whole half (0 0 640 x 480, FULLSCREEN both ways, which the HUD scale leaves alone; with only the
		// horizontal one the mask hung above its half, its lower edge at three quarters of it: Blaze's report); for the whole
		// screen it has its own rectangle back. On a screen wider than 16:9 the mask ended at 16:9 as well, a hard edge with the clear
		// world beside it: there it gets the whole screen the same way.
		// The Javelin's sight (WeaponJavelinHud) has its picture as wide (WeaponJavelinBG), but with a window in it and lamps on its
		// buttons, items of their own: stretched, the lamps stood beside the buttons (a half had it so). It keeps its shape, and the
		// picture's outermost strip goes on to the edges of the screen or the half (BeginMenu); in a half it is drawn with the half's
		// own scale, not the HUD's, which was too high for the half.
		struct WideItem
		{
			Game::itemDef_s* item;
			Game::rectDef_s rect;       // the item's place on the screen (Menu_Paint's Item_SetScreenCoords: rectClient + the menu's place)
			Game::rectDef_s rectClient; // its place in the menu file
		};
		std::vector<WideItem> wideItems;
		Game::itemDef_s* sightPicture = nullptr; // WeaponJavelinBG
		const Game::menuDef_t* sightMenu = nullptr;
		int wideMenuCount = -1;
		void* wideMenu0 = nullptr;
		bool wideFitted = false;

		void FitWideItems(bool fit)
		{
			auto& dc = *reinterpret_cast<Game::UiContext*>(0x6F65E0); // cgDC
			// A level's HUD menus load at the same place as the last level's (the same count, the same first menu): then the items
			// kept here no longer have the rectangles this left them with, and they are found again (a level that began while they
			// were fitted kept them as they were, and the next "give back" wrote old rectangles into whatever item was there)
			bool stale = sightPicture && !(sightPicture->window.rect.w > 640.5f); // (the sight's picture is never changed)
			for (const WideItem& w : wideItems)
			{
				const Game::rectDef_s& r = w.item->window.rect;
				if (wideFitted ? !(r.x == 0.0f && r.y == 0.0f && r.w == 640.0f && r.h == 480.0f && r.horzAlign == 4 && r.vertAlign == 4)
					: std::memcmp(&r, &w.rect, sizeof(r)) != 0)
				{
					stale = true;
					break;
				}
			}
			if (stale || dc.menuCount != wideMenuCount || dc.Menus[0] != wideMenu0)
			{
				// the HUD menus were loaded again: the old items are gone, nothing to give back
				wideItems.clear();
				sightPicture = nullptr;
				wideFitted = false;
				wideMenuCount = dc.menuCount;
				wideMenu0 = dc.Menus[0];
				for (int m = 0; m < dc.menuCount && m < 640; m++)
				{
					Game::menuDef_t* menu = dc.Menus[m];
					if (!menu || !menu->items)
						continue;
					for (int i = 0; i < menu->itemCount; i++)
					{
						Game::itemDef_s* item = menu->items[i];
						if (!item)
							continue;
						const Game::rectDef_s& r = item->window.rect;
						if (r.w > 640.5f && r.h >= 479.5f && r.horzAlign != 4)
						{
							if (menu->window.name && !_stricmp(menu->window.name, "WeaponJavelinHud"))
							{
								sightPicture = item;
								sightMenu = menu;
								continue;
							}
							wideItems.push_back({ item, r, item->window.rectClient });
							Coop::Log("split: wide overlay %s item %d (%g %g %g x %g, align %d %d) gets the whole half or wide screen", menu->window.name ? menu->window.name : "?",
								i, r.x, r.y, r.w, r.h, r.horzAlign, r.vertAlign);
						}
					}
				}
			}
			if (fit == wideFitted)
				return;
			for (WideItem& w : wideItems)
			{
				Game::rectDef_s& r = w.item->window.rect;
				Game::rectDef_s& c = w.item->window.rectClient;
				if (fit)
				{
					c.x = w.rectClient.x - w.rect.x; // the screen's left edge once the menu's place is added
					c.w = 640.0f;
					c.horzAlign = 4;
					c.y = w.rectClient.y - w.rect.y;
					c.h = 480.0f;
					c.vertAlign = 4;
					r.x = r.y = 0.0f;
					r.w = 640.0f;
					r.h = 480.0f;
					r.horzAlign = r.vertAlign = 4;
				}
				else
				{
					c = w.rectClient;
					r = w.rect;
				}
			}
			wideFitted = fit;
		}

		// the size of the picture the cgame's menus are painted on: the half, or the screen
		void PaintSize(float& width, float& height)
		{
			width = splitDrawing ? viewSize[0] : static_cast<float>(*reinterpret_cast<const int*>(0x85BCA4)); // cls.vidConfig display size
			height = splitDrawing ? viewSize[1] : static_cast<float>(*reinterpret_cast<const int*>(0x85BCA8));
		}

		void FitForPicture()
		{
			float width, height;
			PaintSize(width, height);
			FitWideItems(splitDrawing || CoopDisplay::WiderThan16x9(width, height) > 1.0f);
		}

		// The Javelin's sight, right before and after Menu_PaintAll paints its menu (every other menu keeps the placement it has)
		void __cdecl BeginPlainView();
		void __cdecl EndPlainView();
		bool sightPlain = false;

		void __cdecl BeginMenu(const Game::menuDef_t* menu)
		{
			sightPlain = false;
			if (!sightPicture || menu != sightMenu || !Utils::Hook::Call<bool()>(0x430980)()) // CG_JavelinADS
				return;
			float width, height;
			PaintSize(width, height);
			const float shaped = width / CoopDisplay::WiderThan16x9(width, height), side = std::ceil((width - shaped) * 0.5f);
			if (side >= 1.0f && sightPicture->window.background)
			{
				// the first button begins at 0.15 of the picture's width: the strip outside it, mirrored so that no seam shows
				const float strip = (std::min)(side / shaped, 0.13f);
				float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
				Game::R_AddCmdDrawStretchPic(sightPicture->window.background, 0.0f, 0.0f, side, height, strip, 0.0f, 0.0f, 1.0f, white);
				Game::R_AddCmdDrawStretchPic(sightPicture->window.background, width - side, 0.0f, side, height, 1.0f, 0.0f, 1.0f - strip, 1.0f, white);
			}
			if (splitDrawing)
			{
				BeginPlainView();
				sightPlain = true;
			}
		}

		void __cdecl EndMenu()
		{
			if (sightPlain)
				EndPlainView();
			sightPlain = false;
		}

		// replaces the call at 0x571773: Menu_Paint 0x571370 (the menu in EDI, the context on the stack; AL: it was painted)
		void __declspec(naked) MenuPaint_Stub()
		{
			__asm
			{
				pushad
				push edi
				call BeginMenu
				add esp, 4
				popad
				push dword ptr [esp + 4]
				mov eax, 0x571370
				call eax
				add esp, 4
				pushad
				call EndMenu
				popad
				retn
			}
		}

		bool __cdecl CgMenusLeaveOut()
		{
			FitForPicture();
			if (!splitDrawing || !Game::Key_IsCatcherActive(Game::KEYCATCH_UI))
				return false;
			cgMenusLeftOut++;
			cgMenusSkipped = true;
			return true;
		}

		void __declspec(naked) CgMenus_Stub()
		{
			__asm
			{
				pushad
				call CgMenusLeaveOut
				test al, al
				popad
				jnz skip
				push 0x5716A0
				retn
			skip:
				retn
			}
		}

		void __cdecl ScreenUiRefresh()
		{
			if (cgMenusOnce)
			{
				cgMenusOnce = false;
				FitForPicture();
				__asm
				{
					pushad
					mov esi, 0x6F65E0
					mov eax, 0x5716A0
					call eax
					popad
				}
			}
			Utils::Hook::Call<void()>(0x565360)();
		}

		void __cdecl ScreenField(int cgameDrew)
		{
			const bool ui = uiLeftOut;
			uiLeftOut = false;
			cgMenusOnce = cgMenusSkipped;
			cgMenusSkipped = false;
			// (through the Scheduler: its own hook of this call, RenderFrameStub, ran the renderer pipeline (toasts, DevGui, the
			// native cursor); this one, installed after it, replaced it and the pipeline stopped from 12-10 on)
			Scheduler::RenderFrame(ui ? 0 : cgameDrew);
			cgMenusOnce = false;
		}

		// The intro's title lines once over the whole picture (MW2 Enhanced's exp11titles, the owner there: one copy at single
		// player's size and place). The co-op patch of maps/_introscreen.gsc gives the title elements (the corner lines, the
		// centred lines, the date line) the sort 1.0078125 instead of 1 as a marker. Each half's 2D is placed relative to its own
		// half and clipped to it, so DrawSingleHudElem2d (0x41C980: EDI the element, the local client on the stack; its one call
		// in CG_Draw2dHudElems 0x41CC2D) draws a marked element in both halves with the whole screen's placement (no HUD scale),
		// player 2's copy 240 virtual units up (half the screen at the whole screen's height / 480): each half shows its part of
		// the one layout. Before, each half had the whole title at half size. (The console's boxes would cut the one layout: there
		// each has the whole title, at its own size.)
		constexpr float TITLE_SORT = 1.0078125f;

		void DrawHudElem(int localClient, const Game::hudelem_s* elem)
		{
			const Game::hudelem_s* draw = elem;
			Game::hudelem_s copy;
			std::uint8_t saved[sizeof(Placement)];
			const bool title = splitDrawing && !boxes && elem && elem->sort == TITLE_SORT;
			const bool plain = splitDrawing && !title && placementScaled;
			if (plain)
				std::memcpy(reinterpret_cast<void*>(SCR_PLACE_VIEW), &plainPlacement, sizeof(Placement));
			if (title)
			{
				std::memcpy(saved, reinterpret_cast<const void*>(SCR_PLACE_VIEW), sizeof(saved));
				// the whole screen's placement for this element only (not SetViewPlacement: the half's plain and scaled copies stay)
				Utils::Hook::Call<void(void*, float, float, float, float)>(0x448B70)(reinterpret_cast<void*>(SCR_PLACE_VIEW), 0.0f, 0.0f,
					static_cast<float>(*reinterpret_cast<int*>(0x85BCA4)), static_cast<float>(*reinterpret_cast<int*>(0x85BCA8)));
				if (drawView == 1)
				{
					copy = *elem;
					copy.y -= 240.0f;
					copy.fromY -= 240.0f;
					draw = &copy;
				}
			}
			__asm
			{
				push edi
				mov edi, draw
				push localClient
				mov eax, 0x41C980
				call eax
				add esp, 4
				pop edi
				ASM_CALL_LOSES_SSE // (the saved placement was held in xmm0-xmm3)
			}
			if (title)
				std::memcpy(reinterpret_cast<void*>(SCR_PLACE_VIEW), saved, sizeof(saved));
			if (plain)
				std::memcpy(reinterpret_cast<void*>(SCR_PLACE_VIEW), &scaledPlacement, sizeof(Placement));
		}

		// The crosshair (CG_DrawCrosshair 0x413DE0: the spread, a scope's picture) and the friendly fire icon (0x40FE10) are
		// measured on the view, 480 units its height: with the HUD's 1.5x a scope was cut off above and below and the spread was
		// drawn half as wide again as it is; the icon took the whole screen's placement (scrPlaceFull 0x8F8C68) and stood at the
		// split line. Both with the half's own, unscaled placement.
		constexpr std::uintptr_t SCR_PLACE_FULL = 0x8F8C68;
		std::uint8_t viewPlacement[sizeof(Placement)], fullPlacement[sizeof(Placement)];
		bool plainView = false;

		void __cdecl BeginPlainView()
		{
			plainView = splitDrawing;
			if (!plainView)
				return;
			std::memcpy(viewPlacement, reinterpret_cast<const void*>(SCR_PLACE_VIEW), sizeof(Placement));
			std::memcpy(fullPlacement, reinterpret_cast<const void*>(SCR_PLACE_FULL), sizeof(Placement));
			Placement plain = plainPlacement;
			plain.realViewportSize[0] = viewSize[0];
			plain.realViewportSize[1] = viewSize[1];
			std::memcpy(reinterpret_cast<void*>(SCR_PLACE_VIEW), &plain, sizeof(Placement));
			std::memcpy(reinterpret_cast<void*>(SCR_PLACE_FULL), &plain, sizeof(Placement));
		}

		void __cdecl EndPlainView()
		{
			if (!plainView)
				return;
			std::memcpy(reinterpret_cast<void*>(SCR_PLACE_VIEW), viewPlacement, sizeof(Placement));
			std::memcpy(reinterpret_cast<void*>(SCR_PLACE_FULL), fullPlacement, sizeof(Placement));
		}

		void __declspec(naked) Crosshair_Stub()
		{
			__asm
			{
				pushad
				call BeginPlainView
				popad
				push dword ptr [esp + 4] // the local client
				mov eax, 0x413DE0
				call eax
				add esp, 4
				pushad
				call EndPlainView
				popad
				retn
			}
		}

		void __declspec(naked) FriendlyIcon_Stub()
		{
			__asm
			{
				pushad
				call BeginPlainView
				popad
				mov eax, 0x40FE10 // (the cgame in EDX)
				call eax
				pushad
				call EndPlainView
				popad
				retn
			}
		}

		// The sound frame: the renderer runs one at the end of each scene of local client 0 (R_GenerateSortedDrawSurfs: CL_UpdateSound,
		// here inlined at 0x5D43B4), and both halves are his. A loop that only one player's view keeps up (his shell shock; a vehicle
		// only his snapshot has) was taken for ended in the other view's sound frame and began again in the next, every frame, and
		// the sounds of effects started off the main thread played twice (SND_PlayFXSounds leaves its list to SCR_UpdateFrame). MW2
		// Enhanced: one sound frame for one engine frame (snd_frame_hook). So the first view's is left out.
		int loopsEnded = 0; // QA: looping sounds a sound frame took for ended

		void __cdecl SceneFxSounds()
		{
			if (!CoopSplit::SoundFrameWaits())
				Utils::Hook::Call<void()>(0x5CC9A0)();
		}

		void __cdecl SceneLoopingSounds()
		{
			if (CoopSplit::SoundFrameWaits())
				return;
			if (splitDrawing && !*reinterpret_cast<const bool*>(0x14C30E2)) // (not paused)
			{
				const int looptime = *reinterpret_cast<const int*>(0x14C81B4);
				const auto ended = [&](int first, int count)
				{
					for (int i = first; i < first + count; ++i)
					{
						const auto alias = *reinterpret_cast<const std::uintptr_t*>(0x14C962C + i * 0x8C);
						if (alias && (*reinterpret_cast<const std::uint8_t*>(alias + 0x30) & 1) &&
							*reinterpret_cast<const int*>(0x14C962C + i * 0x8C - 0x38) != looptime)
							++loopsEnded;
					}
				};
				ended(0, *reinterpret_cast<const int*>(0x14CB2D0));  // 2D
				ended(8, *reinterpret_cast<const int*>(0x14CB2D4));  // 3D
				ended(40, *reinterpret_cast<const int*>(0x14CB2D8)); // streamed
			}
			Utils::Hook::Call<void()>(0x5CD810)();
		}

		// Shell shock: each player's draw without one ends the shock's sound (EndShellShockSound 0x42A740: the channel volumes
		// and the reverb are one for both), so the other player's was cut off every frame.
		constexpr std::uintptr_t SHOCK_START = 0x728DF0, SHOCK_DURATION = 0x728DF4, SHOCK_LOOP_END = 0x728DF8; // cg_s::shellshock

		void __cdecl EndShockSound()
		{
			const auto* start = context1Valid ? reinterpret_cast<const int*>(Context1Ptr(SHOCK_START)) : nullptr;
			const auto* duration = context1Valid ? reinterpret_cast<const int*>(Context1Ptr(SHOCK_DURATION)) : nullptr;
			const int time = *reinterpret_cast<const int*>(0x714B9C); // cg.time
			if (start && duration && *start && time >= *start && time < *start + *duration)
			{
				*reinterpret_cast<int*>(SHOCK_LOOP_END) = 0;
				return;
			}
			Utils::Hook::Call<void()>(0x42A740)();
		}

		__declspec(naked) void DrawHudElem_Stub()
		{
			__asm
			{
				push edi          // the element
				push [esp + 8]    // the local client (the caller's argument)
				call DrawHudElem
				add esp, 8
				retn
			}
		}

		// The fail screen's quote (CG_DrawDeadQuote 0x424650, ownerdraw 97; its one call at 0x424B7B, EAX = the item's rect, ECX = cg)
		// is laid out with the whole screen's placement (scrPlaceFull 0x8F8C68), so in player 1's half it stood where single player
		// has it, at its size; a long quote crosses the middle of the screen. Player 2's half (his cgame gets opendeadscreen /
		// closedeadscreen too) draws the same quote 240 virtual units up: each half shows its part of the one quote (MW2 Enhanced:
		// one quote for both, laid out for the whole screen, as the intro titles).
		// In the console's boxes each draws the whole quote with its own placement (BeginPlainView).
		Game::rectDef_s deadQuoteRect;
		std::uintptr_t deadQuoteReturn = 0, deadQuoteTarget = 0x424650;

		void __declspec(naked) DeadQuote_Stub()
		{
			__asm
			{
				cmp byte ptr [splitDrawing], 0
				je go
				cmp byte ptr [boxes], 0
				je halves
				pushad
				call BeginPlainView
				popad
				pop deadQuoteReturn // (it sees its stack arguments as from the call)
				call dword ptr [deadQuoteTarget]
				pushad
				call EndPlainView
				popad
				push deadQuoteReturn
				retn
			halves:
				cmp dword ptr [drawView], 1
				jne go
				push esi
				push edi
				push ecx
				mov esi, eax
				lea edi, deadQuoteRect
				mov ecx, 6
				rep movsd
				pop ecx
				pop edi
				pop esi
				lea eax, deadQuoteRect
				fld dword ptr [eax + 4]
				push 0xC3700000          // -240.0f
				fadd dword ptr [esp]
				add esp, 4
				fstp dword ptr [eax + 4]
			go:
				push 0x424650
				retn
			}
		}

		// Shell shock and flash bang screens per view. The cgame saves the screen (CG_DrawShellShockSavedScreenBlendBlurred and
		// ...Flashed: R_AddCmdSaveScreen 0x42A4A0, ESI = timer slot = localClientNum 0) and blends the saved screen back over
		// the view (R_AddCmdBlendSavedScreenShockBlurred 0x5DC420 / ...Flashed 0x5DC490) with the texture rectangle of the
		// whole screen (the view parameters 0,0,1,1 at 0x6E02B0). The PC resolve takes the whole target (RB_SaveScreenSectionCmd is
		// "not implemented on win32"), so in the split screen the bottom view blended the top view's picture into its half. While
		// the split draws, each view's commands take their own half of the saved picture and their own timer slot (MW2: timer
		// slot 1 for player 2, copy only the view's rectangle). One saved picture is shared: when both players are shocked at
		// once the bottom view's trail is its current frame (no ghost) and the top view's holds its last HUD.
		int shockCommands = 0;

		void __cdecl ShockCommand()
		{
			if (!splitDrawing)
				return;
			auto* list = *reinterpret_cast<std::uint8_t**>(0x1621DFC);
			auto* cmd = list ? *reinterpret_cast<std::uint8_t**>(list + 0xC) : nullptr; // the command just added
			if (!cmd)
				return;
			const auto type = *reinterpret_cast<std::uint16_t*>(cmd);
			const auto part = [](float* st0, float* dst) // s0, t0 and ds, dt: of the whole picture -> of this view's place in it
			{
				int r[4];
				ViewRect(drawView, 10000, 10000, r);
				for (int k = 0; k < 2; ++k)
				{
					const float size = static_cast<float>(r[2 + k]) / 10000.0f;
					st0[k] = static_cast<float>(r[k]) / 10000.0f + st0[k] * size;
					dst[k] *= size;
				}
			};
			if (type == 2) // RC_SAVE_SCREEN: screenTimerId
				*reinterpret_cast<int*>(cmd + 4) = drawView;
			else if (type == 0xF) // RC_BLEND_SAVED_SCREEN_BLURRED: fadeMsec, s0, t0, ds, dt, screenTimerId
			{
				part(reinterpret_cast<float*>(cmd + 0x8), reinterpret_cast<float*>(cmd + 0x10));
				*reinterpret_cast<int*>(cmd + 0x18) = drawView;
			}
			else if (type == 0x10) // RC_BLEND_SAVED_SCREEN_FLASHED: whiteout, screengrab, s0, t0, ds, dt
				part(reinterpret_cast<float*>(cmd + 0xC), reinterpret_cast<float*>(cmd + 0x14));
			else
				return;
			if (shockCommands++ < 6)
				Coop::Log("split: shell shock screen command %u in view %d", type, drawView + 1);
		}

		void __declspec(naked) SaveScreen_Stub()
		{
			// replaces CALL 0x42A4A0 (ESI = timer slot, no stack arguments)
			__asm
			{
				mov eax, 0x42A4A0
				call eax
				pushad
				call ShockCommand
				popad
				retn
			}
		}

		std::uintptr_t shockReturn = 0;
		std::uintptr_t shockTarget = 0;

		void __declspec(naked) BlendShock_Stub()
		{
			// replaces CALL 0x5DC420 / 0x5DC490 (stack arguments, caller cleans): the callee sees its arguments as from the call
			__asm
			{
				pop shockReturn
				call shockTarget
				pushad
				call ShockCommand
				popad
				push shockReturn
				retn
			}
		}

		void __declspec(naked) BlendBlurred_Stub()
		{
			__asm
			{
				mov shockTarget, 0x5DC420
				jmp BlendShock_Stub
			}
		}

		void __declspec(naked) BlendFlashed_Stub()
		{
			__asm
			{
				mov shockTarget, 0x5DC490
				jmp BlendShock_Stub
			}
		}

		void IssueRenderCommands(int type)
		{
			issueType = type;
			Utils::Hook::Call<void()>(R_ISSUE_RENDER_COMMANDS)();
			issueType = -1;
		}

		// What the split draw changed, for the error path: a Com_Error in a view's cgame frame (ERR_DROP and the rest leave it with a
		// longjmp) skipped the draw's end, so player 2's client state stayed live (context 1), the views' size and splitDrawing
		// stayed set, and the next level, split or not, ran with the hooks of player 2's frame (server frames deferred for good).
		struct DrawState
		{
			bool active = false;
			int fullWidth = 0, fullHeight = 0;
			float fullAspect = 0.0f;
			float screenWidth = 0.0f, screenHeight = 0.0f;
			bool gpadSet = false, gpadWas = false;
			DWORD thread = 0;
		} drawState;
		bool qaPlayer2Error = false; // QA: coop_qa_p2error, a Com_Error in player 2's next cgame frame

		int __cdecl CGameRendering()
		{
			const bool test = SplitOn();
			twoViewsDrawn = false;
			if (!test)
			{
				*reinterpret_cast<bool*>(SND_LISTENER1_ACTIVE) = false;
				return Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
			}
			fovScale = coop_split_fovscale ? coop_split_fovscale->current.value : 0.75f;
			splitDrawing = true;
			splitMicros = Micros();
			CheckRagdolls();

			auto* cgs = reinterpret_cast<int*>(CGS);
			auto* aspect = reinterpret_cast<float*>(CGS + 0x10);
			const int fullX = cgs[0], fullWidth = cgs[2], fullHeight = cgs[3];
			const float fullAspect = *aspect;
			boxes = coop_split_boxes && coop_split_boxes->current.enabled;
			int rect[2][4], shown[2][4]; // each view's place in the cgame's pixels, in the screen's
			ViewRect(0, fullWidth, fullHeight, rect[0]);
			ViewRect(1, fullWidth, fullHeight, rect[1]);
			const int half = rect[0][3];
			const auto place = [&](int view)
			{
				for (int k = 0; k < 4; ++k)
					cgs[k] = rect[view][k];
				cgs[0] += fullX;
				*aspect = !boxes ? fullAspect * 2.0f : fullAspect * (static_cast<float>(rect[view][2]) / static_cast<float>(fullWidth)) /
					(static_cast<float>(rect[view][3]) / static_cast<float>(fullHeight));
			};
			place(0);
			if (auto* device = Game::GetDevice())
				PatchClear(device);
			const float screenWidth = static_cast<float>(*reinterpret_cast<int*>(0x85BCA4)); // cls.vidConfig.displayWidth
			const float screenHeight = static_cast<float>(*reinterpret_cast<int*>(0x85BCA8));
			drawState = { true, fullWidth, fullHeight, fullAspect, screenWidth, screenHeight, false, false, GetCurrentThreadId() };
			for (int view = 0; view < 2; ++view)
				ViewRect(view, static_cast<int>(screenWidth), static_cast<int>(screenHeight), shown[view]);
			SetViewPlacement(static_cast<float>(boxes ? shown[0][2] : static_cast<int>(screenWidth)), static_cast<float>(half), HudScale());
			drawView = 0;
			const int drew = Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
			if (drew)
			{
				JitView(0);
				const auto* firstData = *reinterpret_cast<std::uint8_t**>(0x1621DEC);
				IssueRenderCommands(1); // BeginScene and player 1's 3D
				// wait until the render thread has drawn it: the second scene's front end rewrites per-frame culling and cache
				// state player 1's 3D still reads (MW2's exp11rtwait); R_SyncRenderThread 0x5DAD30 takes the device back
				Utils::Hook::Call<void()>(0x5DAD30)();
				// the hand-off unlocked the skinned vertex cache (R_UnlockSkinnedCache) and only R_BeginFrame locks it again:
				// without it the second view skins no model (no weapon, no actors). R_LockSkinnedCache 0x5DC750 when
				// gfxBuf.skinCache (0x1D35F55) is on, as R_BeginFrame does.
				if (*reinterpret_cast<volatile bool*>(0x1D35F55))
					Utils::Hook::Call<void()>(0x5DC750)();
				MeshFill(firstData, 0);
				drawView = 1;
				// the second view builds its scene again (R_ClearScene, entities, R_RenderScene): the first scene's entities point
				// into the frame data handed off with it. The QA test runs player 1's cgame draw once more in the bottom half.
				if (Player2Ready())
				{
					// player 2's own cgame frame in the bottom half (phase B)
					twoViewsDrawn = true;
					if (!context1Valid)
						InitContext1();
					const int serverTime = *reinterpret_cast<int*>(0x867090); // clients[0].serverTime (CL_SetCGameTime 0x4384D0)
					skelStampP1 = *reinterpret_cast<int*>(SKEL_TIME_STAMP);
					SwapContext();
					skelStampP2Own = *reinterpret_cast<int*>(SKEL_TIME_STAMP);
					SetSkelStamp(skelStampP1);
					// his clients[0].serverTime is set by nobody else: CL_CGameRendering hands it to CG_DrawActiveFrame as cg.time
					// (else his cgame time stays where his context was taken and his view stands still; MW2's p2time)
					*reinterpret_cast<int*>(0x867090) = serverTime;
					place(1);
					SetViewPlacement(static_cast<float>(boxes ? shown[1][2] : static_cast<int>(screenWidth)), static_cast<float>(rect[1][3]),
						HudScale());
					// his HUD as a pad player's (hud.menu's DPad_Console: the action slots round the d-pad picture, not the
					// keyboard's column of [5] [6] [7] [N]): gpad_in_use, player 1's device, reads true while his view draws
					const bool gpadWas = Dvars::gpad_in_use && Dvars::gpad_in_use->current.enabled;
					drawState.gpadWas = gpadWas;
					drawState.gpadSet = true;
					if (Dvars::gpad_in_use && Player2OnPad())
						Dvars::gpad_in_use->current.enabled = true;
					else if (Dvars::gpad_in_use && CoopInput::Player2Kbm()) // (his keyboard: the keyboard's slots, whatever player 1 holds)
						Dvars::gpad_in_use->current.enabled = false;
					if (qaPlayer2Error)
					{
						qaPlayer2Error = false;
						Game::Com_Error(1, "QA: an error in player 2's cgame frame (coop_qa_p2error)"); // ERR_DROP
					}
					Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
					JitView(1);
					if (Dvars::gpad_in_use)
						Dvars::gpad_in_use->current.enabled = gpadWas;
					drawState.gpadSet = false;
					WaitFrontendWorkers();
					MeshFill(*reinterpret_cast<std::uint8_t**>(0x1621DEC), 1);
					float view[3];
					std::memcpy(view, reinterpret_cast<const void*>(REFDEF_VIEWORG), sizeof(view));
					skelStampP2 = *reinterpret_cast<int*>(SKEL_TIME_STAMP);
					SwapContext();
					SetSkelStamp(skelStampP2);
					if (padPlayer.device >= 0 && p2Frames % 120 == 0)
					{
						const auto* ps2 = reinterpret_cast<const Game::playerState_s*>(Coop::GameClient(1));
						const auto* ps1 = reinterpret_cast<const Game::playerState_s*>(Coop::GameClient(0));
						Coop::LogQuiet("split: QA frame %d: player 2 at %.0f %.0f %.0f looks %.0f %.0f, weapon %u, pm_flags 0x%x, pad buttons 0x%x; "
							"weapon / state / ADS / eFlags / weapAnim: player 1 %u %d %.2f 0x%x 0x%x, player 2 %u %d %.2f 0x%x 0x%x; player 2's gun points %.0f %.0f, his cgame's weapon %d",
							p2Frames, ps2->origin[0], ps2->origin[1], ps2->origin[2], ps2->viewangles[0], ps2->viewangles[1], ps2->weapon,
							ps2->pm_flags, padPlayer.prev, ps1->weapon, ps1->weaponstate, ps1->fWeaponPosFrac, ps1->eFlags, ps1->weapAnim,
							ps2->weapon, ps2->weaponstate, ps2->fWeaponPosFrac, ps2->eFlags, ps2->weapAnim,
							*reinterpret_cast<const float*>(Coop::GameClient(1) + 0xB370), *reinterpret_cast<const float*>(Coop::GameClient(1) + 0xB374),
							*reinterpret_cast<const int*>(Context1Ptr(WEAPON_SELECT)));
					}
					if (p2Frames++ % 600 == 0)
					{
						const float* server = reinterpret_cast<const float*>(Coop::GameClient(1) + 0x1C); // his ps.origin on the server
						Coop::LogQuiet("split: QA frame %d: player 2's view from %.0f %.0f %.0f (he is at %.0f %.0f %.0f), his snapshots %d of "
							"%d server frames, his usercmds made %d, run %d (think calls skipped %d, server frames deferred %d, slices %d); "
							"animations taken over again in his snapshots: %d skipped, %d done (%d set back, by %.3f cycles in all), of his own models stepped %d; his own weapon models made %d, weapon effects placed %d; ragdolls %d, torn apart %d",
							p2Frames, view[0], view[1], view[2], server[0], server[1], server[2], p2Snapshots, serverFrames, p2Cmds,
							p2CmdsRun, p2RunSkipped, deferredFrames, slicesSkipped, transfersSkipped, transfersP2, transfersSetBack,
							transfersSetBackSum, ownAnimSteps, p2WeaponsMade, ownFxPlaced, ragdollCount, ragdollApartCount);
					}
				}
				else
				{
					*reinterpret_cast<bool*>(SND_LISTENER1_ACTIVE) = false;
					place(1);
					Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
				}
				splitFrame = true;
				if (splitFrames++ % 600 == 0)
				{
					const auto* l = reinterpret_cast<const float*>(0x14C8140);
					Coop::LogQuiet("split: QA frame %d: clears that needed the half's viewport %d, cgame menus left out under a menu %d, looping "
						"sounds taken for ended %d", splitFrames, clearViewportFixed, cgMenusLeftOut, loopsEnded);
					Coop::LogQuiet("split: QA frame %d: two views (top %d px, bottom %d px), second view patches %d, FOV x%.2f, "
						"listeners %d (%.0f %.0f %.0f) %d (%.0f %.0f %.0f), sounds started: player 1's cgame %d (player 2's entity events %d), "
						"player 2's %d (his playerstate events %d), loops %d and %d, muted %d (his entity's events, pulse clicks); entity effects left to player 1's "
						"cgame %d; effects started %d and %d (left to player 1's %d), clock kept %d; code mesh most %u/%u indices %u/%u bytes; effects most %d "
						"elements, %d trail elements, %d effects; smoke trails started %d; skeleton stamps: player 1's draw %d, player 2's %d (his own "
						"counter was at %d); player 2's server commands taken %d, delivered %d, dropped %d", splitFrames, half, rect[1][3], secondViewPatches, fovScale,
						*reinterpret_cast<const bool*>(0x14C8140 + 0x34), l[0], l[1], l[2], *reinterpret_cast<const bool*>(SND_LISTENER1_ACTIVE),
						l[14], l[15], l[16], soundStarts[0], soundsFromP2Entity, soundStarts[1], soundsFromP2Playerstate, soundLoops[0], soundLoops[1], soundsMuted, fxSkipped, fxStarts[0], fxStarts[1], fxMuted, fxClockKept, meshMax[0][0], meshMax[1][0],
						meshMax[0][1], meshMax[1][1], fxMax[0], fxMax[1], fxMax[2], geotrails, skelStampP1, skelStampP2, skelStampP2Own,
						p2CommandsTaken, p2CommandsDelivered, p2CommandsDropped);
					std::memset(meshMax, 0, sizeof(meshMax));
					std::memset(fxMax, 0, sizeof(fxMax));
				}
			}
			splitDrawing = false;
			drawView = 0;
			SetViewPlacement(screenWidth, screenHeight);
			cgs[0] = fullX;
			cgs[1] = 0;
			cgs[2] = fullWidth;
			cgs[3] = fullHeight;
			*aspect = fullAspect;
			drawState.active = false;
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

	// The first server frames of a level run before its cgame begins (CG_Init, where his context is let go): with the old one still
	// there his last commands, made in the level before, ran in the new one, and their time, the old level's, became his: the
	// game moves a player only from his time on (Pmove), so he stood still with empty hands until the new level had lasted as
	// long as the old one (Blaze's report: Charlie Don't Surf after Blackout; a restart of the level cured it).
	void CoopSplit::OnLevelStart()
	{
		context1Valid = false;
	}

	bool CoopSplit::SoundFrameWaits()
	{
		return splitDrawing && drawView == 0 && coop_split_soundonce && coop_split_soundonce->current.enabled;
	}

	bool CoopSplit::RunPlayer2()
	{
		if (!SplitOn() || !context1Valid || !Player2Ready())
			return false;
		// level scripts give the view hands (setViewModel: ps.viewmodelIndex +0xE0) only to level.player: while player 2 has none he
		// gets the same (as CoopNet's Execute does over the network); the level script keeps each player's from then on
		// (maps\_coop_looks.gsc hands_watch)
		if (!*reinterpret_cast<int*>(Coop::GameClient(1) + 0xE0))
			*reinterpret_cast<int*>(Coop::GameClient(1) + 0xE0) = *reinterpret_cast<int*>(Coop::GameClient(0) + 0xE0);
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
		// his time (ps.commandTime) is never ahead of the level's: see OnLevelStart; a save made then has it, too
		int& commandTime = *reinterpret_cast<int*>(Coop::GameClient(1));
		const int levelTime = Coop::LevelTimeNow();
		if (commandTime > levelTime + 2000)
		{
			Coop::Log("split: player 2's time %d is ahead of the level's, %d: set back", commandTime, levelTime);
			commandTime = levelTime;
		}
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
		DeliverPlayer2KeyCommands();
		Coop::LogBot();
		return true;
	}

	float CoopSplit::FovScale()
	{
		return splitDrawing ? fovScale : 1.0f;
	}

	int CoopSplit::Context()
	{
		return context;
	}

	void CoopSplit::OnComError()
	{
		if (!drawState.active || drawState.thread != GetCurrentThreadId())
			return;
		drawState.active = false;
		const int wasContext = context, wasView = drawView;
		if (context == 1)
			SwapContext(); // player 1's client state live again, player 2's back in its keeping
		if (drawState.gpadSet && Dvars::gpad_in_use)
			Dvars::gpad_in_use->current.enabled = drawState.gpadWas;
		drawState.gpadSet = false;
		auto* cgs = reinterpret_cast<int*>(CGS);
		cgs[0] = cgs[1] = 0;
		cgs[2] = drawState.fullWidth;
		cgs[3] = drawState.fullHeight;
		*reinterpret_cast<float*>(CGS + 0x10) = drawState.fullAspect;
		splitDrawing = false;
		drawView = 0;
		SetViewPlacement(drawState.screenWidth, drawState.screenHeight);
		Coop::Log("split: a game error while view %d drew (client state %d live): the views and player 1's client state set back",
			wasView + 1, wasContext + 1);
	}

	bool CoopSplit::Drawing()
	{
		return splitDrawing && context1Valid;
	}

	bool CoopSplit::HalfSize(float& width, float& height)
	{
		if (!splitDrawing)
			return false;
		width = viewSize[0];
		height = viewSize[1];
		return true;
	}

	void* CoopSplit::Player2Address(std::uintptr_t addr)
	{
		return context1Valid ? Context1Ptr(addr) : nullptr;
	}

	void CoopSplit::Player2Command(const char* text)
	{
		if (p2ClientCommands.size() < 16)
			p2ClientCommands.push_back(text);
	}

	bool CoopSplit::TwoViews()
	{
		return twoViewsDrawn;
	}

	int CoopSplit::Player2Device()
	{
		return twoViewsDrawn && padPlayer.device != KBM ? padPlayer.device : -1; // (his keyboard and mouse: no pad)
	}

	void CoopSplit::ServerCommand(int player, const char* text)
	{
		// QA (coop_qa_soundlog 1): the ambience's reverb and EQ commands this PC sends its own client
		if (text && coop_qa_soundlog && coop_qa_soundlog->current.enabled && (!std::strncmp(text, "reverb ", 7)
			|| !std::strncmp(text, "deactivatereverb", 16) || !std::strncmp(text, "eq", 2) || !std::strncmp(text, "deactivateeq", 12)))
			Coop::Log("sound: QA: to this PC's client: %.90s", text);
		if (!text || !context1Valid || !SplitOn() || !Player2Ready())
			return;
		std::size_t n = 0;
		while (text[n] && text[n] != ' ')
			++n;
		const std::string_view name(text, n);
		static constexpr std::string_view level[] = { "cs", "scr_blur", "clear_blur", "scr_fade", "opendeadscreen", "closedeadscreen" };
		static constexpr std::string_view own[] = { "sw", "offhand" };
		bool take = false;
		if (player < 0)
			for (const auto& l : level)
				take |= name == l;
		else if (player == 1)
			for (const auto& o : own)
				take |= name == o;
		if (!take)
			return;
		if (p2Commands.size() >= 1024)
		{
			if (p2CommandsDropped++ < 4)
				Coop::Log("split: player 2's server commands: queue full, dropped %.60s", text);
			return;
		}
		p2Commands.emplace_back(text);
		if (p2CommandsTaken++ < 12)
			Coop::LogQuiet("split: server command for player 2's cgame: %.80s", text);
	}

	int CoopSplit::Player2PadKey(const char* command)
	{
		if (Context() != 1 || !command || CoopInput::Player2Kbm()) // (on his keyboard: the keys, as player 1's)
			return 0;
		// PadCommand's layout (both sticks move and look; B taps crouch, holds prone; LB the special grenade)
		static constexpr struct { const char* command; Game::keyNum_t key; } layout[] = {
			{ "+attack", Game::K_BUTTON_RTRIG },
			{ "+speed_throw", Game::K_BUTTON_LTRIG }, { "+speed", Game::K_BUTTON_LTRIG }, { "+toggleads_throw", Game::K_BUTTON_LTRIG },
			{ "toggleads", Game::K_BUTTON_LTRIG },
			{ "+gostand", Game::K_BUTTON_A }, { "+moveup", Game::K_BUTTON_A },
			{ "+stance", Game::K_BUTTON_B }, { "togglecrouch", Game::K_BUTTON_B }, { "toggleprone", Game::K_BUTTON_B },
			{ "gocrouch", Game::K_BUTTON_B }, { "goprone", Game::K_BUTTON_B }, { "+movedown", Game::K_BUTTON_B },
			{ "+prone", Game::K_BUTTON_B }, { "lowerstance", Game::K_BUTTON_B }, { "raisestance", Game::K_BUTTON_A },
			{ "+activate", Game::K_BUTTON_X }, { "+usereload", Game::K_BUTTON_X }, { "+reload", Game::K_BUTTON_X },
			{ "weapnext", Game::K_BUTTON_Y }, { "weapprev", Game::K_BUTTON_Y },
			{ "+melee", Game::K_BUTTON_RSTICK }, { "+melee_breath", Game::K_BUTTON_RSTICK },
			{ "+breath_sprint", Game::K_BUTTON_LSTICK }, { "+holdbreath", Game::K_BUTTON_LSTICK }, { "+sprint", Game::K_BUTTON_LSTICK },
			{ "+frag", Game::K_BUTTON_RSHLDR }, { "+smoke", Game::K_BUTTON_LSHLDR },
			{ "+actionslot 1", Game::K_DPAD_UP }, { "+actionslot 2", Game::K_DPAD_DOWN }, { "+actionslot 3", Game::K_DPAD_LEFT },
			{ "+actionslot 4", Game::K_DPAD_RIGHT }, { "+nightvision", Game::K_DPAD_UP },
		};
		const bool tactical = coop_p2_tactical && coop_p2_tactical->current.enabled; // (ApplyLayout)
		for (const auto& l : layout)
			if (!_stricmp(command, l.command))
				return !tactical ? l.key : l.key == Game::K_BUTTON_B ? Game::K_BUTTON_RSTICK : l.key == Game::K_BUTTON_RSTICK ?
					Game::K_BUTTON_B : l.key;
		// (hud element directives such as the intro titles' FAKE_INTRO_SECONDS:05 come here first: not commands)
		static int unmapped = 0;
		if (!std::strchr(command, ':') && !std::isupper(static_cast<unsigned char>(command[0])) && unmapped++ < 8)
			Coop::Log("split: a hint in player 2's view asks for \"%.40s\": no button on his pad for it, the usual key shown", command);
		return 0;
	}

	// ---- the split screen lobby's mode (phase F) ----
	namespace
	{
		struct Saved
		{
			bool active = false;
			std::string players, bot, pad, gpad;
		} saved;

		std::string DvarText(const char* name)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(name);
			if (!d)
				return "";
			switch (d->type)
			{
			case Game::dvar_type::boolean: return d->current.enabled ? "1" : "0";
			case Game::dvar_type::integer: return std::to_string(d->current.integer);
			case Game::dvar_type::string: return d->current.string ? d->current.string : "";
			default: return "";
			}
		}
	}

	int CoopSplit::ShotsShown()
	{
		return shotsShown;
	}

	bool CoopSplit::Active()
	{
		return coop_split && coop_split->current.enabled;
	}

	void CoopSplit::Begin(int player1Device, int player2Pad)
	{
		if (!saved.active)
		{
			saved.active = true;
			saved.players = DvarText("coop_players");
			saved.bot = DvarText("coop_bot");
			saved.pad = DvarText("coop_split_pad");
			saved.gpad = DvarText("gpad_enabled");
		}
		// player 1: the keyboard and mouse (no pad: the other pads are player 2's) or his own pad (the game's gamepad input on)
		Gamepad::SetSplitPort(player1Device >= 0 ? player1Device : -1);
		if (player1Device >= 0)
		{
			Command::Execute("set gpad_enabled 1", true);
			Gamepad::FirstLayout(); // (the option in the settings was never on: the pad had no buttons)
		}
		Command::Execute(Utils::String::VA("set coop_split_pad %d", player2Pad), true);
		Command::Execute("set coop_players 2", true);
		Command::Execute("set coop_bot stand", true); // (the server's bot think only until his own usercmds arrive)
		Command::Execute("set coop_split 1", true);
		context1Valid = false;
		Coop::Log("split: the lobby's split screen begins: player 1 on %s, player 2 on pad %d", player1Device >= 0 ?
			Utils::String::VA("pad %d", player1Device) : "the keyboard and mouse", player2Pad);
	}

	// Each player's own difficulty for the level's scripts (maps\_coop.gsc skills_apply reads the dvars as the level starts; empty:
	// the level's for both).
	void CoopSplit::SetSkills(int player1, int player2)
	{
		const bool own = player1 >= 0 && player2 >= 0 && player1 != player2;
		Command::Execute(own ? Utils::String::VA("set coop_skill_p1 %d", player1) : "set coop_skill_p1 \"\"", true);
		Command::Execute(own ? Utils::String::VA("set coop_skill_p2 %d", player2) : "set coop_skill_p2 \"\"", true);
		if (own)
			Coop::Log("split: difficulty: player 1 %d, player 2 %d", player1, player2);
	}

	bool CoopSplit::Skills(int (&out)[2])
	{
		const std::string one = DvarText("coop_skill_p1"), two = DvarText("coop_skill_p2");
		if (!SplitOn() || one.empty() || two.empty())
			return false;
		out[0] = std::atoi(one.c_str());
		out[1] = std::atoi(two.c_str());
		return true;
	}

	void CoopSplit::End()
	{
		CoopInput::SetPlayer2(nullptr, nullptr); // (his keyboard and mouse are player 1's again)
		if (!Active() && !saved.active)
			return;
		Command::Execute("set coop_split 0", true);
		SetSkills(-1, -1);
		Gamepad::SetSplitPort(-2);
		if (saved.active)
		{
			saved.active = false;
			if (!saved.players.empty())
				Command::Execute("set coop_players " + saved.players, true);
			if (!saved.bot.empty())
				Command::Execute("set coop_bot " + saved.bot, true);
			if (!saved.pad.empty())
				Command::Execute("set coop_split_pad " + saved.pad, true);
			if (!saved.gpad.empty())
				Command::Execute("set gpad_enabled " + saved.gpad, true);
		}
		context1Valid = false;
		otherFxCamera = nullptr;
		Coop::Log("split: the lobby's split screen ended");
	}

	void CoopSplit::Install()
	{
		Scheduler::Once([]
		{
			coop_split = Dvars::Register::Dvar_RegisterBool("coop_split", "Split screen: two players on this PC (set by the split "
				"screen lobby; player 1 in the top half, player 2 on his pad in the bottom half)", false, Game::none);
			coop_qa_split = Dvars::Register::Dvar_RegisterBool("coop_qa_split", "QA: split screen test (player 1 in the top half; "
				"player 2's own view in the bottom half when he is in the level, else player 1's again)", false, Game::none);
			coop_split_animonce = Dvars::Register::Dvar_RegisterBool("coop_split_animonce", "Split screen: each character's "
				"animation taken over from the server once per server frame (0: also in player 2's snapshot, as before)", true, Game::none);
			coop_split_snaphold = Dvars::Register::Dvar_RegisterBool("coop_split_snaphold", "Split screen: the server's next "
				"frame waits until both players have their snapshot (0: as before)", true, Game::none);
			coop_qa_fxlog = Dvars::Register::Dvar_RegisterBool("coop_qa_fxlog", "QA: the effects started, to the log every 5 s", false,
				Game::none);
			coop_qa_soundlog = Dvars::Register::Dvar_RegisterBool("coop_qa_soundlog", "QA: each ambient sound this PC starts, with "
				"its distance from this PC's player, to the log", false, Game::none);
			coop_qa_jitlog = Dvars::Register::Dvar_RegisterBool("coop_qa_jitlog", "QA: each view's camera and characters per frame "
				"into cod4coop\\jitlog.csv", false, Game::none);
			coop_split_skelfresh = Dvars::Register::Dvar_RegisterBool("coop_split_skelfresh", "Split screen: bones worked out "
				"for one player's view are not used after the other's is in (0: as before)", true, Game::none);
			coop_split_fovscale = Dvars::Register::Dvar_RegisterFloat("coop_split_fovscale", "Split screen: field of view scale "
				"of both players (MW2 Enhanced: 0.75)", 0.75f, 0.2f, 2.0f, Game::saved);
			coop_split_hudscale = Dvars::Register::Dvar_RegisterFloat("coop_split_hudscale", "Split screen: size of each half's HUD "
				"(1: half of single player's; MW2 Enhanced and the Xbox 360: 1.5)", 1.5f, 1.0f, 2.0f, Game::saved);
			coop_split_boxes = Dvars::Register::Dvar_RegisterBool("coop_split_boxes", "Split screen: the players' views as two boxes in "
				"opposite corners, as on the consoles, instead of the top and the bottom half", false, Game::saved);
			coop_split_pad = Dvars::Register::Dvar_RegisterInt("coop_split_pad", "Split screen: player 2's XInput pad port (-1: the "
				"first pad player 1 does not use)", -1, -1, 3, Game::saved);
			coop_qa_pad2 = Dvars::Register::Dvar_RegisterString("coop_qa_pad2", "QA: player 2's pad state on a split screen (\"lx ly "
				"rx ry lt rt buttons\", buttons in hex XInput bits; empty: the real pad)", "", Game::none);
			coop_p2_aimassist = Dvars::Register::Dvar_RegisterBool("coop_p2_aimassist", "Split screen: player 2's aim assist (slowdown "
				"on a target, lock-on while moving, the snap when aiming down the sights)", true, Game::saved);
			coop_p2_sensitivity = Dvars::Register::Dvar_RegisterFloat("coop_p2_sensitivity", "Split screen: player 2's look "
				"sensitivity", 1.0f, 0.25f, 3.0f, Game::saved);
			coop_p2_invert = Dvars::Register::Dvar_RegisterBool("coop_p2_invert", "Split screen: player 2's look up and down "
				"inverted", false, Game::saved);
			coop_p2_southpaw = Dvars::Register::Dvar_RegisterBool("coop_p2_southpaw", "Split screen: player 2's sticks swapped (the "
				"left one looks, the right one moves)", false, Game::saved);
			coop_p2_tactical = Dvars::Register::Dvar_RegisterBool("coop_p2_tactical", "Split screen: player 2's tactical layout "
				"(crouch on the right stick's click, the knife on B)", false, Game::saved);
			coop_split_soundonce = Dvars::Register::Dvar_RegisterBool("coop_split_soundonce", "Split screen: one sound frame for both "
				"players' views (0: one after each, as before)", true, Game::none);
		}, Scheduler::Pipeline::MAIN);
		Utils::Hook(0x5DAF36, DrawType_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x41CC2D, DrawHudElem_Stub, HOOK_CALL).install()->quick();  // CG_Draw2dHudElems: DrawSingleHudElem2d
		Scheduler::Loop(PadMenu, Scheduler::Pipeline::MAIN);
		Utils::Hook(0x447710, ViewUiRefresh, HOOK_CALL).install()->quick(); // CL_CGameRendering: UI_Refresh
		Utils::Hook(0x447872, ScreenField, HOOK_CALL).install()->quick();   // SCR_UpdateFrame: the screen field
		Scheduler::Once([]
		{
			Coop::Log("split: the renderer pipeline runs (the screen field's hook hands over to the Scheduler)");
		}, Scheduler::Pipeline::RENDERER);
		Utils::Hook(0x411107, CgMenus_Stub, HOOK_CALL).install()->quick();  // CG_Draw2D: the cgame's Menu_PaintAll
		Utils::Hook(0x571773, MenuPaint_Stub, HOOK_CALL).install()->quick();  // Menu_PaintAll: a menu that is not on the stack
		Utils::Hook(0x5C4BE3, ClRestart, HOOK_CALL).install()->quick();
		Utils::Hook(0x424B7B, DeadQuote_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x4477E1, ScreenUiRefresh, HOOK_CALL).install()->quick(); // the screen field's UI_Refresh calls
		Utils::Hook(0x44780D, ScreenUiRefresh, HOOK_CALL).install()->quick();
		Utils::Hook(0x42BADC, LeftSnapshotFree_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x42B541, CloneChanged_Stub, HOOK_CALL).install()->quick();       // CG_CreateNextSnap: a changed model
		Utils::Hook(0x42B67D, CloneNew_Stub, HOOK_CALL).install()->quick();           // and a new entity's
		Utils::Hook(0x42BC1D, TakeNewModel_Stub, HOOK_CALL).install()->quick();       // CG_SetNextSnap: a new entity's model
		Utils::Hook::Nop(0x42BC22, 3);
		Utils::Hook(0x42BD30, CellUnlink_Stub, HOOK_CALL).install()->quick(); // CG_ProcessNextSnap
		Utils::Hook(0x447715, EndOfList_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x42A58A, SaveScreen_Stub, HOOK_CALL).install()->quick();    // CG_DrawShellShockSavedScreenBlendBlurred
		Utils::Hook(0x42A715, SaveScreen_Stub, HOOK_CALL).install()->quick();    // CG_DrawShellShockSavedScreenBlendFlashed
		Utils::Hook(0x42A580, BlendBlurred_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x42A6FA, BlendFlashed_Stub, HOOK_CALL).install()->quick();
		Utils::Hook::Nop(0x42BAE1, 4);
		Utils::Hook(0x5FF871, BackendBegin_Stub, HOOK_JUMP).install()->quick(); // RB_RenderCommandFrame (render thread)
		Utils::Hook(0x5FF8A8, Draw3D_Stub, HOOK_CALL).install()->quick();       // its RB_Draw3D
		Command::Add("coop_qa_cells", [](Command::Params* params)
		{
			if (params->size() > 1)
			{
				cellLinksOld = !strcmp(params->get(1), "old");
				modelsOld = !strcmp(params->get(1), "oldmodels");
			}
			CellsStatus();
		});
		// QA: where the sun of this level is in the sky, and each view's state of it
		// QA (cheats only): a Com_Error (ERR_DROP) in player 2's next cgame frame of the split screen
		Command::Add("coop_qa_p2error", []
		{
			const auto* cheats = Dvars::Functions::Dvar_FindVar("sv_cheats");
			if (!cheats || !cheats->current.enabled)
				return;
			qaPlayer2Error = true;
			Coop::Log("split: QA: an error in player 2's next cgame frame");
		});

		Command::Add("coop_qa_sun", []
		{
			const auto* world = *reinterpret_cast<std::uint8_t* const*>(0x1623EA0);
			if (!world || !world[0x17C])
			{
				Coop::Log("sun: none in this level");
				return;
			}
			const auto* sun = reinterpret_cast<const float*>(world + 0x17C);
			const float* at = sun + 21;
			Coop::Log("sun: yaw %.0f pitch %.0f (%.2f %.2f %.2f); flare from %.3f, blind from %.3f, darkens %.2f", std::atan2(at[1], at[0]) * 57.2958f,
				-std::asin(std::clamp(at[2], -1.0f, 1.0f)) * 57.2958f, at[0], at[1], at[2], sun[5], sun[11], sun[13]);
			for (int i = 0; i < 2; ++i)
			{
				const auto* state = reinterpret_cast<const float*>(0x1D9E258 + 0x28 * i);
				Coop::Log("sun: view %d flare %.2f blind %.2f glare %.2f visible %.2f dot %.2f queries %d", i + 1, state[0], state[1], state[2],
					state[4], state[5], (reinterpret_cast<void* const*>(state)[7] != nullptr) + (reinterpret_cast<void* const*>(state)[8] != nullptr));
			}
		});
		Utils::Hook(0x628D98, DrawSun_Stub, HOOK_CALL).install()->quick();       // RB_DrawSun in the lit scene
		Utils::Hook(0x62A515, DrawSun_Stub, HOOK_CALL).install()->quick();       // and in the fullbright one
		Utils::Hook(0x62A78E, SunPostEffects_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x447852, CGameRendering, HOOK_CALL).install()->quick();  // SCR_UpdateFrame
		Utils::Hook(0x4478A2, FrameIssue, HOOK_CALL).install()->quick();       // SCR_UpdateFrame's R_IssueRenderCommands
		// each player's own first-person weapons
		Utils::Hook(0x431083, CreateWeaponTree, HOOK_CALL).install()->quick(); // CG_RegisterWeapon
		Utils::Hook(0x431472, CreateWeaponTree, HOOK_CALL).install()->quick(); // ChangeViewmodelDobj
		for (const auto site : { 0x42136A, 0x421380, 0x4B94B9, 0x4B97FB })
			Utils::Hook(site, FreeWeapons, HOOK_CALL).install()->quick();
		Utils::Hook(0x43824C, CgInit_Stub, HOOK_CALL).install()->quick();             // CL_InitCGame's CG_Init
		Utils::Hook(0x42BF78, PostFrame, HOOK_CALL).install()->quick();               // CG_ProcessSnapshots' server post-frame
		Utils::Hook(0x42F7E8, UpdateEntInfo_Stub, HOOK_CALL).install()->quick();      // CG_DrawActiveFrame
		Utils::Hook(0x42B66C, Transfer_Stub, HOOK_CALL).install()->quick();           // CG_CreateNextSnap's DObjTransfer
		Utils::Hook(0x5314EA, PendingServerFrame_Stub, HOOK_CALL).install()->quick(); // command buffer: pending server frame
		Utils::Hook(0x5C825B, PendingServerFrame_Stub, HOOK_CALL).install()->quick(); // Com_Frame's check
		Utils::Hook(0x5C847B, PendingServerFrame_Stub, HOOK_CALL).install()->quick(); // the server's frame driver
		Utils::Hook(0x5C873C, ServerSlice_Stub, HOOK_CALL).install()->quick();         // the server's spare-time slice
		Utils::Hook(0x42F89A, CreateNewCommands_Stub, HOOK_CALL).install()->quick();  // CG_DrawActiveFrame
		Utils::Hook(0x42F93E, SetListener_Stub, HOOK_CALL).install()->quick();        // CG_DrawActiveFrame
		Utils::Hook(0x57084F, GameMessageWindow_Stub, HOOK_CALL).install()->quick();  // UI: game message window ownerdraw
		Utils::Hook(0x41A33D, EntityEvent_Stub, HOOK_CALL).install()->quick();        // CG_CheckEvents
		Utils::Hook(0x41A3FF, EntityEvent_Stub, HOOK_CALL).install()->quick();        // CG_CheckEvents
		Utils::Hook(0x42593E, PlayerstateEvent_Stub, HOOK_CALL).install()->quick();   // CG_CheckPlayerstateEvents
		Utils::Hook(0x5CC3B0, PlaySound_Stub, HOOK_JUMP).install()->quick();          // SND_PlaySoundAlias_Internal
		Utils::Hook(0x42F715, FxClock_Stub, HOOK_JUMP).install()->quick();            // CG_DrawActiveFrame: FX clock
		Utils::Hook(0x4AE6DB, DamageScale_Stub, HOOK_JUMP).install()->quick();        // G_Damage: player_damageMultiplier
		Utils::Hook(0x4AE271, DeathShield_Stub, HOOK_JUMP).install()->quick();        // player_deathInvulnerableTime
		Utils::Hook(0x471AD0, SpawnFx_Stub, HOOK_JUMP).install()->quick();            // FX_SpawnEffect
		Utils::Hook(0x471F82, WeaponBone_Stub, HOOK_CALL).install()->quick();         // FX_SpawnBoltedEffect: FX_GetBoneOrientation
		Utils::Hook(0x4758A0, WeaponBone_Stub, HOOK_CALL).install()->quick();         // FX_UpdateEffectBolt: the same
		Utils::Hook(0x472E1B, CullElem_Stub, HOOK_CALL).install()->quick();           // FX_SpawnElem: FX_CullElemForSpawn
		Utils::Hook(0x4110DD, Crosshair_Stub, HOOK_CALL).install()->quick();          // CG_Draw2D: CG_DrawCrosshair
		Utils::Hook(0x4110D3, FriendlyIcon_Stub, HOOK_CALL).install()->quick();       // CG_Draw2D: the friendly fire icon
		Utils::Hook(0x42AC7E, EndShockSound, HOOK_CALL).install()->quick();           // CG_UpdateShellShock
		Utils::Hook(0x5D43B9, SceneFxSounds, HOOK_CALL).install()->quick();           // a scene's sound frame: SND_PlayFXSounds
		Utils::Hook(0x5D43BE, SceneLoopingSounds, HOOK_CALL).install()->quick();      // SND_UpdateLoopingSounds (SND_Update: Sound.cpp)
		// UpdateShellShockSound's tail JMP to EndShellShockSound (after its epilogue): a CALL there ran the rest of the function on
		// the caller's frame and broke its EBP (Aftermath, which starts in a shell shock, crashed in CG_DrawActiveFrame)
		Utils::Hook(0x42A7EC, EndShockSound, HOOK_JUMP).install()->quick();
		Utils::Hook(0x4343CD, ActionParms, HOOK_CALL).install()->quick();             // CG_ActionSlotDown_f
		Utils::Hook(0x41829A, EntityFx_Stub, HOOK_CALL).install()->quick();           // CG_AddCEntity: CG_Fx
		Utils::Hook(0x4182A3, EntityLoopFx_Stub, HOOK_CALL).install()->quick();       // CG_AddCEntity: CG_LoopFx
		Utils::Hook(0x418144, FxThrough_Stub, HOOK_CALL).install()->quick();          // entity type change
		Utils::Hook(0x42AD0E, FxThrough_Stub, HOOK_CALL).install()->quick();          // snapshot entity reset
		Utils::Hook(0x43CFC9, PulseSound_Stub, HOOK_CALL).install()->quick();         // CL_PlayTextFXPulseSounds
		Utils::Hook(0x43CFF6, PulseSound_Stub, HOOK_CALL).install()->quick();         // CL_PlayTextFXPulseSounds
	}
}
