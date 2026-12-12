#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include "CoopChat.hpp"
#include "CoopVoice.hpp"

#include <mmsystem.h>

// Push-to-talk voice between the two PCs of a co-op session (from MW2 Enhanced's src/voice.c: "voice chat, a push-to-talk key, so
// that Discord is not needed"). The single player game has no voice of its own, so this is the mod's own (no game address):
// - capture: winmm's waveIn, 16 kHz mono 16-bit, frames of 40 ms; the microphone opens at the first press of the key (never
//   before) and stays open;
// - codec: IMA ADPCM (4:1), 320 bytes a frame, about 8.6 KB/s and only while the key is held (and 200 ms after);
// - transport: packets on CoopNet's socket to the other PC (0xFFFFFFFF "coopVoice1" + a 12-byte header + the frame), handed to the
//   main thread to send; the receive loop takes them off before the link watch counts the other PC's packets (voice comes from a
//   thread of its own and would hide a frozen game);
// - playback: waveOut, a jitter buffer that starts at 3 frames (120 ms) and keeps 10 at most, silence for a lost frame;
// - the key: CAPSLOCK bound once to +coop_talk when it is free (coop_voice_bound); dvars coop_voice (on/off), coop_voice_volume
//   (0..200 %), coop_voice_mic (a part of the microphone's name; empty: Windows' default), all saved;
// - who talks: a line in the chat area when the other player starts talking ("<name> talks"), this PC only (never the scripts:
//   the lockstep).
// QA: coop_voice_qa tone <hz> <ms> sends a generated tone instead of the microphone (no test opens a microphone); the other
// PC's log says every 5 s how many frames came, how many were lost and the share of a frequency in them (a Goertzel filter at
// coop_voice_qa listen <hz>, 440 by default); coop_voice_rx counts the frames that came (QA).

namespace Components
{
	namespace
	{
		constexpr int RATE = 16000;
		constexpr int FRAME = 640; // samples (40 ms)
		constexpr int CODED = FRAME / 2;
		constexpr int IN_BUFS = 4, OUT_BUFS = 6, JITTER_MAX = 10;
		constexpr DWORD TAIL_MS = 200;
		constexpr char TAG[] = "\xff\xff\xff\xff" "coopVoice1";
		constexpr int TAG_LEN = sizeof(TAG) - 1;
		constexpr int HDR = 12; // version, flags, seq (2), ms (4), predictor (2), index, pad
		constexpr int PACKET = TAG_LEN + HDR + CODED;

		struct
		{
			decltype(&waveInOpen) inOpen;
			decltype(&waveInPrepareHeader) inPrepare;
			decltype(&waveInAddBuffer) inAdd;
			decltype(&waveInStart) inStart;
			decltype(&waveInGetNumDevs) inDevs;
			decltype(&waveInGetDevCapsA) inCaps;
			decltype(&waveOutOpen) outOpen;
			decltype(&waveOutPrepareHeader) outPrepare;
			decltype(&waveOutWrite) outWrite;
		} w{};

		// state the threads read (the main thread writes it each frame)
		volatile LONG sessionOn = 0, volumePct = 100;
		volatile LONG keyDown = 0;      // +coop_talk
		volatile LONG talkUntil = 0;    // NowMs: the tail after the key is let go (0: never let go)
		volatile LONG qaToneUntil = 0;  // QA: a tone in place of the microphone until then (0: never asked)
		DWORD tickSkew = 0;             // QA: COD4COOP_TICK_SKEW, ms added to this file's clock (a PC up for weeks)

		DWORD NowMs()
		{
			return GetTickCount() + tickSkew;
		}

		// A time still to come. 0 is "none": without that check an unset time read as still to come once Windows had been up
		// 24.9 days (GetTickCount past 2^31), and the PC sent the QA tone to the other player all session (MW2 Enhanced issue 37)
		bool StillAhead(LONG until, DWORD now)
		{
			return until && static_cast<LONG>(now - static_cast<DWORD>(until)) < 0;
		}
		volatile LONG qaToneHz = 440;
		volatile LONG qaListenHz = 440;
		volatile LONG micOpen = 0, outOpen = 0;
		std::mutex micLock;
		std::string micPart;            // coop_voice_mic (copied by the main thread)
		bool started = false;

