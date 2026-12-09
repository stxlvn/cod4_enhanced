// UPnP port forward for the host (MW2 Enhanced's src/upnp.c): while this PC hosts a co-op lobby or game, the router (an Internet
// Gateway Device) is asked to forward the co-op UDP port (coop_port, 28960) to it, so a partner on the internet can reach it
// without a manual port forward. Removed when hosting has stopped for 10 s; the forward is leased for an hour and renewed, so a
// crashed game leaves nothing behind for long. coop_upnp 0 (saved) turns it off.
//
// Plain UPnP over winsock on a thread of its own (it may take a few seconds):
//   1. SSDP M-SEARCH to 239.255.255.250:1900 (from the address of the internet route) and to the router on that route, for an
//      InternetGatewayDevice -> its LOCATION url
//   2. GET the device description -> the controlURL of WANIPConnection or WANPPPConnection
//   3. SOAP AddPortMapping (UDP <port> -> this PC's address on the router's network)
//   4. SOAP GetExternalIPAddress: a private address there means the provider's own NAT (CGNAT), which no forward on the home
//      router gets through. The log says which kind of address it is, never the address.
// A QA run (COD4COOP_QA) never forwards: test copies on one PC need no forward, and a forward is a change on the owner's router.
// coop_upnp_discover does steps 1 and 2 only and logs what it found (a QA check, and a diagnostic for players).
#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include "CoopUpnp.hpp"
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <atomic>
#include <mutex>
#include <thread>

#pragma comment(lib, "iphlpapi.lib")

namespace Components
{
	namespace
	{
		constexpr const char* DESCRIPTION = "Call of Duty 4 co-op (cod4coop)";
		constexpr int LEASE_S = 3600;

		Game::dvar_s* coop_upnp = nullptr;
		bool qaRun = false;
		std::atomic<int> wanted{ 0 };
		std::atomic<int> mapped{ 0 };
		std::atomic<int> port{ 28960 };
		std::atomic<ULONGLONG> unwantedAt{ 0 };
		HANDLE wake = nullptr;
		std::mutex routerLock; // the router's control address (the worker and coop_upnp_discover)
		std::string controlHost;
		std::string controlPath;
		std::string serviceType;
		std::uint16_t controlPort = 0;
		std::string localIp;
		ULONGLONG mappedAt = 0;

		// Coop::Log is for the main thread: the threads queue their lines
		std::mutex logLock;
		std::vector<std::string> logLines;

		void ThreadLog(const std::string& line)
		{
			std::lock_guard<std::mutex> g(logLock);
			logLines.push_back(line);
		}

		// ------------------------------------------------------------ tiny HTTP

		std::string HttpRequest(const std::string& host, std::uint16_t p, const std::string& request)
		{
			std::string reply;
			addrinfo hints{};
			addrinfo* res = nullptr;
			hints.ai_family = AF_INET;
			hints.ai_socktype = SOCK_STREAM;
			if (getaddrinfo(host.c_str(), std::to_string(p).c_str(), &hints, &res) != 0 || !res)
				return reply;
			SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
			DWORD timeout = 3000;
			setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
			setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
			if (connect(s, res->ai_addr, static_cast<int>(res->ai_addrlen)) == 0)
			{
				// the local address the router sees this PC at
				sockaddr_in me{};
				int len = sizeof(me);
				char text[16] = {};
				if (getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0 && inet_ntop(AF_INET, &me.sin_addr, text, sizeof(text)))
					localIp = text;
				if (send(s, request.data(), static_cast<int>(request.size()), 0) > 0)
				{
					char buf[4096];
					int r;
					while (reply.size() < 65536 && (r = recv(s, buf, sizeof(buf), 0)) > 0)
						reply.append(buf, r);
				}
			}
			closesocket(s);
			freeaddrinfo(res);
			return reply;
		}

		// "http://host:port/path" -> parts
		bool ParseUrl(const std::string& url, std::string& host, std::uint16_t& p, std::string& path)
		{
			if (url.rfind("http://", 0) != 0)
				return false;
			const std::string rest = url.substr(7);
			const size_t slash = rest.find('/');
			const std::string hostPort = rest.substr(0, slash);
			path = slash == std::string::npos ? "/" : rest.substr(slash);
			const size_t colon = hostPort.find(':');
			host = hostPort.substr(0, colon);
			p = colon == std::string::npos ? 80 : static_cast<std::uint16_t>(std::atoi(hostPort.c_str() + colon + 1));
			return !host.empty();
		}

		std::string FindTag(const std::string& xml, const std::string& tag, size_t from = 0)
		{
			const std::string open = "<" + tag + ">";
			const size_t a = xml.find(open, from);
			if (a == std::string::npos)
				return "";
			const size_t b = xml.find("</", a + open.size());
			return b == std::string::npos ? "" : xml.substr(a + open.size(), b - a - open.size());
		}

		// ------------------------------------------------------------ discovery

