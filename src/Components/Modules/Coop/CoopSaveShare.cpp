#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopScripts.hpp"
#include "CoopSaveShare.hpp"
#include "CoopUpdateCore.hpp"


// The host's checkpoint to a partner who does not have it, over the lobby's socket: a campaign begun with one friend goes on with
// another (both PCs load their own copy of a checkpoint, and the copy of a host serves a partner too: the simulation's state is
// the same on both, run resume2 of 11 December with the host's file on the partner's PC).
//
// The partner asks for everything, the host only answers; nothing is sent or stored before the partner's player agreed (the popup
// coop_getsave: the game loads a save as raw memory, so it should come from somebody the player knows).
//   partner "coopSaveAsk <token>"                     the checkpoint the host's lobby is on ("<playthrough>:<tag>")
//   host    "coopSaveInfo <token> <id> <size> <packed size> <packing> <map> <save> <skill> <scripts>", or "coopSaveNo <token>"
//           (id = the file's SHA-256; scripts: the mod's script files it was taken with, the same here or the game refuses it)
//   partner "coopSaveReq <id16> <pieces held> <piece> <piece> ..."    (id16: the id's first 16 digits)
//   host    "coopSaveData <id16> <piece>\n" and the piece's bytes
// The file (3 to 4 MB) goes packed with Windows' own MSZIP (about 1 MB). How many pieces may be under way follows the link:
// more while the answers come fast, fewer after a loss or when they queue up.
// The checkpoint lands in save\coop\<playthrough>, as if the two had played it; the partner's own checkpoint of that
// playthrough, if there is another one, is kept aside (progress.old.txt, <save>.svg.old).

namespace Components
{
	namespace
	{
		constexpr size_t PIECE = 1000;                    // bytes of the packed save in one packet
		constexpr size_t MAX_SAVE = 32u * 1024 * 1024;
		constexpr size_t PIECES_PER_REQUEST = 40;
		constexpr double MAX_UNDER_WAY = 64;
		constexpr ULONGLONG OFFER_AFTER_MS = 3000; // the host's lobby may still move to a playthrough this PC has
		constexpr ULONGLONG GIVE_UP_MS = 10000;

		// ---- packing: Windows' compression API (cabinet.dll, Windows 8 and later; else the save goes as it is)

		constexpr DWORD ALGORITHM_MSZIP = 2;

