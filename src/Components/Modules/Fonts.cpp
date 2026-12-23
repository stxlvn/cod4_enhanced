// Russian game: fonts closer to the English original (a port of MW2 Enhanced's fonts.c, same owner, to IW3SP-MOD / CoD4).
//
// The Russian CoD4 draws its text with generic Cyrillic fonts. The mod replaces the glyphs of the game's font assets with glyphs
// rendered by Windows GDI from the user-selectable files objective.ttf, default.otf and defaultBold.otf in <game dir>\cod4coop\fonts
// (where the bundled ones come from: cod4coop/fonts/FONTS.txt; users can replace the files without changing their names).
//
// How the game's fonts work (IW3, Game::Font_s / Game::Glyph in Structs.hpp):
//   Font_s (asset type 0x13): name, pixelHeight (int), glyphCount (int), Material *material, Material *glowMaterial, Glyph *glyphs.
//   Glyph (24 bytes): letter (u16, a Windows-1251 code in the Russian game), x0 y0 (s8: from the pen to the glyph's top left; the
//   pen is at the bottom of the font's cell), dx (u8 advance), pixelWidth pixelHeight (u8), pad, s0 t0 s1 t1 (floats: the glyph's
//   rectangle in the atlas).
//   The atlas is a material's first texture: Material -> textureTable (MaterialTextureDef, 16 bytes, GfxImage * at +8) -> GfxImage
//   (IW3: mapType at +0, the IDirect3DTexture9 * at +4, width/height u16, cardMemory int[2]).
//   The English game keeps all fonts on one atlas (fonts/gamefonts_pc); IW3SP-MOD's Russian fonts use two (ru_gamefonts_1 / _2).
//   The mod builds one atlas for all the planned fonts, installs it into the first font's atlas image and points every patched
//   font at that material (its glyph rectangles all refer to the new atlas).
// A replacement atlas is built on the game's own D3D9 device. Its glyphs are rasterized at 8x resolution, while the game's glyph
// metrics remain in logical 1x coordinates. The texture has ATLAS_MIPS levels (8x to 1x). Latin letters and their Cyrillic
// look-alikes share identical bitmaps, as they do in the game's own tables.
// The game places a glyph on a grid of whole units only (x0, y0, pixelWidth, pixelHeight, dx). Each glyph's bitmap is therefore
// grown with a transparent margin to a whole number of units on all four sides (the fontgrid helpers below), and its quad is that
// size: the bitmap lands on the quad exactly, with no stretch and no rounding of the ink's edges.
// The unit is 1 / m of a logical pixel (the method of ttf2iwi): a font's pixelHeight is written as its height * m and the engine
// scales text by it, so the size on the screen stays and the positions and advances get m times finer. m is 4, 2 or 1: the finest
// that all glyphs of the font fit in the record's 8-bit fields.
// Runs on the main thread (Scheduler MAIN loop, every 500 ms): patches once the Russian language and the fonts are there, and again
// when the game reloads them (vid_restart, a new language).
#include "STDInc.hpp"

namespace
{
// The game's glyph quads live on a grid (x0, y0 are s8, pixelWidth and pixelHeight u8, dx u8), while fonts.c rasterizes every glyph at FONT_RENDER_SCALE (k) texels per logical
// pixel. The grid's unit is 1/m of a logical pixel: the font's pixelHeight is stored as size * m and the engine normalizes text by it, so the size on the screen does not
// change with m (the method of ttf2iwi: m = 1 is the stock whole-pixel table, m = 2 or 4 puts positions and advances on a half or quarter of a pixel). One unit is q = k / m
// texels. m must divide k.
//
// Rounding the four edges of the ink to the grid one by one (the quad then no longer matches the bitmap that is stretched onto it) makes equal letters differ by up to
// a unit in height and position, and stretches some glyphs by more than 10 % at small sizes: the text looks like it jumps up and down. The fix is to grow the quad
// outwards to the grid, and to put the same transparent margin around the bitmap, so that the quad and the bitmap are exactly q texels per unit and nothing is resampled
// or moved.
//
// Pure integer maths, no Windows headers: tools/test_fontgrid.c checks it on any host.


// Floor and ceiling of a / d for d > 0 and any sign of a (C division truncates towards zero).
static inline int fontgrid_floor_div(int a, int d)
{
	int q = a / d;
	return (a % d != 0 && a < 0) ? q - 1 : q;
}

static inline int fontgrid_ceil_div(int a, int d)
{
	return -fontgrid_floor_div(-a, d);
}

#define FONT_RENDER_SCALE 8 // k
#define FONT_GRID_MAX 4

// value / d rounded to the nearest integer, halves away from zero (an advance in texels to units).
static inline int fontgrid_round_div(double value, int d)
{
	double v = value / d;
	return v < 0.0 ? -(int)(-v + 0.5) : (int)(v + 0.5);
}

typedef struct {
	int left;     // units from the pen to the quad's left edge (the game's x0)
	int top;      // units from the baseline up to the quad's top edge
	int width;    // quad size in units (the game's pixelWidth, pixelHeight)
	int height;
	int pad_left; // transparent texels to add left of / above the rasterized ink so that it fills the quad exactly (0 .. scale - 1)
	int pad_top;
} FontGridBox;

// The ink as the rasterizer reports it, in texels: ox from the pen to the ink's left edge, oy from the baseline up to the ink's top edge (GDI's gmptGlyphOrigin), w and h its
// size; scale = q texels per unit. The result is the smallest whole-unit quad that holds all of it. The bitmap to put on the quad is (width * scale) x (height * scale)
// texels with the ink at (pad_left, pad_top).
static inline FontGridBox fontgrid_box(int ox, int oy, int w, int h, int scale)
{
	FontGridBox b;
	int right = fontgrid_ceil_div(ox + w, scale);
	int bottom = fontgrid_floor_div(oy - h, scale);
	b.left = fontgrid_floor_div(ox, scale);
	b.top = fontgrid_ceil_div(oy, scale);
	b.width = right - b.left;
	b.height = b.top - bottom;
	b.pad_left = ox - b.left * scale;
	b.pad_top = b.top * scale - oy;
	return b;
}

// Everything the game's 24-byte glyph record needs from one glyph, in units.
typedef struct {
	FontGridBox box;
	int y0; // from the pen (the bottom of the font's cell) up: -(baseline + top)
	int dx; // the advance
} FontGridMetrics;

// `base` is the baseline's height above the pen in units, `adv` the advance in texels. A glyph without ink (w or h 0) has no box.
static inline FontGridMetrics fontgrid_metrics(int ox, int oy, int w, int h, double adv, int base, int scale)
{
	FontGridMetrics g = {{0, 0, 0, 0, 0, 0}, 0, fontgrid_round_div(adv, scale)};
	if (w > 0 && h > 0) {
		g.box = fontgrid_box(ox, oy, w, h, scale);
		g.y0 = -(base + g.box.top);
	}
	return g;
}

// 1 when the record's fields hold the values: x0, y0 s8, pixelWidth, pixelHeight, dx u8. A glyph without ink needs only its advance to fit.
static inline int fontgrid_in_range(const FontGridMetrics *g, int has_ink)
{
	if (g->dx > 255)
		return 0;
	if (!has_ink)
		return 1;
	return g->box.left >= -128 && g->box.left <= 127 && g->y0 >= -128 && g->y0 <= 127 && g->box.width >= 1 && g->box.width <= 255 && g->box.height >= 1 &&
	       g->box.height <= 255;
}

// IW3 layout (Game::Font_s, Game::Material, Game::GfxImage)
#define FONT_HEIGHT 4
#define FONT_COUNT 8
#define FONT_MATERIAL 0x0c
#define FONT_GLOW 0x10
#define FONT_GLYPHS 0x14
#define MATERIAL_TABLE offsetof(Game::Material, textureTable)
#define IMAGE_TEX offsetof(Game::GfxImage, texture)
#define IMAGE_DIMS offsetof(Game::GfxImage, width)
#define IMAGE_DATALEN offsetof(Game::GfxImage, cardMemory)
#define FONT_ASSET_TYPE Game::ASSET_TYPE_FONT

// ---- what MW2 Enhanced took from its other files ----
void log_printf(const char* fmt, ...)
{
	char buf[2048];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	Components::Coop::Log("%s", buf);
}

Game::dvar_s* fonts_enable = nullptr;
Game::dvar_s* fonts_force = nullptr;
Game::dvar_s* fonts_lod = nullptr;
Game::dvar_s* fonts_mip = nullptr;

int settings_fonts(void) { return fonts_enable && fonts_enable->current.enabled; }

// How the atlas is filtered. A texture's filter in a material is a code (3 bits the filter, 2 bits the mip mode, 3 bits clamping); the engine turns it into Direct3D's
// states through a table of 24 (0x1DA84F0, made by R_SetTexFilter 0x619060 from the r_texFilter* dvars). The text must not follow those dvars: the game's "Force
// Trilinear" mixes the level with more pixels than the text has on the screen with the one that has fewer, and that is a blur. The bias here (fonts_lod) takes the mix one level
// up, to about the exact part of every pixel that the letter covers. The code (filter 5, mip mode 2) is one the game has no meaning for, so its table entry is the text's
// alone. Bit 31 of the entry, which the engine passes on without looking at it, tells the wrapped R_HW_SetSamplerState (0x618B10) to give the sampler the bias.
constexpr std::uint8_t TEXT_SAMPLER = 0x15;
constexpr std::uint32_t TEXT_FLAG = 0x80000000;
constexpr std::uintptr_t SAMPLER_TABLE = 0x1DA84F0;
float text_lod = -0.8f;

void __cdecl TextFilter()
{
	const bool linear = !fonts_mip || fonts_mip->current.enabled;
	// min and mag linear, no anisotropy, between the levels: the nearest one or a mix of two
	*reinterpret_cast<std::uint32_t*>(SAMPLER_TABLE + TEXT_SAMPLER * 4) = TEXT_FLAG | (linear ? 0x20000u : 0x10000u) | 0x2201u;
	if (fonts_lod)
		text_lod = fonts_lod->current.value;
}

// 0x6191CF, R_SetTexFilter after its loop: mov edx, r_texFilterMipBias (the pointer at 0x18CB3D8)
__declspec(naked) void SetTexFilter_Stub()
{
	__asm
	{
		pushad
		call TextFilter
		popad
		mov edx, ds:[0x18CB3D8]
		push 0x6191D5
		retn
	}
}

// R_HW_SetSamplerState: EAX the new state, EDI the device, on the stack the sampler and the old state
__declspec(naked) void SetSamplerState_Stub()
{
	__asm
	{
		mov edx, [esp + 8]
		xor edx, eax
		jns same // TEXT_FLAG did not change
		mov ecx, text_lod
		test eax, eax
		js set
		mov ecx, ds:[0x1626C54] // the game's own bias
	set:
		push eax
		push ecx
		push 8 // D3DSAMP_MIPMAPLODBIAS
		push dword ptr [esp + 0x10] // the sampler
		push edi
		mov edx, [edi]
		call dword ptr [edx + 0x114]
		pop eax
	same:
		push 0x618B10
		retn
	}
}

// The glow behind a text. The engine draws the letter four more times, 1.75 times as wide and 1.125 times as tall, shifted by a table (0x6C2B34, x and y of +-1) times two of
// the font's own pixels. Its material draws only what is at least half opaque (alpha test >= 128), so the copies' edges are hard, and on fonts as sharp as the mod's the eye
// sees stripes and boxes around the letters. There the copies are GLOW_COPIES, so much fainter, at points of a disc that spreads them as far as the engine's four are on
// the English game's font: that game's glow, blurred. The engine's loop (0x5FE9C6 to 0x5FEB7F) is left alone and only gets another table.
constexpr int GLOW_COPIES = 8; // (more would be a few 256ths of a colour each, and rounded off)
constexpr int GLOW_ENGINE_COPIES = 4;
constexpr float GLOW_ENGINE_FONT = 35.0f;  // the height of the English game's font, in its pixels
constexpr float GLOW_RADIUS = 2.0f;        // of the disc, in the table's +-1 (as spread along x and y as four copies at +-1)
float glow_offsets[GLOW_COPIES][2];
std::uint32_t glow_share = 256;            // how bright a copy is, in 256ths

// 0x5FEAF4, before the engine draws a copy: mov ecx, [esp + 0x10], its colour, and movzx edx, byte ptr [esi + 6]
__declspec(naked) void GlowColor_Stub()
{
	__asm
	{
		mov edx, [esp + 0x10]
		mov ecx, edx
		and edx, 0x00FF00FF // red and blue
		imul edx, glow_share
		shr edx, 8
		and edx, 0x00FF00FF
		mov eax, ecx
		and eax, 0x0000FF00 // green
		imul eax, glow_share
		shr eax, 8
		and eax, 0x0000FF00
		and ecx, 0xFF000000
		or ecx, edx
		or ecx, eax
		movzx edx, byte ptr [esi + 6]
		push 0x5FEAFC
		retn
	}
}

int localize_is_russian(void)
{
	if (fonts_force && fonts_force->current.enabled)
		return 1;
	const auto* loc = Dvars::Functions::Dvar_FindVar("loc_language");
	if (!loc)
		return 0;
	const char* name = Game::SEH_GetLanguageName(loc->current.integer);
	return name && !_stricmp(name, "russian");
}

// textures on the game's device (MW2 Enhanced's modtex.c without its native DX11/12 path)
void modtex_max_size(void* tex, int* w, int* h)
{
	*w = *h = 0;
	IDirect3DDevice9* dev = nullptr;
	D3DCAPS9 caps;
	if (SUCCEEDED(static_cast<IDirect3DTexture9*>(tex)->GetDevice(&dev)) && dev)
	{
		if (SUCCEEDED(dev->GetDeviceCaps(&caps)))
		{
			*w = static_cast<int>(caps.MaxTextureWidth);
			*h = static_cast<int>(caps.MaxTextureHeight);
		}
		dev->Release();
	}
}

// IID_IDirect3DDevice9Ex (d3d9.h; here so no GUID library is needed)
static const GUID IID_Device9Ex = {0xb18b10ce, 0x2649, 0x405a, {0x87, 0x0f, 0x95, 0xf7, 0x77, 0xd4, 0x31, 0x3a}};

// A texture like the game's. With r_d3d9ex 1 the game's device is a D3D9Ex device, which has no managed pool (CreateTexture
// there fails with D3DERR_INVALIDCALL: the Russian fonts never loaded and the atlas was rebuilt on every font asset, an
// owner's log of 6 December): a dynamic texture in the default pool, as the D3D9Ex module does for the game's own textures
// (an Ex device is never lost, so the default pool needs no reset handling). The device may not say that it is one: dxwrapper's
// stands in between and answers as a plain device, so a refused managed texture is asked for again the other way.
IDirect3DTexture9* modtex_create(void* like, UINT w, UINT h, UINT levels, D3DFORMAT format, HRESULT* out_hr)
{
	IDirect3DDevice9* dev = nullptr;
	IDirect3DTexture9* tex = nullptr;
	if (out_hr)
		*out_hr = E_POINTER;
	if (!like || FAILED(static_cast<IDirect3DTexture9*>(like)->GetDevice(&dev)) || !dev)
		return nullptr;
	DWORD usage = 0;
	D3DPOOL pool = D3DPOOL_MANAGED;
	void* ex = nullptr;
	if (SUCCEEDED(dev->QueryInterface(IID_Device9Ex, &ex)) && ex)
	{
		static_cast<IUnknown*>(ex)->Release();
		usage = D3DUSAGE_DYNAMIC;
		pool = D3DPOOL_DEFAULT;
	}
	HRESULT hr = dev->CreateTexture(w, h, levels, usage, format, pool, &tex, nullptr);
	if (hr == D3DERR_INVALIDCALL && pool == D3DPOOL_MANAGED)
		hr = dev->CreateTexture(w, h, levels, D3DUSAGE_DYNAMIC, format, D3DPOOL_DEFAULT, &tex, nullptr);
	dev->Release();
	if (out_hr)
		*out_hr = hr;
	return FAILED(hr) ? nullptr : tex;
}

HRESULT modtex_lock(IDirect3DTexture9* tex, UINT level, D3DLOCKED_RECT* lr, DWORD flags) { return tex->LockRect(level, lr, nullptr, flags); }
HRESULT modtex_unlock(IDirect3DTexture9* tex, UINT level) { return tex->UnlockRect(level); }
void modtex_release(IDirect3DTexture9* tex) { if (tex) tex->Release(); }

// a font atlas material of the game (English fonts/gamefonts_pc, IW3SP-MOD's Russian ru_gamefonts_1 and _2)
int is_atlas_material_name(const char* name)
{
	// (IW3SP-MOD names its Russian atlases without the "fonts/" folder: ru_gamefonts_1, ru_gamefonts_2)
	return name && strstr(name, "gamefonts") != nullptr && !strstr(name, "_glow");
}

#define DEF_IMAGE 8
#define GLYPH_SIZE 24
#define SYSTEM_FALLBACK_WIDTH_PERCENT 86
#define ATLAS_MIN_WIDTH 1024
#define ATLAS_MAX_SIZE 4096
#define ATLAS_GLYPH_PADDING 1
#define FONT_FILE_MARKER "MW2F"
// Levels of the atlas: 8x, 4x, 2x and 1x of the logical size. The packer puts every glyph in a cell whose origin and size are multiples of 8 pixels, so a
// texel of these levels never covers two cells (a 0.5x level would, and bleed one glyph into its neighbour).
#define ATLAS_MIPS 4
#define ATLAS_CELL FONT_RENDER_SCALE

// The faces are the supplied files in cod4coop\fonts: objective.ttf is the in-level text (the English game's squarish stroke font; drawn by
// tools/fonts/make_objective.py), default.otf and defaultBold.otf the menus and subtitles (the English game's Conduit; tools/fonts/make_menu.py).
// The font assets that live on the shared atlas, the face of each asset, and the size and place of its letters in the English game's own
// tables: cap is the height of H, baseline the height of the baseline above the pen, both as a fraction of the asset's pixelHeight.
enum { FACE_OBJECTIVE, FACE_TEXT, FACE_BOLD, FACE_COUNT };
static const char *const face_files[FACE_COUNT] = {"objective.ttf", "default.otf", "defaultBold.otf"};

static const struct {
	const char *name;
	int face;
	double cap, baseline;
} plan[] = {
	// the IW3 names (R_RegisterFont("fonts/objectiveFont") etc.; MW2's table had them in lower case)
	{"fonts/bigFont", FACE_TEXT, 0.555, 0.195},	  {"fonts/extraBigFont", FACE_TEXT, 0.555, 0.195}, {"fonts/objectiveFont", FACE_OBJECTIVE, 0.56, 0.197},
	{"fonts/normalFont", FACE_TEXT, 0.555, 0.195}, {"fonts/smallFont", FACE_TEXT, 0.555, 0.195},   {"fonts/boldFont", FACE_BOLD, 0.555, 0.19},
	{"fonts/consoleFont", FACE_TEXT, 0.533, 0.255},
};
#define PLAN_COUNT (int)(sizeof(plan) / sizeof(plan[0]))

typedef struct {
	// A bitmap is made twice. render() gives the ink as GDI drew it (w, h tight, ox, oy its place). Once the font's grid is known (finish_job), grid_bitmap() makes
	// the bitmap that goes into the atlas from it: the same ink with a transparent margin up to the grid's units, w = lw * q, h = lh * q, and the tight one is dropped.
	int w, h;       // FONT_RENDER_SCALE x bitmap dimensions, used for atlas packing (0 for a blank glyph)
	int ox, oy;     // tight bitmap only: FONT_RENDER_SCALE x left bearing and top above the baseline
	int left, top;  // gridded bitmap only: the quad in units: from the pen to its left edge, from the baseline up to its top edge (the glyph's x0 and, with the baseline, y0)
	int lw, lh;     // the quad's size in units (pixelWidth, pixelHeight)
	double adv;     // FONT_RENDER_SCALE x advance; -1 means the face has no matching character
	uint8_t *alpha; // w * h, 0..255
	uint32_t hash;
	int x, y;       // where the bitmap sits in the atlas (set by the packer)
	int shared;     // index of an identical bitmap, or -1
} Bitmap;

static Bitmap *bitmaps;
static int bitmap_count, bitmap_cap;

static int readable(const void *p, size_t size)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
		return 0;
	return (const uint8_t *)p + size <= (const uint8_t *)mbi.BaseAddress + mbi.RegionSize;
}