		// frames to send (capture thread → main thread) and log lines (any thread → main thread)
		std::mutex outLock;
		std::deque<std::vector<std::uint8_t>> outFrames;
		std::vector<std::string> logLines;

		void Say(const std::string& line)
		{
			std::lock_guard<std::mutex> g(outLock);
			logLines.push_back(line);
		}

		// ---- IMA ADPCM

		const int steps[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
			107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
			1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845,
			8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
		const int indexStep[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

		void Encode(const short* in, std::uint8_t* out, int& pred, int& idx)
		{
			int p = pred, ix = idx;
			for (int i = 0; i < FRAME; i++)
			{
				int diff = in[i] - p, code = 0, step = steps[ix], vd = step >> 3;
				if (diff < 0)
				{
					code = 8;
					diff = -diff;
				}
				if (diff >= step)
				{
					code |= 4;
					diff -= step;
					vd += step;
				}
				step >>= 1;
				if (diff >= step)
				{
					code |= 2;
					diff -= step;
					vd += step;
				}
				step >>= 1;
				if (diff >= step)
				{
					code |= 1;
					vd += step;
				}
				p += (code & 8) ? -vd : vd;
				p = std::clamp(p, -32768, 32767);
				ix = std::clamp(ix + indexStep[code], 0, 88);
				if (i & 1)
					out[i >> 1] |= static_cast<std::uint8_t>(code << 4);
				else
					out[i >> 1] = static_cast<std::uint8_t>(code);
			}
			pred = p;
			idx = ix;
		}

		void Decode(const std::uint8_t* in, short* out, int p, int ix)
		{
			for (int i = 0; i < FRAME; i++)
			{
				const int code = (i & 1) ? in[i >> 1] >> 4 : in[i >> 1] & 15, step = steps[ix];
				int vd = step >> 3;
				if (code & 4)
					vd += step;
				if (code & 2)
					vd += step >> 1;
				if (code & 1)
					vd += step >> 2;
				p += (code & 8) ? -vd : vd;
				p = std::clamp(p, -32768, 32767);
				ix = std::clamp(ix + indexStep[code], 0, 88);
				out[i] = static_cast<short>(p);
			}
		}

		// ---- send (capture thread)

		std::uint16_t seqOut = 0;

		void QueueFrame(const short* pcm, bool last)
		{
			static int pred = 0, idx = 0;
			std::vector<std::uint8_t> pkt(PACKET, 0);
			std::memcpy(pkt.data(), TAG, TAG_LEN);
			std::uint8_t* h = pkt.data() + TAG_LEN;
			const std::uint16_t s = seqOut++;
			const std::uint32_t ms = NowMs();
			h[0] = 1;
			h[1] = last ? 1 : 0;
			std::memcpy(h + 2, &s, 2);
			std::memcpy(h + 4, &ms, 4);
			const std::int16_t p16 = static_cast<std::int16_t>(pred);
			std::memcpy(h + 8, &p16, 2);
			h[10] = static_cast<std::uint8_t>(idx);
			Encode(pcm, h + HDR, pred, idx);
			std::lock_guard<std::mutex> g(outLock);
			outFrames.push_back(std::move(pkt));
			while (outFrames.size() > 12) // (a main thread that stands, a level's load: the oldest go)
				outFrames.pop_front();
		}

		void ToneFrame(short* pcm)
		{
			static double phase = 0.0;
			const double step = 2.0 * 3.14159265358979 * static_cast<double>(qaToneHz) / RATE;
			for (int i = 0; i < FRAME; i++)
			{
				pcm[i] = static_cast<short>(8000.0 * std::sin(phase)); // (about -12 dBFS)
				phase += step;
			}
		}

		bool Talking(DWORD now)
		{
			return (keyDown || StillAhead(talkUntil, now)) && sessionOn;
		}

		DWORD WINAPI CaptureThread(LPVOID)
		{
			HANDLE done = CreateEventA(nullptr, FALSE, FALSE, nullptr);
			HWAVEIN in = nullptr;
			WAVEHDR hdr[IN_BUFS]{};
			static short bufs[IN_BUFS][FRAME];
			WAVEFORMATEX fmt{ WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0 };
			bool wasTalking = false;
			int sent = 0;
			DWORD statAt = NowMs();
			for (;;)
			{
				const DWORD now = NowMs();
				const bool tone = StillAhead(qaToneUntil, now);
				if (tone && sessionOn) // QA: a frame of tone every 40 ms, no microphone
				{
					short pcm[FRAME];
					ToneFrame(pcm);
					QueueFrame(pcm, false);
					sent++;
					Sleep(40);
				}
				else if (Talking(now) && !micOpen) // the microphone opens at the first press and stays open
				{
					UINT dev = WAVE_MAPPER;
					std::string part;
					{
						std::lock_guard<std::mutex> g(micLock);
						part = micPart;
					}
					if (!part.empty() && w.inDevs && w.inCaps)
						for (UINT d = 0; d < w.inDevs(); d++)
						{
							WAVEINCAPSA caps{};
							if (w.inCaps(d, &caps, sizeof(caps)) == MMSYSERR_NOERROR && std::strstr(caps.szPname, part.c_str()))
								dev = d;
						}
					if (w.inOpen && w.inOpen(&in, dev, &fmt, reinterpret_cast<DWORD_PTR>(done), 0, CALLBACK_EVENT) == MMSYSERR_NOERROR)
					{
						for (int i = 0; i < IN_BUFS; i++)
						{
							hdr[i] = {};
							hdr[i].lpData = reinterpret_cast<LPSTR>(bufs[i]);
							hdr[i].dwBufferLength = sizeof(bufs[i]);
							w.inPrepare(in, &hdr[i], sizeof(hdr[i]));
							w.inAdd(in, &hdr[i], sizeof(hdr[i]));
						}
						w.inStart(in);
						InterlockedExchange(&micOpen, 1);
						Say(std::string("voice: the microphone is open (") + (dev == WAVE_MAPPER ? "Windows' default" : "\"" + part + "\"") + ")");
					}
					else
					{
						Say("voice: no microphone could be opened: no voice from this PC");
						InterlockedExchange(&keyDown, 0);
						Sleep(2000);
					}
				}
				else if (micOpen)
				{
					WaitForSingleObject(done, 100);
					for (int i = 0; i < IN_BUFS; i++)
						if (hdr[i].dwFlags & WHDR_DONE)
						{
							const bool talking = Talking(NowMs());
							if (talking)
							{
								QueueFrame(reinterpret_cast<const short*>(hdr[i].lpData), false);
								sent++;
							}
							else if (wasTalking) // the end of a burst: the other PC's buffer plays out
								QueueFrame(reinterpret_cast<const short*>(hdr[i].lpData), true);
							wasTalking = talking;
							hdr[i].dwFlags &= ~WHDR_DONE;
							w.inAdd(in, &hdr[i], sizeof(hdr[i]));
						}
				}
				else
					Sleep(50);
				if (NowMs() - statAt >= 5000)
				{
					if (sent)
						Say("voice: " + std::to_string(sent) + " frame(s) sent in 5 s (" + std::to_string(sent * PACKET / 5) + " bytes/s)");
					sent = 0;
					statAt = NowMs();
				}
			}
		}

		// ---- receive (main thread) and play (playback thread)

		std::mutex jitterLock;
		short jitter[JITTER_MAX][FRAME];
		int jHead = 0, jCount = 0;
		bool jStarted = false;
		int rxFrames = 0, rxLost = 0, underruns = 0, lastSeq = -1;
		double gTone = 0.0, gTotal = 0.0; // QA: a Goertzel filter at the asked frequency over the frames that came, and their energy
		int rxTotal = 0;                  // (main thread: coop_voice_rx)
		DWORD talkNoteAt = 0;

		DWORD WINAPI PlaybackThread(LPVOID)
		{
			HANDLE done = CreateEventA(nullptr, FALSE, FALSE, nullptr);
			HWAVEOUT out = nullptr;
			WAVEFORMATEX fmt{ WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0 };
			if (!w.outOpen || w.outOpen(&out, WAVE_MAPPER, &fmt, reinterpret_cast<DWORD_PTR>(done), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR)
			{
				Say("voice: no sound output could be opened: the other player's voice is not played");
				return 0;
			}
			InterlockedExchange(&outOpen, 1);
			static short bufs[OUT_BUFS][FRAME];
			WAVEHDR hdr[OUT_BUFS]{};
			for (int i = 0; i < OUT_BUFS; i++)
			{
				hdr[i] = {};
				hdr[i].lpData = reinterpret_cast<LPSTR>(bufs[i]);
				hdr[i].dwBufferLength = sizeof(bufs[i]);
				w.outPrepare(out, &hdr[i], sizeof(hdr[i]));
				w.outWrite(out, &hdr[i], sizeof(hdr[i])); // (silence first: the ring runs from now on)
			}
			DWORD statAt = NowMs();
			for (;;)
			{
				WaitForSingleObject(done, 100);
				for (int i = 0; i < OUT_BUFS; i++)
				{
					if (!(hdr[i].dwFlags & WHDR_DONE))
						continue;
					short* b = bufs[i];
					{
						std::lock_guard<std::mutex> g(jitterLock);
						if (!jStarted && jCount >= 3)
							jStarted = true;
						if (jStarted && jCount > 0)
						{
							const int gain = volumePct;
							const short* src = jitter[jHead];
							for (int n = 0; n < FRAME; n++)
								b[n] = static_cast<short>(std::clamp(src[n] * gain / 100, -32768, 32767));
							jHead = (jHead + 1) % JITTER_MAX;
							jCount--;
						}
						else
						{
							if (jStarted)
								underruns++;
							jStarted = jCount >= 3;
							std::memset(b, 0, FRAME * sizeof(short));
						}
					}
					hdr[i].dwFlags &= ~WHDR_DONE;
					w.outWrite(out, &hdr[i], sizeof(hdr[i]));
				}
				if (NowMs() - statAt >= 5000)
				{
					std::string line;
					{
						std::lock_guard<std::mutex> g(jitterLock);
						if (rxFrames)
						{
							char text[200];
							snprintf(text, sizeof(text), "voice: 5 s: %d frame(s) from the other player, %d lost, %d underrun(s); the share of %ld Hz "
								"in the energy %.0f%% (%.1f dBFS)", rxFrames, rxLost, underruns, static_cast<long>(qaListenHz),
								gTotal > 0 ? 100.0 * gTone / gTotal : 0.0, 10.0 * std::log10(gTotal / (rxFrames * static_cast<double>(FRAME)) + 1e-12));
							line = text;
						}
						rxFrames = rxLost = underruns = 0;
						gTone = gTotal = 0.0;
					}
					if (!line.empty())
						Say(line);
					statAt = NowMs();
				}
			}
		}

		void Start()
		{
			if (started)
				return;
			started = true;
			HMODULE m = LoadLibraryA("winmm.dll");
			if (!m)
			{
				Coop::Log("voice: winmm.dll could not be loaded: no voice");
				return;
			}
			w.inOpen = reinterpret_cast<decltype(w.inOpen)>(GetProcAddress(m, "waveInOpen"));
			w.inPrepare = reinterpret_cast<decltype(w.inPrepare)>(GetProcAddress(m, "waveInPrepareHeader"));
			w.inAdd = reinterpret_cast<decltype(w.inAdd)>(GetProcAddress(m, "waveInAddBuffer"));
			w.inStart = reinterpret_cast<decltype(w.inStart)>(GetProcAddress(m, "waveInStart"));
			w.inDevs = reinterpret_cast<decltype(w.inDevs)>(GetProcAddress(m, "waveInGetNumDevs"));
			w.inCaps = reinterpret_cast<decltype(w.inCaps)>(GetProcAddress(m, "waveInGetDevCapsA"));
			w.outOpen = reinterpret_cast<decltype(w.outOpen)>(GetProcAddress(m, "waveOutOpen"));
			w.outPrepare = reinterpret_cast<decltype(w.outPrepare)>(GetProcAddress(m, "waveOutPrepareHeader"));
			w.outWrite = reinterpret_cast<decltype(w.outWrite)>(GetProcAddress(m, "waveOutWrite"));
			if (const char* skew = std::getenv("COD4COOP_TICK_SKEW")) // QA: as if Windows had been up that many ms longer (2147483648: 24.9 days)
			{
				tickSkew = static_cast<DWORD>(std::strtoul(skew, nullptr, 0));
				Coop::Log("voice: QA: the clock is skewed by %lu ms (now %lu)", static_cast<unsigned long>(tickSkew), static_cast<unsigned long>(NowMs()));
			}
			if (HANDLE h = CreateThread(nullptr, 0, CaptureThread, nullptr, 0, nullptr))
				CloseHandle(h);
			if (HANDLE h = CreateThread(nullptr, 0, PlaybackThread, nullptr, 0, nullptr))
				CloseHandle(h);
			Coop::Log("voice: push-to-talk ready (volume %ld%%)", static_cast<long>(volumePct));
		}

		Game::dvar_s* coop_voice = nullptr;
		Game::dvar_s* coop_voice_volume = nullptr;
		Game::dvar_s* coop_voice_mic = nullptr;
	}

	bool CoopVoice::IsPacket(const std::uint8_t* buf, int len)
	{
		return len >= TAG_LEN && !std::memcmp(buf, TAG, TAG_LEN);
	}

	void CoopVoice::OnPacket(const std::uint8_t* buf, int len)
	{
		if (len != PACKET || !coop_voice || !coop_voice->current.enabled)
			return;
		const std::uint8_t* h = buf + TAG_LEN;
		std::uint16_t s;
		std::int16_t p16;
		std::memcpy(&s, h + 2, 2);
		std::memcpy(&p16, h + 8, 2);
		if (h[0] != 1 || h[10] > 88)
			return;
		short pcm[FRAME];
		Decode(h + HDR, pcm, p16, h[10]);
		{
			std::lock_guard<std::mutex> g(jitterLock);
			if (lastSeq >= 0)
			{
				const int gap = static_cast<std::uint16_t>(s - static_cast<std::uint16_t>(lastSeq)) - 1;
				if (gap > 0 && gap < 50)
					rxLost += gap;
			}
			lastSeq = s;
			rxFrames++;
			if (jCount == JITTER_MAX) // full: the oldest goes
			{
				jHead = (jHead + 1) % JITTER_MAX;
				jCount--;
			}
			std::memcpy(jitter[(jHead + jCount) % JITTER_MAX], pcm, sizeof(pcm));
			jCount++;
			// QA: the asked frequency's share of the frame's energy (Goertzel)
			const double k = 2.0 * std::cos(2.0 * 3.14159265358979 * static_cast<double>(qaListenHz) / RATE);
			double s1 = 0.0, s2 = 0.0, e = 0.0;
			for (int i = 0; i < FRAME; i++)
			{
				const double x = pcm[i] / 32768.0, s0 = x + k * s1 - s2;
				s2 = s1;
				s1 = s0;
				e += x * x;
			}
			gTone += (s1 * s1 + s2 * s2 - k * s1 * s2) * 2.0 / FRAME;
			gTotal += e;
		}
		Dvars::Functions::Dvar_SetStringByName("coop_voice_rx", std::to_string(++rxTotal).c_str());
		const DWORD now = NowMs();
		if (now - talkNoteAt > 3000) // the start of the other player's talk (after 3 s without it): one line
		{
			std::string name = CoopNet::TextForGame(CoopNet::PeerNickUtf8());
			if (name.empty())
				name = CoopLobby::Tr("T_VOICE_OTHER");
			std::string line = CoopLobby::Tr("T_VOICE_TALKS");
			const size_t at = line.find("%s");
			if (at != std::string::npos)
				line.replace(at, 2, name);
			CoopChat::LocalLine(line);
			Coop::Log("voice: the other player talks");
		}
		talkNoteAt = now;
	}

	void CoopVoice::Install()
	{
		Events::OnDvarInit([]
		{
			coop_voice = Dvars::Register::Dvar_RegisterBool("coop_voice", "Co-op: push-to-talk voice (CapsLock held)", true, Game::saved);
			coop_voice_volume = Dvars::Register::Dvar_RegisterInt("coop_voice_volume", "Co-op: the other player's voice volume, %", 100, 0, 200, Game::saved);
			coop_voice_mic = Dvars::Register::Dvar_RegisterString("coop_voice_mic", "Co-op: a part of the microphone's name (empty: Windows' default)", "", Game::saved);
			Dvars::Register::Dvar_RegisterBool("coop_voice_bound", "Co-op: the voice key (CapsLock) was bound once", false, Game::saved);
		});

		Command::Add("+coop_talk", [](Command::Params*) { InterlockedExchange(&keyDown, 1); });
		Command::Add("-coop_talk", [](Command::Params*)
		{
			InterlockedExchange(&keyDown, 0);
			InterlockedExchange(&talkUntil, static_cast<LONG>((NowMs() + TAIL_MS) | 1));
		});
		// QA: coop_voice_qa tone <hz> <ms> (a tone sent instead of the microphone), coop_voice_qa listen <hz> (the other PC's frames
		// measured at that frequency)
		Command::Add("coop_voice_qa", [](Command::Params* params)
		{
			const std::string what = params->size() > 1 ? params->get(1) : "";
			const int hz = params->size() > 2 ? std::atoi(params->get(2)) : 0;
			if (what == "listen" && hz > 0)
			{
				InterlockedExchange(&qaListenHz, hz);
				Coop::Log("voice: QA: the other player's frames are measured at %d Hz", hz);
			}
			else if (what == "tone" && params->size() > 3)
			{
				InterlockedExchange(&qaToneHz, hz > 0 ? hz : 440);
				InterlockedExchange(&qaToneUntil, static_cast<LONG>((NowMs() + static_cast<DWORD>(std::atoi(params->get(3)))) | 1));
				Coop::Log("voice: QA: a %ld Hz tone is sent for %s ms (session %s, output %s)", static_cast<long>(qaToneHz), params->get(3),
					sessionOn ? "on" : "off", outOpen ? "open" : "closed");
			}
		});

		Scheduler::Loop([]
		{
			if (!coop_voice)
				return;
			Start();
			InterlockedExchange(&volumePct, coop_voice_volume ? coop_voice_volume->current.integer : 100);
			InterlockedExchange(&sessionOn, coop_voice->current.enabled && CoopNet::Active() && Coop::Players() >= 2 ? 1 : 0);
			if (coop_voice_mic && coop_voice_mic->current.string)
			{
				std::lock_guard<std::mutex> g(micLock);
				micPart = coop_voice_mic->current.string;
			}
			std::deque<std::vector<std::uint8_t>> frames;
			std::vector<std::string> lines;
			{
				std::lock_guard<std::mutex> g(outLock);
				frames.swap(outFrames);
				lines.swap(logLines);
			}
			for (const auto& l : lines)
				Coop::Log("%s", l.c_str());
			for (const auto& f : frames)
				CoopNet::SendPacket(f.data(), static_cast<int>(f.size()));
		}, Scheduler::Pipeline::MAIN);

		// CapsLock for the voice, once: where this PC's config binds it to nothing (coop_voice_bound remembers it was done)
		Scheduler::Loop([]
		{
			static bool done = false;
			if (done)
				return;
			const auto* bound = Dvars::Functions::Dvar_FindVar("coop_voice_bound");
			if (!bound)
				return;
			done = true;
			if (bound->current.enabled)
				return;
			const Game::KeyState& k = Game::playerKeys[0].keys[0x97]; // K_CAPSLOCK
			const bool free = !k.binding || !*k.binding;
			if (free)
				Command::Execute("bind CAPSLOCK +coop_talk", false);
			Command::Execute("seta coop_voice_bound 1", false);
			Coop::Log("voice: CapsLock %s", free ? "bound to +coop_talk" : "already bound: left as it is");
		}, Scheduler::Pipeline::MAIN, 2000ms);
	}
}
