#pragma once

namespace Components
{
	// The looks add-on's own zones (MW2 Enhanced's looks_zone.c / looks_assets.c for IW3): character models and what they
	// need, written from a source zone loaded in memory into cod4coop\looks\cache\ on the player's PC (looks_<source zone>.ff:
	// that zone's models of the catalog), loaded with a level like any zone. Nothing of the game is shipped: the files are made from the player's own zones.
	struct CoopLooksZone
	{
		static constexpr const char* PREFIX = "looks_";
		// the writer's version: a bundle written by another one is written again (the list beside it names it). 2: a technique
		// set's other forms go with it
		static constexpr int WRITER = 2;
		typedef std::unordered_map<std::string, void*> Named; // assets by name (lower case)
		static constexpr const char* FOLDER = "cod4coop\\looks\\cache\\"; // (from the game's folder)

		// the images' structs and load definitions as their zone had them, kept while a source zone loads (Load_Texture)
		static void Capture(bool on);
		static void CaptureReset();
		// from the hook on the call of Load_Texture: keep the image's state; true: the texture is not made (a source zone)
		static bool OnLoadTexture(void* image, const void* loadDef, bool skip);
		// writes the model `model` (the header the source zone gave back, its zone still loaded) and what it needs into
		// <folder>looks_<name>.ff; the file's size, or 0 with the reason in msg
		static long long Build(const void* model, std::string& msg, const std::string& prefix = PREFIX);
		// several models (each a header the source zone gave back) into one zone, <folder><zone>.ff (a source zone's models of the
		// catalog: the bundle); a model the writer cannot take stays out ("<model>: <why>" in left); the size, or 0 (msg)
		// techsets: the source zone's technique sets, to take the other forms of those written (sm / hsm, features off) along
		static long long BuildMany(const std::vector<const void*>& models, const std::string& zone, std::string& msg, std::vector<std::string>& left,
			const Named* techsets = nullptr);
		// the model (a header the game registered, its zone loaded) written once under each of the names into <folder><zone>.ff:
		// the looks add-on's slots, copies the fitting room dresses (CoopLooks.cpp); the size, or 0 (msg)
		static long long BuildCopies(const void* model, const std::vector<std::string>& names, const std::string& zone, std::string& msg);
		static std::string ZonePath(const std::string& zone); // <game folder>\cod4coop\looks\cache\<zone>.ff
		// <game folder>\cod4coop\looks\cache\looks_<name>.ff; "" when it cannot be made
		static std::string CachePath(const std::string& model, const std::string& prefix = PREFIX);
		static std::string ZoneName(const std::string& model, const std::string& prefix = PREFIX); // "looks_<name>" (the characters a file name cannot hold as _)
		// whether two of the cache's files have the same zone data (the round trip check of the writer)
		static bool Same(const std::string& a, const std::string& b, std::string& msg);
	};
}
