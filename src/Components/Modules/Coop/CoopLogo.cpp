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
// The split screen lobby's cards show what each player plays on, as MW2 Enhanced's do (its src/padicon.c, drawn here the same way):
// the items coop_device_pad and coop_device_kbm of ui/coop_split.menu get a gamepad, laid out like an Xbox 360 pad, or a keyboard
// and mouse, in further copies of that material. Shown while ui_coop_devices is set and the player has a device
// (ui_coop_split_p<n>_kind, CoopLobby.cpp).
//
// The textures are this module's to keep: they are released before the device goes (vid_restart, a lost device) and made again after.
// A copy of the material has its own constants and state bits, and it is made again each time the menus are loaded: the game's
// materials, images and technique sets are entries of pools that outlive a zone, but a material's tables lie in the zone's own
// memory, which a level start frees and overwrites (MW2 Enhanced crashed on this in the menu's last frame, its commit 383ee2a).
// The UI's menus are only walked from the main loop and from the menus' own loading: where a vid_restart says that the device
// is back, the UI still lists the menus it freed (a crash on 2026-12-23, the first run of qa/logo_one.txt).

namespace Components
{
	namespace
	{
		constexpr const char* FILE_NAME = "cod4coop/logo-enhanced.tga";
		constexpr const char* LOGO_NAME = "logo_cod2";
		constexpr int WIDTH = 512, HEIGHT = 64;
		constexpr int MAX_DEFS = 8, MAX_CONSTANTS = 16, MAX_STATES = 64, TRIES = 100;

		// a picture of ours: its texture, and the copy of the logo's material that draws it in the menus' items of that name
		struct Picture
		{
			const char* item;
			int width, height;
			std::vector<std::uint8_t> pixels; // BGRA, rows from the top
			IDirect3DTexture9* texture = nullptr;
			Game::Material material{};
			Game::MaterialTextureDef textureDefs[MAX_DEFS]{};
			Game::MaterialConstantDef constantDefs[MAX_CONSTANTS]{};
			Game::GfxStateBits stateDefs[MAX_STATES]{};
			Game::GfxImage image{};
		};
		Picture word{ "coop_logo_enhanced", WIDTH, HEIGHT };
		Picture devices[2]{ { "coop_device_pad", 0, 0 }, { "coop_device_kbm", 0, 0 } };

		bool fileRead = false;
		Game::dvar_s* shown = nullptr;
		Game::dvar_s* devicesShown = nullptr;
		int triesLeft = 0;
		bool said = false;

		// ---- the devices, drawn (from MW2 Enhanced's padicon.c)

		float Circle(float x, float y, float cx, float cy, float r)
		{
			return std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) - r;
		}

		float RoundRect(float x, float y, float cx, float cy, float halfWidth, float halfHeight, float r)
		{
			const float qx = std::fabs(x - cx) - halfWidth + r, qy = std::fabs(y - cy) - halfHeight + r;
			const float ox = (std::max)(qx, 0.0f), oy = (std::max)(qy, 0.0f);
			return std::sqrt(ox * ox + oy * oy) + (std::min)((std::max)(qx, qy), 0.0f) - r;
		}