// Resolve the shared atlas through Material -> textureTable -> GfxImage.
static uint8_t *material_image(const uint8_t *material)
{
	if (!material || !readable(material, MATERIAL_TABLE + sizeof(void *)))
		return NULL;
	const uint8_t *table = *(const uint8_t *const *)(material + MATERIAL_TABLE);
	if (!table || !readable(table, 16))
		return NULL;
	uint8_t *image = *(uint8_t *const *)(table + DEF_IMAGE);
	return image && readable(image, 0x30) ? image : NULL;
}

// ---- GDI: the faces and their glyphs --------------------------------------------------------------------
// GDI selects an HFONT by family name, not by file. Give each private in-memory copy a process-unique
// family name so an installed font with the same original name cannot win GDI font matching.
static wchar_t font_dir[MAX_PATH];
static HDC dc;
static int faces_loaded;
static SRWLOCK faces_lock = SRWLOCK_INIT;
static wchar_t family[FACE_COUNT][LF_FACESIZE];
static LONG face_weight[FACE_COUNT];
static BYTE face_italic[FACE_COUNT];
static BYTE face_is_private[FACE_COUNT];
static uint64_t face_file_hash[FACE_COUNT]; // (the atlas cache's key: a private face's file, FNV-1a 64 of its bytes and size)

static uint64_t font_fnv64(const uint8_t *p, size_t n, uint64_t h)
{
	for (size_t i = 0; i < n; i++)
		h = (h ^ p[i]) * 1099511628211ull;
	return h;
}
static int face_width_percent[FACE_COUNT];
static void *font_memory[FACE_COUNT];
static HANDLE font_memory_handles[FACE_COUNT];
static wchar_t system_fallback_family[LF_FACESIZE];
static int system_fallback_width_percent = SYSTEM_FALLBACK_WIDTH_PERCENT;

static uint16_t font_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static uint32_t font_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

// Read a font file once. Files carrying the MW2F marker are restored to the
// standard TrueType-flavoured SFNT signature in memory; the file on disk is
// never modified. The marker is accepted for any of the three configured faces.
static uint8_t *read_font_file(const wchar_t *path, size_t *out_size)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        log_printf("fonts: cannot open %ls", path);
        return NULL;
    }

    LARGE_INTEGER file_size;
    if (!GetFileSizeEx(file, &file_size) || file_size.QuadPart < 12 || file_size.QuadPart > 64 * 1024 * 1024) {
        log_printf("fonts: invalid or oversized font file %ls", path);
        CloseHandle(file);
        return NULL;
    }

    size_t size = (size_t)file_size.QuadPart;
    uint8_t *data = (uint8_t *)malloc(size);
    if (!data) {
        log_printf("fonts: out of memory reading %ls", path);
        CloseHandle(file);
        return NULL;
    }

    size_t received = 0;
    while (received < size) {
        DWORD chunk = (DWORD)(size - received > 1024 * 1024 ? 1024 * 1024 : size - received);
        DWORD actual = 0;
        if (!ReadFile(file, data + received, chunk, &actual, NULL) || !actual) {
            log_printf("fonts: failed reading %ls", path);
            free(data);
            CloseHandle(file);
            return NULL;
        }
        received += actual;
    }
    CloseHandle(file);

    if (memcmp(data, FONT_FILE_MARKER, 4) == 0) {
        data[0] = 0x00;
        data[1] = 0x01;
        data[2] = 0x00;
        data[3] = 0x00;
    }

    *out_size = size;
    return data;
}

// Read the weight and italic style from the font's own OS/2 and head tables.
// This avoids registering the path on disk, which also means marked files can
// be loaded without creating a temporary unmarked copy.
static int get_font_face_from_data(const uint8_t *source, size_t source_size, LOGFONTW *out)
{
    if (!source || source_size < 12 ||
        (font_be32(source) != 0x00010000u && memcmp(source, "OTTO", 4) != 0 &&
         memcmp(source, "true", 4) != 0 && memcmp(source, "typ1", 4) != 0))
        return 0;

    uint16_t table_count = font_be16(source + 4);
    size_t directory_size = 12u + (size_t)table_count * 16u;
    if (!table_count || directory_size > source_size)
        return 0;

    const uint8_t *os2 = NULL, *head = NULL;
    uint32_t os2_length = 0, head_length = 0;
    for (uint16_t i = 0; i < table_count; i++) {
        const uint8_t *record = source + 12u + (size_t)i * 16u;
        uint32_t offset = font_be32(record + 8);
        uint32_t length = font_be32(record + 12);
        if ((size_t)offset > source_size || (size_t)length > source_size - (size_t)offset)
            return 0;
        if (memcmp(record, "OS/2", 4) == 0) {
            os2 = source + offset;
            os2_length = length;
        } else if (memcmp(record, "head", 4) == 0) {
            head = source + offset;
            head_length = length;
        }
    }
    if (!head || head_length < 46)
        return 0;

    uint16_t mac_style = font_be16(head + 44);
    uint16_t weight = (os2 && os2_length >= 6) ? font_be16(os2 + 4) : 0;
    uint16_t selection = (os2 && os2_length >= 64) ? font_be16(os2 + 62) : 0;

    memset(out, 0, sizeof(*out));
    out->lfWeight = (weight >= 1 && weight <= 1000) ? (LONG)weight : ((mac_style & 1u) ? FW_BOLD : FW_NORMAL);
    out->lfItalic = (BYTE)(((selection & 1u) || (mac_style & 2u)) ? TRUE : FALSE);
    return 1;
}

static void font_put_be16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void font_put_be32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static uint32_t font_checksum(const uint8_t *data, size_t size)
{
    uint32_t sum = 0;
    for (size_t i = 0; i < size; i += 4) {
        uint32_t word = (uint32_t)data[i] << 24;
        if (i + 1 < size) word |= (uint32_t)data[i + 1] << 16;
        if (i + 2 < size) word |= (uint32_t)data[i + 2] << 8;
        if (i + 3 < size) word |= data[i + 3];
        sum += word;
    }
    return sum;
}

static int font_name_id_uses_alias(uint16_t id)
{
    // Family names are what GDI uses for selection. Full and PostScript names are
    // updated as well, so no Windows name record still advertises the old family.
    return id == 1 || id == 4 || id == 6 || id == 16 || id == 18 || id == 21 || id == 25;
}

static int font_name_record_is_unicode(uint16_t platform, uint16_t encoding)
{
    (void)encoding;
    return platform == 0 || platform == 3;
}

