#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopLooksZone.hpp"
#include <set>

// See CoopLooksZone.hpp. MW2 Enhanced's writer (looks_zone.c, looks_assets.c) for IW3's zones; the layouts and the order of the
// stream are KisakCOD's Load_* functions (database/db_load.cpp, db_file_load.cpp), checked against iw3sp_mod.exe where they matter
// (the model's loader 0x44E3B0: quats 8 bytes and trans 16 bytes a moving bone, base matrices 0x20 and bone infos 0x28 a bone).
//
// The file: "IWffu100", version 5 (a 32-bit number), then one zlib stream (DB_LoadXFileInternal): XFile {size, externalSize,
// blockSize[9]} (0x2C), XAssetList {stringList {count, strings}, assetCount, assets} (0x10, read beside the blocks), the script
// strings (VIRTUAL: count pointers, [0] null, then the texts), the XAsset array (VIRTUAL, {type, header} 8 bytes each), then the
// assets as the Load_* functions read them. Blocks: 0 TEMP (given back at each pop from it), 4 VIRTUAL, 7 VERTEX, 8 INDEX. A
// pointer whose data follows is -1. Each asset is written once, after what it needs; a later pointer to it is a stub of its type
// whose only field is the name ",<name>", which DB_AddXAsset resolves to the asset registered (DB_LinkXAssetEntry: a name that
// starts with ',' is looked up, not added). An asset the source zone itself only referred to (",mc/lambert1": the always
// loaded zones have it) is referred to the same way.

namespace Components
{
	namespace
	{
		enum { B_TEMP = 0, B_VIRTUAL = 4, B_VERTEX = 7, B_INDEX = 8, BLOCKS = 9 };
		enum { T_PHYSPRESET = 1, T_XMODEL = 3, T_MATERIAL = 4, T_TECHSET = 5, T_IMAGE = 6 };
		constexpr std::uint32_t FOLLOWS = 0xFFFFFFFFu;

		const std::uint8_t* Ptr(const std::uint8_t* p, std::size_t at)
		{
			std::uint32_t v;
			std::memcpy(&v, p + at, 4);
			return reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(v));
		}
		void SetPtr(std::uint8_t* p, std::size_t at, std::uint32_t v)
		{
			std::memcpy(p + at, &v, 4);
		}
		void Follows(std::uint8_t* s, std::size_t at) // a pointer field of a struct copy: -1 when its data follows, else 0
		{
			SetPtr(s, at, Ptr(s, at) ? FOLLOWS : 0);
		}
		std::uint16_t U16(const std::uint8_t* p, std::size_t at)
		{
			std::uint16_t v;
			std::memcpy(&v, p + at, 2);
			return v;
		}
		std::int16_t S16(const std::uint8_t* p, std::size_t at)
		{
			std::int16_t v;
			std::memcpy(&v, p + at, 2);
			return v;
		}
		std::int32_t S32(const std::uint8_t* p, std::size_t at)
		{
			std::int32_t v;
			std::memcpy(&v, p + at, 4);
			return v;
		}

		// ---- the stream writer: the blocks' positions as the game's loader moves them (DB_PushStreamPos, DB_PopStreamPos which
		// gives TEMP back, DB_AllocStreamPos), so that each block's size in the header is what the load takes
		struct Writer
		{
			std::vector<std::uint8_t> buf;
			std::uint64_t pos[BLOCKS] = {}, top[BLOCKS] = {};
			int block = B_TEMP;
			struct Frame { int block; std::uint64_t temp; };
			std::vector<Frame> stack;
			bool bad = false;

			void Bytes(const void* p, std::size_t n)
			{
				if (bad || !n)
					return;
				const std::size_t at = buf.size();
				buf.resize(at + n);
				if (p)
					std::memcpy(buf.data() + at, p, n);
				pos[block] += n;
				top[block] = (std::max)(top[block], pos[block]);
			}
			void Raw(const void* p, std::size_t n) // in the stream, in no block (the XAssetList)
			{
				const std::size_t at = buf.size();
				buf.resize(at + n);
				std::memcpy(buf.data() + at, p, n);
			}
			void Align(unsigned a)
			{
				pos[block] = (pos[block] + a - 1) & ~static_cast<std::uint64_t>(a - 1);
				top[block] = (std::max)(top[block], pos[block]);
			}
			void Push(int b)
			{
				stack.push_back({ block, pos[b] });
				block = b;
			}
			void Pop()
			{
				if (stack.empty())
				{
					bad = true;
					return;
				}
				const Frame f = stack.back();
				stack.pop_back();
				if (block == B_TEMP)
					pos[B_TEMP] = f.temp;
				block = f.block;
			}
			void PtrField(bool follows)
			{
				const std::uint32_t v = follows ? FOLLOWS : 0;
				Bytes(&v, 4);
			}
			void String(const char* s) // Load_XString: ALLOC 1, the characters and the NUL
			{
				Align(1);
				Bytes(s, std::strlen(s) + 1);
			}
		};

		// ---- the images as their zone had them: Load_Texture (0x600F90, no arguments: varGfxImage 0x8F8F10, varGfxTextureLoad
		// 0x8F9060) sets the image's texture to 0 or to what it makes, and the load definition (in TEMP) is gone after it
		struct Kept
		{
			std::uint8_t image[0x24];
			std::uint8_t def[16];
		};
		std::mutex keptLock;
		std::unordered_map<std::string, Kept> kept;
		volatile LONG capturing = 0;

