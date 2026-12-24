#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLobby.hpp"
#include "CoopMenus.hpp"
#include "CoopTexts.hpp"
#include "CoopUpdate.hpp"
#include "CoopWine.hpp"
#include "CoopGpu.hpp"
#include <dxgi1_6.h>

// The video card of a PC that has two (a laptop: one in the processor, one of its own).
//
// NVIDIA and AMD let a program ask for the fast card with an exported variable (NvOptimusEnablement,
// AmdPowerXpressRequestHighPerformance), which IW3SP-MOD's game.dll has; both write of the program's exe, and ours is IW3SP-MOD's
// unchanged one. What decides on Windows 10 1803 and later is the program's line in Settings > System > Display > Graphics
// (HKCU\Software\Microsoft\DirectX\UserGpuPreferences, the exe's path = "GpuPreference=2;"): tried on 24 December on a laptop with an
// AMD Radeon and an RTX 3060, a Direct3D 9 program followed it both ways, with or without the exports.
//
// So the game looks which card it runs on and which one Windows calls the high-performance one. If they differ, the main menu asks
// once (coop_gpu_ask); Yes writes that line for this exe and starts the game again. A choice the player made in Windows is kept:
// nothing is asked then.

namespace Components
{
	namespace
	{
		constexpr const wchar_t* PREFERENCES = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";

		struct Card
		{
			unsigned vendor = 0, device = 0;
			std::string name;
		};
		Card now, best;
		std::atomic<bool> ask{ false };
		Game::dvar_s* coop_gpu_ask = nullptr;