// Read a replaceable font and make a private copy whose OpenType family name is
// unique to this game process. AddFontMemResourceEx lets us register that copy
// without changing the user's original file in mw2coop\fonts.
// Takes ownership of source and frees it on both success and failure.
static uint8_t *make_private_font_data(uint8_t *source, size_t source_size, const wchar_t *path, const char *alias, DWORD *out_size)
{
    if (!source || source_size < 12) {
        free(source);
        log_printf("fonts: invalid font data for %ls", path);
        return NULL;
    }

    // A normal SFNT (TrueType or OpenType/CFF) has a 12-byte offset table
    // followed by 16-byte table records. TTC collections need a different
    // per-face offset and are rejected rather than silently loading the wrong face.
    if (memcmp(source, "ttcf", 4) == 0 ||
        (font_be32(source) != 0x00010000u && memcmp(source, "OTTO", 4) != 0 &&
         memcmp(source, "true", 4) != 0 && memcmp(source, "typ1", 4) != 0)) {
        log_printf("fonts: unsupported font container in %ls", path);
        free(source);
        return NULL;
    }

    uint16_t table_count = font_be16(source + 4);
    size_t directory_size = 12u + (size_t)table_count * 16u;
    if (!table_count || directory_size > source_size) {
        log_printf("fonts: invalid SFNT table directory in %ls", path);
        free(source);
        return NULL;
    }

    uint8_t *name_record = NULL;
    uint32_t name_offset = 0, name_length = 0, head_offset = 0, head_length = 0;
    for (uint16_t i = 0; i < table_count; i++) {
        uint8_t *record = source + 12u + (size_t)i * 16u;
        uint32_t offset = font_be32(record + 8);
        uint32_t length = font_be32(record + 12);
        if ((size_t)offset > source_size || (size_t)length > source_size - (size_t)offset) {
            log_printf("fonts: invalid SFNT table bounds in %ls", path);
            free(source);
            return NULL;
        }
        if (memcmp(record, "name", 4) == 0) {
            name_record = record;
            name_offset = offset;
            name_length = length;
        } else if (memcmp(record, "head", 4) == 0) {
            head_offset = offset;
            head_length = length;
        }
    }
    if (!name_record || !name_length || !head_offset || head_length < 12) {
        log_printf("fonts: missing name/head table in %ls", path);
        free(source);
        return NULL;
    }

    const uint8_t *old_name = source + name_offset;
    if (name_length < 6) {
        log_printf("fonts: invalid name table in %ls", path);
        free(source);
        return NULL;
    }
    uint16_t format = font_be16(old_name);
    uint16_t name_count = font_be16(old_name + 2);
    uint16_t strings_offset = font_be16(old_name + 4);
    size_t records_end = 6u + (size_t)name_count * 12u;
    if ((format != 0 && format != 1) || records_end > name_length || strings_offset < records_end || strings_offset > name_length) {
        log_printf("fonts: unsupported or invalid name table in %ls", path);
        free(source);
        return NULL;
    }

    size_t alias_length = strlen(alias);
    if (!alias_length || alias_length > 31 || name_length > 65535u ||
        (size_t)name_count > (65535u - name_length) / (alias_length * 2u)) {
        log_printf("fonts: name table is too large to alias in %ls", path);
        free(source);
        return NULL;
    }
    size_t name_capacity = (size_t)name_length + (size_t)name_count * alias_length * 2u;
    uint8_t *new_name = (uint8_t *)malloc(name_capacity ? name_capacity : 1);
    if (!new_name) {
        log_printf("fonts: out of memory rewriting names in %ls", path);
        free(source);
        return NULL;
    }
    memcpy(new_name, old_name, name_length);
    size_t new_name_length = name_length;
    int family_records = 0;

    for (uint16_t i = 0; i < name_count; i++) {
        uint8_t *record = new_name + 6u + (size_t)i * 12u;
        uint16_t platform = font_be16(record);
        uint16_t encoding = font_be16(record + 2);
        uint16_t name_id = font_be16(record + 6);
        if (!font_name_id_uses_alias(name_id))
            continue;
        if (!font_name_record_is_unicode(platform, encoding) && !(platform == 1 && encoding == 0))
            continue;

        size_t encoded_length = alias_length * (font_name_record_is_unicode(platform, encoding) ? 2u : 1u);
        if (new_name_length > 65535u || encoded_length > 65535u - new_name_length ||
            new_name_length < strings_offset || new_name_length - strings_offset > 65535u) {
            log_printf("fonts: aliased name table exceeds SFNT limits in %ls", path);
            free(new_name);
            free(source);
            return NULL;
        }
        uint16_t relative_offset = (uint16_t)(new_name_length - strings_offset);
        for (size_t c = 0; c < alias_length; c++) {
            if (encoded_length == alias_length) {
                new_name[new_name_length + c] = (uint8_t)alias[c];
            } else {
                new_name[new_name_length + c * 2] = 0;
                new_name[new_name_length + c * 2 + 1] = (uint8_t)alias[c];
            }
        }
        font_put_be16(record + 8, (uint16_t)encoded_length);
        font_put_be16(record + 10, relative_offset);
        new_name_length += encoded_length;
        if ((name_id == 1 || name_id == 16) && (platform == 0 || platform == 3))
            family_records++;
    }

    if (!family_records) {
        log_printf("fonts: no Windows family-name records to alias in %ls", path);
        free(new_name);
        free(source);
        return NULL;
    }

    size_t new_name_offset = (source_size + 3u) & ~(size_t)3u;
    size_t output_size = (new_name_offset + new_name_length + 3u) & ~(size_t)3u;
    if (new_name_offset > UINT32_MAX || output_size > MAXDWORD || output_size < new_name_offset) {
        log_printf("fonts: aliased font is too large for GDI in %ls", path);
        free(new_name);
        free(source);
        return NULL;
    }

    uint8_t *output = (uint8_t *)calloc(1, output_size);
    if (!output) {
        log_printf("fonts: out of memory building private font %ls", path);
        free(new_name);
        free(source);
        return NULL;
    }
    memcpy(output, source, source_size);
    memcpy(output + new_name_offset, new_name, new_name_length);

    // Point the SFNT directory to the private name table and refresh its
    // checksum. Recalculate checkSumAdjustment in 'head' for the complete SFNT.
    size_t name_record_offset = (size_t)(name_record - source);
    uint8_t *output_name_record = output + name_record_offset;
    font_put_be32(output_name_record + 4, font_checksum(new_name, new_name_length));
    font_put_be32(output_name_record + 8, (uint32_t)new_name_offset);
    font_put_be32(output_name_record + 12, (uint32_t)new_name_length);
    font_put_be32(output + head_offset + 8, 0);
    font_put_be32(output + head_offset + 8, 0xB1B0AFBAu - font_checksum(output, output_size));

    free(new_name);
    free(source);
    *out_size = (DWORD)output_size;
    return output;
}

static void make_font_alias(int index, char *alias, size_t alias_size)
{
    static const char suffix[FACE_COUNT] = {'O', 'T', 'D'};
    _snprintf(alias, alias_size, "MW2E%08lX%c", (unsigned long)GetCurrentProcessId(), suffix[index]);
    if (alias_size)
        alias[alias_size - 1] = 0;
}

static void alias_to_wide(const char *alias, wchar_t *wide, size_t wide_count)
{
    size_t i = 0;
    if (!wide_count) return;
    while (alias[i] && i + 1 < wide_count) {
        wide[i] = (wchar_t)(unsigned char)alias[i];
        i++;
    }
    wide[i] = 0;
}

static int make_font_path(int index, wchar_t *path, size_t path_count)
{
    static const wchar_t *const files[FACE_COUNT] = {L"objective.ttf", L"default.otf", L"defaultBold.otf"};
    int n = _snwprintf(path, path_count, L"%ls%ls", font_dir, files[index]);
    if (n < 0 || (size_t)n >= path_count) {
        if (path_count) path[path_count - 1] = 0;
        log_printf("fonts: path for %ls is too long", files[index]);
        return 0;
    }
    return 1;
}

// Check for an actually installed family instead of relying on CreateFontW's
// silent font substitution. Nina is the stock Russian-game face; the narrower
// alternatives are preferred in the stated order when Nina is unavailable.
typedef struct {
    const wchar_t *expected;
    int found;
} SystemFontQuery;

static int CALLBACK find_system_font_callback(const LOGFONTW *font, const TEXTMETRICW *metrics, DWORD font_type, LPARAM parameter)
{
    SystemFontQuery *query = (SystemFontQuery *)parameter;
    (void)metrics;
    (void)font_type;
    if (query && font && lstrcmpiW(font->lfFaceName, query->expected) == 0) {
        query->found = 1;
        return 0;
    }
    return 1;
}

static int system_font_is_installed(const wchar_t *name)
{
    HDC screen = GetDC(NULL);
    if (!screen)
        return 0;

    LOGFONTW request;
    memset(&request, 0, sizeof(request));
    request.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(request.lfFaceName, name, LF_FACESIZE);
    SystemFontQuery query = {name, 0};
    EnumFontFamiliesExW(screen, &request, find_system_font_callback, (LPARAM)&query, 0);
    ReleaseDC(NULL, screen);
    return query.found;
}

static int choose_system_fallback(void)
{
    static const struct {
        const wchar_t *name;
        int width_percent;
    } candidates[] = {
        {L"Nina", 100},
        {L"XO Oriel", SYSTEM_FALLBACK_WIDTH_PERCENT},
        {L"Arial", SYSTEM_FALLBACK_WIDTH_PERCENT}
    };

    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        if (system_font_is_installed(candidates[i].name)) {
            lstrcpynW(system_fallback_family, candidates[i].name, LF_FACESIZE);
            system_fallback_width_percent = candidates[i].width_percent;
            log_printf("fonts: system fallback family selected: %ls (width %d%%)", system_fallback_family, system_fallback_width_percent);
            return 1;
        }
    }

    // Arial is present on normal Windows installations. Keep it as the final
    // request even on unusual systems so GDI can apply its own last-resort
    // substitution instead of preventing every game font from being patched.
    lstrcpynW(system_fallback_family, L"Arial", LF_FACESIZE);
    system_fallback_width_percent = SYSTEM_FALLBACK_WIDTH_PERCENT;
    log_printf("fonts: Nina, XO Oriel and Arial were not enumerated; requesting Arial as the final GDI fallback (width %d%%)", SYSTEM_FALLBACK_WIDTH_PERCENT);
    return 1;
}

static void use_system_fallback_face(int index, const wchar_t *reason)
{
    lstrcpynW(family[index], system_fallback_family, LF_FACESIZE);
    face_weight[index] = index == FACE_BOLD ? FW_BOLD : FW_NORMAL;
    face_italic[index] = FALSE;
    face_is_private[index] = FALSE;
    face_width_percent[index] = system_fallback_width_percent;
    if (reason)
        log_printf("fonts: %ls unavailable (%ls); using system %ls at %d%% width",
                   index == FACE_OBJECTIVE ? L"objective.ttf" : index == FACE_TEXT ? L"default.otf" : L"defaultBold.otf",
                   reason, family[index], face_width_percent[index]);
}

static int load_faces_unlocked(void)
{
    static const wchar_t *const files[FACE_COUNT] = {L"objective.ttf", L"default.otf", L"defaultBold.otf"};
    if (faces_loaded)
        return dc != NULL;

    if (!choose_system_fallback())
        return 0;

    DWORD n = GetModuleFileNameW(NULL, font_dir, MAX_PATH);
    int have_font_dir = n && n < MAX_PATH;
    if (have_font_dir) {
        while (n > 0 && font_dir[n - 1] != L'\\' && font_dir[n - 1] != L'/') n--;
        if (!n || n + sizeof(L"cod4coop\\fonts\\") / sizeof(wchar_t) > MAX_PATH) {
            log_printf("fonts: invalid or oversized font directory path; using system fallbacks");
            have_font_dir = 0;
        } else {
            lstrcpyW(font_dir + n, L"cod4coop\\fonts\\");
        }
    } else {
        log_printf("fonts: cannot resolve the game executable path; using system fallbacks");
    }

    dc = CreateCompatibleDC(NULL);
    if (!dc) {
        log_printf("fonts: CreateCompatibleDC failed");
        return 0;
    }

    // Initialize each slot with a valid system face first. A successfully
    // loaded private file replaces only its own slot; another file's failure
    // can no longer cancel the complete font replacement.
    for (int i = 0; i < FACE_COUNT; i++)
        use_system_fallback_face(i, NULL);

    for (int i = 0; i < FACE_COUNT; i++) {
        if (!have_font_dir)
            continue;

        wchar_t path[MAX_PATH];
        if (!make_font_path(i, path, MAX_PATH)) {
            use_system_fallback_face(i, L"font path is invalid");
            continue;
        }

        DWORD attributes = GetFileAttributesW(path);
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            use_system_fallback_face(i, L"file is missing");
            continue;
        }

        // Read and inspect the exact file in memory. This also recognizes the
        // MW2F marker regardless of which face file carries it. The original
        // family name is never passed to CreateFontW, avoiding system collisions.
        size_t source_size = 0;
        uint8_t *source = read_font_file(path, &source_size);
        if (!source) {
            use_system_fallback_face(i, L"file could not be read");
            continue;
        }

        face_file_hash[i] = font_fnv64(source, source_size, 14695981039346656037ull) ^ (uint64_t)source_size;
        LOGFONTW descriptor = {0};
        if (!get_font_face_from_data(source, source_size, &descriptor)) {
            log_printf("fonts: could not read weight/style from %ls", files[i]);
            free(source);
            use_system_fallback_face(i, L"invalid font data");
            continue;
        }

        char alias[LF_FACESIZE];
        make_font_alias(i, alias, sizeof(alias));
        DWORD font_size = 0;
        uint8_t *font_data = make_private_font_data(source, source_size, path, alias, &font_size);
        if (!font_data) {
            use_system_fallback_face(i, L"private font preparation failed");
            continue;
        }

        DWORD memory_added = 0;
        HANDLE font_handle = AddFontMemResourceEx(font_data, font_size, NULL, &memory_added);
        if (!memory_added || !font_handle) {
            log_printf("fonts: Windows could not register private face %ls", files[i]);
            free(font_data);
            use_system_fallback_face(i, L"private font registration failed");
            continue;
        }

        font_memory[i] = font_data;
        font_memory_handles[i] = font_handle;
        alias_to_wide(alias, family[i], LF_FACESIZE);
        face_weight[i] = descriptor.lfWeight;
        face_italic[i] = descriptor.lfItalic;
        face_is_private[i] = TRUE;
        face_width_percent[i] = 100;
        log_printf("fonts: imported %ls as private GDI face %ls (weight %ld, width %d%%)",
                   files[i], family[i], face_weight[i], face_width_percent[i]);
    }

    faces_loaded = 1;
    return 1;
}