		std::string Lower(const char* s)
		{
			std::string r = s ? s : "";
			for (auto& c : r)
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return r;
		}

		// ---- the build of one zone (a job)
		constexpr std::size_t IMAGE_NAME = 0x20;
		const struct { int size; int nameAt; } kind[7] = {
			{}, { 0x2C, 0 } /*physpreset*/, {}, { 0xDC, 0 } /*xmodel*/, { 0x50, 0 } /*material*/, { 0x94, 0 } /*techset*/, { 0x24, IMAGE_NAME } /*image*/,
		};

		struct Job
		{
			Writer z;
			std::vector<std::pair<int, const std::uint8_t*>> deps;
			std::vector<std::string> strs{ std::string() }; // [0]: none
			std::string error;
			int images = 0, stubs = 0;
			const CoopLooksZone::Named* techsets = nullptr; // (DepsTechsetForms) the source zone's technique sets by name
			int forms = 0;				     // the other forms of its technique sets taken along
			std::vector<std::string> as; // (BuildCopies) the name each dep is written under, "" its own
			std::string writingAs;	     // the one being written now

			void Fail(const std::string& what)
			{
				if (error.empty())
					error = what;
			}
			bool Has(int type, const std::uint8_t* h) const
			{
				for (const auto& d : deps)
					if (d.first == type && d.second == h)
						return true;
				return false;
			}
			void Dep(int type, const std::uint8_t* h)
			{
				if (h && !Has(type, h))
					deps.emplace_back(type, h);
			}
			std::uint16_t Str(unsigned idx) // a game-wide script string as an index in the zone's list
			{
				if (!idx)
					return 0;
				const char* s = Game::SL_ConvertToString(idx);
				if (!s)
					return 0;
				for (std::size_t i = 1; i < strs.size(); ++i)
					if (strs[i] == s)
						return static_cast<std::uint16_t>(i);
				strs.emplace_back(s);
				return static_cast<std::uint16_t>(strs.size() - 1);
			}
		};

		const char* Name(int type, const std::uint8_t* h)
		{
			if (!h || type < 0 || type >= 7 || !kind[type].size)
				return nullptr;
			return reinterpret_cast<const char*>(Ptr(h, static_cast<std::size_t>(kind[type].nameAt)));
		}
		bool IsRef(int type, const std::uint8_t* h) // the source zone's own reference to an asset of another zone
		{
			const char* n = Name(type, h);
			return n && n[0] == ',';
		}

		// a reference to an asset written earlier in the zone or registered elsewhere (Load_<T>Ptr: PUSH TEMP, ALLOC 4, the struct,
		// Load_<T> pushes VIRTUAL for the name; every other pointer 0, so nothing else is read)
		void Stub(Job& b, int type, const std::uint8_t* h)
		{
			const char* name = Name(type, h);
			if (!name || !*name)
			{
				b.Fail("an asset without a name");
				return;
			}
			if (*name == ',')
				++name;
			std::uint8_t s[0xDC] = {};
			SetPtr(s, static_cast<std::size_t>(kind[type].nameAt), FOLLOWS);
			b.z.Push(B_TEMP);
			b.z.Align(4);
			b.z.Bytes(s, static_cast<std::size_t>(kind[type].size));
			b.z.Push(B_VIRTUAL);
			b.z.Align(1);
			b.z.Bytes(",", 1);
			b.z.Bytes(name, std::strlen(name) + 1);
			b.z.Pop();
			b.z.Pop();
			b.stubs++;
		}

		void Open(Writer& z, const std::uint8_t* s, std::size_t size)
		{
			z.Push(B_TEMP);
			z.Align(4);
			z.Bytes(s, size);
			z.Push(B_VIRTUAL);
		}
		void Close(Writer& z)
		{
			z.Pop();
			z.Pop();
		}

		// ---- image (6): Load_GfxImage (0x24 in TEMP; VIRTUAL: the name, then Load_GfxTextureLoad: PUSH TEMP, ALLOC 4, the 16-byte
		// load definition and resourceSize bytes of pixels: none for an image read from the game's .iwd files)
		void DepsImage(Job& b, const std::uint8_t* h)
		{
			if (!h || IsRef(T_IMAGE, h))
				return;
			b.Dep(T_IMAGE, h);
		}
		void WriteImage(Job& b, const std::uint8_t* h)
		{
			const char* name = Name(T_IMAGE, h);
			Kept k;
			{
				std::lock_guard<std::mutex> lock(keptLock);
				const auto it = kept.find(Lower(name));
				if (it == kept.end())
				{
					b.Fail(Utils::String::VA("the image %s was not kept while its zone loaded", name ? name : "?"));
					return;
				}
				k = it->second;
			}
			if (S32(k.def, 0xC) != 0)
			{
				b.Fail(Utils::String::VA("the image %s has its pixels in the zone", name));
				return;
			}
			std::uint8_t s[0x24];
			std::memcpy(s, k.image, sizeof(s));
			SetPtr(s, 4, FOLLOWS);
			SetPtr(s, IMAGE_NAME, FOLLOWS);
			Open(b.z, s, sizeof(s));
			b.z.String(name);
			b.z.Push(B_TEMP);
			b.z.Align(4);
			b.z.Bytes(k.def, 16);
			b.z.Pop();
			Close(b.z);
			b.images++;
		}