		// The address this PC reaches the internet from (a UDP connect sends nothing) and the router on that route. With more
		// than one network adapter Windows may send multicast out of another one, and the router never hears the search (MW2
		// Enhanced, 2026-10-22: no answer until the search left from the LAN address).
		bool InternetRoute(in_addr& self, in_addr& gateway)
		{
			SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			sockaddr_in to{};
			sockaddr_in me{};
			to.sin_family = AF_INET;
			to.sin_port = htons(53);
			inet_pton(AF_INET, "8.8.8.8", &to.sin_addr);
			int len = sizeof(me);
			const bool ok = connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0 &&
				getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0;
			closesocket(s);
			if (!ok)
				return false;
			self = me.sin_addr;
			MIB_IPFORWARDROW row{};
			gateway.s_addr = GetBestRoute(to.sin_addr.s_addr, me.sin_addr.s_addr, &row) == NO_ERROR ? row.dwForwardNextHop : 0;
			return true;
		}

		bool Discover()
		{
			SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			DWORD timeout = 2500;
			setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
			in_addr self{};
			in_addr gateway{};
			char selfText[16] = "?";
			char gatewayText[16] = "?";
			if (InternetRoute(self, gateway))
			{
				sockaddr_in from{};
				from.sin_family = AF_INET;
				from.sin_addr = self;
				bind(s, reinterpret_cast<sockaddr*>(&from), sizeof(from));
				setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*>(&self), sizeof(self));
				inet_ntop(AF_INET, &self, selfText, sizeof(selfText));
				inet_ntop(AF_INET, &gateway, gatewayText, sizeof(gatewayText));
			}
			ThreadLog(Utils::String::VA("upnp: searching from %s (router %s)", selfText, gatewayText));
			sockaddr_in to{};
			to.sin_family = AF_INET;
			to.sin_port = htons(1900);
			inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
			static const char search[] = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\n"
				"MX: 2\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";
			sendto(s, search, sizeof(search) - 1, 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
			// and to the router itself: routers answer a search sent straight to them as well
			if (gateway.s_addr)
			{
				to.sin_addr = gateway;
				sendto(s, search, sizeof(search) - 1, 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
			}
			std::string location;
			char buf[1536];
			int n;
			while (location.empty() && (n = recv(s, buf, sizeof(buf) - 1, 0)) > 0)
			{
				buf[n] = 0;
				for (const char* line = buf; line && *line;)
				{
					if (!_strnicmp(line, "LOCATION:", 9))
					{
						const char* v = line + 9;
						while (*v == ' ')
							v++;
						location.assign(v, std::strcspn(v, "\r\n"));
					}
					const char* next = std::strstr(line, "\r\n");
					line = next ? next + 2 : nullptr;
				}
			}
			closesocket(s);
			if (location.empty())
			{
				ThreadLog("upnp: no router answered (UPnP off on the router, or no router)");
				return false;
			}
			std::string host;
			std::string path;
			std::uint16_t p = 0;
			if (!ParseUrl(location, host, p, path))
			{
				ThreadLog("upnp: the router's description address is not an http one");
				return false;
			}
			const std::string desc = HttpRequest(host, p, Utils::String::VA("GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\n\r\n",
				path.c_str(), host.c_str(), p));
			if (desc.empty())
			{
				ThreadLog("upnp: the router's description did not come");
				return false;
			}
			static const char* const services[] = { "urn:schemas-upnp-org:service:WANIPConnection:1",
				"urn:schemas-upnp-org:service:WANIPConnection:2", "urn:schemas-upnp-org:service:WANPPPConnection:1" };
			for (const char* service : services)
			{
				const size_t at = desc.find(service);
				const std::string control = at == std::string::npos ? "" : FindTag(desc, "controlURL", at);
				if (control.empty())
					continue;
				serviceType = service;
				controlHost = host;
				controlPort = p;
				if (control.rfind("http://", 0) == 0)
					ParseUrl(control, controlHost, controlPort, controlPath);
				else
					controlPath = (control[0] == '/' ? "" : "/") + control;
				ThreadLog(Utils::String::VA("upnp: router %s:%u, %s", controlHost.c_str(), controlPort, serviceType.c_str()));
				return true;
			}
			ThreadLog("upnp: the router offers no WAN connection service");
			return false;
		}

		bool Soap(const std::string& action, const std::string& args, std::string& reply)
		{
			const std::string body = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
				"s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" + action + " xmlns:u=\"" + serviceType + "\">" +
				args + "</u:" + action + "></s:Body></s:Envelope>\r\n";
			const std::string request = "POST " + controlPath + " HTTP/1.1\r\nHost: " + controlHost + ":" + std::to_string(controlPort) +
				"\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + serviceType + "#" + action + "\"\r\nContent-Length: " +
				std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
			reply = HttpRequest(controlHost, controlPort, request);
			return reply.size() > 12 && reply.compare(9, 3, "200") == 0;
		}

		bool PrivateAddress(const std::string& ip)
		{
			unsigned a = 0;
			unsigned b = 0;
			sscanf_s(ip.c_str(), "%u.%u", &a, &b);
			return a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 100 && b >= 64 && b < 128);
		}