static int load_faces(void)
{
    AcquireSRWLockExclusive(&faces_lock);
    int result = load_faces_unlocked();
    ReleaseSRWLockExclusive(&faces_lock);
    return result;
}

static HFONT make_font(int face, int px)
{
    HFONT font = CreateFontW(-px, 0, 0, 0, face_weight[face] ? face_weight[face] : FW_DONTCARE, face_italic[face] != 0, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family[face]);
    if (!font && face_is_private[face]) {
        // Registration can succeed even when GDI later refuses to instantiate
        // that face. Fall back only this slot, then retry with the system face.
        use_system_fallback_face(face, L"GDI could not instantiate the private face");
        font = CreateFontW(-px, 0, 0, 0, face_weight[face], face_italic[face] != 0, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family[face]);
    }
    return font;
}

// The height of H as a fraction of the font's size.
static double cap_ratio(int face)
{
    HFONT font = make_font(face, 200);
    if (!font) return 0.7;
    HGDIOBJ old = SelectObject(dc, font);
    GLYPHMETRICS gm;
    MAT2 id = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    double ratio = 0.7;
    if (GetGlyphOutlineW(dc, L'H', GGO_METRICS, &gm, 0, NULL, &id) != GDI_ERROR && gm.gmBlackBoxY) ratio = gm.gmBlackBoxY / 200.0;
    if (ratio < 0.25 || ratio > 0.95) ratio = 0.7;
    SelectObject(dc, old);
    DeleteObject(font);
    return ratio;
}

// Hash glyph coverage first; equal hashes are confirmed by comparing the bitmap contents.
static uint32_t hash_bytes(const uint8_t *p, size_t n, uint32_t h)
{
	for (size_t i = 0; i < n; i++)
		h = (h ^ p[i]) * 16777619u;
	return h;
}

// Apply the face's width correction while retaining the font face's vertical metrics.
static MAT2 glyph_matrix(int width_percent)
{
    MAT2 matrix = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    if (width_percent > 0 && width_percent < 100) {
        matrix.eM11.value = 0;
        matrix.eM11.fract = (WORD)((width_percent * 65536u + 50) / 100);
    }
    return matrix;
}

// Use the face's unhinted ABC advance instead of the rasterizer's grid-fitted cell increment. GDI rounds it to a whole pixel of the font it is asked of, and the
// font table's grid rounds it again (twice the same way makes the words wider), so it is asked of the face at ADVANCE_SCALE times the size.
#define ADVANCE_SCALE 8
static double glyph_advance(HDC context, HFONT large, wchar_t ch, int width_percent, int fallback)
{
    ABCFLOAT abc = {};
    HGDIOBJ old = SelectObject(context, large);
    BOOL known = old && old != HGDI_ERROR && GetCharABCWidthsFloatW(context, ch, ch, &abc);
    if (old && old != HGDI_ERROR)
        SelectObject(context, old);
    if (known) {
        double advance = ((double)abc.abcfA + abc.abcfB + abc.abcfC) / ADVANCE_SCALE;
        advance *= (double)width_percent / 100.0;
        if (advance >= 0.0 && advance <= (double)ATLAS_MAX_SIZE * FONT_RENDER_SCALE)
            return advance;
    }
    return fallback;
}

// Render each glyph once with the face's selected width transform; never substitute a differently rendered face for a GDI error.
static int render(HFONT font, HFONT large, wchar_t ch, int width_percent, const char **failure)
{
    if (failure) *failure = NULL;
    if (bitmap_count == bitmap_cap) {
        if (bitmap_cap > 0x3fffffff) {
            if (failure) *failure = "bitmap table capacity";
            return -1;
        }
        int capacity = bitmap_cap ? bitmap_cap * 2 : 4096;
        Bitmap *items = (Bitmap *)realloc(bitmaps, (size_t)capacity * sizeof(Bitmap));
        if (!items) {
            if (failure) *failure = "bitmap table allocation";
            return -1;
        }
        bitmaps = items;
        bitmap_cap = capacity;
    }

    Bitmap *b = &bitmaps[bitmap_count];
    memset(b, 0, sizeof(*b));
    b->shared = -1;
    MAT2 matrix = glyph_matrix(width_percent);
    HGDIOBJ old = SelectObject(dc, font);
    if (!old || old == HGDI_ERROR) {
        if (failure) *failure = "GDI font selection";
        return -1;
    }

    WORD index = 0xffff;
    if (GetGlyphIndicesW(dc, &ch, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR) {
        if (failure) *failure = "GDI glyph-index query";
        SelectObject(dc, old);
        return -1;
    }
    if (index == 0xffff) {
        b->adv = -1;
        b->hash = hash_bytes((const uint8_t *)"", 0, 2166136261u);
        SelectObject(dc, old);
        return bitmap_count++;
    }

    GLYPHMETRICS gm;
    DWORD size = GetGlyphOutlineW(dc, ch, GGO_GRAY8_BITMAP, &gm, 0, NULL, &matrix);
    if (size == GDI_ERROR) {
        if (failure) *failure = "GDI glyph bitmap size query";
        goto fail;
    }
    b->adv = glyph_advance(dc, large, ch, width_percent, (int)gm.gmCellIncX);
    if (size && gm.gmBlackBoxX && gm.gmBlackBoxY) {
        int width = (int)gm.gmBlackBoxX;
        int height = (int)gm.gmBlackBoxY;
        int stride = (width + 3) & ~3;
        if (width > ATLAS_MAX_SIZE - 2 * ATLAS_GLYPH_PADDING || height > ATLAS_MAX_SIZE - 2 * ATLAS_GLYPH_PADDING ||
            (size_t)stride > SIZE_MAX / (size_t)height || (size_t)stride * (size_t)height > (size_t)size) {
            if (failure) *failure = "invalid or oversized GDI glyph bitmap";
            goto fail;
        }
        uint8_t *raw = (uint8_t *)malloc(size);
        if (!raw) {
            if (failure) *failure = "GDI glyph bitmap allocation";
            goto fail;
        }
        GLYPHMETRICS read_gm;
        if (GetGlyphOutlineW(dc, ch, GGO_GRAY8_BITMAP, &read_gm, size, raw, &matrix) == GDI_ERROR) {
            free(raw);
            if (failure) *failure = "GDI glyph bitmap read";
            goto fail;
        }
        width = (int)read_gm.gmBlackBoxX;
        height = (int)read_gm.gmBlackBoxY;
        stride = (width + 3) & ~3;
        if (width <= 0 || height <= 0 || width > ATLAS_MAX_SIZE - 2 * ATLAS_GLYPH_PADDING ||
            height > ATLAS_MAX_SIZE - 2 * ATLAS_GLYPH_PADDING ||
            (size_t)stride > SIZE_MAX / (size_t)height || (size_t)stride * (size_t)height > (size_t)size) {
            free(raw);
            if (failure) *failure = "invalid GDI glyph bitmap stride";
            goto fail;
        }
        b->w = width;
        b->h = height;
        b->ox = (int)read_gm.gmptGlyphOrigin.x;
        b->oy = (int)read_gm.gmptGlyphOrigin.y;
        b->alpha = (uint8_t *)malloc((size_t)width * (size_t)height);
        if (!b->alpha) {
            free(raw);
            if (failure) *failure = "glyph coverage allocation";
            goto fail;
        }
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++) {
                int value = raw[(size_t)y * stride + x] * 255 / 64;
                b->alpha[(size_t)y * width + x] = (uint8_t)(value > 255 ? 255 : value);
            }
        free(raw);
    }
    SelectObject(dc, old);
    b->hash = hash_bytes(b->alpha ? b->alpha : (const uint8_t *)"", b->alpha ? (size_t)b->w * b->h : 0, 2166136261u ^ (uint32_t)(b->w * 977 + b->h));
    return bitmap_count++;

fail:
    free(b->alpha);
    memset(b, 0, sizeof(*b));
    SelectObject(dc, old);
    return -1;
}

static int is_per_glyph_gdi_failure(const char *failure)
{
    return failure && (!strcmp(failure, "GDI glyph bitmap size query") || !strcmp(failure, "GDI glyph bitmap read"));
}

// Store an empty glyph when a control code or an individual GDI raster operation has no bitmap.
static int add_blank_bitmap(double advance)
{
    if (bitmap_count == bitmap_cap) {
        if (bitmap_cap > 0x3fffffff)
            return -1;
        int capacity = bitmap_cap ? bitmap_cap * 2 : 4096;
        Bitmap *items = (Bitmap *)realloc(bitmaps, (size_t)capacity * sizeof(Bitmap));
        if (!items)
            return -1;
        bitmaps = items;
        bitmap_cap = capacity;
    }
    Bitmap *b = &bitmaps[bitmap_count];
    memset(b, 0, sizeof(*b));
    b->shared = -1;
    b->adv = advance;
    b->hash = hash_bytes((const uint8_t *)"", 0, 2166136261u);
    return bitmap_count++;
}

// The tight bitmap is not needed any more: free its coverage and make the packer skip it.
static void drop_bitmap(int index)
{
	Bitmap *b = &bitmaps[index];
	free(b->alpha);
	b->alpha = NULL;
	b->w = b->h = 0;
	b->hash = hash_bytes((const uint8_t *)"", 0, 2166136261u);
}

// The bitmap that goes into the atlas, made from a tight one for a grid of q texels per unit: the same ink with a transparent margin up to whole units (fontgrid.h), so the
// quad of lw x lh units and the bitmap of (lw * q) x (lh * q) texels match exactly. The tight bitmap is dropped. A bitmap without ink is returned as it is; -1 is out of memory.
static int grid_bitmap(int tight, int q)
{
	if (!bitmaps[tight].w || !bitmaps[tight].h)
		return tight;
	int tw = bitmaps[tight].w, th = bitmaps[tight].h;
	FontGridBox box = fontgrid_box(bitmaps[tight].ox, bitmaps[tight].oy, tw, th, q);
	int grid_w = box.width * q, grid_h = box.height * q;
	if (grid_w > ATLAS_MAX_SIZE - 2 * ATLAS_GLYPH_PADDING || grid_h > ATLAS_MAX_SIZE - 2 * ATLAS_GLYPH_PADDING)
		return -1;
	uint8_t *alpha = (uint8_t *)calloc((size_t)grid_w * (size_t)grid_h, 1);
	if (!alpha)
		return -1;
	int made = add_blank_bitmap(bitmaps[tight].adv); // (may move the table: take the pointers after it)
	if (made < 0) {
		free(alpha);
		return -1;
	}
	const Bitmap *t = &bitmaps[tight];
	for (int y = 0; y < th; y++)
		memcpy(alpha + (size_t)(y + box.pad_top) * grid_w + box.pad_left, t->alpha + (size_t)y * tw, (size_t)tw);
	Bitmap *b = &bitmaps[made];
	b->alpha = alpha;
	b->w = grid_w;
	b->h = grid_h;
	b->left = box.left;
	b->top = box.top;
	b->lw = box.width;
	b->lh = box.height;
	b->hash = hash_bytes(alpha, (size_t)grid_w * (size_t)grid_h, 2166136261u ^ (uint32_t)(grid_w * 977 + grid_h));
	drop_bitmap(tight);
	return made;
}

// ---- packing and DXT5 -----------------------------------------------------------------------------------
// Keep one transparent texel inside each edge DXT5 block; cells remain four-texel aligned to prevent glyphs sharing a block.
static int cmp_height(const void *a, const void *b)
{
	const Bitmap *x = &bitmaps[*(const int *)a], *y = &bitmaps[*(const int *)b];
	return y->h != x->h ? y->h - x->h : y->w - x->w;
}

static int pack(const int *order, int count, int width, int max_height)
{
    int x = 0, y = 0, row_h = 0;
    for (int i = 0; i < count; i++) {
        Bitmap *b = &bitmaps[order[i]];
        // one transparent 8-pixel texel before the bitmap (the next cell's before-texel serves as the one after it): the 1x level's bilinear
        // sample at the quad's edge reads a whole texel outside it, which must not hold a neighbour's glyph
        int cw = ((b->w + ATLAS_CELL - 1) & ~(ATLAS_CELL - 1)) + ATLAS_CELL;
        int ch = ((b->h + ATLAS_CELL - 1) & ~(ATLAS_CELL - 1)) + ATLAS_CELL;
        if (x + cw + ATLAS_CELL > width) {
            x = 0;
            y += row_h;
            row_h = 0;
        }
        if (cw > width) return 0;
        b->x = x + ATLAS_CELL;
        b->y = y + ATLAS_CELL;
        x += cw;
        if (ch > row_h) row_h = ch;
    }
    y += row_h + ATLAS_CELL;
    y = (y + ATLAS_CELL - 1) & ~(ATLAS_CELL - 1);
    return y <= max_height ? y : 0;
}