		// ---- technique set (5): Load_MaterialTechniqueSet (0x94 in TEMP: name +0, hasBeenUploaded +5 and remappedTechniqueSet +8
		// set at registration, techniques[34] +0xC; VIRTUAL: the name, then each technique: ALLOC 4, {name, flags, passCount +6}
		// and its passes (0x14 each) right after; per pass its vertex declaration (ALLOC 4, 0x64, the Direct3D declarations
		// +0x24 made at load), vertex shader and pixel shader (ALLOC 4, {name, Direct3D shader, program +8, programSize u16 +0xC}
		// 0x10, the name, the program: ALLOC 4, programSize dwords), then its arguments (ALLOC 4, 8 each, counts +0xC..+0xE; a
		// literal of type 1 or 7 then has its 16 bytes, ALLOC 4); the technique's name last). Shaders and techniques the source
		// zone shares between passes or slots are written once per use (the loader takes -1 for each).
		void WriteShader(Job& b, const std::uint8_t* h)
		{
			std::uint8_t s[0x10];
			std::memcpy(s, h, sizeof(s));
			Follows(s, 0);
			SetPtr(s, 4, 0);
			Follows(s, 8);
			b.z.Align(4);
			b.z.Bytes(s, sizeof(s));
			if (Ptr(h, 0))
				b.z.String(reinterpret_cast<const char*>(Ptr(h, 0)));
			if (Ptr(h, 8))
			{
				b.z.Align(4);
				b.z.Bytes(Ptr(h, 8), static_cast<std::size_t>(U16(h, 0xC)) * 4);
			}
		}
		void WriteTechset(Job& b, const std::uint8_t* h)
		{
			std::uint8_t s[0x94];
			std::memcpy(s, h, sizeof(s));
			Follows(s, 0);
			s[5] = 0;
			SetPtr(s, 8, 0);
			for (int i = 0; i < 34; ++i)
				Follows(s, 0xC + static_cast<std::size_t>(i) * 4);
			Open(b.z, s, sizeof(s));
			b.z.String(Name(T_TECHSET, h));
			for (int i = 0; i < 34 && b.error.empty(); ++i)
			{
				const std::uint8_t* t = Ptr(h, 0xC + static_cast<std::size_t>(i) * 4);
				if (!t)
					continue;
				const int passes = U16(t, 6);
				std::uint8_t head[8];
				std::memcpy(head, t, sizeof(head));
				Follows(head, 0);
				b.z.Align(4);
				b.z.Bytes(head, sizeof(head));
				for (int p = 0; p < passes; ++p)
				{
					std::uint8_t pass[0x14];
					std::memcpy(pass, t + 8 + static_cast<std::size_t>(p) * 0x14, sizeof(pass));
					Follows(pass, 0);
					Follows(pass, 4);
					Follows(pass, 8);
					Follows(pass, 0x10);
					b.z.Bytes(pass, sizeof(pass));
				}
				for (int p = 0; p < passes; ++p)
				{
					const std::uint8_t* pass = t + 8 + static_cast<std::size_t>(p) * 0x14;
					if (const std::uint8_t* decl = Ptr(pass, 0))
					{
						std::uint8_t d[0x64];
						std::memcpy(d, decl, sizeof(d));
						d[2] = 0; // isLoaded
						std::memset(d + 0x24, 0, 0x40);
						b.z.Align(4);
						b.z.Bytes(d, sizeof(d));
					}
					if (Ptr(pass, 4))
						WriteShader(b, Ptr(pass, 4));
					if (Ptr(pass, 8))
						WriteShader(b, Ptr(pass, 8));
					const std::uint8_t* args = Ptr(pass, 0x10);
					const int n = pass[0xC] + pass[0xD] + pass[0xE];
					if (!args)
						continue;
					b.z.Align(4);
					for (int a = 0; a < n; ++a)
					{
						std::uint8_t arg[8];
						std::memcpy(arg, args + static_cast<std::size_t>(a) * 8, 8);
						const std::uint16_t type = U16(arg, 0);
						if (type == 1 || type == 7)
							Follows(arg, 4);
						b.z.Bytes(arg, 8);
					}
					for (int a = 0; a < n; ++a)
					{
						const std::uint8_t* arg = args + static_cast<std::size_t>(a) * 8;
						const std::uint16_t type = U16(arg, 0);
						if ((type == 1 || type == 7) && Ptr(arg, 4))
						{
							b.z.Align(4);
							b.z.Bytes(Ptr(arg, 4), 16);
						}
					}
				}
				if (Ptr(t, 0))
					b.z.String(reinterpret_cast<const char*>(Ptr(t, 0)));
			}
			Close(b.z);
		}