		std::wstring Exe()
		{
			wchar_t exe[MAX_PATH * 2] = {};
			GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)) - 1);
			return exe;
		}

		// this exe's line in Windows' graphics settings ("" = none)
		std::wstring Preference()
		{
			wchar_t v[512] = {};
			DWORD size = sizeof(v) - sizeof(wchar_t);
			if (RegGetValueW(HKEY_CURRENT_USER, PREFERENCES, Exe().c_str(), RRF_RT_REG_SZ, nullptr, v, &size) != ERROR_SUCCESS)
				return {};
			return v;
		}

		// 0 = Windows decides (or no line), 1 = power saving, 2 = high performance
		int Chosen(const std::wstring& line)
		{
			const size_t at = line.find(L"GpuPreference=");
			return at == std::wstring::npos ? 0 : _wtoi(line.c_str() + at + 14);
		}

		bool ChooseFast()
		{
			std::wstring line = Preference();
			const size_t at = line.find(L"GpuPreference=");
			if (at == std::wstring::npos)
				line += (line.empty() || line.back() == L';' ? L"" : L";") + std::wstring(L"GpuPreference=2;");
			else
			{
				const size_t end = line.find(L';', at);
				line.replace(at, end == std::wstring::npos ? std::wstring::npos : end - at + 1, L"GpuPreference=2;");
			}
			const LSTATUS s = RegSetKeyValueW(HKEY_CURRENT_USER, PREFERENCES, Exe().c_str(), REG_SZ, line.c_str(),
				static_cast<DWORD>((line.size() + 1) * sizeof(wchar_t)));
			Coop::Log("gpu: Windows' graphics settings %s", s == ERROR_SUCCESS ? "now give this game the high-performance card" :
				Utils::String::VA("could not be written (error %ld)", s));
			return s == ERROR_SUCCESS;
		}

		// "NVIDIA GeForce RTX 3060 Laptop GPU" and "AMD Radeon(TM) Graphics" fit the popup's line without these
		std::string Short(std::string name)
		{
			for (const char* part : { "(TM)", "(R)", " Laptop GPU" })
				Utils::String::Replace(name, part, "");
			return name.substr(0, 40);
		}

		// a thread of its own: asking DXGI for the cards may wake a sleeping one
		void Compare()
		{
			using Create = HRESULT(WINAPI*)(REFIID, void**);
			const HMODULE dxgi = LoadLibraryExA("dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
			const auto create = dxgi ? reinterpret_cast<Create>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
			IDXGIFactory6* factory = nullptr;
			if (!create || FAILED(create(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&factory))))
				return; // (before Windows 10 1803)
			IDXGIAdapter1* adapter = nullptr;
			DXGI_ADAPTER_DESC1 d{};
			const bool got = SUCCEEDED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, __uuidof(IDXGIAdapter1),
				reinterpret_cast<void**>(&adapter))) && SUCCEEDED(adapter->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE);
			if (adapter)
				adapter->Release();
			factory->Release();
			if (!got)
				return;
			best = { d.VendorId, d.DeviceId, Utils::String::Convert(d.Description) };
			const int chosen = Chosen(Preference());
			const bool same = best.vendor == now.vendor && best.device == now.device;
			Coop::Log("gpu: the game runs on %s; the high-performance card is %s%s", now.name.c_str(), same ? "the same" : best.name.c_str(),
				chosen ? Utils::String::VA(" (Windows' graphics settings have %d for this game)", chosen) : "");
			if (!same && !chosen)
				ask = true;
		}

		void Tick()
		{
			static bool looked = false;
			static ULONGLONG since = 0;
			if (!CoopLobby::AtMainMenu() || CoopMenus::PopupShown())
			{
				since = 0;
				return;
			}
			if (!since)
				since = GetTickCount64();
			if (GetTickCount64() - since < 2500) // (after the other questions of a start)
				return;
			if (!looked)
			{
				looked = true;
				auto* device = *reinterpret_cast<IDirect3DDevice9**>(0x1623F88);
				D3DDEVICE_CREATION_PARAMETERS made{};
				IDirect3D9* d3d = nullptr;
				D3DADAPTER_IDENTIFIER9 id{};
				if (!device || FAILED(device->GetCreationParameters(&made)) || FAILED(device->GetDirect3D(&d3d)) || !d3d)
					return;
				const HRESULT hr = d3d->GetAdapterIdentifier(made.AdapterOrdinal, 0, &id);
				d3d->Release();
				if (FAILED(hr) || !CoopWine::Describe().empty())
					return;
				now = { id.VendorId, id.DeviceId, id.Description };
				char qa[8];
				if (GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) && GetEnvironmentVariableA("COD4COOP_QA_SLOWCARD", qa, sizeof(qa)))
					now = { 1, 1, "QA Slow Card(TM)" }; // (as if the game ran on another card)
				Utils::Thread::CreateNamedThread("Video Cards", Compare).detach();
				return;
			}
			if (!ask.exchange(false) || !coop_gpu_ask->current.enabled)
				return;
			const auto text = [](const char* key, const std::string& name)
			{
				char line[160];
				snprintf(line, sizeof(line), CoopTexts::GameFormat(key, "s").c_str(), Short(name).c_str());
				return std::string(line);
			};
			Dvars::Functions::Dvar_SetStringByName("ui_coop_gpu_1", text("T_GPU_NOW", now.name).c_str());
			Dvars::Functions::Dvar_SetStringByName("ui_coop_gpu_2", text("T_GPU_BEST", best.name).c_str());
			Coop::Log("gpu: asked in the main menu");
			Command::Execute("openmenu coop_gpu", false);
		}

		void Answered()
		{
			Dvars::Functions::Dvar_SetFromStringByName("coop_gpu_ask", "0");
		}
	}

	void CoopGpu::Install()
	{
		Events::OnDvarInit([]
		{
			coop_gpu_ask = Dvars::Register::Dvar_RegisterBool("coop_gpu_ask", "Ask once in the main menu when the PC has a faster video card "
				"than the one the game runs on (0 after an answer)", true, Game::saved);
			Dvars::Register::Dvar_RegisterString("ui_coop_gpu_1", "Co-op: the video card question, line 1", "", Game::none);
			Dvars::Register::Dvar_RegisterString("ui_coop_gpu_2", "Co-op: the video card question, line 2", "", Game::none);
		});
		Command::Add("coop_gpu_yes", [](Command::Params*)
		{
			Answered();
			if (ChooseFast())
				CoopUpdate::RestartGame("gpu");
		});
		Command::Add("coop_gpu_no", [](Command::Params*)
		{
			if (coop_gpu_ask->current.enabled)
				Coop::Log("gpu: the player keeps the card");
			Answered();
		});
		Scheduler::Loop(Tick, Scheduler::Pipeline::MAIN, 200ms);
	}
}
