#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopRejoin.hpp"

#include <WS2tcpip.h>
#include <ctime>

// Going on with a network session that broke off (MW2 Enhanced's src/rejoin.c, "lobby and continue"). The record of the running
// session, in memory and in the profile's save\coop\rejoin.txt: who hosted, the other player's nickname and address, the
// playthrough, the mission.
//
// - The session breaks off (the other PC silent, or the level stopped with a game error): the host's lobby waits on the
//   playthrough's last checkpoint (HOST_WAIT), the partner's game joins it again for 10 minutes (CLIENT_JOIN). Both are ready by
//   themselves; with the same checkpoint on both PCs the host's lobby starts after 5 s (CoopLobby.cpp).
// - A session that ends as planned (a player quits the mission or the game, the lobby is left, another mission is picked)
//   removes the record.
// - A game that closed or crashed with the record still there: the main menu asks at the next start, within 30 minutes of the
//   session's last minute, whether to go on (the host opens the lobby again, the partner joins the host again).

namespace Components
{
	namespace
	{
		constexpr long long OFFER_SECONDS = 30 * 60;
		constexpr ULONGLONG LIVE_WRITE_MS = 60 * 1000; // the running session's time in the record is at most this old

		CoopRejoin::State state = CoopRejoin::NONE;
		CoopRejoin::Info session;
		ULONGLONG lastWrite = 0;

		const char* StateName(CoopRejoin::State s)
		{
			return s == CoopRejoin::LIVE ? "live" : s == CoopRejoin::HOST_WAIT ? "host_wait" : s == CoopRejoin::CLIENT_JOIN ? "client_join" : "none";
		}

		std::string RecordFile()
		{
			const std::string dir = Coop::SaveDir();
			return dir.empty() ? "" : dir + "\\rejoin.txt";
		}

		void Write()
		{
			const std::string file = RecordFile();
			if (file.empty())
				return;
			lastWrite = GetTickCount64();
			if (state == CoopRejoin::NONE)
			{
				DeleteFileA(file.c_str());
				return;
			}
			const std::string tmp = file + ".tmp";
			{
				std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
				if (!f)
					return;
				in_addr ip{};
				ip.s_addr = session.ip;
				f << "state " << StateName(state) << "\n";
				f << "role " << (session.host ? "host" : "partner") << "\n";
				f << "at " << static_cast<long long>(std::time(nullptr)) << "\n";
				f << "addr " << inet_ntoa(ip) << " " << ntohs(session.port) << "\n";
				f << "key " << (session.key.empty() ? "-" : session.key) << "\n";
				f << "map " << session.map << "\n";
				f << "name " << session.nick << "\n";
			}
			MoveFileExA(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
		}

		bool Read(CoopRejoin::Info& info, std::string& was, long long& at)
		{
			info = {};
			was.clear();
			at = 0;
			const std::string file = RecordFile();
			if (file.empty())
				return false;
			std::ifstream f(file, std::ios::binary);
			std::string line;
			bool role = false;
			while (std::getline(f, line))
			{
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				const size_t sp = line.find(' ');
				if (sp == std::string::npos)
					continue;
				const std::string k = line.substr(0, sp);
				const std::string value = line.substr(sp + 1);
				if (k == "state")
					was = value;
				else if (k == "role")
				{
					role = value == "host" || value == "partner";
					info.host = value == "host";
				}
				else if (k == "at")
					at = std::atoll(value.c_str());
				else if (k == "addr")
				{
					const size_t s = value.find(' ');
					in_addr ip{};
					if (s != std::string::npos && inet_pton(AF_INET, value.substr(0, s).c_str(), &ip) == 1)
					{
						const int port = std::atoi(value.c_str() + s + 1);
						info.ip = ip.s_addr;
						info.port = port > 0 && port < 65536 ? htons(static_cast<std::uint16_t>(port)) : 0;
					}
				}
				else if (k == "key")
					info.key = value != "-" && Coop::ValidPlaythroughKey(value) ? value : "";
				else if (k == "map")
					info.map = value;
				else if (k == "name")
					info.nick = value;
			}
			return role && !was.empty() && was != "none" && (info.host || (info.ip && info.port));
		}
	}

	void CoopRejoin::Live(const Info& info)
	{
		const bool first = state != LIVE;
		const bool changed = info.host != session.host || info.nick != session.nick || info.ip != session.ip || info.port != session.port ||
			info.key != session.key || info.map != session.map;
		if (!first && !changed && GetTickCount64() - lastWrite < LIVE_WRITE_MS)
			return;
		session = info;
		state = LIVE;
		Write();
		if (first)
			Coop::Log("rejoin: a session runs (%s, playthrough %s)", info.host ? "host" : "partner", info.key.empty() ? "root" : info.key.c_str());
	}

	void CoopRejoin::Set(State s, const char* why)
	{
		Coop::Log("rejoin: %s -> %s (%s)", StateName(state), StateName(s), why);
		state = s;
		Write();
	}

	void CoopRejoin::End(const char* why)
	{
		const std::string file = RecordFile();
		const bool record = !file.empty() && GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES;
		if (state == NONE && !record)
			return;
		Coop::Log("rejoin: over (%s)", why);
		state = NONE;
		Write();
	}

	CoopRejoin::State CoopRejoin::Now()
	{
		return state;
	}

	const CoopRejoin::Info& CoopRejoin::Session()
	{
		return session;
	}

	bool CoopRejoin::TakeOffer()
	{
		Info info;
		std::string was;
		long long at = 0;
		if (state != NONE || !Read(info, was, at))
			return false;
		const long long age = static_cast<long long>(std::time(nullptr)) - at;
		if (age < -60 || age > OFFER_SECONDS)
		{
			Coop::Log("rejoin: the session of an earlier run broke off %lld min ago: not offered", age / 60);
			DeleteFileA(RecordFile().c_str());
			return false;
		}
		session = info;
		Coop::Log("rejoin: the session of an earlier run (%s, %s, playthrough %s, %s) broke off %lld s ago", info.host ? "host" : "partner", was.c_str(),
			info.key.empty() ? "root" : info.key.c_str(), info.map.c_str(), age);
		return true;
	}
}