		// ---- a technique set's other forms. The renderer draws a material with the form of its technique set that fits the PC and
		// the settings (Material_RemapTechniqueSet, KisakCOD r_material_override.cpp: in the name "sm" becomes "hsm" on a card with
		// shadow maps of its own, s<n> / d<n> / n<n> / zfeather / outdoor / twk are left out with specular maps, detail maps, normal
		// maps... off; "sm2/" before it for the shader model 2 renderer). It looks that form up by name at each change of zones, and
		// a missing one is a red line on the screen ("Could not load techset mc_l_hsm_skin_r0c0n0s0": seen in each level whose own
		// zone has no such set, QA 2026-12-22 killhouse) and the set drawn as it is. A mission's zone holds the forms of its own
		// sets, so the bundle takes them with a set it writes.
		struct Feature
		{
			const char* name;
			unsigned mask, value;
		};
		const Feature FEATURES[] = {
			{ "s0", 4, 0 }, { "s1", 4, 0 }, { "s2", 4, 0 }, { "s3", 4, 0 }, { "s4", 4, 0 }, { "d0", 8, 0 }, { "d1", 8, 0 }, { "d2", 8, 0 },
			{ "d3", 8, 0 }, { "d4", 8, 0 }, { "n0", 16, 0 }, { "n1", 16, 0 }, { "n2", 16, 0 }, { "n3", 16, 0 }, { "n4", 16, 0 },
			{ "zfeather", 1, 0 }, { "outdoor", 2, 0 }, { "sm", 384, 128 }, { "hsm", 384, 256 }, { "twk", 32, 0 },
		};

		// the name of a set's form: the features of the mask left out, or put as the value has them (Material_RemapTechniqueSetName)
		std::string TechsetForm(const char* name, unsigned mask, unsigned value)
		{
			std::string out;
			const char* p = name;
			while (*p)
			{
				const bool under = !out.empty() && p > name && p[-1] == '_';
				std::string token; // (to a '_', or to the first non-digit after a digit: "r0c0n0s0" is four)
				while (*p)
				{
					if (*p == '_')
					{
						++p;
						break;
					}
					if (!token.empty() && std::isdigit(static_cast<unsigned char>(token.back())) && !std::isdigit(static_cast<unsigned char>(*p)))
						break;
					token += *p++;
				}
				if (token.empty())
					break;
				const Feature* f = nullptr;
				for (const Feature& k : FEATURES)
					if (token == k.name)
						f = &k;
				if (f && (mask & f->mask))
				{
					if (!f->value || !(f->mask & value))
						continue;
					for (const Feature& k : FEATURES)
						if (k.mask == f->mask && k.value == (f->mask & value))
							token = k.name;
				}
				if (under)
					out += '_';
				out += token;
			}
			return out;
		}

		void DepsTechsetForms(Job& b, const std::uint8_t* ts)
		{
			const char* name = Name(T_TECHSET, ts);
			if (!b.techsets || !name || !*name || !std::strncmp(name, "sm2/", 4))
				return;
			std::set<std::string> forms;
			for (unsigned off = 0; off < 64; ++off)
				for (unsigned value = 128; value <= 256; value += 128)
				{
					const std::string form = TechsetForm(name, off | 384, value);
					forms.insert(form);
					forms.insert("sm2/" + form);
				}
			forms.erase(name);
			for (const std::string& form : forms)
			{
				const auto it = b.techsets->find(form); // (the names in lower case, as the game's own are)
				const auto* h = it != b.techsets->end() ? static_cast<const std::uint8_t*>(it->second) : nullptr;
				if (h && !IsRef(T_TECHSET, h) && !b.Has(T_TECHSET, h))
				{
					b.Dep(T_TECHSET, h);
					++b.forms;
				}
			}
		}

		// ---- material (4): Load_Material (0x50 in TEMP: MaterialInfo 0x18 (name +0), textureCount +0x3A, constantCount +0x3B,
		// stateBitsCount +0x3C, techniqueSet +0x40, textureTable +0x44 (ALLOC 4, 0xC each: semantic +7, the image +8; semantic 11
		// is water), constantTable +0x48 (ALLOC 16, 0x20 each), stateBitsTable +0x4C (ALLOC 4, 8 each))
		void DepsMaterial(Job& b, const std::uint8_t* h)
		{
			if (!h || IsRef(T_MATERIAL, h))
				return;
			if (const std::uint8_t* ts = Ptr(h, 0x40))
				if (!IsRef(T_TECHSET, ts) && !b.Has(T_TECHSET, ts))
				{
					b.Dep(T_TECHSET, ts);
					DepsTechsetForms(b, ts);
				}
			const std::uint8_t* tex = Ptr(h, 0x44);
			for (int i = 0; tex && i < h[0x3A]; ++i)
			{
				const std::uint8_t* d = tex + static_cast<std::size_t>(i) * 0xC;
				if (d[7] == 11)
				{
					b.Fail(Utils::String::VA("the material %s has water", Name(T_MATERIAL, h)));
					return;
				}
				DepsImage(b, Ptr(d, 8));
			}
			b.Dep(T_MATERIAL, h);
		}
		void WriteMaterial(Job& b, const std::uint8_t* h)
		{
			std::uint8_t s[0x50];
			std::memcpy(s, h, sizeof(s));
			Follows(s, 0);
			for (std::size_t at = 0x40; at <= 0x4C; at += 4)
				Follows(s, at);
			Open(b.z, s, sizeof(s));
			b.z.String(Name(T_MATERIAL, h));
			if (Ptr(h, 0x40))
				Stub(b, T_TECHSET, Ptr(h, 0x40));
			if (const std::uint8_t* tex = Ptr(h, 0x44))
			{
				b.z.Align(4);
				for (int i = 0; i < h[0x3A]; ++i)
				{
					std::uint8_t d[0xC];
					std::memcpy(d, tex + static_cast<std::size_t>(i) * 0xC, sizeof(d));
					Follows(d, 8);
					b.z.Bytes(d, sizeof(d));
				}
				for (int i = 0; i < h[0x3A]; ++i)
					if (const std::uint8_t* img = Ptr(tex + static_cast<std::size_t>(i) * 0xC, 8))
						Stub(b, T_IMAGE, img);
			}
			if (Ptr(h, 0x48))
			{
				b.z.Align(16);
				b.z.Bytes(Ptr(h, 0x48), static_cast<std::size_t>(h[0x3B]) * 0x20);
			}
			if (Ptr(h, 0x4C))
			{
				b.z.Align(4);
				b.z.Bytes(Ptr(h, 0x4C), static_cast<std::size_t>(h[0x3C]) * 8);
			}
			Close(b.z);
		}

