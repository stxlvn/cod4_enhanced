#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopChat.hpp"
#include "CoopLobby.hpp"
#include "CoopNet.hpp"
#include "CoopVideo.hpp"

// 2026-12-11. vid_restart and snd_restart in a mission: the game saves it as internal/vid_restart, leaves the level, restarts and
// loads that save from the profile's save folder. In co-op the save went into save\coop\... with the others, the load found nothing
// and the game stayed at its title screen. So the game's internal saves always go where its loads look, and the split screen and the
// last co-op save outlive the moment without a level.
// In a network session a restart of one PC would end the mission for both (MW2 Enhanced leaves it out in a co-op level too): the
// player is told, and it is done at the main menu after the session.
// Two resets of the screen while a fast file loads (Alt+Tab in full screen) could hang the game, stock race: the loader's thread
// sleeps 25 ms at a time while a reset runs; a second reset begun before it woke waited for it, and it for the reset.
// And every reset put the game's own images (render targets, the model lighting) into the table of images once more, 13
// places of 2048 each time, never given back: at the 157th reset the table was full and the game hung for good, stock too.

namespace Components
{
	namespace
	{
		constexpr DWORD VID_RESTART = 0x444F90, SND_RESTART = 0x4450E0;
		constexpr ULONGLONG RESTORE_MS = 60000; // (a load that never came)

		constexpr DWORD UI_MENU_TYPE = 0x1E209B4; // g_currentMenuType: 5 = UIMENU_PREGAME (the briefing)

		ULONGLONG restoreUntil = 0;
		ULONGLONG briefingUntil = 0; // the mission came back from a restart: its briefing, seen before, is skipped
		const char* waiting = nullptr; // the restart that waits for the main menu

		bool Refused(const char* command)
		{
			if (!CoopNet::Active())
				return false;
			Coop::Log("video: %s waits for the main menu: a network session runs", command);
			if (!waiting || std::strcmp(command, "snd_restart") == 0) // (the sound's restarts the picture too)
				waiting = command;
			CoopChat::LocalLine(CoopLobby::Tr("T_RESTART_LATER"));
			return true;
		}

		void VidRestart()
		{
			if (!Refused("vid_restart"))
				Utils::Hook::Call<void()>(VID_RESTART)();
		}

		void SndRestart()
		{
			if (!Refused("snd_restart"))
				Utils::Hook::Call<void()>(SND_RESTART)();
		}

		// the save's file name under the profile: an internal one into the game's own folder
		void __cdecl SavePath(char* out, int size, const char* format, const char* name)
		{
			if (std::strncmp(name, "internal/", 9) == 0)
			{
				format = "save\\%s.svg";
				const std::string coop = Coop::SaveDir(); // ("...\save\coop")
				const size_t at = coop.rfind('\\');
				if (at != std::string::npos)
					CreateDirectoryA((coop.substr(0, at) + "\\internal").c_str(), nullptr);
				if (Coop::Players() > 1)
				{
					restoreUntil = GetTickCount64() + RESTORE_MS;
					Coop::Log("video: %s: the mission goes on after the restart", name);
				}
			}
			Utils::Hook::Call<void(char*, int, const char*, const char*)>(0x532A40)(out, size, format, name);
		}

		void SkipBriefing(ULONGLONG now)
		{
			static ULONGLONG since = 0;
			if (!briefingUntil)
				return;
			if (now > briefingUntil)
				briefingUntil = since = 0;
			else if (*reinterpret_cast<int*>(UI_MENU_TYPE) != 5)
				since = 0;
			else if (!since)
				since = now;
			else if (now - since > 500)
			{
				briefingUntil = since = 0;
				Command::Execute("coop_skipbriefing", false);
			}
		}

		std::atomic<bool> loaderWaits = false;

