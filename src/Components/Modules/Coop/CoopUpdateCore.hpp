#pragma once

// The parts of the in-game updater (CoopUpdate.cpp) that touch neither the game nor the network: versions, the zip archive, the
// paths an archive may write, SHA-256.
namespace Components::CoopUpdateCore
{
	struct Version
	{
		int n[3] = {};
		std::string pre;  // "beta" of 0.1.0-beta; "" for 0.1.0
		bool dev = false; // git describe's tail (-3-gabc1234, -dirty): a build between releases
	};
	// "v0.1.0-beta", "0.1.0", "v0.1.0-beta-3-gabc1234-dirty"; false when it has not the three numbers ("nightly-...")
	bool ParseVersion(const std::string& text, Version& out);
	bool Newer(const Version& a, const Version& b); // a than b; 0.1.0 is newer than 0.1.0-beta

	struct ZipEntry
	{
		std::string path;
		std::uint32_t crc = 0, packed = 0, size = 0, offset = 0;
		std::uint16_t method = 0;
	};
	// the archive's files (directories are left out); false when it is not a zip this reader takes (no ZIP64, no encryption)
	bool ZipList(const std::string& zip, std::vector<ZipEntry>& out, size_t max);
	bool ZipExtract(const std::string& zip, const ZipEntry& e, std::string& out); // its CRC-32 is checked

	// a path inside an archive -> the path in the game folder it may be written to (backslashes); false: refused (absolute, a drive
	// letter, "..", not one of the mod's own places: game.dll, the two text files, cod4coop\\ without update\\ and reports\\)
	bool SafePath(const std::string& zipPath, std::string& out);

	std::string Sha256(const std::string& data); // 64 lower-case hex digits, "" when it failed
}