// Encode one alpha-only 4x4 glyph-atlas block as DXT5 with white RGB, matching the game atlas.
static void encode_block(const uint8_t *alpha, int stride, uint8_t out[16])
{
	int mx = 0, mn = 255;
	for (int y = 0; y < 4; y++)
		for (int x = 0; x < 4; x++) {
			int a = alpha[y * stride + x];
			if (a > mx)
				mx = a;
			if (a < mn)
				mn = a;
		}
	int pal[8];
	pal[0] = mx;
	pal[1] = mn;
	if (mx > mn) {
		for (int i = 1; i < 7; i++)
			pal[1 + i] = ((7 - i) * mx + i * mn) / 7;
	} else {
		for (int i = 2; i < 8; i++)
			pal[i] = mx;
	}
	uint64_t bits = 0;
	for (int p = 0; p < 16; p++) {
		int a = alpha[(p / 4) * stride + (p % 4)], best = 0, bd = 1 << 30;
		for (int i = 0; i < 8; i++) {
			int d = abs(a - pal[i]);
			if (d < bd) {
				bd = d;
				best = i;
			}
		}
		bits |= (uint64_t)best << (3 * p);
	}
	out[0] = (uint8_t)mx;
	out[1] = (uint8_t)mn;
	for (int i = 0; i < 6; i++)
		out[2 + i] = (uint8_t)(bits >> (8 * i));
	out[8] = 0xff; // colour end points 0xffff and 0x0000, all indices 0: white, as the game's atlas
	out[9] = 0xff;
	out[10] = 0;
	out[11] = 0;
	memset(out + 12, 0, 4);
}

// Replace the glyph tables and shared texture.
static int patched;
static volatile LONG patch_state; /* 0 = available for retry, 1 = in progress, 2 = successfully patched */
static uint8_t *patched_image;
static IDirect3DTexture9 *patched_texture;
static void *patched_fonts[PLAN_COUNT];
static uint8_t *patched_glyphs[PLAN_COUNT];
static const uint8_t *patched_materials[PLAN_COUNT];
static int patched_counts[PLAN_COUNT];
static uint32_t patched_signatures[PLAN_COUNT];

// The game's glyph table stores Windows-1251 codes, while GDI expects Unicode.
static wchar_t unicode_of(unsigned letter)
{
	if (letter < 0x80 || letter > 0xff)
		return (wchar_t)letter;
	char c = (char)letter;
	wchar_t w = 0;
	if (MultiByteToWideChar(1251, 0, &c, 1, &w, 1) != 1)
		return 0;
	return w;
}

// One game Font_s and the generated bitmap index for each of its glyph entries.
typedef struct {
	uint8_t *font;
	int count;
	int *bitmap_of; // per glyph entry: the bitmap index
	int pixel_height; // the game's own (see height_original)
	int face;
	int plan_index;
	int m, q, base;   // the font's grid: m units per logical pixel, q = FONT_RENDER_SCALE / m texels per unit, the baseline's height above the pen in units (finish_job)
} FontJob;

// The table's pixelHeight is written as pixel_height * m, so a second patch of the same Font_s (after vid_restart the glyph tables stay patched while the texture is made again)
// must start from the game's own height and not from the one written. Not cleared with the rest of the tracking.
static void *height_font[PLAN_COUNT];
static int height_original[PLAN_COUNT], height_applied[PLAN_COUNT];

int fonts_units_per_pixel(const void *font)
{
	for (int p = 0; font && p < PLAN_COUNT; p++)
		if (height_font[p] == font && height_applied[p] > 0 && height_original[p] > 0 && height_applied[p] % height_original[p] == 0)
			return height_applied[p] / height_original[p];
	return 1;
}

static int job_baseline(const FontJob *j, int m)
{
	return (int)(j->pixel_height * plan[j->plan_index].baseline * m + 0.5);
}

// Does every glyph of the font fit the game's 8-bit record on a grid of m units per pixel?
static int job_fits(const FontJob *j, int m)
{
	int q = FONT_RENDER_SCALE / m, base = job_baseline(j, m);
	for (int i = 0; i < j->count; i++) {
		const Bitmap *b = &bitmaps[j->bitmap_of[i]];
		FontGridMetrics g = fontgrid_metrics(b->ox, b->oy, b->w, b->h, b->adv, base, q);
		if (!fontgrid_in_range(&g, b->w > 0 && b->h > 0))
			return 0;
	}
	return 1;
}

// All glyphs of a font are rasterized (tight bitmaps): pick its grid, the finest of 4, 2 or 1 units per pixel that every glyph fits (a taller font
// leaves less room in the s8 y0), and make the bitmaps for the atlas. Returns 0 on out of memory.
static int finish_job(FontJob *j, const char *name)
{
	int m = 1;
	for (int c = FONT_GRID_MAX; c > 1; c--)
		if (FONT_RENDER_SCALE % c == 0 && job_fits(j, c)) {
			m = c;
			break;
		}
	j->m = m;
	j->q = FONT_RENDER_SCALE / m;
	j->base = job_baseline(j, m);
	int outside = 0;
	for (int i = 0; i < j->count; i++) {
		int tight = j->bitmap_of[i];
		if (!bitmaps[tight].w || !bitmaps[tight].h)
			continue;
		const Bitmap *b = &bitmaps[tight];
		FontGridMetrics g = fontgrid_metrics(b->ox, b->oy, b->w, b->h, b->adv, j->base, j->q);
		int bi;
		if (fontgrid_in_range(&g, 1)) {
			bi = grid_bitmap(tight, j->q);
		} else { // only on a grid of 1 unit per pixel: a glyph the record cannot hold is left blank rather than drawn off
			double adv = b->adv;
			outside++;
			bi = add_blank_bitmap(adv);
			if (bi >= 0)
				drop_bitmap(tight);
		}
		if (bi < 0)
			return 0;
		j->bitmap_of[i] = bi;
	}
	log_printf("fonts: %s: grid of %d unit%s per pixel (%d texels each), pixelHeight %d -> %d%s%s", name, m, m == 1 ? "" : "s", j->q, j->pixel_height, j->pixel_height * m,
		   m < FONT_GRID_MAX ? "; a finer grid does not fit the glyphs' 8-bit fields" : "", outside ? "; glyphs outside the record left blank" : "");
	if (outside)
		log_printf("fonts: %s: %d glyphs do not fit the game's glyph record even on the whole-pixel grid and are blank", name, outside);
	return 1;
}

// failed tries to create the atlas texture; at ATLAS_CREATE_TRIES the replacement is given up (fonts_seen)
#define ATLAS_CREATE_TRIES 3
static int atlas_create_failures = 0;

static void free_bitmaps(void)
{
	for (int i = 0; i < bitmap_count; i++)
		free(bitmaps[i].alpha);
	free(bitmaps);
	bitmaps = NULL;
	bitmap_count = bitmap_cap = 0;
}

static void free_jobs(FontJob *jobs, int count)
{
	for (int i = 0; i < count; i++) {
		free(jobs[i].bitmap_of);
		jobs[i].bitmap_of = NULL;
	}
}

// ---- the atlas cache (MW2 Enhanced's fonts.c) ---------------------------------------------------------------------------
// GDI draws the 7 fonts' ~2840 glyphs (8x) in ~0.23 s on the game's main thread, inside the asset lookup that first meets a font, before the
// main menu can show. The finished atlas is kept: cod4coop\cache\fonts.bin holds its 8-bit alpha (runs of zeros packed), its size, each font's
// grid and glyph records, behind a key that lists everything they were made from: the mod's build (its version and when this file was compiled:
// a change of the font code draws again), each face (its file's bytes, weight, style, width, or the system face that stands in for it), each
// font's height and letters, and the texture limits. The key is stored whole and compared byte for byte. A start with the same key makes the
// texture from the file and draws nothing. QA: COD4COOP_NOFONTCACHE=1 neither reads nor writes it; COD4COOP_FONTCACHE_CHECK=1 draws the atlas
// anyway when the file has it and logs whether the two are the same.
#define CACHE_MAGIC "C4FATL01"

typedef struct {
	uint8_t *p;
	size_t n, cap;
	int failed;
} Buf;

static void buf_put(Buf *b, const void *data, size_t n)
{
	if (b->failed)
		return;
	if (b->n + n > b->cap) {
		size_t cap = b->cap ? b->cap : 4096;
		while (cap < b->n + n)
			cap *= 2;
		uint8_t *p = (uint8_t *)realloc(b->p, cap);
		if (!p) {
			b->failed = 1;
			return;
		}
		b->p = p;
		b->cap = cap;
	}
	memcpy(b->p + b->n, data, n);
	b->n += n;
}

static void buf_u32(Buf *b, uint32_t v)
{
	buf_put(b, &v, 4);
}

static void buf_varint(Buf *b, size_t v)
{
	uint8_t t[10];
	int n = 0;
	do {
		t[n] = (uint8_t)(v & 0x7f);
		v >>= 7;
		if (v)
			t[n] |= 0x80;
		n++;
	} while (v);
	buf_put(b, t, (size_t)n);
}

static int cache_path(wchar_t *path, size_t count, int make_dir)
{
	DWORD n = GetModuleFileNameW(NULL, path, (DWORD)count);
	if (!n || n >= count)
		return 0;
	while (n > 0 && path[n - 1] != L'\\' && path[n - 1] != L'/')
		n--;
	if (!n || n + 40 > count)
		return 0;
	lstrcpyW(path + n, L"cod4coop\\cache");
	if (make_dir)
		CreateDirectoryW(path, NULL);
	lstrcatW(path, L"\\fonts.bin");
	return 1;
}

static void cache_key(Buf *k, const FontJob *jobs, int njobs, int max_width, int max_height)
{
	// the build of the mod: its version and when this file was compiled (MSBuild compiles it again when it or a header it includes changes).
	// Not the DLL file's time: a copy of the same DLL would draw again.
	static const char build[] = GIT_DESCRIBE " " __DATE__ " " __TIME__;
	buf_put(k, build, sizeof(build));
	buf_put(k, system_fallback_family, (wcslen(system_fallback_family) + 1) * sizeof(wchar_t));
	buf_u32(k, (uint32_t)system_fallback_width_percent);
	for (int i = 0; i < FACE_COUNT; i++) {
		buf_u32(k, face_is_private[i]);
		buf_u32(k, (uint32_t)face_weight[i]);
		buf_u32(k, face_italic[i]);
		buf_u32(k, (uint32_t)face_width_percent[i]);
		if (face_is_private[i]) // (the private family name holds the process id: the file's bytes instead)
			buf_put(k, &face_file_hash[i], sizeof(face_file_hash[i]));
		else
			buf_put(k, family[i], (wcslen(family[i]) + 1) * sizeof(wchar_t));
	}
	buf_u32(k, (uint32_t)max_width);
	buf_u32(k, (uint32_t)max_height);
	buf_u32(k, (uint32_t)njobs);
	for (int n = 0; n < njobs; n++) {
		const FontJob *j = &jobs[n];
		buf_u32(k, (uint32_t)j->plan_index);
		buf_u32(k, (uint32_t)j->count);
		buf_u32(k, (uint32_t)j->pixel_height);
		buf_u32(k, (uint32_t)j->face);
		const uint8_t *glyphs = *(const uint8_t *const *)(j->font + FONT_GLYPHS);
		for (int i = 0; i < j->count; i++)
			buf_put(k, glyphs + (size_t)i * GLYPH_SIZE, 2); // (the letter: the patch never writes it)
	}
}

typedef struct {
	int atlas_width, atlas_h, content_h;
	int m[16];
	const uint8_t *records[16]; // each job's glyph records (count * GLYPH_SIZE), inside data
	uint8_t *alpha;             // atlas_width * atlas_h
	uint8_t *data;
	size_t size;
} Cached;

static void cached_free(Cached *c)
{
	free(c->alpha);
	free(c->data);
	memset(c, 0, sizeof(*c));
}

static int cache_load(const Buf *key, const FontJob *jobs, int njobs, int max_width, int max_height, Cached *c)
{
	memset(c, 0, sizeof(*c));
	wchar_t path[MAX_PATH];
	if (!cache_path(path, MAX_PATH, 0))
		return 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	LARGE_INTEGER size;
	DWORD got = 0;
	if (!GetFileSizeEx(f, &size) || size.QuadPart < 32 || size.QuadPart > (64 << 20) || !(c->data = (uint8_t *)malloc((size_t)size.QuadPart)) ||
	    !ReadFile(f, c->data, (DWORD)size.QuadPart, &got, NULL) || got != (DWORD)size.QuadPart) {
		CloseHandle(f);
		cached_free(c);
		return 0;
	}
	CloseHandle(f);
	c->size = (size_t)size.QuadPart;
	const uint8_t *p = c->data, *end = c->data + c->size - 8;
	uint64_t sum;
	memcpy(&sum, end, 8);
	uint32_t klen = 0;
	const char *why = NULL;
	if (memcmp(p, CACHE_MAGIC, 8) != 0)
		why = "another format";
	else if (font_fnv64(c->data, c->size - 8, 14695981039346656037ull) != sum)
		why = "damaged";
	else if ((memcpy(&klen, p + 8, 4), klen != key->n) || (size_t)(end - (p + 12)) < klen || memcmp(p + 12, key->p, klen) != 0)
		why = "made from other fonts, another build of the mod or other texture limits";
	if (why) {
		log_printf("fonts: the atlas cache is not for this start (%s): the glyphs are drawn", why);
		cached_free(c);
		return 0;
	}
	p += 12 + klen;
	uint32_t dims[3];
	if (end - p < 12) {
		cached_free(c);
		return 0;
	}
	memcpy(dims, p, 12);
	p += 12;
	c->atlas_width = (int)dims[0];
	c->atlas_h = (int)dims[1];
	c->content_h = (int)dims[2];
	if (c->atlas_width < 16 || c->atlas_width > max_width || c->atlas_width % 16 || c->atlas_h < 16 || c->atlas_h > max_height || (c->atlas_h & (c->atlas_h - 1)) ||
	    c->content_h <= 0 || c->content_h > c->atlas_h) {
		cached_free(c);
		return 0;
	}
	for (int n = 0; n < njobs; n++) {
		uint32_t m = 0;
		const size_t bytes = (size_t)jobs[n].count * GLYPH_SIZE;
		if (end - p < 4 || (memcpy(&m, p, 4), m < 1 || m > FONT_GRID_MAX) || (size_t)(end - (p + 4)) < bytes) {
			cached_free(c);
			return 0;
		}
		c->m[n] = (int)m;
		c->records[n] = p + 4;
		p += 4 + bytes;
	}
	c->alpha = (uint8_t *)calloc((size_t)c->atlas_width * c->atlas_h, 1);
	if (!c->alpha) {
		cached_free(c);
		return 0;
	}
	// the alpha of the content rows: (zeros, literal count, literal bytes) with the counts as 7-bit varints
	const size_t total = (size_t)c->atlas_width * c->content_h;
	size_t at = 0;
	while (at < total && p < end) {
		size_t run[2] = {0, 0};
		for (int r = 0; r < 2; r++)
			for (int shift = 0;; shift += 7) {
				if (p >= end || shift > 35) {
					cached_free(c);
					return 0;
				}
				const uint8_t b = *p++;
				run[r] |= (size_t)(b & 0x7f) << shift;
				if (!(b & 0x80))
					break;
			}
		if (run[0] > total - at || run[1] > total - at - run[0] || (size_t)(end - p) < run[1]) {
			cached_free(c);
			return 0;
		}
		at += run[0];
		memcpy(c->alpha + at, p, run[1]);
		at += run[1];
		p += run[1];
	}
	if (at != total || p != end) {
		cached_free(c);
		return 0;
	}
	return 1;
}

