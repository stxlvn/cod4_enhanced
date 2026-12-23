#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLogo.hpp"

// The logo of the main menu and of the "Press START" screen before it gets a third line, ENHANCED, as MW2 Enhanced's has (its
// src/logo.c).
//
// The word is the mod's own picture, cod4coop\logo-enhanced.tga: 512 x 64, drawn by tools/logo/make_logo_word.py in the manner
// of the game's MODERN WARFARE and on the same columns. The game's logo (material logo_cod2, 512 x 128) is not touched: the word
// has a texture of its own in a copy of the logo's material (the same technique, blending and filter, so it is drawn exactly as
// the logo is), and the items coop_logo_enhanced of our two menus (ui/coop_main_text.menu and ui/coop_main_lockout.menu,
// tools/menus/gen_main_text.py: the logo's rows 108..171, so the two pictures' scan lines run on) get that copy as their
// background. The items are shown while the dvar ui_coop_logo is set: without the file, or while the texture is not there,
// nothing is drawn.
//
// The texture is this module's to keep: it is released before the device goes (vid_restart, a lost device) and made again after.
// The UI's menus are only walked from the main loop and from the menus' own loading: where a vid_restart says that the device
// is back, the UI still lists the menus it freed (a crash on 2026-12-23, the first run of qa/logo_one.txt).

namespace Components
{
	namespace
	{
		constexpr const char* FILE_NAME = "cod4coop/logo-enhanced.tga";
		constexpr const char* ITEM_NAME = "coop_logo_enhanced";
		constexpr const char* LOGO_NAME = "logo_cod2";
		constexpr int WIDTH = 512, HEIGHT = 64;
		constexpr int MAX_DEFS = 8, TRIES = 100;

		std::vector<std::uint8_t> pixels; // BGRA, rows from the top
		bool fileRead = false;
		IDirect3DTexture9* texture = nullptr;
		Game::Material material{};
		Game::MaterialTextureDef textureDefs[MAX_DEFS]{};
		Game::GfxImage image{};
		Game::dvar_s* shown = nullptr;
		int triesLeft = 0;
		bool said = false;

		// an uncompressed 32-bit TGA of the picture's size (what the tool writes)
		bool ReadPicture()
		{
			if (fileRead)
				return !pixels.empty();
			fileRead = true;
			std::string data;
			if (!Utils::IO::ReadFile(FILE_NAME, &data) || data.size() < 18)
			{
				Coop::Log("logo: no %s: the main menu keeps the game's logo as it is", FILE_NAME);
				return false;
			}
			const auto* head = reinterpret_cast<const std::uint8_t*>(data.data());
			const int idLength = head[0], width = head[12] | (head[13] << 8), height = head[14] | (head[15] << 8);
			const size_t at = 18 + static_cast<size_t>(idLength), size = static_cast<size_t>(WIDTH) * HEIGHT * 4;
			if (head[1] != 0 || head[2] != 2 || head[16] != 32 || width != WIDTH || height != HEIGHT || data.size() < at + size)
			{
				Coop::Log("logo: %s is not a %d x %d uncompressed 32-bit TGA (type %d, %d bits, %d x %d): not used", FILE_NAME, WIDTH,
					HEIGHT, head[2], head[16], width, height);
				return false;
			}
			pixels.resize(size);
			const bool fromTop = (head[17] & 0x20) != 0;
			for (int y = 0; y < HEIGHT; y++)
				std::memcpy(&pixels[static_cast<size_t>(y) * WIDTH * 4], head + at + static_cast<size_t>(fromTop ? y : HEIGHT - 1 - y) * WIDTH * 4,
					static_cast<size_t>(WIDTH) * 4);
			return true;
		}