		// ---- physpreset (1): Load_PhysPreset (0x2C: name +0, sndAliasPrefix +0x1C, both XStrings)
		void WritePhysPreset(Job& b, const std::uint8_t* h)
		{
			std::uint8_t s[0x2C];
			std::memcpy(s, h, sizeof(s));
			Follows(s, 0);
			Follows(s, 0x1C);
			Open(b.z, s, sizeof(s));
			b.z.String(Name(T_PHYSPRESET, h));
			if (Ptr(h, 0x1C))
				b.z.String(reinterpret_cast<const char*>(Ptr(h, 0x1C)));
			Close(b.z);
		}

		// ---- the model's surfaces (Load_XSurfaceArray: ALLOC 4, 0x38 each, then per surface: its blend weights (ALLOC 2,
		// vertCount[0] + 3, 5 and 7 times the others' shorts), its vertices (VERTEX, ALLOC 16, 0x20 each), its rigid lists (ALLOC 4,
		// 0xC each, then each one's collision tree: ALLOC 4, 0x28, nodes ALLOC 16 0x10 each, leafs ALLOC 2 2 each), its triangles
		// (INDEX, ALLOC 16, 6 each)). zoneHandle +6 is set at load.
		void WriteSurfaces(Job& b, const std::uint8_t* surfs, int count)
		{
			Writer& z = b.z;
			z.Align(4);
			for (int i = 0; i < count; ++i)
			{
				std::uint8_t x[0x38];
				std::memcpy(x, surfs + static_cast<std::size_t>(i) * 0x38, sizeof(x));
				x[6] = 0;
				Follows(x, 0xC);
				Follows(x, 0x18);
				Follows(x, 0x1C);
				Follows(x, 0x24);
				z.Bytes(x, sizeof(x));
			}
			for (int i = 0; i < count; ++i)
			{
				const std::uint8_t* x = surfs + static_cast<std::size_t>(i) * 0x38;
				const int verts = U16(x, 2), tris = U16(x, 4);
				if (const std::uint8_t* blend = Ptr(x, 0x18))
				{
					const int n = S16(x, 0x10) + 3 * S16(x, 0x12) + 5 * S16(x, 0x14) + 7 * S16(x, 0x16);
					z.Align(2);
					z.Bytes(blend, static_cast<std::size_t>(n) * 2);
				}
				z.Push(B_VERTEX);
				if (const std::uint8_t* v = Ptr(x, 0x1C))
				{
					z.Align(16);
					z.Bytes(v, static_cast<std::size_t>(verts) * 0x20);
				}
				z.Pop();
				if (const std::uint8_t* vl = Ptr(x, 0x24))
				{
					const int lists = S32(x, 0x20);
					z.Align(4);
					for (int l = 0; l < lists; ++l)
					{
						std::uint8_t r[0xC];
						std::memcpy(r, vl + static_cast<std::size_t>(l) * 0xC, sizeof(r));
						Follows(r, 8);
						z.Bytes(r, sizeof(r));
					}
					for (int l = 0; l < lists; ++l)
					{
						const std::uint8_t* tree = Ptr(vl + static_cast<std::size_t>(l) * 0xC, 8);
						if (!tree)
							continue;
						std::uint8_t t[0x28];
						std::memcpy(t, tree, sizeof(t));
						Follows(t, 0x1C);
						Follows(t, 0x24);
						z.Align(4);
						z.Bytes(t, sizeof(t));
						if (Ptr(tree, 0x1C))
						{
							z.Align(16);
							z.Bytes(Ptr(tree, 0x1C), static_cast<std::size_t>(S32(tree, 0x18)) * 0x10);
						}
						if (Ptr(tree, 0x24))
						{
							z.Align(2);
							z.Bytes(Ptr(tree, 0x24), static_cast<std::size_t>(S32(tree, 0x20)) * 2);
						}
					}
				}
				z.Push(B_INDEX);
				if (const std::uint8_t* idx = Ptr(x, 0xC))
				{
					z.Align(16);
					z.Bytes(idx, static_cast<std::size_t>(tris) * 6);
				}
				z.Pop();
			}
		}