static void cache_save(const Buf *key, const FontJob *jobs, int njobs, int atlas_width, int atlas_h, int content_h, const uint8_t *alpha)
{
	Buf f = {0};
	buf_put(&f, CACHE_MAGIC, 8);
	buf_u32(&f, (uint32_t)key->n);
	buf_put(&f, key->p, key->n);
	buf_u32(&f, (uint32_t)atlas_width);
	buf_u32(&f, (uint32_t)atlas_h);
	buf_u32(&f, (uint32_t)content_h);
	for (int n = 0; n < njobs; n++) {
		buf_u32(&f, (uint32_t)jobs[n].m);
		buf_put(&f, *(const uint8_t *const *)(jobs[n].font + FONT_GLYPHS), (size_t)jobs[n].count * GLYPH_SIZE); // (as the patch wrote them)
	}
	const size_t total = (size_t)atlas_width * content_h;
	for (size_t i = 0; i < total;) {
		size_t z = i;
		while (z < total && !alpha[z])
			z++;
		size_t l = z;
		while (l < total) { // a literal run takes in gaps of fewer than 8 zeros (inside a glyph's row)
			if (alpha[l]) {
				l++;
				continue;
			}
			size_t e = l;
			while (e < total && !alpha[e] && e - l < 8)
				e++;
			if (e < total && alpha[e] && e - l < 8) {
				l = e;
				continue;
			}
			break;
		}
		buf_varint(&f, z - i);
		buf_varint(&f, l - z);
		buf_put(&f, alpha + z, l - z);
		i = l;
	}
	uint64_t sum = font_fnv64(f.p, f.n, 14695981039346656037ull);
	buf_put(&f, &sum, 8);
	wchar_t path[MAX_PATH], tmp[MAX_PATH + 8];
	if (f.failed || !cache_path(path, MAX_PATH, 1)) {
		free(f.p);
		return;
	}
	_snwprintf_s(tmp, MAX_PATH + 8, _TRUNCATE, L"%ls.tmp", path);
	HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD wrote = 0;
	int ok = h != INVALID_HANDLE_VALUE && WriteFile(h, f.p, (DWORD)f.n, &wrote, NULL) && wrote == (DWORD)f.n;
	if (h != INVALID_HANDLE_VALUE)
		CloseHandle(h);
	ok = ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
	if (!ok)
		DeleteFileW(tmp);
	log_printf(ok ? "fonts: the atlas is kept for the next start (cod4coop\\cache\\fonts.bin, %lu KB)" : "fonts: the atlas could not be kept for the next start (%lu KB)",
		   (unsigned long)(f.n / 1024));
	free(f.p);
}

// the key and a cache read, let go on every way out of patch_all_impl
struct CacheScratch {
	Buf key = {};
	Cached cached = {};
	~CacheScratch()
	{
		free(key.p);
		cached_free(&cached);
	}
};

// The DXT5 texture of an 8-bit alpha atlas on the game's device: ATLAS_MIPS levels, each texel of a smaller level the average of the
// 2 x 2 above it (MW2 Enhanced's atlas_texture). NULL when it fails (logged).
static IDirect3DTexture9 *atlas_texture(IDirect3DTexture9 *old_tex, const uint8_t *alpha, int atlas_width, int atlas_h)
{
	HRESULT hr = E_FAIL;
	IDirect3DTexture9 *tex = modtex_create(old_tex, atlas_width, atlas_h, ATLAS_MIPS, D3DFMT_DXT5, &hr);
	if (FAILED(hr) || !tex) {
		// (each try renders every glyph again: after a few the game's own fonts stay, instead of a rebuild on every font asset)
		if (++atlas_create_failures >= ATLAS_CREATE_TRIES)
			log_printf("fonts: cannot create the replacement atlas texture (hr=0x%08lx); %d tries failed, the game's own fonts stay", (unsigned long)hr, atlas_create_failures);
		else
			log_printf("fonts: cannot create the replacement atlas texture (hr=0x%08lx); will retry on the next font asset", (unsigned long)hr);
		return NULL;
	}
	D3DLOCKED_RECT r;
	if (FAILED(modtex_lock(tex, 0, &r, 0))) {
		log_printf("fonts: cannot lock the replacement atlas texture");
		modtex_release(tex);
		return NULL;
	}
	for (int by = 0; by < atlas_h / 4; by++)
		for (int bx = 0; bx < atlas_width / 4; bx++)
			encode_block(alpha + (size_t)(by * 4) * atlas_width + bx * 4, atlas_width, (uint8_t *)r.pBits + (size_t)by * r.Pitch + (size_t)bx * 16);
	if (FAILED(modtex_unlock(tex, 0))) {
		log_printf("fonts: cannot unlock the replacement atlas texture");
		modtex_release(tex);
		return NULL;
	}
	// The smaller levels: each texel the average of the 2 x 2 of the level above, encoded like level 0.
	{
		int lw = atlas_width, lh = atlas_h;
		const uint8_t *prev = alpha;
		for (int lvl = 1; lvl < ATLAS_MIPS; lvl++) {
			int nw = lw / 2, nh = lh / 2;
			uint8_t *next = (uint8_t *)malloc((size_t)nw * nh);
			D3DLOCKED_RECT mr;
			if (!next || FAILED(modtex_lock(tex, lvl, &mr, 0))) {
				log_printf("fonts: cannot build mip level %d of the atlas; the text is drawn without it", lvl);
				free(next);
				break;
			}
			for (int y = 0; y < nh; y++)
				for (int x = 0; x < nw; x++) {
					const uint8_t *q = prev + (size_t)(2 * y) * lw + 2 * x;
					next[(size_t)y * nw + x] = (uint8_t)((q[0] + q[1] + q[lw] + q[lw + 1] + 2) / 4);
				}
			for (int by = 0; by < nh / 4; by++)
				for (int bx = 0; bx < nw / 4; bx++)
					encode_block(next + (size_t)(by * 4) * nw + bx * 4, nw, (uint8_t *)mr.pBits + (size_t)by * mr.Pitch + (size_t)bx * 16);
			modtex_unlock(tex, lvl);
			if (prev != alpha)
				free((void *)prev);
			prev = next;
			lw = nw;
			lh = nh;
		}
		if (prev != alpha)
			free((void *)prev);
	}
	return tex;
}

// The texture into the atlas image, the patched fonts onto the atlas material, the patch remembered.
static void atlas_install(uint8_t *image, const uint8_t *atlas_material, IDirect3DTexture9 *old_tex, IDirect3DTexture9 *tex, int atlas_width, int atlas_h, FontJob *jobs, int njobs)
{
	*(IDirect3DTexture9 **)(image + IMAGE_TEX) = tex;
	// The texture the image had (the game's, or this module's from an earlier patch) is in nothing of the game's now; it was
	// never released, and it held its device: after each vid_restart the old device stayed alive with it. Released a second
	// later, when no frame that was being drawn can still use it.
	if (old_tex && old_tex != tex)
		Components::Scheduler::Once([old_tex] { modtex_release(old_tex); }, Components::Scheduler::Pipeline::MAIN, 1000ms);
	*(uint16_t *)(image + IMAGE_DIMS) = (uint16_t)atlas_width;
	*(uint16_t *)(image + IMAGE_DIMS + 2) = (uint16_t)atlas_h;
	uint32_t texture_bytes = (uint32_t)atlas_width * (uint32_t)atlas_h;
	*(uint32_t *)(image + IMAGE_DATALEN) = texture_bytes;
	*(uint32_t *)(image + IMAGE_DATALEN + 4) = texture_bytes;
	{
		uint8_t *table = *(uint8_t *const *)(atlas_material + MATERIAL_TABLE);
		uint8_t before = table[6];
		// the atlas's own filter code (see TextFilter): nothing else in the game uses it
		table[6] = (uint8_t)((table[6] & 0xe0) | TEXT_SAMPLER);
		log_printf("fonts: atlas texture def sampler state 0x%02x -> 0x%02x", before, table[6]);
	}
	// every patched font on the atlas material (IW3SP-MOD's Russian fonts are spread over two atlases)
	{
		const uint8_t *glow = NULL;
		for (int n = 0; n < njobs && !glow; n++)
			if (*(const uint8_t **)(jobs[n].font + FONT_MATERIAL) == atlas_material)
				glow = *(const uint8_t **)(jobs[n].font + FONT_GLOW);
		for (int n = 0; n < njobs; n++) {
			*(const uint8_t **)(jobs[n].font + FONT_MATERIAL) = atlas_material;
			if (glow)
				*(const uint8_t **)(jobs[n].font + FONT_GLOW) = glow;
		}
	}
	patched_image = image;
	patched_texture = tex;
	for (int n = 0; n < njobs; n++) {
		FontJob *j = &jobs[n];
		int p = j->plan_index;
		patched_fonts[p] = j->font;
		patched_glyphs[p] = *(uint8_t **)(j->font + FONT_GLYPHS);
		patched_materials[p] = *(const uint8_t **)(j->font + FONT_MATERIAL);
		patched_counts[p] = j->count;
		patched_signatures[p] = hash_bytes(patched_glyphs[p], (size_t)j->count * GLYPH_SIZE, 2166136261u);
	}
	patched = 1;
	log_printf("fonts: %d fonts now use the mod's glyphs (objective.ttf, default.otf, defaultBold.otf)", njobs);
}