		float Capsule(float x, float y, float ax, float ay, float bx, float by, float r)
		{
			const float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay;
			const float h = std::clamp((px * dx + py * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
			return std::sqrt((px - dx * h) * (px - dx * h) + (py - dy * h) * (py - dy * h)) - r;
		}

		// a union with rounded joins (k: how far the rounding reaches)
		float SmoothMin(float a, float b, float k)
		{
			const float h = std::clamp(0.5f + 0.5f * (b - a) / k, 0.0f, 1.0f);
			return b + (a - b) * h - k * h * (1.0f - h);
		}

		constexpr float PAD_CENTER = 0.78f; // the pad's layout: 1.56 wide, y 0.11 to 0.99 with its outline and shadow

		float PadBody(float x, float y)
		{
			float d = RoundRect(x, y, PAD_CENTER, 0.39f, 0.52f, 0.25f, 0.2f);
			d = SmoothMin(d, Capsule(x, y, PAD_CENTER - 0.42f, 0.42f, PAD_CENTER - 0.55f, 0.78f, 0.17f), 0.08f);
			return SmoothMin(d, Capsule(x, y, PAD_CENTER + 0.42f, 0.42f, PAD_CENTER + 0.55f, 0.78f, 0.17f), 0.08f);
		}

		// a stick: a light ring with a grey cap
		bool Stick(float x, float y, float cx, float cy, float& grey)
		{
			const float d = Circle(x, y, cx, cy, 0.095f);
			if (d >= 0.0f)
				return false;
			grey = d > -0.024f ? 0.9f : Circle(x, y, cx, cy, 0.045f) < 0.0f ? 0.62f : 0.1f;
			return true;
		}

		// One sample of the pad: a black body with a white outline, light grey details, a soft dark edge and shadow
		void SamplePad(float x, float y, float& grey, float& alpha)
		{
			constexpr float line = 0.024f, edge = 0.016f, c = PAD_CENTER;
			const float body = PadBody(x, y);
			grey = alpha = 0.0f;
			if (body >= 0.0f)
			{
				if (body < edge)
					alpha = 0.45f;
				else if (PadBody(x - 0.02f, y - 0.03f) < 0.0f)
					alpha = 0.25f;
				return;
			}
			alpha = 1.0f;
			grey = body > -line ? 0.93f : 0.1f;
			if (body > -line || Stick(x, y, c - 0.34f, 0.34f, grey) || Stick(x, y, c + 0.17f, 0.5f, grey))
				return;
			const float px = std::fabs(x - (c - 0.17f)), py = std::fabs(y - 0.5f); // the d-pad
			bool detail = (px < 0.024f && py < 0.07f) || (py < 0.024f && px < 0.07f);
			constexpr float faces[4][2] = { { 0.34f, 0.265f }, { 0.34f, 0.415f }, { 0.265f, 0.34f }, { 0.415f, 0.34f } };
			for (const auto& f : faces)
				detail |= Circle(x, y, c + f[0], f[1], 0.036f) < 0.0f;
			const float guide = Circle(x, y, c, 0.25f, 0.05f); // (a ring), Back and Start beside it
			if (detail || (guide < 0.0f && guide > -0.018f))
				grey = 0.75f;
			else if (Circle(x, y, c - 0.13f, 0.36f, 0.022f) < 0.0f || Circle(x, y, c + 0.13f, 0.36f, 0.022f) < 0.0f)
				grey = 0.6f;
		}

		// the keyboard and mouse, in the pixels of MW2's picture (keyboard x 45-525, y 160-405; mouse x 560-700, y 265-475; its cable)
		float KeyboardBody(float x, float y)
		{
			return (std::min)(RoundRect(x, y, 285.0f, 282.0f, 240.0f, 123.0f, 16.0f), RoundRect(x, y, 630.0f, 370.0f, 70.0f, 105.0f, 64.0f));
		}

		void SampleKeyboard(float x, float y, float& grey, float& alpha)
		{
			constexpr float line = 6.0f, edge = 4.0f;
			const float body = KeyboardBody(x, y);
			grey = alpha = 0.0f;
			if (body >= 0.0f)
			{
				const float cable = 626.0f - 8.0f * std::sin((y - 115.0f) / 150.0f * 3.7f);
				if (y > 115.0f && y < 268.0f && std::fabs(x - cable) < 2.2f)
				{
					grey = 0.85f;
					alpha = 1.0f;
				}
				else if (body < edge)
					alpha = 0.45f;
				else if (KeyboardBody(x - 10.0f, y - 14.0f) < 0.0f)
					alpha = 0.28f;
				return;
			}
			alpha = 1.0f;
			grey = body > -line ? 0.95f : 0.1f;
			if (body > -line)
				return;
			if (x >= 540.0f) // the mouse: its two buttons
			{
				if ((std::fabs(x - 630.0f) < 3.0f && y < 340.0f && y > 262.0f) || std::fabs(y - 340.0f) < 3.0f)
					grey = 0.95f;
				return;
			}
			constexpr struct { float y, height, x, width, step; int keys; } rows[] = { { 190.0f, 12.0f, 70.0f, 30.0f, 38.0f, 11 },
				{ 242.0f, 29.0f, 72.0f, 29.0f, 38.0f, 11 }, { 281.0f, 29.0f, 52.0f, 29.0f, 38.0f, 12 }, { 321.0f, 29.0f, 72.0f, 29.0f, 38.0f, 11 } };
			for (const auto& r : rows)
			{
				const float key = std::floor((x - r.x) / r.step);
				if (std::fabs(y - r.y) < r.height / 2.0f && key >= 0.0f && key < static_cast<float>(r.keys) && x - r.x - key * r.step < r.width)
					grey = 0.8f;
			}
			if (RoundRect(x, y, 285.0f, 367.0f, 150.0f, 15.0f, 3.0f) < 0.0f) // the space bar
				grey = 0.8f;
		}

		// twice as wide as high, each pixel the average of 4 x 4 samples; the size by the screen's (the items are 72 x 36 of 480 high)
		void DrawDevices()
		{
			const int height = *reinterpret_cast<const int*>(0x85BCA8) >= 1000 ? 128 : 64; // cls.vidConfig.displayHeight
			for (int k = 0; k < 2; k++)
			{
				auto& p = devices[k];
				if (p.height == height)
					continue;
				p.height = height;
				p.width = height * 2;
				p.pixels.resize(static_cast<size_t>(p.width) * p.height * 4);
				const float unit = (k ? 360.0f : 0.88f) / static_cast<float>(height); // the layout's height on the texture's
				const float left = (k ? 370.0f : PAD_CENTER) - unit * static_cast<float>(height), top = k ? 115.0f : 0.11f;
				for (int i = 0; i < p.width * p.height; i++)
				{
					float grey = 0.0f, alpha = 0.0f;
					for (int n = 0; n < 16; n++)
					{
						float g = 0.0f, a = 0.0f;
						const float x = left + unit * (static_cast<float>(i % p.width) + (static_cast<float>(n % 4) + 0.5f) / 4.0f);
						const float y = top + unit * (static_cast<float>(i / p.width) + (static_cast<float>(n / 4) + 0.5f) / 4.0f);
						(k ? SampleKeyboard : SamplePad)(x, y, g, a);
						grey += g * a;
						alpha += a;
					}
					auto* out = &p.pixels[static_cast<size_t>(i) * 4];
					out[0] = out[1] = out[2] = static_cast<std::uint8_t>(alpha > 0.0f ? grey / alpha * 255.0f + 0.5f : 0.0f);
					out[3] = static_cast<std::uint8_t>(alpha / 16.0f * 255.0f + 0.5f);
				}
			}
		}

		// ---- the word

		// an uncompressed 32-bit TGA of the picture's size (what the tool writes)
		bool ReadPicture()
		{
			if (fileRead)
				return !word.pixels.empty();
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
			word.pixels.resize(size);
			const bool fromTop = (head[17] & 0x20) != 0;
			for (int y = 0; y < HEIGHT; y++)
				std::memcpy(&word.pixels[static_cast<size_t>(y) * WIDTH * 4], head + at + static_cast<size_t>(fromTop ? y : HEIGHT - 1 - y) * WIDTH * 4,
					static_cast<size_t>(WIDTH) * 4);
			return true;
		}

		// the menus' items of that name (with a material: each gets it as its background); how many there are
		int Items(const char* name, Game::Material* give)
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
					if (!item || !item->window.name || std::strcmp(item->window.name, name))
						continue;
					if (give)
						item->window.background = give;
					found++;
				}
			}
			return found;
		}

		// the items are drawn while these dvars are set (their "visible when" in the menu files)
		void Show(bool logo, bool pictures)
		{
			if (!shown)
				shown = Dvars::Register::Dvar_RegisterBool("ui_coop_logo", "Co-op: the main menu's logo has its ENHANCED line "
					"(set by the mod when the picture is loaded)", false, Game::none);
			if (!devicesShown)
				devicesShown = Dvars::Register::Dvar_RegisterBool("ui_coop_devices", "Co-op: the pictures of the players' devices are "
					"there (set by the mod)", false, Game::none);
			if (shown)
				shown->current.enabled = logo;
			if (devicesShown)
				devicesShown->current.enabled = pictures;
		}

		// the copy of the logo's material that draws a picture: everything the game keeps in a zone's memory is copied too
		void Copy(const Game::Material* logo, Picture& p)
		{
			p.image = *logo->textureTable[0].u.image;
			p.image.texture.map = p.texture;
			p.image.width = static_cast<decltype(p.image.width)>(p.width);
			p.image.height = static_cast<decltype(p.image.height)>(p.height);
			p.image.name = p.item;
			std::memcpy(p.textureDefs, logo->textureTable, sizeof(Game::MaterialTextureDef) * logo->textureCount);
			p.textureDefs[0].u.image = &p.image;
			if (logo->constantTable)
				std::memcpy(p.constantDefs, logo->constantTable, sizeof(Game::MaterialConstantDef) * logo->constantCount);
			if (logo->stateBitsTable)
				std::memcpy(p.stateDefs, logo->stateBitsTable, sizeof(Game::GfxStateBits) * logo->stateBitsCount);
			Game::Material made = *logo;
			made.info.name = p.item;
			made.textureTable = p.textureDefs;
			made.constantTable = logo->constantTable ? p.constantDefs : nullptr;
			made.stateBitsTable = logo->stateBitsTable ? p.stateDefs : nullptr;
			p.material = made;
		}

		// a picture's texture on the game's device, and its material
		bool Make(Picture& p)
		{
			const Game::Material* logo = Game::DB_FindXAssetHeader(Game::ASSET_TYPE_MATERIAL, LOGO_NAME).material;
			if (!logo || !logo->textureTable || logo->textureCount < 1 || logo->textureCount > MAX_DEFS || logo->constantCount < 0
				|| logo->constantCount > MAX_CONSTANTS || logo->stateBitsCount < 0 || logo->stateBitsCount > MAX_STATES)
				return false;
			const Game::GfxImage* logoImage = logo->textureTable[0].u.image;
			if (!logoImage || !logoImage->texture.map)
				return false; // (not loaded yet)
			if (p.texture)
			{
				Copy(logo, p); // (the menus were loaded again: the logo's own tables may lie elsewhere now)
				return true;
			}
			HRESULT hr = S_OK;
			IDirect3DTexture9* made = Fonts::CreateTexture(logoImage->texture.map, p.width, p.height, 1, D3DFMT_A8R8G8B8, &hr);
			D3DLOCKED_RECT lock{};
			if (!made || FAILED(hr = made->LockRect(0, &lock, nullptr, 0)))
			{
				if (!said)
					Coop::Log("logo: no texture for %s (0x%08lx): the menus go without it", p.item, hr);
				said = true;
				if (made)
					made->Release();
				triesLeft = 0;
				return false;
			}
			const size_t row = static_cast<size_t>(p.width) * 4;
			for (int y = 0; y < p.height; y++)
				std::memcpy(static_cast<std::uint8_t*>(lock.pBits) + static_cast<size_t>(y) * lock.Pitch, &p.pixels[static_cast<size_t>(y) * row], row);
			made->UnlockRect(0);
			p.texture = made;
			Copy(logo, p);
			if (!said && &p == &word)
			{
				Coop::Log("logo: the ENHANCED line is under the logo of %d menu item(s) (%s, %d x %d; the logo's image is %d x %d)",
					Items(p.item, nullptr), FILE_NAME, WIDTH, HEIGHT, logoImage->width, logoImage->height);
				said = true;
			}
			return true;
		}

		void Try()
		{
			bool again = false, logo = false, pictures = false;
			if (Items(word.item, nullptr) && ReadPicture()) // (else our menus are not loaded: nothing to give the picture to)
			{
				logo = Make(word);
				if (logo)
					Items(word.item, &word.material);
				again = !logo;
			}
			if (Items(devices[0].item, nullptr))
			{
				DrawDevices();
				pictures = Make(devices[0]) && Make(devices[1]);
				for (auto& p : devices)
					if (pictures)
						Items(p.item, &p.material);
				again |= !pictures;
			}
			Show(logo, pictures);
			if (again && triesLeft-- > 0) // the logo's own image may not be loaded yet
				Scheduler::Once(Try, Scheduler::Pipeline::MAIN, 100ms);
		}

		// the device is about to be reset or made anew: nothing of ours may hold it (the items keep the copies as their background
		// and are not drawn until the textures are there again)
		void Drop()
		{
			Show(false, false);
			for (Picture* p : { &word, &devices[0], &devices[1] })
			{
				if (p->texture)
					p->texture->Release();
				p->texture = nullptr;
				p->image.texture.map = nullptr;
			}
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