		// ---- model (3): Load_XModel (0xDC in TEMP: name +0, numBones +4, numRootBones +5, numsurfs +6, boneNames +8 (script
		// strings, u16 indices of the zone's list), parentList +0xC, quats +0x10, trans +0x14, partClassification +0x18,
		// baseMat +0x1C, surfs +0x20, materialHandles +0x24, lodInfo[4] +0x28 (0x1C each, its static model cache bytes +0x19..
		// set at run time), collSurfs +0x98 (numCollSurfs +0x9C, 0x2C each, collTris +0 of numCollTris +4, 0x30 each), boneInfo
		// +0xA4 (0x28 a bone), physPreset +0xD4, physGeoms +0xD8)
		void DepsXModel(Job& b, const std::uint8_t* h)
		{
			const std::uint8_t* mats = Ptr(h, 0x24);
			for (int i = 0; mats && i < h[6]; ++i)
				DepsMaterial(b, Ptr(mats, static_cast<std::size_t>(i) * 4));
			if (const std::uint8_t* pp = Ptr(h, 0xD4))
				if (!IsRef(T_PHYSPRESET, pp))
					b.Dep(T_PHYSPRESET, pp);
			if (Ptr(h, 0xD8))
				b.Fail("a model with physics shapes (physGeoms): not written yet");
			const std::uint8_t* names = Ptr(h, 8);
			for (int i = 0; names && i < h[4]; ++i)
				b.Str(U16(names, static_cast<std::size_t>(i) * 2));
			b.Dep(T_XMODEL, h);
		}
		void WriteXModel(Job& b, const std::uint8_t* h)
		{
			Writer& z = b.z;
			std::uint8_t s[0xDC];
			std::memcpy(s, h, sizeof(s));
			Follows(s, 0);
			for (std::size_t at = 8; at <= 0x24; at += 4)
				Follows(s, at);
			for (int l = 0; l < 4; ++l)
				std::memset(s + 0x28 + l * 0x1C + 0x19, 0, 3);
			Follows(s, 0x98);
			Follows(s, 0xA4);
			Follows(s, 0xD4);
			SetPtr(s, 0xD8, 0);
			Open(z, s, sizeof(s));
			z.String(b.writingAs.empty() ? Name(T_XMODEL, h) : b.writingAs.c_str());
			const int bones = h[4], roots = h[5], moving = bones > roots ? bones - roots : 0;
			if (const std::uint8_t* names = Ptr(h, 8))
			{
				z.Align(2);
				for (int i = 0; i < bones; ++i)
				{
					const std::uint16_t idx = b.Str(U16(names, static_cast<std::size_t>(i) * 2));
					z.Bytes(&idx, 2);
				}
			}
			static const struct { std::uint8_t at, align, per, all; } arrays[] = {
				{ 0x0C, 1, 1, 0 }, { 0x10, 2, 8, 0 }, { 0x14, 4, 16, 0 }, { 0x18, 1, 1, 1 }, { 0x1C, 4, 0x20, 1 },
			};
			for (const auto& a : arrays)
				if (Ptr(h, a.at))
				{
					z.Align(a.align);
					z.Bytes(Ptr(h, a.at), static_cast<std::size_t>(a.all ? bones : moving) * a.per);
				}
			if (const std::uint8_t* surfs = Ptr(h, 0x20))
				WriteSurfaces(b, surfs, h[6]);
			if (const std::uint8_t* mats = Ptr(h, 0x24))
			{
				z.Align(4);
				for (int i = 0; i < h[6]; ++i)
					z.PtrField(Ptr(mats, static_cast<std::size_t>(i) * 4) != nullptr);
				for (int i = 0; i < h[6]; ++i)
					if (const std::uint8_t* m = Ptr(mats, static_cast<std::size_t>(i) * 4))
						Stub(b, T_MATERIAL, m);
			}
			if (const std::uint8_t* coll = Ptr(h, 0x98))
			{
				const int n = S32(h, 0x9C);
				z.Align(4);
				for (int i = 0; i < n; ++i)
				{
					std::uint8_t c[0x2C];
					std::memcpy(c, coll + static_cast<std::size_t>(i) * 0x2C, sizeof(c));
					Follows(c, 0);
					z.Bytes(c, sizeof(c));
				}
				for (int i = 0; i < n; ++i)
				{
					const std::uint8_t* c = coll + static_cast<std::size_t>(i) * 0x2C;
					if (Ptr(c, 0))
					{
						z.Align(4);
						z.Bytes(Ptr(c, 0), static_cast<std::size_t>(S32(c, 4)) * 0x30);
					}
				}
			}
			if (const std::uint8_t* info = Ptr(h, 0xA4))
			{
				z.Align(4);
				z.Bytes(info, static_cast<std::size_t>(bones) * 0x28);
			}
			if (Ptr(h, 0xD4))
				Stub(b, T_PHYSPRESET, Ptr(h, 0xD4));
			Close(z);
		}

		void Write(Job& b, int type, const std::uint8_t* h)
		{
			switch (type)
			{
			case T_IMAGE: WriteImage(b, h); break;
			case T_TECHSET: WriteTechset(b, h); break;
			case T_MATERIAL: WriteMaterial(b, h); break;
			case T_PHYSPRESET: WritePhysPreset(b, h); break;
			case T_XMODEL: WriteXModel(b, h); break;
			default: b.Fail("an asset type the writer does not know");
			}
		}

		// ---- the file: header, then the stream in stored deflate blocks inside a zlib wrapper (the game's inflate reads it)
		std::uint32_t Adler(std::uint32_t a, const std::uint8_t* p, std::size_t n)
		{
			std::uint32_t s1 = a & 0xFFFF, s2 = a >> 16;
			while (n)
			{
				std::size_t k = n < 5552 ? n : 5552;
				n -= k;
				while (k--)
				{
					s1 += *p++;
					s2 += s1;
				}
				s1 %= 65521;
				s2 %= 65521;
			}
			return (s2 << 16) | s1;
		}