static void patch_all_impl(void *(*find)(int, const char *), const uint8_t *atlas_material)
{
	if (!load_faces()) {
		log_printf("fonts: GDI font context is unavailable; will retry on the next font asset");
		return;
	}
	const DWORD t0 = GetTickCount();
	double ratio[FACE_COUNT];
	for (int i = 0; i < FACE_COUNT; i++)
		ratio[i] = cap_ratio(i);
	FontJob jobs[16];
	memset(jobs, 0, sizeof(jobs)); // (free_jobs on a way out frees every job's map, drawn yet or not)
	int njobs = 0;
	for (int p = 0; p < PLAN_COUNT && njobs < 16; p++) {
		uint8_t *f = (uint8_t *)find(FONT_ASSET_TYPE, plan[p].name);
		if (!f || !readable(f, 0x30))
			continue;
		{
			const uint8_t *fm = *(const uint8_t *const *)(f + FONT_MATERIAL);
			if (!fm || !readable(fm, 8) || !is_atlas_material_name(*(const char *const *)fm))
				continue;
		}
		FontJob *j = &jobs[njobs++];
		j->font = f;
		j->count = *(const int *)(f + FONT_COUNT);
		j->pixel_height = *(const int *)(f + FONT_HEIGHT);
		if (height_font[p] == (void *)f && height_applied[p] && j->pixel_height == height_applied[p])
			j->pixel_height = height_original[p]; // this table was patched before: its height is the one we wrote
		else {
			height_font[p] = f;
			height_original[p] = j->pixel_height;
			height_applied[p] = 0;
		}
		j->face = plan[p].face;
		j->plan_index = p;
		j->m = 1;
		j->q = FONT_RENDER_SCALE;
		const uint8_t *glyphs = *(const uint8_t *const *)(f + FONT_GLYPHS);
		if (j->count <= 0 || j->count > 4096 || j->pixel_height <= 0 || !readable(glyphs, (size_t)j->count * GLYPH_SIZE)) {
			njobs--;
			log_printf("fonts: invalid glyph data for %s", plan[p].name);
			continue;
		}
	}
	if (!njobs) {
		log_printf("fonts: none of the planned fonts lives on the shared atlas; will retry on the next font asset");
		free_bitmaps();
		return;
	}
	uint8_t *image = material_image(atlas_material);
	IDirect3DTexture9 *old_tex = image ? *(IDirect3DTexture9 **)(image + IMAGE_TEX) : NULL;
	int tex_max_w = 0, tex_max_h = 0;
	if (old_tex)
		modtex_max_size(old_tex, &tex_max_w, &tex_max_h);
	if (!old_tex || tex_max_w <= 0 || tex_max_h <= 0) {
		log_printf("fonts: cannot query the renderer texture limits");
		free_bitmaps();
		return;
	}
	int max_width = tex_max_w < ATLAS_MAX_SIZE ? tex_max_w : ATLAS_MAX_SIZE;
	int max_height = tex_max_h < ATLAS_MAX_SIZE ? tex_max_h : ATLAS_MAX_SIZE;
	// the atlas of the last start (MW2 Enhanced's fonts.c "the atlas cache")
	CacheScratch scratch;
	Buf &key = scratch.key;
	Cached &cached = scratch.cached;
	const int use_cache = !getenv("COD4COOP_NOFONTCACHE");
	if (use_cache)
		cache_key(&key, jobs, njobs, max_width, max_height);
	const int have = use_cache && !key.failed && cache_load(&key, jobs, njobs, max_width, max_height, &cached);
	const Cached *check = have ? &cached : NULL;
	const int keep = use_cache && !key.failed && !have;
	if (have && !getenv("COD4COOP_FONTCACHE_CHECK")) {
		IDirect3DTexture9 *ctex = atlas_texture(old_tex, cached.alpha, cached.atlas_width, cached.atlas_h);
		if (ctex) {
			for (int n = 0; n < njobs; n++) {
				FontJob *j = &jobs[n];
				uint8_t *glyphs = *(uint8_t **)(j->font + FONT_GLYPHS);
				j->m = cached.m[n];
				*(int *)(j->font + FONT_HEIGHT) = j->pixel_height * j->m;
				height_applied[j->plan_index] = j->pixel_height * j->m;
				for (int i = 0; i < j->count; i++) // (all but the letter, which the key holds)
					memcpy(glyphs + (size_t)i * GLYPH_SIZE + 2, cached.records[n] + (size_t)i * GLYPH_SIZE + 2, GLYPH_SIZE - 2);
			}
			log_printf("fonts: the atlas of the last start is used (cod4coop\\cache\\fonts.bin: %d fonts, atlas %d x %d, %lu ms)", njobs, cached.atlas_width, cached.atlas_h,
				   (unsigned long)(GetTickCount() - t0));
			atlas_install(image, atlas_material, old_tex, ctex, cached.atlas_width, cached.atlas_h, jobs, njobs);
		}
		free_bitmaps();
		return;
	}
	for (int n = 0; n < njobs; n++) {
		FontJob *j = &jobs[n];
		const int p = j->plan_index;
		const uint8_t *glyphs = *(const uint8_t *const *)(j->font + FONT_GLYPHS);
		j->bitmap_of = (int *)malloc((size_t)j->count * sizeof(int));
		if (!j->bitmap_of) {
			log_printf("fonts: out of memory allocating glyph map for %s", plan[p].name);
			free_jobs(jobs, njobs);
			free_bitmaps();
			return;
		}
		int fallback_face = plan[p].face == FACE_TEXT ? FACE_BOLD : FACE_TEXT;
		int font_px = (int)(j->pixel_height * plan[p].cap / ratio[plan[p].face] + 0.5);
		int fallback_px = (int)(j->pixel_height * plan[p].cap / ratio[fallback_face] + 0.5);
		if (font_px < 1) font_px = 1;
		if (fallback_px < 1) fallback_px = 1;
		HFONT font = make_font(plan[p].face, font_px * FONT_RENDER_SCALE);
		HFONT fallback = make_font(fallback_face, fallback_px * FONT_RENDER_SCALE);
		struct OwnedFont {
			HFONT handle;
			~OwnedFont() { if (handle) DeleteObject(handle); }
		};
		OwnedFont large = {make_font(plan[p].face, font_px * FONT_RENDER_SCALE * ADVANCE_SCALE)}; // for the advances
		OwnedFont fallback_large = {make_font(fallback_face, fallback_px * FONT_RENDER_SCALE * ADVANCE_SCALE)};
		int font_width = face_width_percent[plan[p].face] ? face_width_percent[plan[p].face] : 100;
		int fallback_width = face_width_percent[fallback_face] ? face_width_percent[fallback_face] : 100;
		if (!font || !fallback || !large.handle || !fallback_large.handle) {
			log_printf("fonts: GDI could not create the requested font for %s", plan[p].name);
			if (font) DeleteObject(font);
			if (fallback) DeleteObject(fallback);
			free_jobs(jobs, njobs);
			free_bitmaps();
			return;
		}
		int fallback_count = 0;
		int fallback_still_missing = 0;
		int control_count = 0;
		int gdi_render_error_count = 0;
		int blank_after_failure_count = 0;
		int printable_count = 0;
		for (int i = 0; i < j->count; i++) {
			unsigned letter = *(const uint16_t *)(glyphs + (size_t)i * GLYPH_SIZE);
			wchar_t ch = unicode_of(letter);
			const char *render_failure = NULL;
			int bi;
			if (ch < L' ' || ch == 0x7f) {
				control_count++;
				bi = add_blank_bitmap(0);
			} else {
				printable_count++;
				bi = render(font, large.handle, ch, font_width, &render_failure);
				int primary_failed = bi < 0;
				int primary_missing = bi >= 0 && bitmaps[bi].adv < 0;
				if (primary_failed && is_per_glyph_gdi_failure(render_failure)) {
					gdi_render_error_count++;
					bi = add_blank_bitmap(j->pixel_height * FONT_RENDER_SCALE / 3);
					if (bi >= 0) {
						blank_after_failure_count++;
						static LONG glyph_error_logged;
						if (InterlockedCompareExchange(&glyph_error_logged, 1, 0) == 0)
							log_printf("fonts: GDI could not rasterize U+%04X for %s (%s); leaving it blank rather than mixing font faces", (unsigned)ch, plan[p].name, render_failure);
					}
				} else if (primary_missing) {
					fallback_count++;
					const char *fallback_failure = NULL;
					int fallback_bi = render(fallback, fallback_large.handle, ch, fallback_width, &fallback_failure);
					if (fallback_bi >= 0) {
						bi = fallback_bi;
						if (bitmaps[bi].adv < 0) {
							fallback_still_missing++;
							bitmaps[bi].adv = j->pixel_height * FONT_RENDER_SCALE / 3;
						}
					} else {
						bi = add_blank_bitmap(j->pixel_height * FONT_RENDER_SCALE / 3);
						if (bi >= 0) {
							fallback_still_missing++;
							blank_after_failure_count++;
							static LONG fallback_error_logged;
							if (InterlockedCompareExchange(&fallback_error_logged, 1, 0) == 0)
								log_printf("fonts: fallback could not rasterize U+%04X for %s (%s); using an empty glyph", (unsigned)ch, plan[p].name, fallback_failure ? fallback_failure : "unknown fallback error");
						}
					}
				}
			}
			if (bi < 0) {
				DeleteObject(font);
				DeleteObject(fallback);
				log_printf("fonts: unable to process glyph U+%04X for %s (%s)", (unsigned)ch, plan[p].name, render_failure ? render_failure : "glyph record allocation failed");
				free_jobs(jobs, njobs);
				free_bitmaps();
				return;
			}
			if (bitmaps[bi].adv < 0)
				bitmaps[bi].adv = j->pixel_height * FONT_RENDER_SCALE / 3;
			j->bitmap_of[i] = bi;
		}
		log_printf("fonts: %s fallback %d/%d printable glyphs from %s; unresolved %d, skipped controls %d, GDI render errors kept in primary face %d, empty after failure %d", plan[p].name, fallback_count, printable_count, face_files[plan[p].face], fallback_still_missing, control_count, gdi_render_error_count, blank_after_failure_count);
		DeleteObject(font);
		DeleteObject(fallback);
		if (!finish_job(j, plan[p].name)) {
			log_printf("fonts: out of memory making the glyph bitmaps for %s", plan[p].name);
			free_jobs(jobs, njobs);
			free_bitmaps();
			return;
		}
	}
	// Identical bitmaps (including Latin letters and their Cyrillic look-alikes) are stored once.
	int *unique = (int *)malloc((size_t)bitmap_count * sizeof(int));
	if (!unique) {
		log_printf("fonts: out of memory allocating atlas index");
		free_jobs(jobs, njobs);
		free_bitmaps();
		return;
	}
	int nuniq = 0;
	for (int i = 0; i < bitmap_count; i++) {
		Bitmap *b = &bitmaps[i];
		if (!b->w || !b->h)
			continue;
		int found = -1;
		for (int k = 0; k < nuniq && found < 0; k++) {
			Bitmap *other = &bitmaps[unique[k]];
			if (other->hash == b->hash && other->w == b->w && other->h == b->h && !memcmp(other->alpha, b->alpha, (size_t)b->w * b->h))
				found = unique[k];
		}
		if (found >= 0)
			b->shared = found;
		else
			unique[nuniq++] = i;
	}
	qsort(unique, (size_t)nuniq, sizeof(int), cmp_height);
	int widths[] = {ATLAS_MIN_WIDTH, 2048, ATLAS_MAX_SIZE};
	int atlas_width = 0, atlas_h = 0, content_h = 0;
	for (int i = 0; i < (int)(sizeof(widths) / sizeof(widths[0])); i++) {
		if (widths[i] > max_width)
			continue;
		int packed_h = pack(unique, nuniq, widths[i], max_height);
		int texture_h = 1;
		while (texture_h < packed_h && texture_h < ATLAS_MAX_SIZE)
			texture_h <<= 1;
		if (packed_h && texture_h >= packed_h && texture_h <= max_height) {
			atlas_width = widths[i];
			atlas_h = texture_h;
			content_h = packed_h;
			break;
		}
	}
	log_printf("fonts: %d fonts, %d glyph renders, %d distinct bitmaps, atlas %d x %d (content height %d), native raster %dx, ABC advances with GDI fallback, glyph quads grown to each font's grid (bitmap and quad match exactly), advances rounded to that grid, four mip levels, system fallback width %d%%", njobs, bitmap_count, nuniq, atlas_width, atlas_h, content_h, FONT_RENDER_SCALE, system_fallback_width_percent);
	if (!atlas_h) {
		log_printf("fonts: glyphs do not fit supported texture dimensions; will retry on the next font asset");
		free(unique);
		free_jobs(jobs, njobs);
		free_bitmaps();
		return;
	}
	// Build the atlas as 8-bit alpha, then encode it as DXT5.
	uint8_t *alpha = (uint8_t *)calloc((size_t)atlas_width * atlas_h, 1);
	if (!alpha) {
		log_printf("fonts: out of memory allocating atlas pixels");
		free(unique);
		free_jobs(jobs, njobs);
		free_bitmaps();
		return;
	}
	for (int k = 0; k < nuniq; k++) {
		Bitmap *b = &bitmaps[unique[k]];
		for (int y = 0; y < b->h; y++)
			memcpy(alpha + (size_t)(b->y + y) * atlas_width + b->x, b->alpha + (size_t)y * b->w, (size_t)b->w);
	}
	IDirect3DTexture9 *tex = atlas_texture(old_tex, alpha, atlas_width, atlas_h);
	if (!tex) {
		free(alpha);
		free(unique);
		free_jobs(jobs, njobs);
		free_bitmaps();
		return;
	}
	// Update the glyph tables, then install the new texture.
	int yoff_clamped = 0; // glyphs whose y0 does not fit the game's s8 (they would be drawn off by the clamp)
	for (int n = 0; n < njobs; n++) {
		FontJob *j = &jobs[n];
		uint8_t *glyphs = *(uint8_t **)(j->font + FONT_GLYPHS);
		// The table's grid is 1 / m of a logical pixel (finish_job): the engine scales text by the font's pixelHeight, so the height goes up by m with all the units.
		*(int *)(j->font + FONT_HEIGHT) = j->pixel_height * j->m;
		height_applied[j->plan_index] = j->pixel_height * j->m;
		int baseline = j->base;
		for (int i = 0; i < j->count; i++) {
			Bitmap *b = &bitmaps[j->bitmap_of[i]];
			Bitmap *src = b->shared >= 0 ? &bitmaps[b->shared] : b;
			uint8_t *g = glyphs + (size_t)i * GLYPH_SIZE;
			int advance = fontgrid_round_div(b->adv, j->q);
			if (advance < 0) advance = 0;
			if (advance > 255) advance = 255;
			g[4] = (uint8_t)advance;
			if (src->w && src->h) {
				// The quad was fixed when the bitmap was made for the font's grid (grid_bitmap): its bitmap is exactly lw x lh units at q texels, so the
				// game's x0, y0, pixelWidth and pixelHeight carry it with no rounding and no stretch. Only y0 still depends on the baseline.
				int yoff = -(baseline + b->top);
				if (yoff < -128 || yoff > 127) {
					yoff_clamped++;
					yoff = yoff < -128 ? -128 : 127;
				}
				g[2] = (uint8_t)(int8_t)b->left;
				g[3] = (uint8_t)(int8_t)yoff;
				g[5] = (uint8_t)b->lw;
				g[6] = (uint8_t)b->lh;
				*(float *)(g + 8) = (float)src->x / atlas_width;
				*(float *)(g + 12) = (float)src->y / atlas_h;
				*(float *)(g + 16) = (float)(src->x + src->w) / atlas_width;
				*(float *)(g + 20) = (float)(src->y + src->h) / atlas_h;
			} else {
				g[2] = 0;
				g[3] = (uint8_t)(int8_t)(-j->pixel_height * j->m < -128 ? -128 : -j->pixel_height * j->m); // (no ink: where it sits does not matter, it must only fit the s8)
				g[5] = 0;
				g[6] = 0;
				*(float *)(g + 8) = *(float *)(g + 16) = 0.99f;
				*(float *)(g + 12) = *(float *)(g + 20) = 0.99f;
			}
		}
	}
	if (yoff_clamped)
		log_printf("fonts: %d glyphs have a vertical offset outside the game's glyph record range and were clamped", yoff_clamped);
	free_jobs(jobs, njobs);
	if (check) { // QA: the cache's atlas against the one drawn now
		int same = check->atlas_width == atlas_width && check->atlas_h == atlas_h && check->content_h == content_h &&
			   !memcmp(check->alpha, alpha, (size_t)atlas_width * atlas_h);
		int records_same = 1;
		for (int n = 0; n < njobs; n++)
			if (check->m[n] != jobs[n].m || memcmp(check->records[n], *(const uint8_t *const *)(jobs[n].font + FONT_GLYPHS), (size_t)jobs[n].count * GLYPH_SIZE) != 0)
				records_same = 0;
		log_printf("fonts: cache check: the cached atlas %s the drawn one, the cached glyph records %s the written ones", same ? "IS the same as" : "DIFFERS from",
			   records_same ? "ARE the same as" : "DIFFER from");
	}
	atlas_install(image, atlas_material, old_tex, tex, atlas_width, atlas_h, jobs, njobs);
	if (keep)
		cache_save(&key, jobs, njobs, atlas_width, atlas_h, content_h, alpha);
	free(alpha);
	log_printf("fonts: drawn in %lu ms", (unsigned long)(GetTickCount() - t0));
	free_bitmaps();
	free(unique);
}