		bool RequestMapping(int lease, std::string& reply)
		{
			const int p = port.load();
			return Soap("AddPortMapping", Utils::String::VA("<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort>"
				"<NewProtocol>UDP</NewProtocol><NewInternalPort>%d</NewInternalPort><NewInternalClient>%s</NewInternalClient>"
				"<NewEnabled>1</NewEnabled><NewPortMappingDescription>%s</NewPortMappingDescription><NewLeaseDuration>%d"
				"</NewLeaseDuration>", p, p, localIp.c_str(), DESCRIPTION, lease), reply);
		}

		void AddMapping()
		{
			std::string reply;
			bool ok = RequestMapping(LEASE_S, reply);
			if (!ok && FindTag(reply, "errorCode") == "725") // OnlyPermanentLeasesSupported
				ok = RequestMapping(0, reply);
			if (!ok)
			{
				const std::string code = FindTag(reply, "errorCode");
				ThreadLog(Utils::String::VA("upnp: the router refused to forward UDP %d (error %s)", port.load(), code.empty() ? "?" : code.c_str()));
				return;
			}
			if (mapped)
				return; // a renewal
			mappedAt = GetTickCount64();
			mapped = 1;
			std::string ext;
			if (Soap("GetExternalIPAddress", "", reply))
				ext = FindTag(reply, "NewExternalIPAddress");
			ThreadLog(Utils::String::VA("upnp: UDP %d forwarded to this PC; the router's internet address is %s", port.load(),
				ext.empty() ? "not known" : PrivateAddress(ext) ? "a provider's private one (players on the internet cannot reach it: "
				"use a VPN)" : "a public one"));
		}

		void DeleteMapping()
		{
			std::string reply;
			Soap("DeletePortMapping", Utils::String::VA("<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort>"
				"<NewProtocol>UDP</NewProtocol>", port.load()), reply);
			mapped = 0;
			ThreadLog(Utils::String::VA("upnp: the forward of UDP %d is removed", port.load()));
		}

		void Worker()
		{
			bool found = false;
			bool tried = false;
			for (;;)
			{
				WaitForSingleObject(wake, 5000);
				std::lock_guard<std::mutex> g(routerLock);
				if (wanted && !mapped)
				{
					if (!found && !tried)
					{
						tried = true; // one search per run: a router without UPnP stays without it
						found = Discover();
					}
					if (found)
						AddMapping();
					if (!mapped)
						wanted = 0; // no retry every few seconds
				}
				else if (!wanted && mapped)
				{
					// starting a level ends the lobby a moment before the session is up: only a lasting stop counts
					if (GetTickCount64() - unwantedAt >= 10000)
						DeleteMapping();
				}
				else if (wanted && mapped && GetTickCount64() - mappedAt > (LEASE_S / 2) * 1000ull)
				{
					mappedAt = GetTickCount64();
					AddMapping(); // renew the lease
				}
			}
		}

		void Want(bool hosting)
		{
			static int last = -1;
			if (!wake || static_cast<int>(hosting) == last)
				return;
			last = hosting ? 1 : 0;
			if (!hosting)
				unwantedAt = GetTickCount64();
			wanted = hosting ? 1 : 0;
			SetEvent(wake);
		}
	}

	void CoopUpnp::Install()
	{
		char qa[8] = {};
		qaRun = GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)) > 0;
		WSADATA wsa;
		WSAStartup(MAKEWORD(2, 2), &wsa);
		Scheduler::Once([]
		{
			coop_upnp = Dvars::Register::Dvar_RegisterBool("coop_upnp", "Co-op: while hosting, ask the router (UPnP) to forward the co-op "
				"port to this PC", true, Game::saved);
			if (qaRun)
				Coop::Log("upnp: off in a QA run (no forward on the router; coop_upnp_discover searches only)");
			else
			{
				wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
				std::thread(Worker).detach();
			}
		}, Scheduler::Pipeline::MAIN);

		// the host's state into the worker, the threads' lines into the log
		Scheduler::Loop([]
		{
			const auto* p = Dvars::Functions::Dvar_FindVar("coop_port");
			port = p && p->current.integer > 0 ? p->current.integer : 28960;
			const bool hosting = coop_upnp && coop_upnp->current.enabled &&
				(CoopLobby::Hosting() || (CoopNet::Active() && CoopNet::Role() == CoopNet::ROLE_HOST));
			Want(hosting);
			std::vector<std::string> lines;
			{
				std::lock_guard<std::mutex> g(logLock);
				lines.swap(logLines);
			}
			for (const auto& line : lines)
				Coop::Log("%s", line.c_str());
		}, Scheduler::Pipeline::MAIN, 500ms);

		// the search alone (steps 1 and 2: the router and its WAN service), no forward
		Command::Add("coop_upnp_discover", []
		{
			std::thread([]
			{
				std::lock_guard<std::mutex> g(routerLock);
				const bool ok = Discover();
				ThreadLog(ok ? "upnp: discover: a router with a WAN service answered (nothing was asked of it)" : "upnp: discover: no usable router");
			}).detach();
		});
	}
}