		long long Save(const Writer& z, const std::string& path)
		{
			if (z.bad || !z.stack.empty())
				return 0;
			std::uint32_t head[11] = { static_cast<std::uint32_t>(z.buf.size()), 0 };
			for (int b = 0; b < BLOCKS; ++b)
				head[2 + b] = z.top[b] ? static_cast<std::uint32_t>(z.top[b] + z.top[b] / 16 + 4096) : 0;
			std::vector<std::uint8_t> data(sizeof(head) + z.buf.size());
			std::memcpy(data.data(), head, sizeof(head));
			if (!z.buf.empty())
				std::memcpy(data.data() + sizeof(head), z.buf.data(), z.buf.size());
			std::vector<std::uint8_t> out;
			out.reserve(data.size() + data.size() / 65535 * 5 + 32);
			const char magic[] = "IWffu100";
			out.insert(out.end(), magic, magic + 8);
			const std::uint32_t version = 5;
			out.insert(out.end(), reinterpret_cast<const std::uint8_t*>(&version), reinterpret_cast<const std::uint8_t*>(&version) + 4);
			out.push_back(0x78);
			out.push_back(0x01);
			std::size_t done = 0;
			do
			{
				const std::size_t n = (std::min)(data.size() - done, static_cast<std::size_t>(65535));
				out.push_back(done + n == data.size() ? 1 : 0);
				out.push_back(static_cast<std::uint8_t>(n));
				out.push_back(static_cast<std::uint8_t>(n >> 8));
				out.push_back(static_cast<std::uint8_t>(~n));
				out.push_back(static_cast<std::uint8_t>(~n >> 8));
				out.insert(out.end(), data.begin() + static_cast<std::ptrdiff_t>(done), data.begin() + static_cast<std::ptrdiff_t>(done + n));
				done += n;
			} while (done < data.size());
			const std::uint32_t adler = Adler(1, data.data(), data.size());
			out.push_back(static_cast<std::uint8_t>(adler >> 24));
			out.push_back(static_cast<std::uint8_t>(adler >> 16));
			out.push_back(static_cast<std::uint8_t>(adler >> 8));
			out.push_back(static_cast<std::uint8_t>(adler));
			const std::string tmp = path + ".tmp";
			HANDLE f = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (f == INVALID_HANDLE_VALUE)
				return 0;
			DWORD wrote = 0;
			const BOOL ok = WriteFile(f, out.data(), static_cast<DWORD>(out.size()), &wrote, nullptr) && wrote == out.size();
			CloseHandle(f);
			if (!ok || !MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
			{
				DeleteFileA(tmp.c_str());
				return 0;
			}
			return static_cast<long long>(out.size());
		}

		std::string GameFolder()
		{
			char dir[MAX_PATH];
			const DWORD got = GetModuleFileNameA(nullptr, dir, sizeof(dir));
			char* slash = got && got < sizeof(dir) ? std::strrchr(dir, '\\') : nullptr;
			if (!slash)
				return "";
			*slash = 0;
			return dir;
		}
	}

	void CoopLooksZone::Capture(bool on)
	{
		InterlockedExchange(&capturing, on ? 1 : 0);
	}

	void CoopLooksZone::CaptureReset()
	{
		std::lock_guard<std::mutex> lock(keptLock);
		kept.clear();
	}

	bool CoopLooksZone::OnLoadTexture(void* image, const void* loadDef, bool skip)
	{
		if (!capturing || !image || !loadDef)
			return false;
		auto* img = static_cast<std::uint8_t*>(image);
		const char* name = reinterpret_cast<const char*>(Ptr(img, IMAGE_NAME));
		if (name && *name)
		{
			Kept k;
			std::memcpy(k.image, img, sizeof(k.image));
			std::memcpy(k.def, loadDef, sizeof(k.def));
			std::lock_guard<std::mutex> lock(keptLock);
			kept[Lower(name)] = k;
		}
		if (!skip)
			return false;
		// a source zone's image: nothing is drawn from it, it gets no texture (the state Load_Texture gives with no renderer)
		SetPtr(img, 4, 0);
		std::memset(img + 0x10, 0, 8);
		return true;
	}

