#include "STDInc.hpp"
#include "CoopUpdateCore.hpp"

#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

// The updater's core (CoopUpdateCore.hpp): no game, no network. From MW2 Enhanced's src/updcore.c: the inflate is the canonical
// Huffman decoder of RFC 1951 (the shape of Mark Adler's puff.c); the zip reader takes the archives tools/release/make_release.py
// makes (Python's zipfile, deflate or stored, no ZIP64).

#pragma warning(push)
#pragma warning(disable: 4244 4456 4457 4267 4701)

namespace
{
// ---------------------------------------------------------------------------------------------- CRC-32, inflate

static uint32_t upd_crc32(uint32_t crc, const void *data, size_t len)
{
	static uint32_t table[256];
	static volatile LONG ready;
	if (!ready) {
		for (uint32_t n = 0; n < 256; n++) {
			uint32_t c = n;
			for (int k = 0; k < 8; k++)
				c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
			table[n] = c;
		}
		InterlockedExchange(&ready, 1);
	}
	const uint8_t *p = static_cast<const uint8_t *>(data);
	crc = ~crc;
	while (len--)
		crc = table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
	return ~crc;
}

#define MAXBITS 15
#define MAXLCODES 286
#define MAXDCODES 30
#define FIXLCODES 288

typedef struct {
	const uint8_t *in;
	size_t inlen, incnt;
	uint32_t bitbuf;
	int bitcnt, err;
	uint8_t *out;
	size_t outlen, outcnt;
} inf_t;

typedef struct {
	short count[MAXBITS + 1];
	short symbol[FIXLCODES];
} huff_t;

static int inf_bits(inf_t *s, int need)
{
	uint32_t val = s->bitbuf;
	while (s->bitcnt < need) {
		if (s->incnt >= s->inlen) {
			s->err = 1; // out of input
			return 0;
		}
		val |= (uint32_t)s->in[s->incnt++] << s->bitcnt;
		s->bitcnt += 8;
	}
	s->bitbuf = need >= 32 ? 0 : val >> need;
	s->bitcnt -= need;
	return (int)(val & ((1u << need) - 1));
}

static int inf_stored(inf_t *s)
{
	s->bitbuf = 0;
	s->bitcnt = 0;
	if (s->incnt + 4 > s->inlen)
		return -1;
	unsigned len = s->in[s->incnt] | (unsigned)s->in[s->incnt + 1] << 8;
	if (s->in[s->incnt + 2] != (~len & 0xff) || s->in[s->incnt + 3] != ((~len >> 8) & 0xff))
		return -2;
	s->incnt += 4;
	if (s->incnt + len > s->inlen || s->outcnt + len > s->outlen)
		return -3;
	memcpy(s->out + s->outcnt, s->in + s->incnt, len);
	s->incnt += len;
	s->outcnt += len;
	return 0;
}

static int inf_decode(inf_t *s, const huff_t *h)
{
	int code = 0, first = 0, index = 0;
	for (int len = 1; len <= MAXBITS; len++) {
		code |= inf_bits(s, 1);
		if (s->err)
			return -10;
		int count = h->count[len];
		if (code - count < first)
			return h->symbol[index + (code - first)];
		index += count;
		first += count;
		first <<= 1;
		code <<= 1;
	}
	return -10;
}

static int inf_construct(huff_t *h, const short *length, int n)
{
	short offs[MAXBITS + 1];
	for (int len = 0; len <= MAXBITS; len++)
		h->count[len] = 0;
	for (int symbol = 0; symbol < n; symbol++)
		h->count[length[symbol]]++;
	if (h->count[0] == n)
		return 0;
	int left = 1;
	for (int len = 1; len <= MAXBITS; len++) {
		left <<= 1;
		left -= h->count[len];
		if (left < 0)
			return left;
	}
	offs[1] = 0;
	for (int len = 1; len < MAXBITS; len++)
		offs[len + 1] = (short)(offs[len] + h->count[len]);
	for (int symbol = 0; symbol < n; symbol++)
		if (length[symbol] != 0)
			h->symbol[offs[length[symbol]]++] = (short)symbol;
	return left;
}

static int inf_codes(inf_t *s, const huff_t *lencode, const huff_t *distcode)
{
	static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
	static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
	static const short dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
	static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
	int symbol;
	do {
		symbol = inf_decode(s, lencode);
		if (symbol < 0)
			return symbol;
		if (symbol < 256) {
			if (s->outcnt >= s->outlen)
				return -20;
			s->out[s->outcnt++] = (uint8_t)symbol;
		} else if (symbol > 256) {
			symbol -= 257;
			if (symbol >= 29)
				return -10;
			size_t len = (size_t)(lbase[symbol] + inf_bits(s, lext[symbol]));
			int d = inf_decode(s, distcode);
			if (d < 0)
				return d;
			if (d >= 30)
				return -10;
			size_t dist = (size_t)(dbase[d] + inf_bits(s, dext[d]));
			if (s->err)
				return -10;
			if (dist > s->outcnt)
				return -11; // before the start of the output
			if (s->outcnt + len > s->outlen)
				return -20;
			for (size_t i = 0; i < len; i++, s->outcnt++)
				s->out[s->outcnt] = s->out[s->outcnt - dist];
		}
	} while (symbol != 256);
	return 0;
}

static int inf_fixed(inf_t *s)
{
	static huff_t lencode, distcode;
	static volatile LONG built;
	if (!built) {
		short lengths[FIXLCODES];
		int symbol = 0;
		for (; symbol < 144; symbol++)
			lengths[symbol] = 8;
		for (; symbol < 256; symbol++)
			lengths[symbol] = 9;
		for (; symbol < 280; symbol++)
			lengths[symbol] = 7;
		for (; symbol < FIXLCODES; symbol++)
			lengths[symbol] = 8;
		inf_construct(&lencode, lengths, FIXLCODES);
		for (symbol = 0; symbol < MAXDCODES; symbol++)
			lengths[symbol] = 5;
		inf_construct(&distcode, lengths, MAXDCODES);
		InterlockedExchange(&built, 1);
	}
	return inf_codes(s, &lencode, &distcode);
}

static int inf_dynamic(inf_t *s)
{
	static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
	short lengths[MAXLCODES + MAXDCODES];
	huff_t lencode, distcode;
	int nlen = inf_bits(s, 5) + 257, ndist = inf_bits(s, 5) + 1, ncode = inf_bits(s, 4) + 4;
	if (s->err || nlen > MAXLCODES || ndist > MAXDCODES)
		return -3;
	int index = 0;
	for (; index < ncode; index++)
		lengths[order[index]] = (short)inf_bits(s, 3);
	for (; index < 19; index++)
		lengths[order[index]] = 0;
	if (s->err || inf_construct(&lencode, lengths, 19) != 0)
		return -4;
	index = 0;
	while (index < nlen + ndist) {
		int symbol = inf_decode(s, &lencode), len = 0;
		if (symbol < 0)
			return symbol;
		if (symbol < 16) {
			lengths[index++] = (short)symbol;
			continue;
		}
		if (symbol == 16) {
			if (index == 0)
				return -5;
			len = lengths[index - 1];
			symbol = 3 + inf_bits(s, 2);
		} else if (symbol == 17)
			symbol = 3 + inf_bits(s, 3);
		else
			symbol = 11 + inf_bits(s, 7);
		if (s->err || index + symbol > nlen + ndist)
			return -6;
		while (symbol--)
			lengths[index++] = (short)len;
	}
	if (lengths[256] == 0)
		return -9;
	int err = inf_construct(&lencode, lengths, nlen);
	if (err && (err < 0 || nlen != lencode.count[0] + lencode.count[1]))
		return -7;
	err = inf_construct(&distcode, lengths + nlen, ndist);
	if (err && (err < 0 || ndist != distcode.count[0] + distcode.count[1]))
		return -8;
	return inf_codes(s, &lencode, &distcode);
}

static long upd_inflate(const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen)
{
	inf_t s = {in, inlen, 0, 0, 0, 0, out, outlen, 0};
	int last, err;
	do {
		last = inf_bits(&s, 1);
		int type = inf_bits(&s, 2);
		if (s.err)
			return -1;
		err = type == 0 ? inf_stored(&s) : type == 1 ? inf_fixed(&s) : type == 2 ? inf_dynamic(&s) : -1;
		if (err || s.err)
			return -1;
	} while (!last);
	return (long)s.outcnt;
}

// ---------------------------------------------------------------------------------------------- zip

static uint16_t rd16(const uint8_t *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

}

#pragma warning(pop)

namespace Components::CoopUpdateCore
{
	bool ParseVersion(const std::string& text, Version& out)
	{
		out = {};
		const char* s = text.c_str();
		if (*s == 'v' || *s == 'V')
			s++;
		for (int i = 0; i < 3; i++)
		{
			if (*s < '0' || *s > '9')
				return false;
			long n = 0;
			while (*s >= '0' && *s <= '9' && n < 100000)
				n = n * 10 + (*s++ - '0');
			out.n[i] = static_cast<int>(n);
			if (i < 2 && *s++ != '.')
				return false;
		}
		if (*s && *s != '-')
			return false;
		std::string rest = *s ? s + 1 : "";
		// git describe's tail after the tag: -<commits>-g<hash>[-dirty]
		if (rest == "dirty" || rest.ends_with("-dirty"))
		{
			out.dev = true;
			rest.resize(rest.size() > 6 ? rest.size() - 6 : 0);
		}
		const size_t g = rest.rfind("-g");
		if (g != std::string::npos && g + 2 < rest.size() &&
			rest.find_first_not_of("0123456789abcdef", g + 2) == std::string::npos)
		{
			size_t d = g;
			while (d > 0 && rest[d - 1] >= '0' && rest[d - 1] <= '9')
				d--;
			if (d < g && (d == 0 || rest[d - 1] == '-'))
			{
				out.dev = true;
				rest.resize(d > 0 ? d - 1 : 0);
			}
		}
		out.pre = rest;
		return true;
	}