		template <typename T>
		T CabinetProc(const char* name)
		{
			static const HMODULE dll = LoadLibraryExW(L"cabinet.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
			return dll ? reinterpret_cast<T>(GetProcAddress(dll, name)) : nullptr;
		}

		bool Pack(const std::string& in, std::string& out)
		{
			const auto create = CabinetProc<BOOL(WINAPI*)(DWORD, void*, void**)>("CreateCompressor");
			const auto run = CabinetProc<BOOL(WINAPI*)(void*, const void*, SIZE_T, void*, SIZE_T, SIZE_T*)>("Compress");
			const auto close = CabinetProc<BOOL(WINAPI*)(void*)>("CloseCompressor");
			void* h = nullptr;
			if (!create || !run || !close || !create(ALGORITHM_MSZIP, nullptr, &h))
				return false;
			out.resize(in.size() + 64 * 1024);
			SIZE_T got = 0;
			const bool ok = run(h, in.data(), in.size(), out.data(), out.size(), &got) && got < in.size();
			close(h);
			out.resize(ok ? got : 0);
			return ok;
		}

		bool Unpack(const std::string& in, size_t size, std::string& out)
		{
			const auto create = CabinetProc<BOOL(WINAPI*)(DWORD, void*, void**)>("CreateDecompressor");
			const auto run = CabinetProc<BOOL(WINAPI*)(void*, const void*, SIZE_T, void*, SIZE_T, SIZE_T*)>("Decompress");
			const auto close = CabinetProc<BOOL(WINAPI*)(void*)>("CloseDecompressor");
			void* h = nullptr;
			if (!create || !run || !close || !create(ALGORITHM_MSZIP, nullptr, &h))
				return false;
			out.resize(size);
			SIZE_T got = 0;
			const bool ok = run(h, in.data(), in.size(), out.data(), out.size(), &got) && got == size;
			close(h);
			return ok;
		}

		// ---- the host's side

		struct Out
		{
			std::string token, id, data, info;
			size_t have = 0; // pieces the partner holds
			ULONGLONG at = 0; // its last request
		} out;

		bool Prepare(const std::string& token, const Coop::Progress& save)
		{
			if (out.token == token && !out.info.empty())
				return true;
			out = {};
			std::string raw;
			std::ifstream f(Coop::CheckpointFile(save), std::ios::binary);
			raw.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
			if (raw.empty() || raw.size() > MAX_SAVE)
			{
				Coop::Log("save share: the checkpoint %s cannot be read (%zu bytes)", token.c_str(), raw.size());
				return false;
			}
			const std::string id = CoopUpdateCore::Sha256(raw);
			if (id.empty())
				return false;
			const bool packed = Pack(raw, out.data);
			if (!packed)
				out.data = raw;
			out.token = token;
			out.id = id;
			out.info = Utils::String::VA("coopSaveInfo %s %s %u %u %d %s %s %d %s", token.c_str(), id.c_str(), static_cast<unsigned>(raw.size()),
				static_cast<unsigned>(out.data.size()), packed ? 1 : 0, save.map.c_str(), save.save.c_str(), save.skill, save.scripts.c_str());
			Coop::Log("save share: the partner gets the checkpoint %s: %zu bytes, %zu packed", token.c_str(), raw.size(), out.data.size());
			return true;
		}

		// ---- the partner's side

		enum class In { NONE, ASKING, GETTING };
		struct Get
		{
			In state = In::NONE;
			std::string token, id, map, save;
			int skill = 1, packing = 0, asks = 0;
			size_t size = 0, packedSize = 0;
			std::string data;
			std::vector<char> held;              // a piece is here
			size_t count = 0, next = 0;
			std::map<size_t, ULONGLONG> underWay; // piece -> when it was asked for
			double window = 8;
			ULONGLONG lastAsk = 0, lastGot = 0, lastCut = 0, startedAt = 0;
			double rtt = 0, rttMin = 0;
		} get;

		std::string lackToken;      // the checkpoint of the host's lobby this PC has not
		ULONGLONG lackSince = 0;
		std::string offeredToken;   // the one the popup asked about
		std::string hostNick;
		bool done = false, failed = false;

		size_t Pieces(size_t bytes)
		{
			return (bytes + PIECE - 1) / PIECE;
		}

		void Give(const char* why)
		{
			Coop::Log("save share: %s", why);
			get = {};
			failed = true;
		}

		int DropPercent() // (QA: pieces lost on the way)
		{
			static char qa[8];
			static const bool on = GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) > 0;
			const auto* d = on ? Dvars::Functions::Dvar_FindVar("coop_qa_savedrop") : nullptr;
			return d && d->current.string && d->type == Game::dvar_type::string ? std::atoi(d->current.string) : 0;
		}

		bool SafeName(const std::string& s, bool slash)
		{
			return !s.empty() && s.size() < 60 && std::all_of(s.begin(), s.end(), [slash](unsigned char c)
			{
				return std::isalnum(c) || c == '_' || c == '-' || (slash && c == '/');
			});
		}

		void Finish()
		{
			std::string raw;
			if (get.packing == 0)
				raw = get.data;
			else if (!Unpack(get.data, get.size, raw))
				return Give("the save cannot be unpacked");
			if (raw.size() != get.size || CoopUpdateCore::Sha256(raw) != get.id)
				return Give("the save arrived damaged");
			const size_t colon = get.token.find(':');
			Coop::Progress p;
			p.key = get.token.substr(0, colon);
			p.tag = get.token.substr(colon + 1);
			p.map = get.map;
			p.save = get.save;
			p.skill = get.skill;
			p.scripts = CoopScripts::FilesHash();
			p.members = { hostNick };
			const ULONGLONG ms = GetTickCount64() - get.startedAt;
			if (!Coop::StoreCheckpoint(p, raw))
				return Give("the save cannot be written");
			Coop::Log("save share: the host's checkpoint %s is here: %zu bytes (%zu packed) in %.1f s", get.token.c_str(), raw.size(),
				get.packedSize, static_cast<double>(ms) / 1000.0);
			get = {};
			done = true;
		}