static void clear_patch_tracking(void)
{
	patched_image = NULL;
	patched_texture = NULL;
	memset(patched_fonts, 0, sizeof(patched_fonts));
	memset(patched_glyphs, 0, sizeof(patched_glyphs));
	memset(patched_materials, 0, sizeof(patched_materials));
	memset(patched_counts, 0, sizeof(patched_counts));
	memset(patched_signatures, 0, sizeof(patched_signatures));
}

static void run_patch(void *(*find)(int, const char *), const uint8_t *atlas_material)
{
	patched = 0;
	clear_patch_tracking();
	patch_all_impl(find, atlas_material);
	InterlockedExchange(&patch_state, patched ? 2 : 0);
}

static void patch_all(void *(*find)(int, const char *), const uint8_t *atlas_material)
{
	if (InterlockedCompareExchange(&patch_state, 1, 0) != 0)
		return;
	run_patch(find, atlas_material);
}

void fonts_seen(void *font, const char *name, void *(*find)(int, const char *))
{
	(void)name;
	if (!font)
		return;
	const uint8_t *f = (const uint8_t *)font;
	if (!readable(f, 0x30))
		return;
	const uint8_t *mat = *(const uint8_t *const *)(f + FONT_MATERIAL);
	if (!mat || !readable(mat, 8))
		return;
	const char *mname = *(const char *const *)mat;
	if (!mname || !readable(mname, 8) || !is_atlas_material_name(mname))
		return;
	uint8_t *image = material_image(mat);
	if (!image || !*(void **)(image + IMAGE_TEX))
		return;
	if (!settings_fonts() || !localize_is_russian())
		return;
	if (atlas_create_failures >= ATLAS_CREATE_TRIES)
		return;
	// Font lookups can be frequent while zones are loading. The state is published with
	// InterlockedExchange after the patch is complete, so an acquire load is sufficient;
	// a no-op compare-exchange here would serialize every font lookup unnecessarily.
	LONG state = InterlockedCompareExchange(&patch_state, 0, 0);
	if (state == 2) {
		int changed = image != patched_image || *(IDirect3DTexture9 **)(image + IMAGE_TEX) != patched_texture;
		for (int p = 0; p < PLAN_COUNT && !changed; p++) {
			uint8_t *current = (uint8_t *)find(FONT_ASSET_TYPE, plan[p].name);
			if (!current || !readable(current, 0x30))
				continue;
			const uint8_t *current_mat = *(const uint8_t *const *)(current + FONT_MATERIAL);
			if (!current_mat || !readable(current_mat, 8) || material_image(current_mat) != image)
				continue;
			const uint8_t *glyphs = *(const uint8_t *const *)(current + FONT_GLYPHS);
			int count = *(const int *)(current + FONT_COUNT);
			if (!patched_fonts[p] || current != patched_fonts[p] || current_mat != patched_materials[p] || glyphs != patched_glyphs[p] || count != patched_counts[p] || count <= 0 || count > 4096 || !readable(glyphs, (size_t)count * GLYPH_SIZE) || hash_bytes(glyphs, (size_t)count * GLYPH_SIZE, 2166136261u) != patched_signatures[p])
				changed = 1;
		}
		if (!changed)
			return;
		if (InterlockedCompareExchange(&patch_state, 1, 2) != 2)
			return;
		run_patch(find, mat);
		return;
	}
	patch_all(find, mat);
}

// A font lookup can arrive before loc_language and/or the shared atlas is ready. The
// localization hook calls this on ordinary asset lookups too, so a transient startup miss cannot
// disable fonts for the rest of the session. Keep the work bounded: at most one retry every 500 ms.
static volatile LONG retry_tick;
static volatile LONG waiting_language_logged;
static volatile LONG waiting_atlas_logged;

// The lookup hook's request and the tick that serves it. Until 2026-11-17 the hook ran fonts_retry itself, inside the game's asset lookup: during a level's load
// the script compiler asks for every script and include through that lookup (a deep recursion of its own), and the retry's font lookups went deeper still from
// there; the 32-bit main thread's stack (640 KB, the exe's) overflowed at the af_caves load in two level chains (the official 32-bit exe and iw4x-sp, QA hop).
void fonts_retry(void *(*find)(int, const char *));
static void *(*volatile retry_find)(int, const char *);
void fonts_retry_later(void *(*find)(int, const char *))
{
	if (find && !retry_find)
		retry_find = find;
}
void fonts_retry_tick(void)
{
	void *(*find)(int, const char *) = retry_find;
	if (find)
		fonts_retry(find);
}

void fonts_retry(void *(*find)(int, const char *))
{
	// Called for ordinary non-font asset lookups too. These cached-state reads are on a
	// potentially very hot path; reserve locked operations for the occasional retry claim.
	if (!find || !settings_fonts() || InterlockedCompareExchange(&patch_state, 0, 0) != 0)
		return;

	DWORD now = GetTickCount();
	LONG last = InterlockedCompareExchange(&retry_tick, 0, 0);
	if ((DWORD)(now - (DWORD)last) < 500)
		return;
	if (InterlockedCompareExchange(&retry_tick, (LONG)now, last) != last)
		return;

	if (!localize_is_russian()) {
		if (InterlockedCompareExchange(&waiting_language_logged, 1, 0) == 0)
			log_printf("fonts: waiting for Russian game localization; will retry on later asset lookups");
		return;
	}
	InterlockedExchange(&waiting_language_logged, 0);

	for (int p = 0; p < PLAN_COUNT; p++) {
		uint8_t *font = (uint8_t *)find(FONT_ASSET_TYPE, plan[p].name);
		if (!font || !readable(font, 0x30))
			continue;
		const uint8_t *mat = *(const uint8_t *const *)(font + FONT_MATERIAL);
		if (!mat || !readable(mat, 8))
			continue;
		const char *mname = *(const char *const *)mat;
		if (!mname || !readable(mname, 8) || !is_atlas_material_name(mname))
			continue;
		uint8_t *image = material_image(mat);
		if (!image || !*(void **)(image + IMAGE_TEX))
			continue;

		InterlockedExchange(&waiting_atlas_logged, 0);
		log_printf("fonts: retrying font replacement after the game assets became ready");
		patch_all(find, mat);
		return;
	}
	if (InterlockedCompareExchange(&waiting_atlas_logged, 1, 0) == 0)
		log_printf("fonts: Russian localization is active, waiting for the shared font atlas");
}


} // namespace

namespace Components
{
	// The fonts are looked up among the loaded ones only (DB_EnumXAssets, refreshed every tick): DB_FindXAssetHeader on the
	// main thread while zones load gives up the renderer's thread ownership and waits for the database thread (KisakCOD
	// db_registry.cpp), which hung the game at a level load when this ran from the main loop.
	std::vector<std::pair<std::string, void*>> Fonts::Loaded;

	int Fonts::UnitsPerPixel(const Game::Font_s* font)
	{
		return fonts_units_per_pixel(font);
	}

	IDirect3DTexture9* Fonts::CreateTexture(IDirect3DTexture9* like, UINT width, UINT height, UINT levels, D3DFORMAT format, HRESULT* hr)
	{
		return modtex_create(like, width, height, levels, format, hr);
	}

	void Fonts::Collect(Game::XAssetHeader header, void*)
	{
		const auto* font = static_cast<const Game::Font_s*>(header.data);
		if (font && font->fontName)
			Loaded.emplace_back(font->fontName, header.data);
	}

	void* Fonts::Find(int type, const char* name)
	{
		if (type != FONT_ASSET_TYPE || !name)
			return nullptr;
		for (const auto& f : Loaded)
		{
			if (!_stricmp(f.first.c_str(), name))
				return f.second;
		}
		return nullptr;
	}

	// why the module waits, logged when it changes (QA)
	void Fonts::Waiting(const std::string& why)
	{
		static std::string last;
		if (why != last)
		{
			last = why;
			if (!why.empty())
				log_printf("fonts: waiting: %s", why.c_str());
		}
	}

	// The glow of the mod's fonts (see GlowColor_Stub). The engine counts the copies' shifts in the font's own pixels, which are several times finer in the mod's fonts
	// (see the top of the file), so they follow the height of the level-title font.
	void Fonts::Glow()
	{
		const auto* font = static_cast<const std::uint8_t*>(Find(FONT_ASSET_TYPE, "fonts/objectiveFont"));
		const float spread = font ? static_cast<float>(*reinterpret_cast<const int*>(font + FONT_HEIGHT)) / GLOW_ENGINE_FONT : 0.0f;
		static float applied = 1.0f;
		if (spread <= 1.0f || spread == applied) // the game's own fonts: their glow is left alone
			return;
		applied = spread;
		for (int i = 0; i < GLOW_COPIES; i++)
		{
			const float radius = std::sqrt((static_cast<float>(i) + 0.5f) / GLOW_COPIES) * GLOW_RADIUS * spread;
			const float angle = static_cast<float>(i) * 2.399963f; // the golden angle
			glow_offsets[i][0] = std::cos(angle) * radius;
			glow_offsets[i][1] = std::sin(angle) * radius;
		}
		glow_share = 256 * GLOW_ENGINE_COPIES / GLOW_COPIES;
		// the loop's start first: the renderer may be in it, and with the other order it would run past the old table's end
		Utils::Hook::Set<std::uintptr_t>(0x5FE9C7, reinterpret_cast<std::uintptr_t>(&glow_offsets[0][1]));
		Utils::Hook::Set<std::uintptr_t>(0x5FEB71, reinterpret_cast<std::uintptr_t>(&glow_offsets[0][1]) + sizeof(glow_offsets));
		log_printf("fonts: text glow of %d copies, spread %.2f", GLOW_COPIES, spread);
	}

	void Fonts::Tick()
	{
		Glow();
		TextFilter();
		if (!settings_fonts())
			return Waiting("fonts_enable is 0");
		if (!localize_is_russian())
			return Waiting("the game is not Russian (loc_language)");
		Loaded.clear();
		Game::DB_EnumXAssets(Game::ASSET_TYPE_FONT, Collect, nullptr, false);
		{
			// the loaded fonts and their atlas materials, logged when the list changes (QA)
			std::string list;
			for (const auto& f : Loaded)
			{
				const auto* mat = *reinterpret_cast<const std::uint8_t* const*>(static_cast<const std::uint8_t*>(f.second) + FONT_MATERIAL);
				const char* mname = mat ? *reinterpret_cast<const char* const*>(mat) : nullptr;
				list += f.first + "=" + (mname ? mname : "(none)") + " ";
			}
			static std::string lastList;
			if (list != lastList)
			{
				lastList = list;
				log_printf("fonts: loaded: %s", list.c_str());
			}
		}
		std::string seen;
		for (int p = 0; p < PLAN_COUNT; p++)
		{
			auto* font = static_cast<const std::uint8_t*>(Find(FONT_ASSET_TYPE, plan[p].name));
			if (!font)
			{
				seen += std::string(plan[p].name) + " not loaded; ";
				continue;
			}
			const auto* mat = *reinterpret_cast<const std::uint8_t* const*>(font + FONT_MATERIAL);
			const char* mname = mat ? *reinterpret_cast<const char* const*>(mat) : nullptr;
			if (!is_atlas_material_name(mname))
			{
				seen += std::string(plan[p].name) + " on material " + (mname ? mname : "(none)") + "; ";
				continue;
			}
			const std::uint8_t* image = material_image(mat);
			if (!image || !*reinterpret_cast<void* const*>(image + IMAGE_TEX))
			{
				seen += std::string(plan[p].name) + " atlas " + mname + " has no texture yet; ";
				continue;
			}
			Waiting("");
			fonts_seen(const_cast<std::uint8_t*>(font), plan[p].name, Find); // the first patch, and again when the game reloaded its fonts or their atlas
			return;
		}
		Waiting(seen);
	}

	Fonts::Fonts()
	{
		Events::OnDvarInit([]
		{
			fonts_enable = Dvars::Register::Dvar_RegisterBool("fonts_enable", "Russian game: draw the text with the mod's fonts (cod4coop\\fonts)", true, Game::saved);
			fonts_force = Dvars::Register::Dvar_RegisterBool("fonts_force", "Test: the mod's fonts in any language", false, Game::none);
			fonts_lod = Dvars::Register::Dvar_RegisterFloat("fonts_lod", "The mod's text: LOD bias of its atlas (lower: sharper)", -0.8f, -4.0f, 4.0f, Game::none);
			fonts_mip = Dvars::Register::Dvar_RegisterBool("fonts_mip", "The mod's text: its atlas filtered between two levels", true, Game::none);
		});
		Utils::Hook(0x5FEAF4, GlowColor_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x6191CF, SetTexFilter_Stub, HOOK_JUMP).install()->quick();
		Utils::Hook(0x619E56, SetSamplerState_Stub, HOOK_CALL).install()->quick(); // R_SetSampler
		Utils::Hook(0x619EC2, SetSamplerState_Stub, HOOK_CALL).install()->quick(); // R_SetSamplerState
		Scheduler::Loop(Tick, Scheduler::Pipeline::MAIN, 500ms);
	}
}