	std::string CoopLooksZone::ZoneName(const std::string& model, const std::string& prefix)
	{
		std::string safe = prefix;
		for (const char c : model)
			safe += (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ? c : '_';
		return safe;
	}

	std::string CoopLooksZone::CachePath(const std::string& model, const std::string& prefix)
	{
		return ZonePath(ZoneName(model, prefix));
	}

	std::string CoopLooksZone::ZonePath(const std::string& zone)
	{
		const std::string dir = GameFolder();
		if (dir.empty())
			return "";
		CreateDirectoryA((dir + "\\cod4coop").c_str(), nullptr);
		CreateDirectoryA((dir + "\\cod4coop\\looks").c_str(), nullptr);
		CreateDirectoryA((dir + "\\cod4coop\\looks\\cache").c_str(), nullptr);
		return dir + "\\" + FOLDER + zone + ".ff";
	}

	long long CoopLooksZone::Build(const void* model, std::string& msg, const std::string& prefix)
	{
		const auto* h = static_cast<const std::uint8_t*>(model);
		const char* name = h ? Name(T_XMODEL, h) : nullptr;
		if (!name || !*name || *name == ',')
		{
			msg = "no model";
			return 0;
		}
		std::vector<std::string> left;
		return BuildMany({ model }, ZoneName(name, prefix), msg, left);
	}

	namespace
	{
		long long WriteZone(Job& job, const std::string& zone, std::string& msg)
		{
			Job* b = &job;
			Writer& z = b->z;
			const bool strings = b->strs.size() > 1;
			const std::uint32_t list[4] = { strings ? static_cast<std::uint32_t>(b->strs.size()) : 0, strings ? FOLLOWS : 0,
				static_cast<std::uint32_t>(b->deps.size()), FOLLOWS };
			z.Raw(list, sizeof(list));
			z.Push(B_VIRTUAL);
			if (strings)
			{
				z.Align(4);
				for (std::size_t i = 0; i < b->strs.size(); ++i)
					z.PtrField(i != 0);
				for (std::size_t i = 1; i < b->strs.size(); ++i)
					z.String(b->strs[i].c_str());
			}
			z.Pop();
			z.Push(B_VIRTUAL);
			z.Align(4);
			for (const auto& d : b->deps)
			{
				const std::uint32_t a[2] = { static_cast<std::uint32_t>(d.first), FOLLOWS };
				z.Bytes(a, sizeof(a));
			}
			for (std::size_t i = 0; i < b->deps.size() && b->error.empty(); ++i)
			{
				b->writingAs = i < b->as.size() ? b->as[i] : std::string();
				Write(*b, b->deps[i].first, b->deps[i].second);
			}
			z.Pop();
			if (!b->error.empty())
			{
				msg = b->error;
				return 0;
			}
			const std::string path = CoopLooksZone::ZonePath(zone);
			const long long size = path.empty() ? 0 : Save(z, path);
			if (!size)
			{
				msg = "the file could not be written";
				return 0;
			}
			int count[7] = {};
			for (const auto& d : b->deps)
				count[d.first]++;
			msg = Utils::String::VA("%u assets (%d images, %d technique sets (%d of them other forms), %d materials, %d physics presets, %d models), %d references, %u bone names, "
				"stream %u bytes, blocks temp %llu virtual %llu vertex %llu index %llu", static_cast<unsigned>(b->deps.size()), count[T_IMAGE], count[T_TECHSET], b->forms,
				count[T_MATERIAL], count[T_PHYSPRESET], count[T_XMODEL], b->stubs, static_cast<unsigned>(b->strs.size() - 1), static_cast<unsigned>(z.buf.size()),
				z.top[B_TEMP], z.top[B_VIRTUAL], z.top[B_VERTEX], z.top[B_INDEX]);
			return size;
		}
	}

	long long CoopLooksZone::BuildMany(const std::vector<const void*>& models, const std::string& zone, std::string& msg, std::vector<std::string>& left,
		const Named* techsets)
	{
		auto b = std::make_unique<Job>();
		b->techsets = techsets;
		int in = 0;
		for (const void* model : models)
		{
			const auto* h = static_cast<const std::uint8_t*>(model);
			const char* name = h ? Name(T_XMODEL, h) : nullptr;
			if (!name || !*name || *name == ',')
				continue;
			// (a model the writer cannot take stays out; the others are written)
			auto trial = std::make_unique<Job>();
			DepsXModel(*trial, h);
			if (!trial->error.empty())
			{
				left.push_back(std::string(name) + ": " + trial->error);
				continue;
			}
			DepsXModel(*b, h);
			++in;
		}
		if (!in)
		{
			msg = left.empty() ? "no model to write" : left.front();
			return 0;
		}
		return WriteZone(*b, zone, msg);
	}

	long long CoopLooksZone::BuildCopies(const void* model, const std::vector<std::string>& names, const std::string& zone, std::string& msg)
	{
		const auto* h = static_cast<const std::uint8_t*>(model);
		const char* name = h ? Name(T_XMODEL, h) : nullptr;
		if (!name || !*name || *name == ',' || names.empty())
		{
			msg = "no model";
			return 0;
		}
		auto b = std::make_unique<Job>();
		DepsXModel(*b, h);
		if (!b->error.empty())
		{
			msg = b->error;
			return 0;
		}
		// the model itself once per name, nothing else: its materials and physics preset are written as references (WriteXModel's
		// stubs), which the load finds registered by name (the model is a registered one: the zones that have them are in)
		b->deps.clear();
		b->as.clear();
		for (const auto& n : names)
		{
			b->deps.emplace_back(T_XMODEL, h);
			b->as.push_back(n);
		}
		return WriteZone(*b, zone, msg);
	}

	bool CoopLooksZone::Same(const std::string& a, const std::string& b, std::string& msg)
	{
		std::string da, db;
		if (!Utils::IO::FileExists(a) || !Utils::IO::FileExists(b))
		{
			msg = "a file is missing";
			return false;
		}
		da = Utils::IO::ReadFile(a);
		db = Utils::IO::ReadFile(b);
		if (da == db)
		{
			msg = Utils::String::VA("the same (%u bytes)", static_cast<unsigned>(da.size()));
			return true;
		}
		std::size_t at = 0;
		while (at < da.size() && at < db.size() && da[at] == db[at])
			++at;
		msg = Utils::String::VA("different from byte %u (sizes %u and %u)", static_cast<unsigned>(at), static_cast<unsigned>(da.size()), static_cast<unsigned>(db.size()));
		return false;
	}
}