		void Request(ULONGLONG now, const CoopSaveShare::Send& send)
		{
			// a piece asked for long ago is lost: ask again, and more slowly
			const double wait = std::max(300.0, get.rtt * 3.0);
			for (auto it = get.underWay.begin(); it != get.underWay.end();)
			{
				if (static_cast<double>(now - it->second) < wait)
				{
					++it;
					continue;
				}
				get.next = std::min(get.next, it->first);
				it = get.underWay.erase(it);
				if (static_cast<double>(now - get.lastCut) > wait)
				{
					get.lastCut = now;
					get.window = std::max(4.0, get.window * 0.7);
				}
			}
			std::string list;
			size_t n = 0;
			const auto flush = [&]
			{
				if (n)
					send(Utils::String::VA("coopSaveReq %s %u%s", get.id.substr(0, 16).c_str(), static_cast<unsigned>(get.count), list.c_str()));
				list.clear();
				n = 0;
			};
			while (get.underWay.size() < static_cast<size_t>(get.window))
			{
				while (get.next < get.held.size() && (get.held[get.next] || get.underWay.contains(get.next)))
					get.next++;
				if (get.next >= get.held.size())
					break;
				get.underWay[get.next] = now;
				list += " " + std::to_string(get.next);
				get.next++;
				if (++n >= PIECES_PER_REQUEST)
					flush();
			}
			flush();
		}
	}

	void CoopSaveShare::Reset()
	{
		out = {};
		get = {};
		lackToken.clear();
		offeredToken.clear();
		done = failed = false;
	}

	void CoopSaveShare::OnPartnerPacket(const std::string& packet, const std::string& token, const Coop::Progress& save, const Send& send)
	{
		std::istringstream in(packet);
		std::string cmd, what;
		in >> cmd >> what;
		if (cmd == "coopSaveAsk")
		{
			if (token.empty() || what != token || save.key.empty() || !Prepare(token, save))
			{
				Coop::Log("save share: the partner asks for %s, the lobby is on %s: no", what.substr(0, 60).c_str(), token.empty() ? "none" : token.c_str());
				send("coopSaveNo " + what.substr(0, 60));
				return;
			}
			out.at = GetTickCount64();
			send(out.info);
		}
		else if (cmd == "coopSaveReq" && !out.id.empty() && what == out.id.substr(0, 16))
		{
			size_t have = 0, piece = 0;
			in >> have;
			out.have = have;
			out.at = GetTickCount64();
			for (size_t n = 0; n < PIECES_PER_REQUEST && in >> piece;)
			{
				n++;
				if (piece >= Pieces(out.data.size()))
					continue;
				send(Utils::String::VA("coopSaveData %s %u\n", what.c_str(), static_cast<unsigned>(piece)) + out.data.substr(piece * PIECE, PIECE));
			}
		}
	}

	int CoopSaveShare::Sent()
	{
		if (out.info.empty() || GetTickCount64() > out.at + 5000)
			return -1;
		const size_t all = Pieces(out.data.size());
		return all ? static_cast<int>(std::min(out.have, all) * 100 / all) : 0;
	}

	void CoopSaveShare::Tick(const std::string& token, bool lacks, const std::string& nick, const Send& send)
	{
		const ULONGLONG now = GetTickCount64();
		hostNick = nick;
		if (!lacks || token != lackToken)
		{
			lackToken = lacks ? token : "";
			lackSince = now;
			if (get.state != In::NONE && (get.token != token || !lacks))
			{
				Coop::Log("save share: the host's lobby is not on %s any more", get.token.c_str());
				get = {};
			}
		}
		if (get.state == In::ASKING && now - get.lastAsk > 500)
		{
			if (++get.asks > 16)
				return Give("the host does not send its checkpoint");
			get.lastAsk = now;
			send("coopSaveAsk " + get.token);
		}
		else if (get.state == In::GETTING)
		{
			if (now - get.lastGot > GIVE_UP_MS)
				return Give("the save stopped coming");
			Request(now, send);
		}
	}

