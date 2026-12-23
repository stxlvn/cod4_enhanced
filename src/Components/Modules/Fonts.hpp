#pragma once

namespace Components
{
	// Russian game: the text drawn with the mod's fonts (objective.ttf, default.otf, defaultBold.otf in <game dir>\cod4coop\fonts)
	// instead of the generic Cyrillic ones; a port of MW2 Enhanced's fonts.c (see Fonts.cpp)
	class Fonts : public Component
	{
	public:
		Fonts();

		// How many units a pixel of this font's table has: 1 for the game's own table, 2 or 4 once the mod's glyphs are on it (the
		// table's pixelHeight is then that many times the game's). The game scales its own texts by pixelHeight; a text drawn at a
		// raw scale (R_AddCmdDrawText without R_NormalizedTextScale) must be divided by this, or it comes out that many times larger.
		static int UnitsPerPixel(const Game::Font_s* font);

		// A texture of the mod's own on the device of one of the game's textures: in the managed pool, or a dynamic one in the
		// default pool where the device has no managed pool (r_d3d9ex 1; see modtex_create in Fonts.cpp). nullptr and *hr on failure.
		static IDirect3DTexture9* CreateTexture(IDirect3DTexture9* like, UINT width, UINT height, UINT levels, D3DFORMAT format, HRESULT* hr);

	private:
		static void* Find(int type, const char* name);
		static void Collect(Game::XAssetHeader header, void* userdata);
		static std::vector<std::pair<std::string, void*>> Loaded;
		static void Glow();
		static void Tick();
		static void Waiting(const std::string& why);
	};
}
