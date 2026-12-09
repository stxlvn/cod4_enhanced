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
#include <d3d9.h>

namespace Components
{
	namespace
	{
		constexpr std::uintptr_t CL_CGAMERENDERING = 0x4476A0;    // returns nonzero when the cgame drew
		constexpr std::uintptr_t R_ISSUE_RENDER_COMMANDS = 0x5DAED0;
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
				cgs[1] = half;
				cgs[3] = fullHeight - half;
				Utils::Hook::Call<int()>(CL_CGAMERENDERING)();
				cgs[1] = 0;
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

	void CoopSplit::Install()
	{
		Scheduler::Once([]
		{
			coop_qa_split = Dvars::Register::Dvar_RegisterBool("coop_qa_split", "QA: split screen renderer test (player 1's view "
				"in both halves)", false, Game::none);
		}, Scheduler::Pipeline::MAIN);
		Utils::Hook(0x5DAF36, DrawType_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x5FF871, BackendBegin_Stub, HOOK_JUMP).install()->quick(); // RB_RenderCommandFrame (render thread)
		Utils::Hook(0x5FF8A8, Draw3D_Stub, HOOK_CALL).install()->quick();       // its RB_Draw3D
		Utils::Hook(0x447852, CGameRendering, HOOK_CALL).install()->quick();  // SCR_UpdateFrame
		Utils::Hook(0x4478A2, FrameIssue, HOOK_CALL).install()->quick();       // SCR_UpdateFrame's R_IssueRenderCommands
	}
}