	void CoopSaveShare::OnHostPacket(const std::string& packet)
	{
		if (packet.rfind("coopSaveData ", 0) == 0)
		{
			const size_t eol = packet.find('\n');
			if (get.state != In::GETTING || eol == std::string::npos)
				return;
			std::istringstream in(packet.substr(0, eol));
			std::string cmd, id;
			size_t piece = 0;
			if (!(in >> cmd >> id >> piece) || id != get.id.substr(0, 16) || piece >= get.held.size() || get.held[piece])
				return;
			const size_t from = piece * PIECE, want = std::min(PIECE, get.packedSize - from);
			if (packet.size() - eol - 1 != want)
				return;
			const int drop = DropPercent();
			if (drop > 0 && std::rand() % 100 < drop)
				return;
			const ULONGLONG now = GetTickCount64();
			const auto asked = get.underWay.find(piece);
			if (asked != get.underWay.end())
			{
				const double took = static_cast<double>(now - asked->second);
				get.rtt = get.rtt > 0 ? get.rtt * 0.875 + took * 0.125 : took;
				get.rttMin = get.rttMin > 0 ? std::min(get.rttMin, took) : took;
				// (answers that take much longer than the fastest one wait in a queue: no more pieces under way)
				get.window = took < get.rttMin + 120.0 ? std::min(MAX_UNDER_WAY, get.window + 0.5) : std::max(4.0, get.window - 0.25);
				get.underWay.erase(asked);
			}
			get.data.replace(from, want, packet, eol + 1, want);
			get.held[piece] = 1;
			get.count++;
			get.lastGot = now;
			if (get.count == get.held.size())
				Finish();
			return;
		}
		std::istringstream in(packet);
		std::string cmd, token;
		in >> cmd >> token;
		if (get.state != In::ASKING || token != get.token)
			return;
		if (cmd == "coopSaveNo")
			return Give("the host has not that checkpoint to send");
		if (cmd != "coopSaveInfo")
			return;
		std::string scripts;
		in >> get.id >> get.size >> get.packedSize >> get.packing >> get.map >> get.save >> get.skill >> scripts;
		const bool idOk = get.id.size() == 64 && get.id.find_first_not_of("0123456789abcdef") == std::string::npos;
		const std::string name = get.save.rfind("autosave/", 0) == 0 ? get.save.substr(9) : get.save;
		if (in.fail() || !idOk || !get.size || get.size > MAX_SAVE || !get.packedSize || get.packedSize > MAX_SAVE || get.packing < 0 ||
			get.packing > 1 || (get.packing == 0 && get.packedSize != get.size) || get.skill < 0 || get.skill > 3 || !SafeName(get.map, false) ||
			!SafeName(name, false))
			return Give("the host's description of its checkpoint makes no sense");
		if (scripts != CoopScripts::FilesHash())
			return Give("the host's checkpoint is from other script files of the mod: the game would not load it");
		get.state = In::GETTING;
		get.data.assign(get.packedSize, '\0');
		get.held.assign(Pieces(get.packedSize), 0);
		get.lastGot = get.startedAt = GetTickCount64();
		Coop::Log("save share: getting the host's checkpoint %s: %zu bytes, %zu packed", get.token.c_str(), get.size, get.packedSize);
	}

	bool CoopSaveShare::TakeOffer()
	{
		if (!CanGet() || offeredToken == lackToken || GetTickCount64() - lackSince < OFFER_AFTER_MS)
			return false;
		offeredToken = lackToken;
		return true;
	}

	bool CoopSaveShare::CanGet()
	{
		return get.state == In::NONE && !lackToken.empty();
	}

	void CoopSaveShare::Start()
	{
		if (!CanGet())
			return;
		get = {};
		get.state = In::ASKING;
		get.token = lackToken;
		done = failed = false;
		Coop::Log("save share: asking the host for its checkpoint %s", get.token.c_str());
	}

	int CoopSaveShare::Got()
	{
		return get.state == In::NONE ? -1 : get.held.empty() ? 0 : static_cast<int>(get.count * 100 / get.held.size());
	}

	bool CoopSaveShare::TakeDone()
	{
		return std::exchange(done, false);
	}

	bool CoopSaveShare::TakeFailed()
	{
		return std::exchange(failed, false);
	}
}
