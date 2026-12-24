// Tests of the updater's core (src/Components/Modules/Coop/CoopUpdateCore.cpp) outside the game. Built and run by
// tools/qa/updcore_test.py; from MW2 Enhanced's tools/updcore_test.c.
//   updcore_test selftest              versions, the paths an archive may write, SHA-256, damaged archives' ends
//   updcore_test zip <file>            every file of an archive unpacked: "<sha256> <size> <path>" a line
//   updcore_test fuzz <file> <seed> <n> n damaged copies of an archive: none may crash, no damaged file may come out as a good one
#include "STDInc.hpp"
#include "../../../src/Components/Modules/Coop/CoopUpdateCore.hpp"

using namespace Components::CoopUpdateCore;

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static bool Load(const char* path, std::string& out)
{
	FILE* f = fopen(path, "rb");
	if (!f)
		return false;
	char b[65536];
	for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;)
		out.append(b, n);
	fclose(f);
	return true;
}

static bool NewerThan(const char* a, const char* b)
{
	Version x, y;
	CHECK(ParseVersion(a, x));
	CHECK(ParseVersion(b, y));
	return Newer(x, y);
}

static bool Refused(const std::string& path)
{
	std::string out;
	return !SafePath(path, out);
}

static bool Written(const char* path, const char* as)
{
	std::string out;
	return SafePath(path, out) && out == as;
}

static void SelfTest()
{
	Version v;
	CHECK(ParseVersion("v0.1.5-beta", v) && v.n[0] == 0 && v.n[1] == 1 && v.n[2] == 5 && v.pre == "beta" && !v.dev);
	CHECK(ParseVersion("0.1.5-beta", v) && v.pre == "beta");
	CHECK(ParseVersion("v1.0.0", v) && v.n[0] == 1 && v.pre.empty() && !v.dev);
	CHECK(ParseVersion("v0.1.0-beta-3-gabc1234-dirty", v) && v.pre == "beta" && v.dev);
	CHECK(!ParseVersion("nightly-20261223-f683535", v));
	CHECK(!ParseVersion("dev", v));
	CHECK(!ParseVersion("v1.5", v));
	CHECK(!ParseVersion("", v));
	CHECK(NewerThan("v0.1.5-beta", "0.1.4-beta"));
	CHECK(NewerThan("v0.1.10-beta", "0.1.9-beta"));
	CHECK(NewerThan("v0.2.0-beta", "0.1.10-beta"));
	CHECK(NewerThan("v0.1.5", "0.1.5-beta"));
	CHECK(!NewerThan("v0.1.5-beta", "0.1.5"));
	CHECK(!NewerThan("v0.1.5-beta", "0.1.5-beta"));
	CHECK(!NewerThan("v0.1.4-beta", "0.1.5-beta"));

	CHECK(Written("game.dll", "game.dll"));
	CHECK(Written("cod4coop/scripts/maps/_coop.gsc", "cod4coop\\scripts\\maps\\_coop.gsc"));
	CHECK(Written("cod4coop/release.txt", "cod4coop\\release.txt"));
	CHECK(Written("README.txt", "README_cod4_enhanced.txt"));
	CHECK(Written("LICENSE", "LICENSE_cod4_enhanced.txt"));
	static const char* const refused[] = { "", "iw3sp.exe", "iw3sp_mod.exe", "iw3sp_data/iw3sp_mod.iwd", "main/iw_00.iwd", "../game.dll",
		"cod4coop/../game.exe", "cod4coop/../../x.dll", "cod4coop/./x", "/game.dll", "\\game.dll", "C:/Windows/x.dll", "cod4coop//x",
		"cod4coop/", "cod4coop/x.", "cod4coop/x ", "cod4coop/x:stream", "cod4coop/a\x01" "b", "cod4coop/update/staging/game.dll",
		"COD4COOP/Update/x", "cod4coop/reports/x.zip", "cod4coop/*.gsc", "players/profiles/x.svg" };
	for (const char* p : refused)
	{
		CHECK(Refused(p));
		if (!Refused(p))
			printf("     not refused: \"%s\"\n", p);
	}
	CHECK(Refused("cod4coop/" + std::string(300, 'a')));

	CHECK(Sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	CHECK(Sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

	std::vector<ZipEntry> e;
	CHECK(!ZipList("", e, 100));
	CHECK(!ZipList("PK", e, 100));
	CHECK(!ZipList(std::string(100000, '\0'), e, 100));
	CHECK(!ZipList(std::string(100000, 'P'), e, 100));
}

static int Zip(const char* path)
{
	std::string zip;
	std::vector<ZipEntry> list;
	if (!Load(path, zip) || !ZipList(zip, list, 4096))
	{
		printf("not a zip\n");
		return 1;
	}
	int bad = 0;
	for (const auto& e : list)
	{
		std::string data;
		if (!ZipExtract(zip, e, data))
		{
			printf("FAIL %s\n", e.path.c_str());
			bad++;
			continue;
		}
		printf("%s %u %s\n", Sha256(data).c_str(), static_cast<unsigned>(data.size()), e.path.c_str());
	}
	return bad != 0;
}

static int Fuzz(const char* path, unsigned seed, int count)
{
	std::string whole;
	std::vector<ZipEntry> good;
	if (!Load(path, whole) || !ZipList(whole, good, 4096))
		return 1;
	std::vector<std::string> sums;
	for (const auto& g : good)
	{
		std::string data;
		sums.push_back(ZipExtract(whole, g, data) ? data : "");
	}
	srand(seed);
	int refused = 0, listed = 0, ok = 0, bad = 0, wrong = 0;
	for (int k = 0; k < count; k++)
	{
		std::string b = whole;
		for (int c = 1 + rand() % 8; c > 0; c--)
			b[((static_cast<size_t>(rand()) << 15) ^ static_cast<size_t>(rand())) % b.size()] = static_cast<char>(rand());
		if (rand() % 4 == 0)
			b.resize(b.size() - static_cast<size_t>(rand()) % (b.size() / 2 + 1)); // a download cut short
		std::vector<ZipEntry> e;
		if (!ZipList(b, e, 4096))
		{
			refused++;
			continue;
		}
		listed++;
		for (const auto& x : e)
		{
			std::string data;
			if (!ZipExtract(b, x, data))
			{
				bad++;
				continue;
			}
			ok++;
			for (size_t g = 0; g < good.size(); g++)
				if (good[g].path == x.path && good[g].size == x.size && sums[g] != data)
					wrong++;
		}
	}
	printf("fuzz %d: archive refused %d, listed %d, files unpacked %d, files refused %d, wrong bytes %d\n", count, refused, listed, ok, bad, wrong);
	return wrong != 0;
}

int main(int argc, char** argv)
{
	if (argc >= 2 && !strcmp(argv[1], "selftest"))
	{
		SelfTest();
		printf("selftest: %d failure(s)\n", failures);
		return failures != 0;
	}
	if (argc >= 3 && !strcmp(argv[1], "zip"))
		return Zip(argv[2]);
	if (argc >= 5 && !strcmp(argv[1], "fuzz"))
		return Fuzz(argv[2], static_cast<unsigned>(atoi(argv[3])), atoi(argv[4]));
	printf("usage: updcore_test selftest | zip <file> | fuzz <file> <seed> <n>\n");
	return 2;
}