	bool Newer(const Version& a, const Version& b)
	{
		for (int i = 0; i < 3; i++)
		{
			if (a.n[i] != b.n[i])
				return a.n[i] > b.n[i];
		}
		if (a.pre == b.pre)
			return false;
		if (a.pre.empty() || b.pre.empty())
			return a.pre.empty(); // 1.0.0 is newer than 1.0.0-beta
		return a.pre > b.pre;
	}

	bool ZipList(const std::string& zip, std::vector<ZipEntry>& out, size_t max)
	{
		out.clear();
		const size_t len = zip.size();
		const auto* z = reinterpret_cast<const uint8_t*>(zip.data());
		if (len < 22)
			return false;
		size_t eocd = std::string::npos;
		const size_t lowest = len > 22 + 65535 ? len - 22 - 65535 : 0;
		for (size_t at = len - 22 + 1; at-- > lowest;)
		{
			if (rd32(z + at) == 0x06054b50)
			{
				eocd = at;
				break;
			}
		}
		if (eocd == std::string::npos)
			return false;
		const unsigned entries = rd16(z + eocd + 10);
		const uint32_t cdSize = rd32(z + eocd + 12), cdOff = rd32(z + eocd + 16);
		if (entries == 0xffff || cdOff == 0xffffffffu || cdOff > eocd || cdSize > eocd - cdOff)
			return false; // ZIP64 or damaged
		size_t at = cdOff;
		for (unsigned i = 0; i < entries; i++)
		{
			if (at + 46 > eocd || rd32(z + at) != 0x02014b50)
				return false;
			const uint8_t* h = z + at;
			const size_t nameLen = rd16(h + 28), extraLen = rd16(h + 30), commentLen = rd16(h + 32);
			if (at + 46 + nameLen + extraLen + commentLen > eocd || !nameLen || nameLen >= 260)
				return false;
			if (rd16(h + 8) & 1)
				return false; // encrypted
			ZipEntry e;
			e.path.assign(reinterpret_cast<const char*>(h + 46), nameLen);
			e.method = rd16(h + 10);
			e.crc = rd32(h + 16);
			e.packed = rd32(h + 20);
			e.size = rd32(h + 24);
			e.offset = rd32(h + 42);
			if (e.packed == 0xffffffffu || e.size == 0xffffffffu || e.offset == 0xffffffffu)
				return false;
			at += 46 + nameLen + extraLen + commentLen;
			if (e.path.back() == '/' || e.path.back() == '\\')
				continue; // a directory
			if (out.size() >= max)
				return false;
			out.push_back(std::move(e));
		}
		return true;
	}