		// the loader's thread, between two assets of the fast file: lets the reset go on and waits for its end
		void LoaderWaits()
		{
			loaderWaits = true;
			*reinterpret_cast<volatile bool*>(0x800E7F) = true; // g_mayRecoverLostAssets
			while (*reinterpret_cast<volatile bool*>(0x926A6D)) // g_isRecoveringLostDevice
				Sleep(5);
			loaderWaits = false;
		}

		constexpr int IMAGES = 2048;
		Game::GfxImage** const images = reinterpret_cast<Game::GfxImage**>(0x1D35F58); // imageGlobals.imageHashTable
		constexpr DWORD OWN_IMAGES = 0x1D43580, OWN_IMAGES_END = 0x1D43778, IMAGE_SIZE = 0x24, IMAGE_NAME = 0x20; // g_imageProgs

		// 0x600A40 Image_GetAvailableHashLocation, name in edx: one of the game's own images keeps the place it has
		int __fastcall ImagePlace(int, const char* name)
		{
			for (DWORD own = OWN_IMAGES; own < OWN_IMAGES_END; own += IMAGE_SIZE)
			{
				if (*reinterpret_cast<const char**>(own + IMAGE_NAME) != name)
					continue;
				for (int i = 0; i < IMAGES; i++)
					if (images[i] == reinterpret_cast<Game::GfxImage*>(own))
						return i;
			}
			int hash = 0;
			for (const char* c = name; *c; c++)
				hash = hash * 33 ^ *c;
			hash &= IMAGES - 1;
			while (images[hash])
				hash = (hash + 1) & (IMAGES - 1);
			return hash;
		}

		int qaLost = 0; // QA (coop_qa_lostdevice <n>): so many frames begin with the screen lost

		void Tick()
		{
			if (qaLost > 0)
			{
				if (--qaLost % 50 == 0)
					Coop::Log("video: (QA) %d images in the table", static_cast<int>(IMAGES - std::count(images, images + IMAGES, nullptr)));
				*reinterpret_cast<bool*>(0x1626BEC) = true; // dx.deviceLost: R_CheckLostDevice 0x5DA1F0 resets it
			}
			static ULONGLONG since = 0;
			const ULONGLONG now = GetTickCount64();
			SkipBriefing(now);
			if (!waiting || !CoopLobby::AtMainMenu())
				since = 0;
			else if (!since)
				since = now;
			else if (now - since > 1500)
			{
				since = 0;
				Coop::Log("video: the %s that waited", waiting);
				Command::Execute(waiting, false);
				waiting = nullptr;
			}
		}
	}

	void CoopVideo::BeforeRecover()
	{
		while (loaderWaits) // (the last reset is over, so it leaves by itself)
			Sleep(1);
	}

	bool CoopVideo::Restoring()
	{
		return restoreUntil && GetTickCount64() < restoreUntil;
	}

	void CoopVideo::LevelStarts()
	{
		briefingUntil = Restoring() ? GetTickCount64() + 30000 : 0;
		restoreUntil = 0;
	}

	void CoopVideo::Install()
	{
		Utils::Hook::Set<DWORD>(0x446544, reinterpret_cast<DWORD>(VidRestart)); // the commands' functions (CL_Init)
		Utils::Hook::Set<DWORD>(0x4465A0, reinterpret_cast<DWORD>(SndRestart));
		Utils::Hook(0x4FAE1A, SavePath, HOOK_CALL).install()->quick();
		Utils::Hook(0x45B630, LoaderWaits, HOOK_CALL).install()->quick(); // in the fast file loader (after each asset)
		Utils::Hook::Set<WORD>(0x45B635, 0x16EB); // over its own loop
		Utils::Hook(0x600A40, ImagePlace, HOOK_JUMP).install()->quick();
		Scheduler::Loop(Tick, Scheduler::Pipeline::MAIN);
		Command::Add("coop_qa_lostdevice", [](Command::Params* params)
		{
			char qa[8];
			if (GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) && params->size() > 1)
				qaLost = std::atoi(params->get(1));
		});
	}
}