		// the menus' items of that name (with a material: each gets it as its background); how many there are
		int Items(Game::Material* give)
		{
			char* dc = reinterpret_cast<char*>(0x1290F50); // uiInfo.uiDC: Menus at + 0x30, menuCount at + 0xA30 (CoopMenus.cpp)
			const int count = *reinterpret_cast<int*>(dc + 0xA30);
			auto** menus = reinterpret_cast<Game::menuDef_t**>(dc + 0x30);
			int found = 0;
			for (int i = 0; i < count && i < 640; i++)
			{
				const Game::menuDef_t* menu = menus[i];
				for (int k = 0; menu && menu->items && k < menu->itemCount; k++)
				{
					Game::itemDef_s* item = menu->items[k];
					if (!item || !item->window.name || std::strcmp(item->window.name, ITEM_NAME))
						continue;
					if (give)
						item->window.background = give;
					found++;
				}
			}
			return found;
		}

		// the item is drawn while this dvar is set (its "visible when" in the menu file)
		void Show(bool on)
		{
			if (!shown)
				shown = Dvars::Register::Dvar_RegisterBool("ui_coop_logo", "Co-op: the main menu's logo has its ENHANCED line "
					"(set by the mod when the picture is loaded)", false, Game::none);
			if (shown)
				shown->current.enabled = on;
		}

		// the word's texture on the game's device, and the copy of the logo's material that draws it
		bool Make()
		{
			if (texture)
				return true;
			if (!ReadPicture())
				return false;
			const Game::Material* logo = Game::DB_FindXAssetHeader(Game::ASSET_TYPE_MATERIAL, LOGO_NAME).material;
			if (!logo || !logo->textureTable || logo->textureCount < 1 || logo->textureCount > MAX_DEFS)
				return false;
			const Game::GfxImage* logoImage = logo->textureTable[0].u.image;
			if (!logoImage || !logoImage->texture.map)
				return false; // (not loaded yet)
			HRESULT hr = S_OK;
			IDirect3DTexture9* made = Fonts::CreateTexture(logoImage->texture.map, WIDTH, HEIGHT, 1, D3DFMT_A8R8G8B8, &hr);
			D3DLOCKED_RECT lock{};
			if (!made || FAILED(hr = made->LockRect(0, &lock, nullptr, 0)))
			{
				if (!said)
					Coop::Log("logo: no texture for the ENHANCED line (0x%08lx): the main menu keeps the game's logo as it is", hr);
				said = true;
				if (made)
					made->Release();
				triesLeft = 0;
				return false;
			}
			for (int y = 0; y < HEIGHT; y++)
				std::memcpy(static_cast<std::uint8_t*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch, &pixels[static_cast<size_t>(y) * WIDTH * 4],
					static_cast<size_t>(WIDTH) * 4);
			made->UnlockRect(0);

			image = *logoImage;
			image.texture.map = made;
			image.width = WIDTH;
			image.height = HEIGHT;
			image.name = ITEM_NAME;
			std::memcpy(textureDefs, logo->textureTable, sizeof(Game::MaterialTextureDef) * logo->textureCount);
			textureDefs[0].u.image = &image;
			material = *logo;
			material.info.name = ITEM_NAME;
			material.textureTable = textureDefs;
			texture = made;
			if (!said)
				Coop::Log("logo: the ENHANCED line is under the logo of %d menu item(s) (%s, %d x %d; the logo's image is %d x %d)",
					Items(nullptr), FILE_NAME, WIDTH, HEIGHT, logoImage->width, logoImage->height);
			said = true;
			return true;
		}

		void Try()
		{
			if (!Items(nullptr))
				return; // (our menus are not loaded: nothing to give the picture to)
			if (Make())
			{
				Items(&material);
				Show(true);
				return;
			}
			if (triesLeft-- > 0) // the logo's own image may not be loaded yet
				Scheduler::Once(Try, Scheduler::Pipeline::MAIN, 100ms);
		}

		// the device is about to be reset or made anew: nothing of ours may hold it (the item keeps the copy as its background
		// and is not drawn until the texture is there again)
		void Drop()
		{
			Show(false);
			if (texture)
				texture->Release();
			texture = nullptr;
			image.texture.map = nullptr;
		}
	}

	void CoopLogo::Apply()
	{
		triesLeft = TRIES;
		Try();
	}

	void CoopLogo::Install()
	{
		Renderer::OnDeviceRecoveryBegin(Drop);
		Renderer::OnDeviceRecoveryEnd([] { Scheduler::Once(Apply, Scheduler::Pipeline::MAIN); });
	}
}