	bool ZipExtract(const std::string& zip, const ZipEntry& e, std::string& out)
	{
		out.clear();
		const size_t len = zip.size(), at = e.offset;
		const auto* z = reinterpret_cast<const uint8_t*>(zip.data());
		if (len < 30 || at > len - 30 || rd32(z + at) != 0x04034b50)
			return false;
		const size_t data = at + 30 + rd16(z + at + 26) + rd16(z + at + 28);
		if (data > len || e.packed > len - data || e.size > 256u * 1024 * 1024)
			return false;
		out.resize(e.size);
		auto* o = reinterpret_cast<uint8_t*>(out.data());
		bool ok = false;
		if (e.method == 0)
		{
			ok = e.packed == e.size;
			if (ok)
				std::memcpy(o, z + data, e.size);
		}
		else if (e.method == 8)
			ok = upd_inflate(z + data, e.packed, o, e.size) == static_cast<long>(e.size);
		return ok && upd_crc32(0, o, e.size) == e.crc;
	}

	bool SafePath(const std::string& zipPath, std::string& out)
	{
		out.clear();
		if (zipPath.empty() || zipPath.size() > 200 || zipPath[0] == '/' || zipPath[0] == '\\')
			return false;
		for (const char ch : zipPath)
		{
			const auto c = static_cast<unsigned char>(ch);
			if (c < 0x20 || c >= 0x7f || std::strchr("<>\"|?*:", c))
				return false;
			out += c == '/' ? '\\' : ch;
		}
		// every part: not empty, no trailing dot or space (Windows drops them; this takes "." and ".." too)
		for (size_t from = 0;;)
		{
			const size_t end = out.find('\\', from);
			const std::string part = out.substr(from, end == std::string::npos ? end : end - from);
			if (part.empty() || part.back() == '.' || part.back() == ' ')
				return false;
			if (end == std::string::npos)
				break;
			from = end + 1;
		}
		if (out.find('\\') == std::string::npos)
		{
			// the mod-only archive's text files get the names the full archive gives them (a README.txt of something else may be here)
			if (!_stricmp(out.c_str(), "README.txt"))
				out = "README_cod4_enhanced.txt";
			else if (!_stricmp(out.c_str(), "LICENSE"))
				out = "LICENSE_cod4_enhanced.txt";
			return !_stricmp(out.c_str(), "game.dll") || !_stricmp(out.c_str(), "README_cod4_enhanced.txt") ||
				!_stricmp(out.c_str(), "LICENSE_cod4_enhanced.txt");
		}
		return !_strnicmp(out.c_str(), "cod4coop\\", 9) && _strnicmp(out.c_str(), "cod4coop\\update\\", 16) &&
			_strnicmp(out.c_str(), "cod4coop\\reports\\", 17);
	}

	std::string Sha256(const std::string& data)
	{
		BCRYPT_ALG_HANDLE alg = nullptr;
		BCRYPT_HASH_HANDLE hash = nullptr;
		UCHAR digest[32] = {};
		bool ok = false;
		if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
			BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0)
		{
			ok = BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), static_cast<ULONG>(data.size()), 0) == 0 &&
				BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0;
		}
		if (hash)
			BCryptDestroyHash(hash);
		if (alg)
			BCryptCloseAlgorithmProvider(alg, 0);
		std::string hex;
		char b[3];
		for (int i = 0; ok && i < 32; i++)
		{
			snprintf(b, sizeof(b), "%02x", digest[i]);
			hex += b;
		}
		return hex;
	}
}
