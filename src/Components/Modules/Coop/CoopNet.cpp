#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include "CoopTexts.hpp"
#include "CoopScripts.hpp"
#include "CoopPing.hpp"
#include "CoopChat.hpp"
#include "CoopReport.hpp"
#include "CoopConsole.hpp"
#include "CoopVoice.hpp"
#include "CoopSplit.hpp"
#include "CoopWatchdog.hpp"
#include "CoopMapCheck.hpp"
#include "CoopLooks.hpp"
#include "CoopLooksRoom.hpp"
#include "CoopSteam.hpp"

#include <unordered_set>

#pragma comment(lib, "ws2_32.lib")

// Phase 2: IW4 Spec Ops style lockstep between two PCs. Spec: local/cod4/IW4-NETCODE-SPEC.md (sections 3-7, 9).
//
// Session:  host `coop_host <map>` listens on coop_port; partner `coop_connect <ip>[:port]` sends coopConnect until coopAccept;
//           host replies coopAccept + coopLaunch <map> <serverId> <seed> <skill>, both run `devmap <map>`; the partner sends coopLoaded when
//           its level runs; the host's simulation is held until then (load barrier).
// Tick T:   G_RunFrame state 1 (the stock input hand-over 0x4403F0, called from 0x4A3F6A) = our ExecuteTick:
//           host: frame T = { T, state hash, block player 0 = host's new usercmds, block player 1 = partner's queued usercmds },
//                 sent to the partner (all unacked frames) and executed; partner: executes frame T (hash compared first).
//           The second stock hand-over (G_RunFrame state 7, 0x4BB11D) does nothing in a session.
// Pacing:   the server stepper call 0x5C85BD gets only as much time as frames allow (partner: frames held; host: partner not
//           too far behind, IW4's 10/5 frames), else it is skipped like SV_Frame's cl_paused path. sv_framerate_smoothing is
//           forced off so a frame runs whole inside its 50 ms step.
// View:     the partner's client gets snapshots of client 1 (the 3 calls of SV_BuildAndSendClientSnapshot 0x5C8A50, ECX + 0xD728).
// End:      coopDis <reason> (left the level, game closed, coop_stop) or 10 s of silence; the lobby takes over (EndSession ->
//           CoopLobby::OnSessionEnd: both PCs back in the host's lobby where it makes sense, see CoopLobby.cpp).
//
// Restart:  the host's "Last Checkpoint" / "Restart Level" in the pause menu go through the frames (RestartCommand_Hook): both PCs.

namespace Components
{
	namespace
	{
		constexpr int PROTOCOL = 0x2D; // 0x1E: coopLaunch carries the host's loc_language; 0x1F: and the checkpoint to continue from;
		                               // 0x20: coopConnect carries the hash of the mod's script and patch files (CoopScripts::FilesHash);
		                               // 0x21: coopLaunch carries the playthrough the session saves into (Coop::SetPlaythrough);
		                               // 0x22: usercmds as the bytes that changed (PutCmds); 0x23: the partner's input carries its
		                               // press counts (SendInput, InjectPresses); 0x24: a link test before the level (coopAccept's
		                               // 4th field, test packets [proto][2], coopBwRes, coopLaunch's 9th and 10th fields: LinkTestSend);
		                               // 0x25: coopLaunch's 11th field, the host's friendly fire (Coop::SetFriendlyFire), 12th..14th:
		                               // the session options (fall damage, jump height, gravity: ApplySessionOptions);
		                               // 0x26: 15th, what a bleed-out does (CoopNet::Respawn); 0x27: the host's restart goes through
		                               // the frames (cooprestart), the seed grows with each level life, 10 bodies on both PCs;
		                               // 0x28: the host's sv_cheats goes through the frames (coopcheats); 0x29: each player's
		                               // commands meet the other's body where that player's PC drew it (ExecuteInputs, coop_net_rewind);
		                               // 0x2A: coopDesync carries the frames that agreed before it, coopresync the desync's tick,
		                               // coopMapFiles (CoopMapCheck) and coopNetNote (ShowNote); 0x2B: coopConnect's 3rd field, the
		                               // looks add-on's fingerprint; coopLaunch's 16th..22nd, the host's Change of looks and the
		                               // choice the session starts with (CoopLooks::SessionStart: six models); 0x2C: coopConnect's
		                               // 4th and 5th fields, the mod's version (CoopNet::Version) and the lobby's key (sessionKey);
		                               // coopLaunch's 23rd, the host's coop_net_rewind; coopHb names the session (FollowPort);
		                               // 0x2D: a frame carries the sum of the scripts' dvar reads (Frame::dv)
		constexpr int USERCMD = 0x38;
		constexpr int TICK = 50;
		constexpr DWORD CL_CMDS = 0x868734;       // usercmd_s cl.cmds[64]
		constexpr DWORD CL_CMDNUMBER = 0x869534;
		constexpr DWORD CL_CMDACK = 0x869538;
		constexpr DWORD CL_RELSEQ = 0x819678;     // client reliable commands (client -> server)
		constexpr DWORD CL_RELACK = 0x81967C;
		constexpr DWORD ClientCommand_f = 0x4AD860; // player 1 (entity 0) only
		constexpr DWORD HandOver_f = 0x4403F0;
		constexpr DWORD LEVEL_TIME = 0xE18E50;
		constexpr DWORD STEP_ACCUM = 0x14B10FC;
		constexpr DWORD HOLDRAND = 0x6DDAAC;
		// The host holds at MAX_BEHIND unacked frames until fewer than MIN_BEHIND are. Unacked frames are about the round trip
		// over 50 ms: 10 (as first) held the game at a 500 ms round trip, the relay's hell profile (200 +-150 ms each way, 8 %
		// loss) ran at 88 % with 44 holds, and an owner's session with a friend was much like it (87 %, 6 December). 40 = 2 s.
		constexpr int MAX_BEHIND = 40;
		constexpr int MIN_BEHIND = 30;
		constexpr int MAX_CMDS_PER_BLOCK = 8;
		constexpr int MAX_PACKET = 1400;
		constexpr size_t FRESH_PACKETS = 2; // host: a new frame goes out with the unacked ones before it, in this many packets

		using Cmd = std::array<std::uint8_t, USERCMD>;

		struct Frame
		{
			int time = 0;
			std::uint32_t hash = 0;
			std::uint32_t dv = 0;          // the sum of the scripts' dvar reads before this tick (protocol 0x2D; RecTick::dvSum)
			std::vector<Cmd> cmds[2];
			std::vector<std::pair<int, std::string>> rel[2]; // reliable client commands (seq, text): menu responses, cheats
			std::vector<std::uint8_t> bytes;
			ULONGLONG sentAt = 0;          // host: last time it went out
		};

		constexpr int MAX_REL_PER_BLOCK = 16;
		constexpr int MAX_REL_TEXT = 1000;
		// A frame's reliable commands fill what the frame's commands leave of one packet (header 7, length 2): 16 of them of 1000
		// bytes for each player made a frame of 32 KB, sent as 23 IP fragments that a lossy link rarely got all of, and the frame
		// was sent again and again while the game waited for it. Those that do not fit go in the next frames.
		constexpr size_t FRAME_BYTES_MAX = MAX_PACKET - 7 - 2;

		SOCKET sock = INVALID_SOCKET;
		sockaddr_in peer{};
		bool havePeer = false;
		int role = CoopNet::ROLE_OFF;
		bool accepted = false;      // partner: coopAccept seen
		bool launched = false;      // a session map was launched (Active)
		bool partnerLoaded = false; // host: coopLoaded received
		bool hostSawFrames = false; // partner: first frame received (stops coopLoaded)
		int seed = 0;
		std::uint32_t serverId = 0;
		std::uint32_t levelEpoch = 0; // level lives in this session (launch, death reload, save load): both PCs count the same
		std::uint32_t LifeId() { return serverId + levelEpoch; }
		// player 1's death reload (loadgame_continue) by simulation time: reloadTick = death + g_deathDelay on both PCs
		int reloadTick = 0;
		bool reloadPending = false;   // stepper held until the reload runs
		ULONGLONG reloadPendingSince = 0;

		std::string pendingCmd = "loadgame_continue\n"; // the level command of reloadTick (death reload, level exit)
		bool ownReload = false; // the session itself queued a level command: RestartCommand_Hook lets it run
		// this level life began with a level restart (not a checkpoint): the host says so in coopMap, for a partner who missed it
		bool restartQueued = false, lifeRestarted = false, hostLifeRestarted = false;
		std::string hostMap;                     // partner: map of the host's newest level life (coopMap)
		std::uint32_t hostMapLife = 0;           // that level life's number in this session (levelEpoch there); 0 = not heard yet
		ULONGLONG hostMapSeen = 0;

		// ---- both PCs hold the same checkpoint (MW2 Enhanced's saves.c: "mw2coop_cp", and its checkpoint that leads to the failure)
		// A failed mission and the pause menu's "Last Checkpoint" make each PC load its own copy of the last checkpoint. A PC that
		// has not that copy (its save failed, the file is gone) loads another state, and the two games differ from the load on. When
		// such a reload is armed each PC says through the frames which checkpoint it holds ("coopckpt <tag>", "-" for none): both
		// PCs read both answers at the same ticks, so at the reload's tick both decide the same without a message of its own:
		// tags that differ -> both restart the level at its start point (MW2's host decides and tells the client three times).
		// A checkpoint that leads straight back to the failure (taken a moment before a timer ran out): the second failure at the
		// same level time after loading the same checkpoint restarts the level too (MW2: twelve loads in a row, 2026-11-18).
		std::string heldTag[2];
		bool heldKnown[2] = {};
		bool heldAsked = false;
		int failTick = 0;     // the level time at which a failure armed the reload (0: the reload is not a failure's)
		int lastFailTick = 0; // ... of the failure whose reload loaded lastFailTag
		std::string lastFailTag;
		Game::dvar_s* coop_qa_faketag = nullptr;
		Game::dvar_s* coop_qa_noguard = nullptr;
		Game::dvar_s* coop_qa_loaddelay = nullptr;
		Game::dvar_s* coop_qa_loadwait = nullptr;

		bool QaSwitch(const Game::dvar_s* d)
		{
			char qa[8];
			return d && d->current.enabled && GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa));
		}

		void SayHeld()
		{
			heldKnown[0] = heldKnown[1] = false;
			heldAsked = true;
			Coop::Progress own;
			std::string tag = "-";
			if (QaSwitch(coop_qa_faketag))
				tag = "qa_fake"; // (QA: this PC's checkpoint is another one)
			else if (Coop::ReadProgress(own) && !own.tag.empty() && own.tag.find(' ') == std::string::npos
				&& GetFileAttributesA(Coop::CheckpointFile(own).c_str()) != INVALID_FILE_ATTRIBUTES)
				tag = own.tag;
			Coop::Log("net: this PC's checkpoint for the reload: %s", tag.c_str());
			Command::Execute(Utils::String::VA("coopckpt %s", tag.c_str()), false); // (an unknown command: sent as this client's command)
		}

		// A checkpoint that leads straight to the failure (MW2 Enhanced saves.c, 2026-11-18: a checkpoint taken a moment after the
		// control room's explosives were hit; every load of it exploded again). MW2's rule is "the second failure at the same game
		// time after loading the same checkpoint". Here it also has to come within DOOM_AFTER of the load: a level's timer that
		// runs out fails at the same game time on every try too, and those tries are the players' to lose (Mile High Club saves at
		// the start of its 5 s hostage timer: two slow shots in a row must not start the level again). The time is counted from
		// the level life's first tick, not from the checkpoint's tag: a save holds the moment it was begun, its tag the moment it
		// was committed (up to seconds later, and after a load the level time is the earlier one).
		constexpr int DOOM_AFTER = 2000, DOOM_SAME = 300;
		int lifeFirstTick = -1;                      // this level life's first tick in the session's frames (StateHash), the same on both PCs
		int splitPrevTime = -1, splitLifeStart = -1; // the split screen: the level time where this level life began (HandOver1)

		// a checkpoint's level time from its tag (<map>_<level time>, maps/_coop_saves.gsc committed()); -1 without one
		int TagTime(const std::string& tag)
		{
			const size_t at = tag.rfind('_');
			if (at == std::string::npos || at + 1 >= tag.size() || !std::isdigit(static_cast<unsigned char>(tag[at + 1])))
				return -1;
			return std::atoi(tag.c_str() + at + 1);
		}

		bool Doomed(const std::string& tag, int fail, int lastFail, const std::string& lastTag, int lifeStart)
		{
			return lastFail && std::abs(fail - lastFail) < DOOM_SAME && tag == lastTag && lifeStart >= 0 && fail >= lifeStart
				&& fail - lifeStart <= DOOM_AFTER;
		}

		// at the reload's tick, on both PCs from the same frames: load the checkpoint, or restart the level
		void DecideReload()
		{
			const int fail = failTick;
			const bool asked = heldAsked;
			failTick = 0;
			heldAsked = false;
			if (pendingCmd != "loadgame_continue\n" || !asked || QaSwitch(coop_qa_noguard))
				return;
			if (heldKnown[0] && heldKnown[1] && heldTag[0] != heldTag[1])
			{
				Coop::Log("net: the checkpoints differ (host %s, partner %s): both PCs restart the level at its start point", heldTag[0].c_str(),
					heldTag[1].c_str());
				CoopChat::LocalLine(CoopTexts::Game("T_NET_CKPT_DIFFER"));
				pendingCmd = "fast_restart\n";
				lastFailTick = 0;
				return;
			}
			if (!heldKnown[0] || !heldKnown[1])
				Coop::Log("net: the reload at tick %d: the %s checkpoint is not known (no answer in the frames up to it): loaded as it is", reloadTick,
					!heldKnown[0] && !heldKnown[1] ? "two PCs'" : !heldKnown[0] ? "host's" : "partner's");
			if (!fail)
				return;
			const std::string tag = heldKnown[0] ? heldTag[0] : heldKnown[1] ? heldTag[1] : "?";
			if (Doomed(tag, fail, lastFailTick, lastFailTag, lifeFirstTick))
			{
				Coop::Log("net: the mission failed again at the same moment (level time %d, before it %d), %d ms after the checkpoint %s was "
					"loaded: the checkpoint leads to the failure, both PCs restart the level at its start point", fail, lastFailTick,
					fail - lifeFirstTick, tag.c_str());
				CoopChat::LocalLine(CoopTexts::Game("T_NET_CKPT_DOOMED"));
				pendingCmd = "fast_restart\n";
				lastFailTick = 0;
				return;
			}
			lastFailTick = fail;
			lastFailTag = tag;
		}

		void QueueReload(bool decide = true)
		{
			if (decide)
				DecideReload();
			else
				failTick = 0, heldAsked = false;
			if (pendingCmd.find("_restart") != std::string::npos)
				lastFailTick = 0; // (a level started again has other checkpoints)
			Coop::Log("net: level command at tick %d: %s", reloadTick, pendingCmd.c_str());
			reloadTick = 0;
			reloadPending = false;
			ownReload = true;
			restartQueued = pendingCmd.find("_restart") != std::string::npos;
			Game::Cbuf_AddText(0, pendingCmd.c_str());
			pendingCmd = "loadgame_continue\n";
		}
		ULONGLONG notRunningSince = 0;
		std::string mapName;
		// continue from a co-op checkpoint (save\coop\<playthrough>\progress.txt, Coop.cpp coopcheckpoint; MW2 Enhanced's snapshot
		// tags): the save both PCs load instead of the map's start ("" = the start), relative to save\coop ("<key>/<save>"), and its
		// tag <map>_<level time>; coopLaunch carries both, and the playthrough the session saves into (Coop::Playthrough)
		std::string loadSave;
		std::string loadTag;
		ULONGLONG roleSince = 0;    // coop_host / coop_connect: before the level, the wait for the other PC ends after PRELAUNCH_*
		ULONGLONG lastRecv = 0, lastConnectSend = 0, lastLaunchSend = 0, lastInputSend = 0, lastResend = 0, lastStatus = 0;

		// The mod's version at a join (MW2 Enhanced's modver.c: "players with different versions of the mod joined each other
		// without a word, and their games went apart from the first frame or later"). PROTOCOL is changed by hand and the files'
		// hash covers the scripts and patches only: two builds with the same number and files but other code joined. The joining
		// PC sends its build's version in coopConnect (and in the lobby's coopJoin); the host takes the same version only and
		// answers another one with its own, so the joining PC can say which version the host has. The host's coop_version_check 0
		// lets in every version whose protocol and files match (MW2's [network] version_check).
		Game::dvar_s* coop_version_check = nullptr;
		Game::dvar_s* coop_qa_version = nullptr;

		// a version as a word of [A-Za-z0-9._-], at most 47 characters (what goes into a packet and a menu line)
		std::string VersionWord(const std::string& v)
		{
			std::string out;
			for (const char c : v)
			{
				if (out.size() < 47 && ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
					out += c;
			}
			return out;
		}

		// The session of a lobby takes the lobby's player only (MW2 Enhanced's access.c checks the password and the friend on the
		// connect itself). The lobby asked for the password, but the session then took the first coopConnect that passed the file
		// checks, from any address: a third PC with the same mod got in before the partner, who was then told the game is full.
		// The host's lobby makes a key at Start (64 random bits) and gives it to its player in coopGo; the partner's coopConnect
		// carries it, and the host refuses a connect without it (coopReject COOP_NOTINVITED). A session set up from the console
		// (coop_host without a lobby) has no key and takes any player, as before.
		std::string pendingKey;      // CoopNet::SetSessionKey: for the next coop_host / coop_connect
		ULONGLONG pendingKeyAt = 0;
		std::string sessionKey;      // this session's ("" = none: the host takes any player)
		int refusedConnects = 0;     // host: connects refused for the key (logged up to 10 a session)

		std::string TakeSessionKey()
		{
			std::string key;
			if (GetTickCount64() - pendingKeyAt < 10000)
				key = pendingKey;
			pendingKey.clear();
			return key;
		}

		std::map<int, Frame> frames;  // host: sent, unacked; partner: received, not executed
		int partnerAck = 0;           // host: newest contiguous frame time the partner holds
		bool hostHolding = false;
		std::vector<Cmd> partnerQueue; // host: partner cmds not yet in a frame
		int partnerQueuedTime = INT_MIN;
		int lastLocalCmd = 0;          // cl.cmdNumber already taken from the local client
		int lastSentCmd = 0;           // partner: cl.cmdNumber already sent to the host
		// Presses (down edges) of each button bit: counted over each PC's own commands (CountMade) and over each player's commands
		// in frames that run (InjectPresses). Lost: while the partner waits for a frame its game time stands, so all its commands
		// of the wait carry one serverTime and only the first runs (the host keeps a newer serverTime only; ExecuteInputs too);
		// and a loss burst longer than the 8 commands a packet holds. On the relay's hell profile 2-8 of 40 clicks of player 2
		// ran (8 December). The host adds the missing presses to the next commands that run, on both PCs alike (they are in the frame).
		int madePresses[32] = {};      // this PC: presses in its own commands this level life
		int madeCmd = 0, madeButtons = 0; // this PC: cl.cmdNumber counted up to, and its buttons
		int partnerPresses[32] = {};   // host: the partner's madePresses, newest of those it sent
		int framedPresses[2][32] = {}; // host: presses in each player's commands in frames that run
		int framedButtons[2] = {};     // host: buttons of each player's last command in a frame that runs
		int framedTime[2] = { INT_MIN, INT_MIN }; // host: its serverTime (an older or equal one does not run: ExecuteInputs)
		int injected = 0;              // host: presses added (InjectPresses)
		// This PC's newest usercmd while it still takes in newer ones (CoopNet::NewCommand); 0 = none open. Presses of the commands
		// as the client made them, of those that stay in its ring, and how many of the first the second do not have.
		Game::dvar_s* coop_net_merge = nullptr;
		constexpr int CMD_MSEC = 16;
		constexpr int MAX_QUEUED_CMDS = 48; // host: the partner's commands waiting for a frame (over 0.75 s of them); more: folded
		int openCmd = 0;
		bool mergeStarted = false;
		int rawButtons = 0, keptButtons = 0;
		int rawPresses[32] = {}, keptPresses[32] = {}, mergedPresses[32] = {};
		// this PC's own player as its client predicts him, for the status line: times the host's frames put him elsewhere
		// (CG_PredictPlayerState, cg.predictedErrorTime / predictedError) and how far
		int predictionMisses = 0, predictionMissTime = 0;
		float predictionMissMax = 0, predictionMissSum = 0;
		// the first misses of each status period in detail (LogMiss): what the player did and how far back the client predicted
		int missDetails = 0;
		// partner: its own commands that ran here (ExecuteInputs) against its ring: run, made but never run (and the game time
		// they covered), run with other bytes than it predicted with (CheckOwnCmd)
		int ownRun = 0, ownLost = 0, ownLostMs = 0, ownChanged = 0, ownLogged = 0;
		// partner: what its cgame predicted for each of its command times (NewCommand, newest prediction kept), compared with where
		// the command put its player when it ran here (CompareOwnRun): which command first went elsewhere, and in what
		struct PredictedState
		{
			float origin[3];
			float velocity[3];
			int pm_flags;
			int pm_time;
			int groundEntityNum;
			int speed;
			float yaw;
		};
		struct Predicted
		{
			int time = 0;
			PredictedState ps;
		};
		std::array<Predicted, 128> predicted{};
		int ownDiverged = 0, ownDivergedFirst = 0, divergeLogged = 0;
		int rewinds = 0; // the other player's body put where a player's PC showed it for his commands (ExecuteInputs)
		// test: the other player's body where this PC's cgame last had it (cg_entities 0x72B6E8, 0x180 each: pose.origin +0x14, the
		// point its prediction collides with) against where this PC's commands then met it
		float cgOtherPose[3] = {};
		int poseFrames = 0;
		float poseDiffMax = 0, poseDiffSum = 0;
		bool lastOwnMatched = true;
		constexpr int MISS_DETAIL_MAX = 8;
		constexpr float MISS_DETAIL_UNITS = 2.0f;
		int ignoredOOB = 0;            // co-op messages from an address not the other PC's (HandleOOB; logged up to 10 a level life)
		constexpr int MAX_PRESS_DEBT = 16; // presses still to add per button bit at most (more: dropped, not a burst of them)
		// presses of the attack button (status line): made on this PC, and run by the frames for each player
		int localPresses = 0, localCounted = 0, execPresses[2] = {};
		int lockTrace[2] = {}; // commands still traced after a press with a lock-on weapon (the press loop)
		bool localDown = false, execDown[2] = {};
		std::vector<std::pair<int, std::string>> partnerRelQueue; // host: partner's reliable commands not yet in a frame
		int partnerRelQueued = INT_MIN;
		int execRelSeq[2] = { INT_MIN, INT_MIN }; // newest reliable command executed per player
		int lastExecuted = 0;          // partner: newest executed frame time
		int hashOk = 0, hashBad = 0, firstBad = -1, missing = 0;
		int lifeOk = 0;                // partner: frames whose hashes agreed in this level life
		int firstAgreed = -1;          // ... before its first difference (coopDesync)
		ULONGLONG lastDesyncSend = 0;  // partner: the report goes again every 15 s while the games differ
		bool resyncWatch = false;      // a resync was armed: the partner says when the hashes agree again after the load
		int snapshotOffset = 0;        // added to ECX for SV_BuildAndSendClientSnapshot (0 or one client_t)
		int snapshotCalls = 0, snapshotShifted = 0;

		// briefing (pregame menu with the level film; the world is paused until UI_PlayerStart 0x565330 closes it)
		bool localBriefDone = false;   // this PC's pregame closed (film over, skipped, or no film)
		bool peerBriefDone = false;    // the other PC's
		ULONGLONG lastBriefSend = 0;
		ULONGLONG lastTickTime = 0;    // real time of the last executed tick (waiting text)
		constexpr ULONGLONG WAIT_TEXT_AFTER = 1000; // the waiting text comes after a second without a tick
		ULONGLONG waitTick = 0, waitDrawn = 0, waitReal = 0; // the tick time last seen, the last overlay frame, the wait so far
		ULONGLONG waitTextSince = 0, waitTextMs = 0; // the waiting text on screen: since when, how long in this status period
		int waitTextTimes = 0;
		bool wasRunning = false;       // the session level was running (to notice a local disconnect)
		char dropMessage[256] = {};    // set -> Com_Error(ERR_DROP) at the next stepper call
		constexpr DWORD UI_PlayerStart_f = 0x565330;
		constexpr DWORD UI_MENU_TYPE = 0x1E209B4; // g_currentMenuType, 5 = UIMENU_PREGAME
		constexpr int HOST_TIMEOUT = 10000;       // IW4 coop_hosttimeout
		constexpr int PRELAUNCH_SILENT = 45000;   // before the level: the other PC heard from no more (or never, a wrong address)
		constexpr int PRELAUNCH_ALONE = 60000;    // before the level: the host still without a partner

		Game::dvar_s* coop_port = nullptr;
		Game::dvar_s* coop_localbot = nullptr;
		Game::dvar_s* coop_localbotfire = nullptr;
		Game::dvar_s* coop_testgod = nullptr;

		int LevelTime()
		{
			return *reinterpret_cast<int*>(LEVEL_TIME);
		}

		// Tick the next server step executes: the stepper first runs SV_PreFrame (level.time += 50) when no frame is prepared
		// (0x14C30AC == 0, e.g. right after a load, where the last run frame was G_LoadLevel's). A prepared frame may also have
		// run already (0x14B110C), with only its snapshot left to hand over: the command buffer runs it before a server command
		// (SV_WaitServer, inlined at 0x5314C0 and 0x5305DC), and the stepper then marks it prepared again (14C30AC = 1) without
		// level.time += 50. Taken for a frame still to run, the partner waited for good for one it had already used up (any
		// server command on his PC: the pause menu's difficulty or restart rows).
		int NextTick()
		{
			const bool prepared = *reinterpret_cast<int*>(0x14C30AC) != 0, ran = *reinterpret_cast<int*>(0x14B110C) != 0;
			return LevelTime() + (prepared && !ran ? 0 : TICK);
		}

		bool LevelRunning()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			return running && running->current.enabled;
		}

		const char* Addr(const sockaddr_in& a)
		{
			static char buf[64];
			snprintf(buf, sizeof(buf), "%s:%d", inet_ntoa(a.sin_addr), ntohs(a.sin_port));
			return buf;
		}

		bool Open(int port)
		{
			if (sock != INVALID_SOCKET)
				return true;
			WSADATA wsa;
			WSAStartup(MAKEWORD(2, 2), &wsa);
			sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			if (sock == INVALID_SOCKET)
			{
				Coop::Log("net: socket failed %d", WSAGetLastError());
				return false;
			}
			u_long nb = 1;
			ioctlsocket(sock, FIONBIO, &nb);
			int buf = 1 << 20;
			setsockopt(sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<char*>(&buf), sizeof(buf));
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_addr.s_addr = htonl(INADDR_ANY);
			a.sin_port = htons(static_cast<u_short>(port));
			if (bind(sock, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == SOCKET_ERROR)
			{
				Coop::Log("net: bind to port %d failed %d", port, WSAGetLastError());
				closesocket(sock);
				sock = INVALID_SOCKET;
				return false;
			}
			sockaddr_in b{};
			int bl = sizeof(b);
			getsockname(sock, reinterpret_cast<sockaddr*>(&b), &bl);
			Coop::Log("net: UDP socket on port %d", ntohs(b.sin_port));
			return true;
		}

		void Close()
		{
			if (sock != INVALID_SOCKET)
				closesocket(sock);
			sock = INVALID_SOCKET;
		}

		Game::dvar_s* coop_droptest = nullptr;
		std::uint32_t dropRng = 12345;
		int droppedPackets = 0, sentPackets = 0;
		// link figures for the status line (each 2 s, then reset): bytes both ways, coopRtt round trip (includes both PCs' frame
		// times), this PC's frames and longest frame, the host's time held; and the other PC's own (coopStat), so one PC's log
		// tells a slow network from a slow PC (an owner's first two-PC session ran at 27-75 % speed, 6 December, cause unknown)
		std::uint64_t sentBytes = 0, recvBytes = 0;
		int rttMax = -1;
		int srtt = 0, rttVar = 0; // smoothed coopRtt round trip and its deviation (host: ResendAfter)
		ULONGLONG rttFrom = 0;     // since when both PCs run the level (round trip samples from then on)
		int pumpFrames = 0;
		ULONGLONG lastPump = 0, longestFrame = 0, heldMs = 0, holdSince = 0;
		ULONGLONG waitSince = 0, waitMax = 0; // partner: longest time with no frame to run (the picture stands, then catches up)
		ULONGLONG waitTotal = 0;              // and all of it
		int waits = 0, jumpMax = 0;           // how often (over 60 ms), and the most game time one engine frame ran

		// Partner: the picture on a link with jitter and bursts of loss (PlayoutCap). Frames held above a cushion are run a little
		// faster than real time, not all at once; the cushion grows by what the waits take while they keep coming.
		Game::dvar_s* coop_net_smooth = nullptr;
		constexpr int CUSHION = 2 * TICK;        // always kept (one wait less for every late packet)
		constexpr int BUFFER_MAX = 4 * TICK;     // the most the waits add to it: the world is shown that much later
		constexpr int BUFFER_DECAY = 10;         // ms taken off it each second without waits
		constexpr ULONGLONG WAITS_TOGETHER = 10000; // a wait alone (the host's PC loading something) adds nothing: one after another within this time
		constexpr int SNAP_BEHIND = 1500;        // farther behind than this: the rest at once, as IW4
		constexpr float CATCHUP_MS = 400.0f;     // behind by this much: twice the speed; less behind, less of it (at least 1.1)
		constexpr float SLOWDOWN_MS = 300.0f;    // more than a tick short of the cushion: slower, down to half the speed, so that a
		                                         // late packet makes the game slow for a moment rather than stand
		float bufferMs = 0, catchUpCarry = 0;
		ULONGLONG lastWaitEnd = 0, bufferAt = 0;
		bool silentSaid = false;       // "no sign of your partner for N s" is up (MW2 Enhanced's netwatch NOTE_SILENT)
		int silentSecs = 0;
		ULONGLONG silentNext = 0;
		ULONGLONG silentFrom = 0;      // the last packet before the silence
		ULONGLONG cutUntil = 0; // QA coop_qa_cut: all co-op traffic of this PC (session and lobby, both ways) is lost until then

		void SendRaw(const void* data, int len)
		{
			if (sock == INVALID_SOCKET || !havePeer)
				return;
			sentPackets++;
			if (CoopNet::LinkCut())
				return;
			// test: lose this share of the outgoing game packets (not OOB handshake text), own RNG (never the game's)
			if (coop_droptest && coop_droptest->current.integer > 0 && static_cast<const std::uint8_t*>(data)[0] == PROTOCOL)
			{
				dropRng = dropRng * 1103515245u + 12345u;
				if (static_cast<int>((dropRng >> 16) % 100) < coop_droptest->current.integer)
				{
					droppedPackets++;
					return;
				}
			}
			if (CoopSteam::IsVirtual(peer)) // (a Steam friend's address: through Steam's session channel, CoopSteam.cpp)
				CoopSteam::Send(CoopSteam::SESSION, peer, data, len);
			else if (!CoopSteam::NoDirect())
				sendto(sock, static_cast<const char*>(data), len, 0, reinterpret_cast<const sockaddr*>(&peer), sizeof(peer));
			sentBytes += static_cast<unsigned>(len);
		}

		void SendOOB(const std::string& text)
		{
			std::string p = "\xff\xff\xff\xff" + text;
			SendRaw(p.data(), static_cast<int>(p.size()));
		}

		// Link test before a session's level (MW2 does one: iw4sp 0x1400d6590, "bwres"). For BW_MS both PCs send the other packets
		// of random bytes (the host BW_HOST_BYTES, the partner BW_PARTNER_BYTES, spread over that time); each counts what arrives in
		// BW_MS from the first of them, so it knows the other PC's upload towards it. The host waits for the partner's count
		// (coopBwRes, BW_WAIT at most), launches the level and tells the partner the host's count (coopLaunch). Both log the counts.
		// Send limits, only with coop_linklimits 1 on the host (off by default, see below), for a link under BW_SLOW of the test:
		// - the host's frame resends get a byte budget (BW_SHARE of its upload, BW_BURST_MS of it saved up at most); new frames
		//   always go out as before (FRESH_PACKETS: they also heal short losses). (First try: new frames in one packet below
		//   56 kB/s and a 250 ms burst: through the relay's hell profile, whose loss alone brings the test to 314 of 512 kbit/s,
		//   the host held 0.6-1.4 s in each of 4 runs and the partner waited up to 1.6-2.4 s; none of 3 runs without limits held.)
		// - the partner's input goes out less often (BW_INPUT_SHARE of its upload: every 10 ms up to every 50 ms).
		// Off by default: no QA run showed a gain. Through hell the partner waited up to 0.8-1.0 s with these limits, 0.7-0.9 s
		// without (3 + 3 runs), and with a 256 kbit/s lossy link (bad_wifi) they changed nothing (2 + 2 runs).
		// coop_linktest 0 on the host: no test.
		constexpr int BW_MS = 500;
		constexpr size_t BW_HOST_BYTES = 128 * 1024;   // ~2 Mbit/s at most: above what the host's frames take at worst (~1.5)
		constexpr size_t BW_PARTNER_BYTES = 32 * 1024; // ~512 kbit/s at most: the partner's input takes ~200 at most
		constexpr int BW_PACKET = 1200;
		constexpr int BW_WAIT = 3000;
		constexpr int UDP_OVERHEAD = 28;               // IPv4 + UDP header bytes of a packet (in the test's counts and the budgets)
		constexpr double BW_SLOW = 0.5, BW_SHARE = 0.7, BW_INPUT_SHARE = 0.5;
		constexpr int BW_BURST_MS = 1000;
		Game::dvar_s* coop_linktest = nullptr;
		Game::dvar_s* coop_linklimits = nullptr;
		bool linkLimits = false;    // the send limits are on in this session (host: coop_linklimits; partner: coopLaunch's 10th field)
		int bwPhase = 0;            // 0 no test, 1 running, 2 over
		ULONGLONG bwStart = 0;      // this PC's test packets: since then
		size_t bwSent = 0;          // their bytes so far (with UDP_OVERHEAD)
		size_t bwGot = 0;           // bytes of the other PC's test packets after the first of them
		ULONGLONG bwGotFirst = 0;   // that first one's arrival
		int bwDown = 0;             // bits/s from the other PC to this one (this PC's count), 0 = not known
		int bwUp = 0;               // bits/s from this PC to the other (the other PC's count: coopBwRes, coopLaunch), 0 = not known
		ULONGLONG lastBwRes = 0;
		std::uint32_t bwRng = 0x9E3779B9u; // own generator for the random bytes (never the game's: both PCs must keep it equal)
		int hostUpBudget = 0;       // host: bytes a second its frame packets may take (0: no limit)
		double sendTokens = 0;      // host: bytes of the budget left (refilled with time, BW_BURST_MS of it at most)
		ULONGLONG tokensAt = 0;
		int inputBudget = 0;        // partner: bytes a second its input packets may take (0: one every 10 ms)
		double inputAvg = 0;        // partner: average input packet (with UDP_OVERHEAD)

		void ResetLinkTest()
		{
			bwPhase = 0;
			bwStart = bwGotFirst = lastBwRes = tokensAt = 0;
			bwSent = bwGot = 0;
			bwDown = bwUp = 0;
			hostUpBudget = inputBudget = 0;
			linkLimits = false;
			sendTokens = inputAvg = 0;
		}

		void StartLinkTest(const char* with)
		{
			ResetLinkTest();
			bwPhase = 1;
			bwStart = GetTickCount64();
			Coop::Log("net: link test with the %s (%d ms)", with, BW_MS);
		}

		// this PC's test packets due by now ([proto][2][random bytes]), total bytes over BW_MS
		void LinkTestSend(size_t total, ULONGLONG now)
		{
			const ULONGLONG elapsed = now - bwStart;
			const size_t due = elapsed >= static_cast<ULONGLONG>(BW_MS) ? total : static_cast<size_t>(total * elapsed / BW_MS);
			std::vector<std::uint8_t> pkt(BW_PACKET);
			while (bwSent < due && sock != INVALID_SOCKET && havePeer)
			{
				pkt[0] = static_cast<std::uint8_t>(PROTOCOL);
				pkt[1] = 2;
				for (size_t i = 2; i < pkt.size(); i++)
				{
					bwRng ^= bwRng << 13;
					bwRng ^= bwRng >> 17;
					bwRng ^= bwRng << 5;
					pkt[i] = static_cast<std::uint8_t>(bwRng);
				}
				SendRaw(pkt.data(), static_cast<int>(pkt.size()));
				bwSent += pkt.size() + UDP_OVERHEAD;
			}
		}

		// a test packet of the other PC arrived (HandleBinary)
		void LinkTestGot(int len)
		{
			if (bwPhase != 1 || bwDown)
				return;
			if (!bwGotFirst)
				bwGotFirst = GetTickCount64();
			else
				bwGot += static_cast<size_t>(len) + UDP_OVERHEAD;
		}

		// BW_MS after the other PC's first test packet: what arrived since, as bits a second
		void LinkTestCount(ULONGLONG now, const char* from)
		{
			if (bwPhase != 1 || bwDown || !bwGotFirst || now - bwGotFirst < static_cast<ULONGLONG>(BW_MS))
				return;
			bwDown = std::max(1, static_cast<int>(static_cast<unsigned long long>(bwGot) * 8000ull / (now - bwGotFirst)));
			Coop::Log("net: link test: %s -> this PC %d kbit/s", from, bwDown / 1000);
		}

		// host: the budget of its frame packets from the partner's count of this PC's upload (bwUp)
		void ApplyHostLimits()
		{
			sentBytes = recvBytes = 0; // (the test's packets are not the session's traffic: the status line's kB/s)
			const double cap = BW_HOST_BYTES * 8000.0 / BW_MS;
			linkLimits = coop_linklimits && coop_linklimits->current.enabled;
			const bool slow = bwUp > 0 && bwUp < cap * BW_SLOW;
			if (slow && linkLimits)
			{
				hostUpBudget = static_cast<int>(bwUp / 8.0 * BW_SHARE);
				sendTokens = hostUpBudget * BW_BURST_MS / 1000.0;
			}
			Coop::Log("net: link test over: this PC -> partner %s kbit/s, partner -> this PC %s kbit/s: %s",
				bwUp ? std::to_string(bwUp / 1000).c_str() : "unknown", bwDown ? std::to_string(bwDown / 1000).c_str() : "unknown",
				hostUpBudget ? Utils::String::VA("frame resends up to %d kB/s", hostUpBudget / 1024)
					: slow ? "slow link, send limits off (coop_linklimits 0)" : "no send limits");
		}

		// partner: how often its input may go out, from the host's count of this PC's upload (bwUp)
		void ApplyInputLimit()
		{
			sentBytes = recvBytes = 0; // (as ApplyHostLimits)
			const double cap = BW_PARTNER_BYTES * 8000.0 / BW_MS;
			const bool slow = bwUp > 0 && bwUp < cap * BW_SLOW;
			if (slow && linkLimits)
				inputBudget = static_cast<int>(bwUp / 8.0 * BW_INPUT_SHARE);
			Coop::Log("net: link test over: this PC -> host %s kbit/s, host -> this PC %s kbit/s: %s",
				bwUp ? std::to_string(bwUp / 1000).c_str() : "unknown", bwDown ? std::to_string(bwDown / 1000).c_str() : "unknown",
				inputBudget ? Utils::String::VA("input up to %d B/s (every 10-50 ms)", inputBudget)
					: slow ? "slow link, send limits off (the host's coop_linklimits 0)" : "no send limits");
		}

		// partner: ms between input packets
		int InputEvery()
		{
			if (!inputBudget || inputAvg <= 0)
				return 10;
			return std::clamp(static_cast<int>(std::ceil(1000.0 * inputAvg / inputBudget)), 10, 50);
		}

		void ResetSession()
		{
			frames.clear();
			partnerQueue.clear();
			partnerQueuedTime = INT_MIN;
			partnerAck = 0;
			hostHolding = false;
			partnerLoaded = false;
			hostSawFrames = false;
			lastExecuted = 0;
			hashOk = hashBad = missing = 0;
			firstBad = -1;
			lifeOk = 0;
			firstAgreed = -1;
			lastDesyncSend = 0;
			resyncWatch = false;
			silentSaid = false;
			CoopMapCheck::Reset();
			lastLocalCmd = *reinterpret_cast<int*>(CL_CMDNUMBER);
			lastSentCmd = localCounted = lastLocalCmd;
			localPresses = execPresses[0] = execPresses[1] = 0;
			localDown = execDown[0] = execDown[1] = false;
			openCmd = 0;
			mergeStarted = false;
			std::fill(std::begin(mergedPresses), std::end(mergedPresses), 0);
			heldMs = 0;
			srtt = rttVar = 0;
			std::fill(std::begin(madePresses), std::end(madePresses), 0);
			std::fill(std::begin(partnerPresses), std::end(partnerPresses), 0);
			std::fill(&framedPresses[0][0], &framedPresses[0][0] + 64, 0);
			madeCmd = lastLocalCmd - MAX_CMDS_PER_BLOCK; // the first input packet carries up to 8 commands from before: count those too
			madeButtons = framedButtons[0] = framedButtons[1] = injected = 0;
			framedTime[0] = framedTime[1] = INT_MIN;
			ignoredOOB = 0;
			partnerRelQueue.clear();
			partnerRelQueued = INT_MIN;
			execRelSeq[0] = execRelSeq[1] = INT_MIN;
			*reinterpret_cast<int*>(CL_RELACK) = *reinterpret_cast<int*>(CL_RELSEQ); // commands from before the session are dropped
			localBriefDone = peerBriefDone = false;
			lastBriefSend = lastTickTime = 0;
			wasRunning = false;
			// the host's map of the session before: kept, it was taken for a newer level life of this session whenever that session's
			// id was the larger number, and 3 s in the partner's PC loaded the old mission (issue 1, "different missions")
			hostMap.clear();
			hostMapLife = 0;
			hostMapSeen = 0;
			restartQueued = lifeRestarted = hostLifeRestarted = false;
		}

		// ---- what differed at a desync (MW2 Enhanced's netwatchrec: the hash's additions recorded on both PCs, compared by a tool)
		// The hash is this mod's own function here, so what it took is simply kept for the last REC_TICKS ticks, always: the
		// game's random number and each entity's number, type, class name, health and origin. At the first differing tick
		// the partner sends the host a digest of what it hashed at that tick (coopRec, in parts; again with its next report while
		// no answer came); the host compares it with its own values of that tick, writes the entities that differ into its log and
		// names them to the partner (coopRecDiff), who writes its own values of them. The two logs of a bug report hold both
		// sides then; tools/qa/desync_compare.py puts them side by side.
		constexpr size_t REC_TICKS = 320; // 16 s: the partner's report comes again 15 s later (bog_a: 1542 entities, 37 kB a tick)
		constexpr size_t REC_SHOWN = 24;
		struct RecEnt
		{
			std::uint16_t num = 0, cls = 0;
			std::int32_t type = 0, health = 0;
			float origin[3] = {};
		};
		// The scripts' dvar reads (MW2 Enhanced netwatch.c adds each script GetDvar's name and value to its hash; its issue 27 was
		// found so: every entity agreed and one dvar read differed). Here they are a sum of their own in each frame (Frame::dv),
		// beside the state hash: a read that differs is no desync yet, and no checkpoint is loaded for it (a setting that differs
		// per PC would load one again and again: MW2's own counter gave 32 useless loads). But it is what steers the scripts
		// apart, so at the first tick it differs both logs name the dvar and each PC's value.
		struct DvRead
		{
			std::uint32_t name = 0, value = 0;
		};
		struct RecTick
		{
			int tick = INT_MIN;
			std::uint32_t life = 0, rand = 0, dvSum = 0;
			std::vector<RecEnt> ents;
			std::vector<DvRead> dv; // the script dvar reads since the tick before
		};
		constexpr size_t DV_KEPT = 4096, DV_TEXTS = 2048, DV_SHOWN = 16, DV_SENT = 60;
		std::vector<DvRead> dvNow;      // since the last tick's hash
		std::uint32_t dvRun = 2166136261u;
		std::unordered_map<std::uint32_t, std::string> dvNames;
		std::unordered_map<std::uint64_t, std::string> dvTexts; // (name, value) -> the value as text, the first DV_TEXTS seen
		int dvBad = 0, dvSent = 0, dvLastSent = INT_MIN, dvHandled = INT_MIN;
		std::vector<RecTick> rec;
		size_t recAt = 0;
		bool recAnswered = false; // partner: the host said what differs in this level life
		struct RecGot
		{
			std::uint32_t life = 0, rand = 0;
			int tick = INT_MIN;
			size_t parts = 0, have = 0;
			std::vector<std::string> hex;
			std::string answer; // sent when all parts came (again for a part that comes after it)
		} recGot; // host: the partner's digest of its first differing tick
		int qaNudge = 0; // QA (coop_qa_nudge): this PC alone moves one entity that never moves by this many units

		const RecTick* RecOf(int tick)
		{
			for (const RecTick& r : rec)
			{
				if (r.tick == tick && r.life == LifeId())
					return &r;
			}
			return nullptr;
		}

		// a script reads a dvar (GetDvarGuard, with the value the script is given): into this tick's sum
		void NoteDvRead(const std::string& lower, const Game::dvar_s* dv)
		{
			auto fnv = [](const void* p, size_t n)
			{
				std::uint32_t h = 2166136261u;
				for (size_t i = 0; i < n; i++)
					h = (h ^ static_cast<const std::uint8_t*>(p)[i]) * 16777619u;
				return h;
			};
			DvRead r;
			r.name = fnv(lower.data(), lower.size());
			if (!dv)
				r.value = 0x6E6F6E65; // (no such dvar on this PC)
			else if (dv->type == Game::dvar_type::string || dv->type == Game::dvar_type::enumeration)
			{
				const char* text = dv->type == Game::dvar_type::string && dv->current.string ? dv->current.string : "";
				r.value = dv->type == Game::dvar_type::string ? fnv(text, std::strlen(text)) : fnv(&dv->current.integer, 4);
			}
			else if (dv->type == Game::dvar_type::boolean)
				r.value = dv->current.enabled ? 1u : 0u;
			else
				r.value = fnv(&dv->current, dv->type == Game::dvar_type::vec2 ? 8 : dv->type == Game::dvar_type::vec3 ? 12
					: dv->type == Game::dvar_type::vec4 ? 16 : 4);
			dvRun = (dvRun ^ r.name) * 16777619u;
			dvRun = (dvRun ^ r.value) * 16777619u;
			if (dvNow.size() < DV_KEPT)
				dvNow.push_back(r);
			if (dvNames.size() < DV_TEXTS && !dvNames.count(r.name))
				dvNames[r.name] = lower;
			const std::uint64_t key = (static_cast<std::uint64_t>(r.name) << 32) | r.value;
			if (dvTexts.size() < DV_TEXTS && !dvTexts.count(key))
			{
				std::string text = "(no such dvar)";
				if (dv && dv->type == Game::dvar_type::string)
					text = std::string("\"") + (dv->current.string ? std::string(dv->current.string).substr(0, 60) : std::string()) + "\"";
				else if (dv && dv->type == Game::dvar_type::boolean)
					text = dv->current.enabled ? "1" : "0";
				else if (dv && dv->type == Game::dvar_type::value)
					text = Utils::String::VA("%g", dv->current.value);
				else if (dv && (dv->type == Game::dvar_type::integer || dv->type == Game::dvar_type::enumeration))
					text = std::to_string(dv->current.integer);
				else if (dv)
					text = Utils::String::VA("(type %d) %08x", static_cast<int>(dv->type), r.value);
				dvTexts[key] = text;
			}
		}

		// one tick's reads by dvar: the sum of its values in the order they were read, and the last value
		struct DvName
		{
			std::uint32_t sum = 2166136261u, last = 0;
			int reads = 0;
		};
		std::map<std::uint32_t, DvName> DvByName(const RecTick& r)
		{
			std::map<std::uint32_t, DvName> out;
			for (const DvRead& d : r.dv)
			{
				DvName& n = out[d.name];
				n.sum = (n.sum ^ d.value) * 16777619u;
				n.last = d.value;
				n.reads++;
			}
			return out;
		}

		void DvLog(const RecTick& r, std::uint32_t name, const char* other)
		{
			const auto all = DvByName(r);
			const auto it = all.find(name);
			const auto nameIt = dvNames.find(name);
			const char* shown = nameIt != dvNames.end() ? nameIt->second.c_str() : "?";
			if (it == all.end())
			{
				Coop::Log("net: dv t %d %s: not read on this PC in this tick (%s)", r.tick, shown, other);
				return;
			}
			const auto text = dvTexts.find((static_cast<std::uint64_t>(name) << 32) | it->second.last);
			Coop::Log("net: dv t %d %s: this PC read %s (%d read(s) in this tick; %s)", r.tick, shown,
				text != dvTexts.end() ? text->second.c_str() : "a value not kept as text", it->second.reads, other);
		}

		// partner: the sum of this tick's reads is not the host's
		void DvDiffers(int tick, std::uint32_t hosts, std::uint32_t mine)
		{
			dvBad++;
			const RecTick* r = RecOf(tick);
			if (!r || dvSent >= 3 || (dvSent && tick - dvLastSent < 5000))
				return;
			dvSent++;
			dvLastSent = tick;
			Coop::Log("net: the scripts' dvar reads differ at tick %d (host %08x, partner %08x; %d read(s) here): no desync by itself, the "
				"host is asked which", tick, hosts, mine, static_cast<int>(r->dv.size()));
			std::string text = "coopDv " + std::to_string(LifeId()) + " " + std::to_string(tick) + " ";
			size_t sent = 0;
			for (const auto& [name, one] : DvByName(*r))
			{
				if (sent++ >= DV_SENT)
					break;
				char hex[20];
				snprintf(hex, sizeof(hex), "%08x%08x", name, one.sum);
				text += hex;
			}
			if (!sent)
				text += "-";
			for (int k = 0; k < 2; k++)
				SendOOB(text);
		}

		// host: the partner's reads of a tick whose sum differed, by dvar; the ones that differ go into the log and back
		void HostDv(std::uint32_t life, int tick, const std::string& hex)
		{
			if (life != LifeId() || tick == dvHandled)
				return;
			dvHandled = tick;
			const RecTick* r = RecOf(tick);
			if (!r)
			{
				Coop::Log("net: the scripts' dvar reads differ at tick %d (the partner's report): this PC's reads of it are not kept any more", tick);
				return;
			}
			std::map<std::uint32_t, std::uint32_t> theirs;
			for (size_t i = 0; hex != "-" && i + 16 <= hex.size(); i += 16)
				theirs[static_cast<std::uint32_t>(std::strtoul(hex.substr(i, 8).c_str(), nullptr, 16))] =
					static_cast<std::uint32_t>(std::strtoul(hex.substr(i + 8, 8).c_str(), nullptr, 16));
			const auto own = DvByName(*r);
			std::vector<std::uint32_t> differ;
			for (const auto& [name, one] : own)
			{
				const auto it = theirs.find(name);
				if (it == theirs.end() ? theirs.size() < DV_SENT : it->second != one.sum)
					differ.push_back(name);
			}
			for (const auto& [name, sum] : theirs)
			{
				if (!own.count(name))
					differ.push_back(name);
			}
			Coop::Log("net: the scripts' dvar reads differ at tick %d: %zu dvar(s) of %zu read here, %zu there (no desync by itself; what the "
				"scripts do with them can become one)", tick, differ.size(), own.size(), theirs.size());
			std::string list;
			for (size_t i = 0; i < differ.size() && i < DV_SHOWN; i++)
			{
				DvLog(*r, differ[i], "the partner's log has its value");
				char hex8[12];
				snprintf(hex8, sizeof(hex8), "%s%08x", i ? "," : "", differ[i]);
				list += hex8;
			}
			for (int k = 0; k < 2; k++)
				SendOOB(Utils::String::VA("coopDvDiff %u %d %s", life, tick, list.empty() ? "-" : list.c_str()));
		}

		// partner: the dvars the host found different
		void PartnerDv(std::uint32_t life, int tick, const std::string& list)
		{
			static int shownTick = INT_MIN;
			const RecTick* r = RecOf(tick);
			if (life != LifeId() || tick == shownTick || !r)
				return;
			shownTick = tick;
			std::istringstream in(list);
			std::string one;
			while (list != "-" && std::getline(in, one, ','))
				DvLog(*r, static_cast<std::uint32_t>(std::strtoul(one.c_str(), nullptr, 16)), "the host's log has its value");
		}

		const RecEnt* RecEntOf(const RecTick* r, int num)
		{
			if (r)
			{
				for (const RecEnt& e : r->ents)
				{
					if (e.num == num)
						return &e;
				}
			}
			return nullptr;
		}

		// (what the hash takes of an entity: its origin and its health)
		std::uint32_t RecDigest(const RecEnt& e)
		{
			std::uint32_t h = 2166136261u;
			const auto mix = [&h](const void* p, size_t n)
			{
				const auto* b = static_cast<const std::uint8_t*>(p);
				for (size_t i = 0; i < n; i++)
					h = (h ^ b[i]) * 16777619u;
			};
			mix(e.origin, 12);
			mix(&e.health, 4);
			return h;
		}

		// one entity's values of a kept tick and of the tick before it (which both PCs still agreed on)
		void RecLog(const RecTick& r, int num)
		{
			const RecEnt* e = RecEntOf(&r, num);
			const RecEnt* b = RecEntOf(RecOf(r.tick - TICK), num);
			char was[128] = "not in use";
			if (b)
				snprintf(was, sizeof(was), "health %d pos %.3f %.3f %.3f", b->health, b->origin[0], b->origin[1], b->origin[2]);
			if (!e)
			{
				Coop::Log("net: rec t %d ent %d not in use on this PC (the tick before: %s)", r.tick, num, was);
				return;
			}
			const char* cn = e->cls ? Game::SL_ConvertToString(e->cls) : nullptr;
			std::uint32_t raw[3];
			std::memcpy(raw, e->origin, sizeof(raw));
			Coop::Log("net: rec t %d ent %d type %d class %s health %d pos %.3f %.3f %.3f (%08x %08x %08x) (the tick before: %s)", r.tick, num,
				e->type, cn && *cn ? cn : "-", e->health, e->origin[0], e->origin[1], e->origin[2], raw[0], raw[1], raw[2], was);
		}

		// partner: the digest of what this PC hashed at its first differing tick, to the host
		void SendRec(int tick)
		{
			const RecTick* r = RecOf(tick);
			if (recAnswered)
				return;
			if (!r)
			{
				Coop::Log("net: rec: the values of tick %d are not kept any more", tick);
				return;
			}
			constexpr size_t PER = 80;
			const size_t parts = (std::max)(static_cast<size_t>(1), (r->ents.size() + PER - 1) / PER);
			for (size_t part = 0; part < parts; part++)
			{
				std::string text = "coopRec " + std::to_string(LifeId()) + " " + std::to_string(tick) + " " + std::to_string(part) + " "
					+ std::to_string(parts) + " " + std::to_string(r->rand) + " ";
				bool any = false;
				for (size_t i = part * PER; i < r->ents.size() && i < (part + 1) * PER; i++)
				{
					char one[16];
					snprintf(one, sizeof(one), "%04x%08x", r->ents[i].num, RecDigest(r->ents[i]));
					text += one;
					any = true;
				}
				if (!any)
					text += "-";
				SendOOB(text);
			}
			Coop::Log("net: rec: this PC's values of tick %d sent to the host (%zu entities, random number %08x, %zu packet(s))", tick, r->ents.size(),
				r->rand, parts);
		}

		// host: a part of the partner's digest; with the last one the comparison
		void HostRec(std::uint32_t life, int tick, size_t part, size_t parts, std::uint32_t rnd, const std::string& hex)
		{
			if (life != LifeId() || !parts || parts > 64 || part >= parts || hex.size() > 80 * 12)
				return;
			if (recGot.life != life || recGot.tick != tick || recGot.parts != parts)
			{
				recGot = RecGot{};
				recGot.life = life;
				recGot.tick = tick;
				recGot.parts = parts;
				recGot.rand = rnd;
				recGot.hex.assign(parts, "?");
			}
			if (!recGot.answer.empty())
			{
				SendOOB(recGot.answer); // (the first answer may be lost: the partner sent its values again)
				return;
			}
			if (recGot.hex[part] != "?")
				return;
			recGot.hex[part] = hex == "-" ? "" : hex;
			if (++recGot.have < parts)
				return;
			std::map<int, std::uint32_t> theirs;
			for (const std::string& h : recGot.hex)
			{
				for (size_t i = 0; i + 12 <= h.size(); i += 12)
					theirs[static_cast<int>(std::strtoul(h.substr(i, 4).c_str(), nullptr, 16))] = std::strtoul(h.substr(i + 4, 8).c_str(), nullptr, 16);
			}
			const size_t theirCount = theirs.size();
			recGot.answer = "coopRecDiff " + std::to_string(life) + " " + std::to_string(tick) + " ";
			const RecTick* own = RecOf(tick);
			if (!own)
			{
				Coop::Log("net: desync at tick %d, what differed: the host's values of that tick are not kept any more", tick);
				recGot.answer += "0 -";
				SendOOB(recGot.answer);
				return;
			}
			std::vector<int> differ, hostOnly, partnerOnly;
			for (const RecEnt& e : own->ents)
			{
				const auto it = theirs.find(e.num);
				if (it == theirs.end())
					hostOnly.push_back(e.num);
				else
				{
					if (it->second != RecDigest(e))
						differ.push_back(e.num);
					theirs.erase(it);
				}
			}
			for (const auto& [num, digest] : theirs)
				partnerOnly.push_back(num);
			const bool randDiffers = rnd != own->rand;
			Coop::Log("net: desync at tick %d, what differed: %zu entities (of %zu here, %zu there; in use here only %zu, there only %zu); the game's "
				"random number %s (host %08x, partner %08x)", tick, differ.size(), own->ents.size(), theirCount, hostOnly.size(), partnerOnly.size(),
				randDiffers ? "DIFFERS" : "is the same", own->rand, rnd);
			std::vector<int> all = differ;
			all.insert(all.end(), hostOnly.begin(), hostOnly.end());
			all.insert(all.end(), partnerOnly.begin(), partnerOnly.end());
			std::sort(all.begin(), all.end());
			if (all.empty() && !randDiffers)
				Coop::Log("net: rec t %d: nothing the hash takes differs in the kept values", tick);
			if (all.size() > REC_SHOWN)
			{
				Coop::Log("net: rec t %d: the first %zu of %zu follow", tick, REC_SHOWN, all.size());
				all.resize(REC_SHOWN);
			}
			recGot.answer += randDiffers ? "1 " : "0 ";
			for (size_t i = 0; i < all.size(); i++)
			{
				RecLog(*own, all[i]);
				recGot.answer += (i ? "," : "") + std::to_string(all[i]);
			}
			if (all.empty())
				recGot.answer += "-";
			SendOOB(recGot.answer);
			SendOOB(recGot.answer);
		}

		// partner: the host's comparison names the entities; this PC's values of them
		void PartnerRec(std::uint32_t life, int tick, bool randDiffers, const std::string& list)
		{
			if (life != LifeId() || recAnswered)
				return;
			recAnswered = true;
			const RecTick* own = RecOf(tick);
			if (!own)
			{
				Coop::Log("net: desync at tick %d, what differed: this PC's values of that tick are not kept any more", tick);
				return;
			}
			Coop::Log("net: desync at tick %d, what differed (the host compared): this PC's values; the game's random number %s (here %08x)", tick,
				randDiffers ? "DIFFERS" : "is the same", own->rand);
			if (list == "-")
			{
				if (!randDiffers)
					Coop::Log("net: rec t %d: nothing the hash takes differs in the kept values", tick);
				return;
			}
			std::istringstream nums(list);
			std::string one;
			size_t shown = 0;
			while (std::getline(nums, one, ',') && shown++ < REC_SHOWN)
				RecLog(*own, std::atoi(one.c_str()));
		}

		// FNV-1a over the simulation state that must be equal on both PCs: tick, game RNG, every entity in use (number, origin, health).
		std::uint32_t qaHashSalt = 0; // QA (coop_qa_desync <n> always): this PC's hash differs from now on, as with files that differ unseen

		// (frame: the frame the hash is of; its values are kept under it)
		std::uint32_t StateHash(int frame)
		{
			if (lifeFirstTick < 0)
			{
				lifeFirstTick = frame;
				Coop::Log("net: level life %u: its first tick in the frames is %d", levelEpoch, frame);
			}
			if (qaNudge)
			{
				// QA: the highest entity in use that is no actor, no player, no missile and no event moves here only (a trigger, a
				// script origin)
				for (int i = (std::min)(*reinterpret_cast<int*>(0xE18E24), 0x880) - 1; i >= 2; i--)
				{
					std::uint8_t* e = Coop::Entity(i);
					const int type = *reinterpret_cast<int*>(e + 4);
					const std::uint16_t cls = *reinterpret_cast<const std::uint16_t*>(e + 0x11C);
					const char* cn = cls ? Game::SL_ConvertToString(cls) : nullptr;
					if (!e[0xA8] || type != 0 || !cn || !std::strcmp(cn, "tempEntity"))
						continue;
					*reinterpret_cast<float*>(e + 0xE0 + 8) += static_cast<float>(qaNudge);
					Coop::Log("net: QA: entity %d moved by %d units on this PC only (tick %d)", i, qaNudge, frame);
					break;
				}
				qaNudge = 0;
			}
			if (rec.empty())
				rec.resize(REC_TICKS);
			RecTick& kept = rec[recAt++ % REC_TICKS];
			kept.tick = frame;
			kept.life = LifeId();
			kept.rand = *reinterpret_cast<std::uint32_t*>(HOLDRAND);
			kept.ents.clear();
			kept.dv.clear();
			kept.dv.swap(dvNow);
			kept.dvSum = dvRun;
			dvRun = 2166136261u;
			std::uint32_t h = 2166136261u ^ qaHashSalt;
			auto mix = [&h](const void* p, size_t n)
			{
				const auto* b = static_cast<const std::uint8_t*>(p);
				for (size_t i = 0; i < n; i++)
					h = (h ^ b[i]) * 16777619u;
			};
			const int t = LevelTime();
			mix(&t, 4);
			mix(reinterpret_cast<void*>(HOLDRAND), 4);
			const int n = *reinterpret_cast<int*>(0xE18E24);
			for (int i = 0; i < n && i < 0x880; i++)
			{
				const std::uint8_t* e = Coop::Entity(i);
				if (!e[0xA8])
					continue;
				mix(&i, 4);
				mix(e + 0xE0, 12);  // r.currentOrigin
				mix(e + 0x144, 4);  // health
				RecEnt k;
				k.num = static_cast<std::uint16_t>(i);
				k.cls = *reinterpret_cast<const std::uint16_t*>(e + 0x11C);
				k.type = *reinterpret_cast<const std::int32_t*>(e + 4);
				k.health = *reinterpret_cast<const std::int32_t*>(e + 0x144);
				std::memcpy(k.origin, e + 0xE0, 12);
				kept.ents.push_back(k);
			}
			return h;
		}

		// usercmds on the wire: [n] then each command as a 7-byte mask of which of its 56 bytes differ from the command before it
		// in the block (the first: from zeros) and those bytes. Consecutive commands differ in the time, the view angles and little
		// else: ~10-20 bytes a command instead of 56. (Whole commands made a frame of 16 ~900 bytes, one per packet; at a 190 ms
		// round trip the host sent ~170 kB/s, 6 December.)
		void PutCmds(std::vector<std::uint8_t>& b, const std::vector<Cmd>& cmds)
		{
			b.push_back(static_cast<std::uint8_t>(cmds.size()));
			Cmd prev{};
			for (const auto& c : cmds)
			{
				std::uint64_t mask = 0;
				for (int i = 0; i < USERCMD; i++)
					if (c[i] != prev[i])
						mask |= 1ull << i;
				for (int k = 0; k < USERCMD / 8; k++)
					b.push_back(static_cast<std::uint8_t>(mask >> (8 * k)));
				for (int i = 0; i < USERCMD; i++)
					if (mask >> i & 1)
						b.push_back(c[i]);
				prev = c;
			}
		}

		bool GetCmds(const std::uint8_t* d, int len, int& at, std::vector<Cmd>& out)
		{
			out.clear();
			if (at >= len)
				return false;
			const int n = d[at++];
			if (n > MAX_CMDS_PER_BLOCK)
				return false;
			Cmd c{};
			for (int k = 0; k < n; k++)
			{
				if (at + USERCMD / 8 > len)
					return false;
				std::uint64_t mask = 0;
				for (int j = 0; j < USERCMD / 8; j++)
					mask |= static_cast<std::uint64_t>(d[at++]) << (8 * j);
				for (int i = 0; i < USERCMD; i++)
					if (mask >> i & 1)
					{
						if (at >= len)
							return false;
						c[i] = d[at++];
					}
				out.push_back(c);
			}
			return true;
		}

		void Serialize(Frame& f)
		{
			auto& b = f.bytes;
			b.clear();
			auto put32 = [&b](std::uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
			put32(static_cast<std::uint32_t>(f.time));
			put32(f.hash);
			put32(f.dv);
			for (int p = 0; p < 2; p++)
			{
				PutCmds(b, f.cmds[p]);
				b.push_back(static_cast<std::uint8_t>(f.rel[p].size()));
				for (const auto& [seq, text] : f.rel[p])
				{
					put32(static_cast<std::uint32_t>(seq));
					b.push_back(static_cast<std::uint8_t>(text.size()));
					b.push_back(static_cast<std::uint8_t>(text.size() >> 8));
					b.insert(b.end(), text.begin(), text.end());
				}
			}
			static int bigLogged = 0;
			if (b.size() > FRAME_BYTES_MAX && bigLogged < 10)
			{
				bigLogged++;
				Coop::Log("net: frame %d is %d bytes, more than one packet holds (%d): sent in IP fragments", f.time, static_cast<int>(b.size()),
					static_cast<int>(FRAME_BYTES_MAX));
			}
		}

		bool Deserialize(const std::uint8_t* d, int len, Frame& f)
		{
			if (len < 14)
				return false;
			auto get32 = [d](int at) { return static_cast<std::uint32_t>(d[at] | (d[at + 1] << 8) | (d[at + 2] << 16) | (d[at + 3] << 24)); };
			f.time = static_cast<int>(get32(0));
			f.hash = get32(4);
			f.dv = get32(8);
			int at = 12;
			for (int p = 0; p < 2; p++)
			{
				if (!GetCmds(d, len, at, f.cmds[p]))
					return false;
				if (at >= len)
					return false;
				const int nr = d[at++];
				f.rel[p].clear();
				for (int i = 0; i < nr; i++)
				{
					if (at + 6 > len)
						return false;
					const int seq = static_cast<int>(get32(at));
					const int tl = d[at + 4] | (d[at + 5] << 8);
					at += 6;
					if (tl > MAX_REL_TEXT || at + tl > len)
						return false;
					f.rel[p].emplace_back(seq, std::string(reinterpret_cast<const char*>(d + at), tl));
					at += tl;
				}
			}
			return true;
		}

		// Time after which the host takes an unacked frame that no longer goes with the new ones for lost: the round trip
		// (coopRtt) plus two deviations and 50 ms, at most 600 ms.
		ULONGLONG ResendAfter()
		{
			if (!srtt)
				return 250;
			return static_cast<ULONGLONG>(std::clamp(srtt + 2 * rttVar + 50, 100, 600));
		}

		// host -> partner: [proto][1][serverId][n] n x { u16 len, frame }, oldest first, as many as fit (4 packets at most).
		// fresh (a new frame was made): the newest unacked frames, as many as fit in FRESH_PACKETS packets (~12 frames, ~600 ms:
		// a lost packet, or a burst of them, heals with the next frame); else (Pump, each 30 ms): the unacked frames last sent
		// longer ago than ResendAfter (older than that, or the host holds or hitches). (All unacked frames with each new frame and
		// every 30 ms: at a 190 ms round trip ~170 kB/s from the host, which a 1 Mbit/s link held to 63 % speed; only the newest
		// 4: lost frames waited up to a second, the partner froze and jumped, 6 December.)
		// A slow link (the link test, hostUpBudget): new frames still go out each time, resends only while the budget has bytes
		// left (a resend round stops at an empty budget; the frames not sent wait for the next round).
		void SendFrames(bool fresh)
		{
			const ULONGLONG now = GetTickCount64();
			if (hostUpBudget)
			{
				if (tokensAt)
					sendTokens = std::min(sendTokens + hostUpBudget * static_cast<double>(now - tokensAt) / 1000.0, hostUpBudget * BW_BURST_MS / 1000.0);
				tokensAt = now;
				if (!fresh && sendTokens <= 0)
					return;
			}
			std::vector<Frame*> list;
			if (fresh)
			{
				size_t room = FRESH_PACKETS * (MAX_PACKET - 7);
				auto it = frames.end();
				while (it != frames.begin())
				{
					auto prev = std::prev(it);
					const size_t need = prev->second.bytes.size() + 2;
					if (it != frames.end() && need > room)
						break;
					room -= std::min(need, room);
					it = prev;
				}
				for (; it != frames.end(); ++it)
					list.push_back(&it->second);
			}
			else
			{
				const ULONGLONG after = ResendAfter();
				for (auto& [t, f] : frames)
					if (now - f.sentAt >= after)
						list.push_back(&f);
			}
			if (list.empty())
				return;
			std::vector<std::uint8_t> pkt;
			auto start = [&pkt]()
			{
				pkt.assign({ static_cast<std::uint8_t>(PROTOCOL), 1 });
				for (int i = 0; i < 4; i++)
					pkt.push_back(static_cast<std::uint8_t>(LifeId() >> (8 * i)));
				pkt.push_back(0);
			};
			start();
			auto send = [&pkt]()
			{
				SendRaw(pkt.data(), static_cast<int>(pkt.size()));
				if (hostUpBudget)
					sendTokens -= static_cast<double>(pkt.size() + UDP_OVERHEAD);
			};
			int packets = 0;
			for (Frame* f : list)
			{
				if (pkt[6] && (pkt.size() + 2 + f->bytes.size() > MAX_PACKET || pkt[6] == 20)) // (an empty one is not sent)
				{
					send();
					if (++packets >= 4 || (!fresh && hostUpBudget && sendTokens <= 0))
						return;
					start();
				}
				pkt.push_back(static_cast<std::uint8_t>(f->bytes.size()));
				pkt.push_back(static_cast<std::uint8_t>(f->bytes.size() >> 8));
				pkt.insert(pkt.end(), f->bytes.begin(), f->bytes.end());
				pkt[6]++;
				f->sentAt = now;
			}
			if (pkt[6])
				send();
		}

		// A map name the other PC sent goes into a console command (devmap, spmap, the level exit's map): letters, digits and '_'
		// only, as the game's maps have. A ';' or a line break would end the command there and run the rest as console commands.
		bool ValidMapName(const std::string& map)
		{
			return !map.empty() && map.size() < 64 &&
				map.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string::npos;
		}

		int CmdButtons(const Cmd& c)
		{
			return *reinterpret_cast<const int*>(c.data() + 4);
		}

		// More usercmds than a block holds: a frame rate above 160 fps makes more than 8 in a 50 ms tick (an owner played with
		// com_maxfps 0), and the older ones were dropped, so a short click could vanish (player 2's shots at the range "did not
		// count", 6 December). The newest MAX_CMDS_PER_BLOCK stay; the buttons of the older ones go into the first of them, so a
		// press inside the dropped part still happens (one command later).
		void FoldCmds(std::vector<Cmd>& cmds, size_t most = MAX_CMDS_PER_BLOCK)
		{
			if (cmds.size() <= most)
				return;
			const size_t drop = cmds.size() - most;
			int buttons = 0;
			for (size_t i = 0; i < drop; i++)
				buttons |= CmdButtons(cmds[i]);
			if (buttons & 1)
				Coop::LogQuiet("net: fire folded from %zu dropped command(s) (weapons %d..%d) into one with weapon %d", drop,
					static_cast<int>(static_cast<std::uint8_t>(cmds[0][20])), static_cast<int>(static_cast<std::uint8_t>(cmds[drop - 1][20])),
					static_cast<int>(static_cast<std::uint8_t>(cmds[drop][20])));
			*reinterpret_cast<int*>(cmds[drop].data() + 4) |= buttons;
			cmds.erase(cmds.begin(), cmds.begin() + drop);
		}

		// command number n of this PC (taken or sent in number order): its presses into madePresses
		void CountMade(const Cmd& c, int n)
		{
			if (n <= madeCmd)
				return;
			madeCmd = n;
			const int down = CmdButtons(c) & ~madeButtons;
			for (int bit = 0; bit < 32; bit++)
				if (down >> bit & 1)
					madePresses[bit]++;
			madeButtons = CmdButtons(c);
		}

		// this PC's presses so far, those merged commands lost included (NewCommand)
		std::array<int, 32> MadePresses()
		{
			std::array<int, 32> made;
			for (int bit = 0; bit < 32; bit++)
				made[bit] = madePresses[bit] + mergedPresses[bit];
			return made;
		}

		// host: player p's commands, the first `framed` of them for the frame being built (the rest wait for the next ones). Only a
		// command newer than the last that ran runs (ExecuteInputs); presses made (made) but not in those that ran or wait go into
		// the next commands that run: a command without the button between two without it gets it (an exact new press; the last
		// command's next is not known yet, a press there that merges with one in the next tick shows up as missing again and is
		// added later).
		void InjectPresses(std::vector<Cmd>& cmds, int p, const int* made, size_t framed)
		{
			std::vector<size_t> run;
			size_t now = 0; // how many of them run in this frame
			int t = framedTime[p];
			for (size_t i = 0; i < cmds.size(); i++)
			{
				const int st = *reinterpret_cast<const int*>(cmds[i].data());
				if (st > t)
				{
					run.push_back(i);
					t = st;
					if (i < framed)
						now++;
				}
			}
			if (!now)
				return;
			auto buttons = [&](size_t j) { return CmdButtons(cmds[run[j]]); };
			auto presses = [&](int bit, size_t count)
			{
				int n = 0, prev = framedButtons[p];
				for (size_t j = 0; j < count; j++)
				{
					n += (buttons(j) & ~prev) >> bit & 1;
					prev = buttons(j);
				}
				return n;
			};
			for (int bit = 0; bit < 32; bit++)
			{
				int debt = made[bit] - framedPresses[p][bit] - presses(bit, run.size());
				if (debt > MAX_PRESS_DEBT)
				{
					framedPresses[p][bit] += debt - MAX_PRESS_DEBT;
					debt = MAX_PRESS_DEBT;
				}
				const int b = 1 << bit;
				for (size_t j = 0; j < now && debt > 0; j++)
				{
					const int prev = j ? buttons(j - 1) : framedButtons[p];
					const int next = j + 1 < run.size() ? buttons(j + 1) : 0;
					if (!((prev | buttons(j) | next) & b))
					{
						*reinterpret_cast<int*>(cmds[run[j]].data() + 4) |= b;
						if (bit == 0)
							Coop::LogQuiet("net: fire press of player %d added to a command with weapon %d", p + 1,
								static_cast<int>(static_cast<std::uint8_t>(cmds[run[j]][20])));
						debt--;
						injected++;
					}
				}
			}
			for (int bit = 0; bit < 32; bit++)
				framedPresses[p][bit] = std::min(framedPresses[p][bit] + presses(bit, now), std::max(made[bit], framedPresses[p][bit]));
			framedButtons[p] = buttons(now - 1);
			framedTime[p] = *reinterpret_cast<const int*>(cmds[run[now - 1]].data());
		}

		std::uint8_t* RingCmd(int n)
		{
			return reinterpret_cast<std::uint8_t*>(CL_CMDS) + (n & 63) * USERCMD;
		}

		// the newest of this PC's commands that is done (NewCommand: an open one still changes)
		int LastCmd()
		{
			const int number = *reinterpret_cast<int*>(CL_CMDNUMBER);
			return openCmd && openCmd == number ? number - 1 : number;
		}

		// partner: its own command c runs in the frame of tick `tick` after one of time `last`: the commands of its ring between them
		// were made, predicted with and never run (the prediction then puts the player elsewhere), and c's bytes are those it
		// predicted with
		// partner: its command of time st ran here (ExecuteInputs); its player against the cgame's newest prediction of that time
		void CompareOwnRun(int st, const Cmd& c, int tick)
		{
			const Predicted& pr = predicted[static_cast<unsigned>(st) % predicted.size()];
			if (pr.time != st)
				return;
			const auto* ps = reinterpret_cast<const Game::playerState_s*>(Coop::GameClient(CoopNet::LocalClient()));
			const float dx = ps->origin[0] - pr.ps.origin[0], dy = ps->origin[1] - pr.ps.origin[1], dz = ps->origin[2] - pr.ps.origin[2];
			const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
			const float vx = ps->velocity[0] - pr.ps.velocity[0], vy = ps->velocity[1] - pr.ps.velocity[1];
			if (d < 0.25f && vx * vx + vy * vy < 4.0f)
			{
				lastOwnMatched = true;
				return;
			}
			ownDiverged++;
			const bool first = lastOwnMatched;
			lastOwnMatched = false;
			if (!first)
				return;
			ownDivergedFirst++;
			if (divergeLogged >= 8)
				return;
			divergeLogged++;
			const auto* uc = reinterpret_cast<const Game::usercmd_s*>(c.data());
			// solid entities around the player (r.inuse +0xA8, r.linked +0xA4, r.contents +0xC4 in the player's clipmask, r.absmin /
			// absmax +0xC8 / +0xD4 within 32 units): what the command may have met that the prediction did not
			std::string around;
			const int total = (std::min)(*reinterpret_cast<const int*>(0xE18E24), 0x880); // level.num_entities
			for (int i = 0; i < total && around.size() < 200; i++)
			{
				if (i == CoopNet::LocalClient())
					continue;
				const std::uint8_t* e = Coop::Entity(i);
				if (!e[0xA8] || !e[0xA4] || !(*reinterpret_cast<const int*>(e + 0xC4) & 0x281C011))
					continue;
				const float* mn = reinterpret_cast<const float*>(e + 0xC8);
				const float* mx = reinterpret_cast<const float*>(e + 0xD4);
				float gap = 0.0f;
				for (int k = 0; k < 3; k++)
					gap = (std::max)(gap, (std::max)(mn[k] - ps->origin[k], ps->origin[k] - mx[k]));
				if (gap < 32.0f)
				{
					// and how far this PC's cgame last drew it from here (its pose.origin against r.currentOrigin)
					const float* cg = reinterpret_cast<const float*>(reinterpret_cast<const std::uint8_t*>(0x72B6E8) + i * 0x180 + 0x14);
					const float* sv = reinterpret_cast<const float*>(e + 0xE0);
					const float cx = cg[0] - sv[0], cy = cg[1] - sv[1];
					const float px = ps->origin[0] - sv[0], py = ps->origin[1] - sv[1];
					around += Utils::String::VA(" #%d type %d contents 0x%x gap %.0f centre %.1f, drawn %.1f off", i, e[0],
						*reinterpret_cast<const int*>(e + 0xC4), gap, std::sqrt(px * px + py * py), std::sqrt(cx * cx + cy * cy));
				}
			}
			const float* other = reinterpret_cast<float*>(Coop::Entity(1 - CoopNet::LocalClient()) + 0xE0);
			const float ox = ps->origin[0] - other[0], oy = ps->origin[1] - other[1], oz = ps->origin[2] - other[2];
			Coop::LogQuiet("net: own command %d (tick %d) put the player %.2f units from the prediction (%.2f %.2f %.2f) | here: vel (%.0f %.0f %.0f)"
				" flags 0x%x time %d ground %d speed %d yaw %.1f view height %.0f | predicted: vel (%.0f %.0f %.0f) flags 0x%x time %d ground %d"
				" speed %d yaw %.1f | move f %d r %d buttons 0x%x | other player %.0f units | near:%s", st, tick, d, dx, dy, dz, ps->velocity[0],
				ps->velocity[1], ps->velocity[2], ps->pm_flags, ps->pm_time, ps->groundEntityNum, ps->speed, ps->viewangles[1],
				ps->viewHeightCurrent, pr.ps.velocity[0], pr.ps.velocity[1], pr.ps.velocity[2], pr.ps.pm_flags, pr.ps.pm_time,
				pr.ps.groundEntityNum, pr.ps.speed, pr.ps.yaw, uc->forwardmove, uc->rightmove, uc->buttons,
				std::sqrt(ox * ox + oy * oy + oz * oz), around.empty() ? " none" : around.c_str());
		}

		void CheckOwnCmd(int last, const Cmd& c, int tick)
		{
			const int st = *reinterpret_cast<const int*>(c.data());
			const int number = LastCmd();
			int lost = 0, lostFrom = 0;
			const std::uint8_t* same = nullptr;
			for (int n = number; n > number - 64 && n >= 1; n--)
			{
				const std::uint8_t* r = RingCmd(n);
				const int t = *reinterpret_cast<const int*>(r);
				if (t == st)
					same = r;
				else if (t > last && t < st && last > 0)
				{
					lost++;
					lostFrom = t;
				}
			}
			ownRun++;
			if (lost)
			{
				ownLost += lost;
				ownLostMs += st - lostFrom;
			}
			int diff = -1;
			if (same)
				for (int i = 0; i < USERCMD; i++)
					if (same[i] != c[i])
					{
						diff = i;
						break;
					}
			if (diff >= 0)
				ownChanged++;
			if ((lost || diff >= 0) && ownLogged < 8)
			{
				ownLogged++;
				Coop::LogQuiet("net: own command %d at tick %d: %d made before it never ran (from %d, last run %d)%s", st, tick, lost,
					lostFrom, last, diff >= 0 ? Utils::String::VA(", byte %d differs from the one predicted with (%02x here, %02x made)",
						diff, c[diff], same[diff]) : same ? "" : ", not in the ring");
			}
		}

		// the open command is done: its presses counted, and those that went under in it
		void CloseCmd()
		{
			if (!openCmd)
				return;
			const int buttons = *reinterpret_cast<int*>(RingCmd(openCmd) + 4);
			openCmd = 0;
			const int down = buttons & ~keptButtons;
			keptButtons = buttons;
			for (int bit = 0; bit < 32; bit++)
			{
				keptPresses[bit] += down >> bit & 1;
				mergedPresses[bit] = std::max(mergedPresses[bit], rawPresses[bit] - keptPresses[bit]);
			}
		}

		// attack presses made on this PC (each command of the client's ring once)
		void CountLocalPresses()
		{
			const int number = LastCmd();
			for (int n = std::max(localCounted + 1, number - 63); n <= number; n++)
			{
				const bool down = (*reinterpret_cast<int*>(CL_CMDS + (n & 63) * USERCMD + 4) & 1) != 0;
				if (down && !localDown)
					localPresses++;
				localDown = down;
			}
			localCounted = number;
		}

		// The local player's new usercmds from the client's ring (test bot fills them when coop_localbot is set).
		std::vector<Cmd> TakeLocalCmds(int self)
		{
			std::vector<Cmd> out;
			// the host's own go into this frame as they are: done now, unless its game time has not moved (it would not run)
			if (openCmd && *reinterpret_cast<int*>(RingCmd(openCmd)) > *reinterpret_cast<int*>(RingCmd(openCmd - 1)))
				CloseCmd();
			const int number = LastCmd();
			CountLocalPresses();
			int from = lastLocalCmd + 1;
			if (number - from + 1 > 63)
				from = number - 63 + 1; // the ring holds 64
			const char* bot = coop_localbot ? coop_localbot->current.string : "";
			for (int n = from; n <= number; n++)
			{
				Cmd c;
				std::memcpy(c.data(), reinterpret_cast<std::uint8_t*>(CL_CMDS) + (n & 63) * USERCMD, USERCMD);
				if (bot && bot[0])
					Coop::FillBotCmd(self, 1 - self, c.data(), bot, coop_localbotfire && coop_localbotfire->current.enabled);
				CountMade(c, n);
				out.push_back(c);
			}
			lastLocalCmd = number;
			*reinterpret_cast<int*>(CL_CMDACK) = *reinterpret_cast<int*>(CL_CMDNUMBER);
			FoldCmds(out);
			return out;
		}

		const char* ReliableText(int seq)
		{
			return reinterpret_cast<const char*>(0x819680 + ((seq & 0xFF) << 10)); // clc.reliableCommands[256][1024]
		}

		// host: its own new reliable commands go into frame block 0 (they run on both PCs when the frame runs)
		// (room: bytes left in the frame, 6 a command plus its text; one always goes when force is set)
		std::vector<std::pair<int, std::string>> TakeLocalReliable(size_t& room, bool force)
		{
			std::vector<std::pair<int, std::string>> out;
			int& seq = *reinterpret_cast<int*>(CL_RELSEQ);
			int& ack = *reinterpret_cast<int*>(CL_RELACK);
			while (ack != seq && static_cast<int>(out.size()) < MAX_REL_PER_BLOCK)
			{
				std::string text(ReliableText(ack + 1));
				if (text.size() > MAX_REL_TEXT)
					text.resize(MAX_REL_TEXT);
				const size_t need = 6 + text.size();
				if (need > room && !(force && out.empty()))
					break;
				room -= (std::min)(need, room);
				ack++;
				out.emplace_back(ack, std::move(text));
			}
			return out;
		}

		// partner -> host: [proto][0][serverId][ackTime] its newest cmds (PutCmds; the host keeps the new ones)
		//                  then [k] k x { u8 button bit, u16 presses }: how many times each button went down in its commands
		//                  this level life, low 16 bits (madePresses; bits never pressed left out; the host: InjectPresses)
		//                  then [m] m x { u32 seq, u16 len, text } (its reliable commands not yet executed)
		void SendInput()
		{
			std::vector<std::uint8_t> pkt{ static_cast<std::uint8_t>(PROTOCOL), 0 };
			auto put32 = [&pkt](std::uint32_t v) { for (int i = 0; i < 4; i++) pkt.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
			put32(LifeId());
			// newest contiguous frame held, counted from the tick this PC runs next (the pending level.time)
			int ack = NextTick() - TICK;
			while (frames.count(ack + TICK))
				ack += TICK;
			put32(static_cast<std::uint32_t>(ack));
			// newest cmds of the ring (resent each packet: losses heal, the host drops duplicates by serverTime); more new ones
			// since the last packet than a packet holds (a stall of this PC): all of them, folded (FoldCmds)
			const int number = LastCmd();
			CountLocalPresses();
			std::vector<Cmd> cmds;
			const char* bot = coop_localbot ? coop_localbot->current.string : "";
			const int cmdFrom = number - lastSentCmd > MAX_CMDS_PER_BLOCK ? std::max(lastSentCmd + 1, number - 63) : number - MAX_CMDS_PER_BLOCK + 1;
			lastSentCmd = number;
			for (int n = std::max(cmdFrom, 1); n <= number; n++)
			{
				Cmd c;
				std::memcpy(c.data(), reinterpret_cast<std::uint8_t*>(CL_CMDS) + (n & 63) * USERCMD, USERCMD);
				if (bot && bot[0])
					Coop::FillBotCmd(1, 0, c.data(), bot, coop_localbotfire && coop_localbotfire->current.enabled);
				CountMade(c, n);
				cmds.push_back(c);
			}
			FoldCmds(cmds);
			*reinterpret_cast<int*>(CL_CMDACK) = *reinterpret_cast<int*>(CL_CMDNUMBER);
			PutCmds(pkt, cmds);
			{
				const auto made = MadePresses();
				int k = 0;
				for (int bit = 0; bit < 32; bit++)
					k += made[bit] > 0;
				pkt.push_back(static_cast<std::uint8_t>(k));
				for (int bit = 0; bit < 32; bit++)
					if (made[bit] > 0)
					{
						pkt.push_back(static_cast<std::uint8_t>(bit));
						pkt.push_back(static_cast<std::uint8_t>(made[bit]));
						pkt.push_back(static_cast<std::uint8_t>(made[bit] >> 8));
					}
			}
			const int seq = *reinterpret_cast<int*>(CL_RELSEQ);
			const int relAck = *reinterpret_cast<int*>(CL_RELACK); // set when a frame with the command runs here
			// from the oldest one no frame has run yet, as many as fit in MAX_PACKET (the first always): the rest once the host's
			// frames have run those. (It was the newest 8: once they no longer fit in one packet, one between could be passed over)
			const int from = relAck + 1;
			const size_t countAt = pkt.size();
			pkt.push_back(0);
			for (int n = from; n <= seq; n++)
			{
				std::string text(ReliableText(n));
				if (text.size() > MAX_REL_TEXT)
					text.resize(MAX_REL_TEXT);
				if (n > from && (pkt.size() + 6 + text.size() > static_cast<size_t>(MAX_PACKET) || pkt[countAt] == 255))
					break;
				put32(static_cast<std::uint32_t>(n));
				pkt.push_back(static_cast<std::uint8_t>(text.size()));
				pkt.push_back(static_cast<std::uint8_t>(text.size() >> 8));
				pkt.insert(pkt.end(), text.begin(), text.end());
				pkt[countAt]++;
			}
			SendRaw(pkt.data(), static_cast<int>(pkt.size()));
			const double bytes = static_cast<double>(pkt.size() + UDP_OVERHEAD);
			inputAvg = inputAvg > 0 ? (7 * inputAvg + bytes) / 8 : bytes; // (InputEvery)
		}

		const DWORD clientCommandEnt0[] = { 0x4AD915, 0x4AD98D, 0x4AD9B9, 0x4AD9E5, 0x4ADA0E, 0x4ADA37, 0x4ADA60, 0x4ADA89, 0x4ADAB2,
			0x4ADADB, 0x4ADB22, 0x4ADB4E, 0x4ADB7A, 0x4ADBEE }; // PUSH / MOV EAX / MOV EDI imm32 0xC81418 (&g_entities[0])
		bool clientCommandSitesOk = false;
		char clientCommandText[1024];

		void CallClientCommand()
		{
			__asm
			{
				mov ecx, offset clientCommandText
				mov eax, 0x4AD860
				call eax
			}
		}

		void ClientCommandFor(int n, const std::string& text)
		{
			strncpy_s(clientCommandText, text.c_str(), _TRUNCATE);
			if (n != 0)
			{
				if (!clientCommandSitesOk)
				{
					Coop::Log("net: command of player %d NOT run (ClientCommand sites unknown): %s", n + 1, text.c_str());
					return;
				}
				for (const DWORD at : clientCommandEnt0)
					Utils::Hook::Set<DWORD>(at + 1, reinterpret_cast<DWORD>(Coop::Entity(n)));
			}
			CallClientCommand();
			if (n != 0)
				for (const DWORD at : clientCommandEnt0)
					Utils::Hook::Set<DWORD>(at + 1, 0xC81418);
		}

		void ExecuteInputs(const Frame& f);
		void ApplySessionSkill(int skill, int tick);
		void ArmRestart(int command, int tick);

		void Execute(const Frame& f)
		{
			// test only, set on BOTH PCs: players keep full health (done at the same point of the same tick on both, so it stays deterministic)
			if (coop_testgod && coop_testgod->current.enabled)
				for (int p = 0; p < 2; p++)
					if (*reinterpret_cast<int*>(Coop::Entity(p) + 0x144) > 0)
						*reinterpret_cast<int*>(Coop::Entity(p) + 0x144) = 100;
			// level scripts give the view hands only to level.player (setViewModel -> ps.viewmodelIndex +0xE0); without them player 2's
			// cgame gets no viewmodel DObj (CG_RegisterWeapon 0x430FF0) and crashes at 0x430A28 when he holds a weapon (run p2l).
			// While player 2 has none he gets player 1's, at the same point of the tick on both PCs; from then on the level script
			// keeps each player's (maps\_coop_looks.gsc hands_watch: the mission's, or his own choice of the looks add-on).
			{
				const int hands1 = *reinterpret_cast<int*>(Coop::GameClient(0) + 0xE0);
				int& hands2 = *reinterpret_cast<int*>(Coop::GameClient(1) + 0xE0);
				if (!hands2 && hands1)
					hands2 = hands1;
			}
			ExecuteInputs(f);
		}

		// Resync after a desync (MW2 Enhanced's netwatch + saves_resync): the partner reports the first differing tick and its last
		// checkpoint's tag (coopDesync); the host, when its own last checkpoint has the same tag and was taken before that tick, at
		// most twice per checkpoint and 15 s apart, sends the client command "coopresync <tag>": the frames run it on both PCs at
		// one tick, each arms the reload of its own copy 1 s later (the death reload's way: held until the partner has the tick).
		// Both copies hold the same state (committed at the same tick of the same session), so the pair is equal again.
		ULONGLONG lastResync = 0;
		std::map<std::string, int> resyncCount;

		// What this PC's player is told of the lockstep's health (MW2 Enhanced's netwatch notices), as a line where the chat's are.
		enum Note { NOTE_DESYNC, NOTE_RESYNC, NOTE_RESYNCFAIL, NOTE_RESYNCED, NOTE_FILES, NOTE_USELESS, NOTE_COUNT };
		const char* const NOTE_NAMES[NOTE_COUNT] = { "T_NET_DESYNC_FMT", "T_NET_RESYNC_FMT", "T_NET_RESYNCFAIL_FMT", "T_NET_RESYNCED",
			"T_NET_FILES", "T_NET_USELESS" };
		const char* const NOTE_WORDS[NOTE_COUNT] = { "desync", "resync", "fail", "resynced", "files", "useless" };

		void ShowNote(int kind, int secs)
		{
			if (kind < 0 || kind >= NOTE_COUNT)
				return;
			const char* name = NOTE_NAMES[kind];
			if (kind <= NOTE_RESYNCFAIL)
				CoopChat::LocalLine(Utils::String::VA(CoopTexts::GameFormat(name, "d").c_str(), secs));
			else
				CoopChat::LocalLine(CoopTexts::Game(name));
			if (kind == NOTE_FILES || kind == NOTE_USELESS)
				CoopChat::LocalLine(CoopTexts::Game(kind == NOTE_FILES ? "T_NET_FILES2" : "T_NET_USELESS2"));
			Coop::Log("net: shown: %s", name);
		}

		// the host: this PC's player and the partner's are told (the partner by coopNetNote)
		void NoteBoth(int kind, int secs)
		{
			ShowNote(kind, secs);
			SendOOB(Utils::String::VA("coopNetNote %u %s %d", LifeId(), NOTE_WORDS[kind], secs));
		}

		// Games that went apart within 100 frames (5 s) of a level's start or a load differed from its start: a checkpoint cannot
		// help when the two PCs' files of the mission differ (CoopMapCheck), and is loaded twice at most on one map when they do not.
		constexpr int EARLY_FRAMES = 100;
		constexpr int EARLY_LOADS = 2;
		std::string earlyMap;
		int earlyCount = 0;
		std::uint32_t earlyLife = 0;
		int stopKind = -1, stopTimes = 0; // the notice given in place of a checkpoint, and how often (shown again 15 s later three
		ULONGLONG stopAt = 0;             // times, then every 2 minutes, as the partner's report comes again)
		struct HeldDesync
		{
			int tick = 0, agreed = -1;
			std::string tag;
			ULONGLONG since = 0;
		} heldDesync; // the host waits up to 4 s for the partner's files of the mission when the games differed early

		void ArmResync(const std::string& args, int tick)
		{
			std::istringstream in(args);
			std::string tag;
			int desyncTick = 0;
			in >> tag >> desyncTick;
			Coop::Progress own;
			if (!Coop::ReadProgress(own) || own.tag != tag)
			{
				Coop::Log("net: resync %s at tick %d: this PC's last checkpoint is %s, not loaded", tag.c_str(), tick, own.tag.c_str());
				return;
			}
			if (reloadTick || reloadPending)
				return;
			ShowNote(NOTE_RESYNC, desyncTick / 1000);
			resyncWatch = true;
			reloadTick = tick + 1000;
			pendingCmd = std::string("loadgame coop/") + own.LoadPath() + "\n";
			Coop::Log("net: resync: both PCs load the checkpoint %s (save\\coop\\%s) at tick %d", tag.c_str(), own.LoadPath().c_str(), reloadTick);
		}

		// a notice in place of a checkpoint, both PCs (again 15 s later three times, then every 2 minutes)
		std::uint32_t stopLife = 0;

		void StopNote(int kind, int secs, ULONGLONG now)
		{
			// (a new level life, a restart or a load, shows it at once and counts the repeats anew, as MW2 Enhanced's told_gen)
			if (kind != stopKind || stopLife != LifeId())
				stopTimes = 0;
			else if (now - stopAt < (stopTimes >= 3 ? 119000ull : 14000ull)) // (the partner's report comes every 15 s)
				return;
			stopKind = kind;
			stopLife = LifeId();
			stopTimes++;
			stopAt = now;
			NoteBoth(kind, secs);
		}

		void HostDesync(int tick, const std::string& partnerTag, int agreed)
		{
			Coop::Progress own;
			const ULONGLONG now = GetTickCount64();
			const bool early = agreed >= 0 && agreed < EARLY_FRAMES;
			const int differs = CoopMapCheck::Differs();
			if (early && differs < 0)
			{
				// the partner's files of the mission are not known yet: his packet is waited for (Pump calls this again)
				if (!heldDesync.since)
				{
					heldDesync = HeldDesync{ tick, agreed, partnerTag, now };
					Coop::Log("net: desync at tick %d, %d frames after the start: waiting for the partner's files of the mission", tick, agreed);
				}
				if (now - heldDesync.since < 4000)
					return;
			}
			heldDesync = HeldDesync{};
			const std::string map = CoopMapCheck::Map();
			if (map != earlyMap)
			{
				earlyMap = map;
				earlyCount = 0;
			}
			if (early && earlyLife != LifeId())
			{
				earlyLife = LifeId();
				earlyCount++;
			}
			const int stop = !early ? -1 : differs > 0 ? NOTE_FILES : earlyCount > EARLY_LOADS ? NOTE_USELESS : -1;
			if (stop >= 0)
			{
				Coop::Log("net: desync at tick %d: no checkpoint is loaded for it: %s (%d frames agreed before, %d. time on this map)", tick,
					stop == NOTE_FILES ? "the two PCs' files of this mission differ" : "the games differ from its start each time", agreed,
					earlyCount);
				StopNote(stop, tick / 1000, now);
				return;
			}
			const char* why = nullptr;
			if (!Coop::ReadProgress(own))
				why = "no checkpoint on the host";
			else if (own.tag != partnerTag)
				why = "the partner's last checkpoint differs";
			else if (TagTime(own.tag) < 0 || TagTime(own.tag) >= tick)
				why = "the checkpoint is not older than the desync";
			else if (lastResync && now - lastResync < 15000)
				why = "a resync ran less than 15 s ago";
			else if (resyncCount[own.tag] >= 2)
				why = "this checkpoint was loaded twice already";
			if (why)
			{
				Coop::Log("net: desync at tick %d (partner's checkpoint %s): no resync, %s", tick, partnerTag.c_str(), why);
				// (a resync less than 15 s ago: the partner's report comes again in 15 s)
				if (!(lastResync && now - lastResync < 15000))
					StopNote(differs > 0 ? NOTE_FILES : NOTE_RESYNCFAIL, tick / 1000, now);
				return;
			}
			lastResync = now;
			resyncCount[own.tag]++;
			Coop::Log("net: desync at tick %d: resync from the checkpoint %s (%d. time)", tick, own.tag.c_str(), resyncCount[own.tag]);
			Command::Execute(Utils::String::VA("coopresync %s %d", own.tag.c_str(), tick), false);
		}

		// SV_LinkEntity 0x5C8B80 (entity in EDI; ClientThink_real 0x4A38D0 calls it at 0x4A3ABB): the entity's world links from its
		// r.currentOrigin (+0xE0), r.linked +0xA4
		void LinkEntity(std::uint8_t* ent)
		{
			__asm
			{
				push edi
				mov edi, ent
				mov eax, 0x5C8B80
				call eax
				pop edi
			}
		}

		// The other player's body where each player's own PC showed it. A PC predicts its player's commands against the other
		// player's body as its cgame draws it (CG_ClipMoveToEntity collides with the drawn pose): his entity's trajectory of the
		// last frame (G_PlayerStateToEntityStateExtrapolate: TR_LINEAR_STOP from his last command's time, its velocity for up to
		// 50 ms) at that frame's time, which the drawing reaches as the next frame comes. The server ran the host's commands against
		// the partner where his last command left him: the partner's commands lag the host's frames by the round trip, so the
		// host's PC draws him 50 ms ahead of that, ~9 units at a run, and the host's player bumped into a body that was not there
		// (the host's own prediction missed up to 8.5 units in killhouse, 11 December). For each player's commands the other's body
		// goes to that drawn point, then back. Both PCs do it: the same moves. Each player keeps the other's collision (the owner's
		// wish, 12 December: no walking through each other).
		Game::dvar_s* coop_net_rewind = nullptr;
		// Both PCs must do it or neither, else the moves differ: the session's value is the host's dvar at the launch (coopLaunch's
		// 23rd field), as the host's other session options are. Each PC read its own dvar before: one PC with it off desynced.
		bool sessionRewind = true;

		// a player's body on the trajectory of his entity state (es.lerp.pos +0xC: trType, trTime, trDuration, trBase, trDelta;
		// BG_EvaluateTrajectory's TR_LINEAR_STOP) at `time`
		void BodyAt(const std::uint8_t* ent, int time, float* out)
		{
			const int trType = *reinterpret_cast<const int*>(ent + 0xC);
			const int trTime = *reinterpret_cast<const int*>(ent + 0x10);
			const int trDuration = *reinterpret_cast<const int*>(ent + 0x14);
			const float* base = reinterpret_cast<const float*>(ent + 0x18);
			const float* delta = reinterpret_cast<const float*>(ent + 0x24);
			float dt = 0.0f;
			if (trType == 3) // TR_LINEAR_STOP
				dt = static_cast<float>(std::max(0, std::min(time, trTime + trDuration) - trTime)) * 0.001f;
			for (int i = 0; i < 3; i++)
				out[i] = base[i] + dt * delta[i];
		}

		void ExecuteInputs(const Frame& f)
		{
			float shown[2][3];
			for (int q = 0; q < 2; q++)
				BodyAt(Coop::Entity(q), f.time - TICK, shown[q]);
			for (int p = 0; p < 2; p++)
			{
				if (*reinterpret_cast<int*>(Coop::GameClient(p) + 0xB2D8) != 2)
					continue;
				for (const auto& [seq, text] : f.rel[p])
				{
					if (seq <= execRelSeq[p])
						continue;
					execRelSeq[p] = seq;
					Coop::LogQuiet("net: command of player %d (seq %d) at tick %d: %s", p + 1, seq, f.time, text.c_str());
					// QA (cheats only): "coopexit <map>" = what the script changelevel(map) does (GScr_ChangeLevel 0x4D2ED0), on both PCs
					// at this tick: map name 0xE0D988, flag 0xE198FC for G_RunFrame's level exit 0x4B9C60 -> 0x4B9E40 -> 0x4B9DC0
					const auto* cheats = Dvars::Functions::Dvar_FindVar("sv_cheats");
					if (text.rfind("coopexit ", 0) == 0 && cheats && cheats->current.enabled && ValidMapName(text.substr(9)))
					{
						strncpy_s(reinterpret_cast<char*>(0xE0D988), 64, text.c_str() + 9, _TRUNCATE);
						*reinterpret_cast<int*>(0xE19908) = 0;
						*reinterpret_cast<int*>(0xE1990C) = 0;
						*reinterpret_cast<int*>(0xE198FC) = 1;
						continue;
					}
					// a key command notification of this player (CommandNotify_Hook)
					if (text.rfind("coopcmdn ", 0) == 0)
						Coop::CommandNotify(p, text.c_str() + 9);
					// the host's resync (HandleOOB coopDesync): both PCs load the checkpoint <tag> 1 s from this tick, as the death reload
					else if (text.rfind("coopresync ", 0) == 0 && p == 0)
						ArmResync(text.substr(11), f.time);
					// the checkpoint this player's PC holds, said when a reload was armed (SayHeld; DecideReload reads both)
					else if (text.rfind("coopckpt ", 0) == 0)
					{
						heldTag[p] = text.substr(9);
						heldKnown[p] = true;
					}
					// the host's sv_cheats in the developer console (CoopConsole.cpp): both PCs at this tick
					else if (text.rfind("coopcheats ", 0) == 0)
					{
						if (p == 0)
							CoopConsole::SetCheats(std::atoi(text.c_str() + 11) != 0);
					}
					// the host's difficulty chosen in a menu (SkillCommand_Hook): both PCs at this tick
					else if (text.rfind("coopskill ", 0) == 0)
					{
						if (p == 0)
							ApplySessionSkill(std::atoi(text.c_str() + 10), f.time);
					}
					// the host's restart or last checkpoint from the pause menu (RestartCommand_Hook): both PCs at this tick
					else if (text.rfind("cooprestart ", 0) == 0)
					{
						if (p == 0)
							ArmRestart(std::atoi(text.c_str() + 12), f.time);
					}
					// QA (cheats only): "coophurt <damage> [attacker]" = damage this player through G_Damage, on both PCs at this tick
					// (attacker: the player 1 or 2 the damage comes from, else the world)
					else if (text.rfind("coophurt ", 0) == 0 && cheats && cheats->current.enabled)
					{
						int dmg = 0;
						int by = 0;
						std::istringstream hin(text.substr(9));
						hin >> dmg >> by;
						Coop::Hurt(p, dmg, 0, -1000.0f, by >= 1 && by <= 2 ? by - 1 : -1);
					}
					// QA (cheats only): "coopqaset <dvar> <value ...>" = set a coop_qa_* dvar on both PCs at this tick (the QA dvars level
					// scripts read: coop_qa_cmd, coop_qa_kh, ...; a dvar set on one PC alone would be a desync)
					else if (text.rfind("coopqaset coop_qa_", 0) == 0 && cheats && cheats->current.enabled)
					{
						const size_t sp = text.find(' ', 10);
						const std::string name = text.substr(10, sp == std::string::npos ? std::string::npos : sp - 10);
						std::string value = sp == std::string::npos ? "" : text.substr(sp + 1);
						if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
							value = value.substr(1, value.size() - 2);
						Dvars::Functions::Dvar_SetStringByName(name.c_str(), value.c_str());
					}
					else
						ClientCommandFor(p, text);
					if (p == CoopNet::LocalClient() && role == CoopNet::ROLE_PARTNER)
						*reinterpret_cast<int*>(CL_RELACK) = std::max(*reinterpret_cast<int*>(CL_RELACK), seq);
				}
				std::uint8_t* other = Coop::Entity(1 - p);
				float otherNow[3];
				std::memcpy(otherNow, other + 0xE0, sizeof(otherNow));
				const bool moveOther = !f.cmds[p].empty() && sessionRewind && other[0xA4]
					&& *reinterpret_cast<int*>(Coop::GameClient(1 - p) + 0xB2D8) == 2 && std::memcmp(otherNow, shown[1 - p], sizeof(otherNow)) != 0;
				if (moveOther)
				{
					std::memcpy(other + 0xE0, shown[1 - p], sizeof(otherNow));
					LinkEntity(other);
					rewinds++;
				}
				if (p == CoopNet::LocalClient() && !f.cmds[p].empty())
				{
					// test: the other's body where this PC's cgame last had it against where this PC's commands now meet it
					const float* at = reinterpret_cast<float*>(other + 0xE0);
					const float dx = at[0] - cgOtherPose[0], dy = at[1] - cgOtherPose[1], dz = at[2] - cgOtherPose[2];
					const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
					poseFrames++;
					poseDiffSum += d;
					poseDiffMax = std::max(poseDiffMax, d);
				}
				for (const auto& c : f.cmds[p])
				{
					const int st = *reinterpret_cast<const int*>(c.data());
					if (st > *reinterpret_cast<int*>(Coop::ServerClient(p) + 0x2410))
					{
						const bool own = role == CoopNet::ROLE_PARTNER && p == CoopNet::LocalClient();
						if (own)
							CheckOwnCmd(*reinterpret_cast<int*>(Coop::ServerClient(p) + 0x2410), c, f.time);
						const bool down = (CmdButtons(c) & 1) != 0;
						const bool press = down && !execDown[p];
						if (press)
							execPresses[p]++;
						execDown[p] = down;
						// a press with a lock-on weapon (Stinger, Javelin; lock flags set): its weapon state here, before and over the next
						// commands, to tell a refused shot (no lock, a friendly in the crosshair, in the air) from a lost one (12 December)
						auto* ps = reinterpret_cast<Game::playerState_s*>(Coop::GameClient(p));
						const int stateBefore = ps->weaponstate;
						if (press && ps->weapLockFlags)
						{
							Coop::Log("net: player %d presses fire with a lock-on weapon at tick %d (the command's weapon %d): weapon %u weaponstate %d delay %d time %d lock %x"
								" weapflags %x ground %d ads %.2f pmf %x", p + 1, f.time, static_cast<int>(static_cast<std::uint8_t>(c[20])), ps->weapon, ps->weaponstate, ps->weaponDelay, ps->weaponTime,
								ps->weapLockFlags, ps->weapFlags, ps->groundEntityNum, ps->fWeaponPosFrac, ps->pm_flags);
							lockTrace[p] = 16;
						}
						Coop::Think(p, c.data());
						if (lockTrace[p] > 0)
						{
							lockTrace[p]--;
							if (press || ps->weaponstate != stateBefore)
								Coop::Log("net: player %d after a command (fire %d): weapon %u weaponstate %d delay %d time %d lock %x weapflags %x",
									p + 1, down ? 1 : 0, ps->weapon, ps->weaponstate, ps->weaponDelay, ps->weaponTime, ps->weapLockFlags, ps->weapFlags);
						}
						if (own)
							CompareOwnRun(st, c, f.time);
					}
				}
				// (back where it is, unless his commands moved it meanwhile: a script's setorigin of the other player stays)
				if (moveOther && !std::memcmp(other + 0xE0, shown[1 - p], sizeof(otherNow)))
				{
					std::memcpy(other + 0xE0, otherNow, sizeof(otherNow));
					LinkEntity(other);
				}
			}
		}

		void HoldCorpseCount();

		// G_RunFrame state 1: the co-op frame for tick T = level.time.
		void __cdecl HandOver1()
		{
			if (!CoopNet::Active())
			{
				if (CoopSplit::Active())
				{
					// where this level life began: the level time went back (a load, a restart) or jumped (a save's time after the
					// load's first frames)
					const int now = LevelTime();
					if (splitPrevTime < 0 || now < splitPrevTime || now - splitPrevTime > 500)
						splitLifeStart = now;
					splitPrevTime = now;
				}
				Utils::Hook::Call<void()>(HandOver_f)();
				return;
			}
			const int t = LevelTime();
			HoldCorpseCount();
			if (role == CoopNet::ROLE_HOST)
			{
				if (!partnerLoaded)
					return; // load-time frames (settle, G_LoadLevel): no input on either PC (reliable commands wait in the ring)
				Frame f;
				f.time = t;
				f.hash = StateHash(t);
				if (const RecTick* kept = RecOf(t))
					f.dv = kept->dvSum;
				f.cmds[0] = TakeLocalCmds(0);
				InjectPresses(f.cmds[0], 0, MadePresses().data(), f.cmds[0].size()); // its commands taken after a hold share one serverTime
				std::sort(partnerQueue.begin(), partnerQueue.end(), [](const Cmd& a, const Cmd& b)
				{
					return *reinterpret_cast<const int*>(a.data()) < *reinterpret_cast<const int*>(b.data());
				});
				// more of them than a block holds (a late packet's with those after it): the rest in the next frames, so that each runs
				// as the partner's own PC already showed it. Folded, they ran otherwise there, and he was thrown back (11 December)
				const bool keepAll = !coop_net_merge || coop_net_merge->current.enabled;
				FoldCmds(partnerQueue, keepAll ? MAX_QUEUED_CMDS : MAX_CMDS_PER_BLOCK);
				const size_t framed = std::min<size_t>(partnerQueue.size(), MAX_CMDS_PER_BLOCK);
				InjectPresses(partnerQueue, 1, partnerPresses, framed);
				f.cmds[1].assign(partnerQueue.begin(), partnerQueue.begin() + framed);
				partnerQueue.erase(partnerQueue.begin(), partnerQueue.begin() + framed);
				{
					// reliable commands in what the commands leave of one packet (FRAME_BYTES_MAX); the first player's next one goes
					// even when it alone is longer, the host's on odd ticks, the partner's on even ones
					std::vector<std::uint8_t> cmdBytes;
					PutCmds(cmdBytes, f.cmds[0]);
					PutCmds(cmdBytes, f.cmds[1]);
					const size_t base = 12 + cmdBytes.size() + 2; // (a frame's time, hash and dvar sum)
					size_t room = base < FRAME_BYTES_MAX ? FRAME_BYTES_MAX - base : 0;
					const int first = (t / TICK) & 1 ? 0 : 1;
					for (int k = 0; k < 2; k++)
					{
						const bool force = k == 0;
						if ((k == 0 ? first : 1 - first) == 0)
						{
							f.rel[0] = TakeLocalReliable(room, force);
							continue;
						}
						size_t n = 0;
						for (; n < partnerRelQueue.size(); n++)
						{
							const size_t need = 6 + partnerRelQueue[n].second.size();
							if (need > room && !(force && n == 0))
								break;
							room -= (std::min)(need, room);
						}
						f.rel[1].assign(partnerRelQueue.begin(), partnerRelQueue.begin() + n);
						partnerRelQueue.erase(partnerRelQueue.begin(), partnerRelQueue.begin() + n);
					}
				}
				Serialize(f);
				Execute(f);
				lastTickTime = GetTickCount64();
				frames[t] = std::move(f);
				SendFrames(true);
				if (reloadTick && t >= reloadTick && !reloadPending)
				{
					reloadPending = true; // the host reloads once the partner holds this tick (Pump)
					reloadPendingSince = GetTickCount64();
					reloadTick = t;
				}
				return;
			}
			auto it = frames.find(t);
			if (it == frames.end())
			{
				if (hostSawFrames && missing++ < 20)
					Coop::Log("net: MISSING frame %d (executed up to %d)", t, lastExecuted);
				return;
			}
			const std::uint32_t mine = StateHash(t);
			if (const RecTick* kept = RecOf(t); kept && kept->dvSum != it->second.dv)
				DvDiffers(t, it->second.dv, kept->dvSum);
			if (mine == it->second.hash)
			{
				hashOk++;
				if (firstBad < 0 && ++lifeOk == EARLY_FRAMES)
					Coop::Log("net: %d frames agreed in this level life (after a resync: %s)", lifeOk, resyncWatch ? "yes" : "no");
				if (firstBad < 0 && lifeOk == EARLY_FRAMES && resyncWatch)
				{
					// the games agree again after the resync's load: both players are told
					resyncWatch = false;
					ShowNote(NOTE_RESYNCED, 0);
					SendOOB(Utils::String::VA("coopNetNote %u resynced 0", LifeId()));
				}
			}
			else
			{
				hashBad++;
				const ULONGLONG now = GetTickCount64();
				if (firstBad < 0)
				{
					firstBad = t;
					firstAgreed = lifeOk;
					Coop::Log("net: STATE HASH DIFFERS first at tick %d (host %08x, partner %08x), %d frames agreed before in this level life", t,
						it->second.hash, mine, lifeOk);
					ShowNote(NOTE_DESYNC, t / 1000);
				}
				if (!lastDesyncSend || now - lastDesyncSend >= 15000)
				{
					// resync (MW2 Enhanced's saves_resync): the host decides whether both PCs load the last common checkpoint; the report
					// comes again every 15 s while the games differ
					lastDesyncSend = now;
					Coop::Progress own;
					const std::string tag = Coop::ReadProgress(own) ? own.tag : "-";
					for (int k = 0; k < 3; k++)
						SendOOB(Utils::String::VA("coopDesync %u %d %s %d", LifeId(), firstBad, tag.c_str(), firstAgreed));
					Coop::Log("net: desync reported to the host (this PC's last checkpoint %s)", tag.c_str());
					SendRec(firstBad); // what this PC hashed at that tick: the host says what differs
				}
			}
			Execute(it->second);
			lastExecuted = t;
			lastTickTime = GetTickCount64();
			if (reloadTick && t >= reloadTick)
			{
				reloadTick = t;
				reloadPending = true;
				QueueReload();
				reloadPending = true; // no more steps of this level life
			}
			frames.erase(frames.begin(), frames.upper_bound(t));
		}

		void __cdecl HandOver7()
		{
			if (!CoopNet::Active())
				Utils::Hook::Call<void()>(HandOver_f)();
		}

		// Partner: a wait for a frame of `ms` is over.
		void WaitEnded(ULONGLONG ms)
		{
			const ULONGLONG now = GetTickCount64();
			waitTotal += ms;
			if (ms < 60)
				return;
			waits++;
			if (lastWaitEnd && now - lastWaitEnd < WAITS_TOGETHER && ms < 5000)
				bufferMs = std::min(bufferMs + static_cast<float>(ms), static_cast<float>(BUFFER_MAX));
			lastWaitEnd = now;
		}

		// Partner: the game time to run this engine frame, `cap` ms of it being in the frames held (IW4 runs all of it when more than
		// 100 ms are held: after each wait the picture jumps by the whole wait, and the next late packet makes it stand again).
		int PlayoutCap(int msec, int cap)
		{
			const ULONGLONG now = GetTickCount64();
			if (bufferAt && bufferMs > 0)
				bufferMs = std::max(0.0f, bufferMs - static_cast<float>(now - bufferAt) * BUFFER_DECAY / 1000.0f);
			bufferAt = now;
			const int over = cap - (TICK - 1) - CUSHION - static_cast<int>(bufferMs) - msec;
			if (over > SNAP_BEHIND)
			{
				catchUpCarry = 0;
				return over + msec;
			}
			if (over > 0)
			{
				const float speed = std::clamp(static_cast<float>(over) / CATCHUP_MS, 0.1f, 1.0f);
				catchUpCarry += static_cast<float>(msec) * speed;
				const int extra = std::min(static_cast<int>(catchUpCarry), over);
				catchUpCarry -= static_cast<float>(static_cast<int>(catchUpCarry));
				msec += extra;
			}
			else if (over < -TICK)
			{
				const float speed = std::clamp(1.0f + static_cast<float>(over + TICK) / SLOWDOWN_MS, 0.5f, 1.0f);
				catchUpCarry += static_cast<float>(msec) * speed;
				msec = std::min(static_cast<int>(catchUpCarry), msec);
				catchUpCarry -= static_cast<float>(msec);
			}
			return std::min(msec, cap);
		}

		// Time the server stepper may use this engine frame; -1 = skip it (held), like SV_Frame's cl_paused path.
		int __cdecl StepCap(int msec)
		{
			if (dropMessage[0])
			{
				static char msg[256];
				std::memcpy(msg, dropMessage, sizeof(msg));
				dropMessage[0] = 0;
				Game::Com_Error(1, "%s", msg); // ERR_DROP: back to the main menu with the message (longjmp)
			}
			if (!CoopNet::Active())
				return msec;
			if (auto* smoothing = *reinterpret_cast<Game::dvar_s**>(0x14C30B0))
				smoothing->current.enabled = false;
			const int t = NextTick();
			const int accum = *reinterpret_cast<int*>(STEP_ACCUM);
			bool skip = false;
			if (role == CoopNet::ROLE_HOST)
			{
				const int behind = static_cast<int>(frames.size());
				if (!hostHolding && behind >= MAX_BEHIND)
				{
					hostHolding = true;
					holdSince = GetTickCount64();
					Coop::Log("net: host holds at tick %d, partner %d frame(s) behind (acked %d)", t, behind, partnerAck);
				}
				else if (hostHolding && behind < MIN_BEHIND)
				{
					hostHolding = false;
					heldMs += GetTickCount64() - holdSince;
					Coop::Log("net: host resumes at tick %d", t);
				}
				skip = !partnerLoaded || hostHolding || reloadPending;
			}
			else
			{
				int held = 0;
				while (frames.count(t + held * TICK))
					held++;
				if (!held && hostSawFrames && !reloadPending)
				{
					const ULONGLONG now = GetTickCount64();
					if (!waitSince)
						waitSince = now;
					waitMax = std::max(waitMax, now - waitSince);
				}
				else
				{
					if (waitSince)
						WaitEnded(GetTickCount64() - waitSince);
					waitSince = 0;
				}
				if (!held || reloadPending)
					skip = true;
				else
				{
					const int cap = held * TICK + (TICK - 1) - accum;
					if (coop_net_smooth && coop_net_smooth->current.enabled)
						msec = PlayoutCap(msec, cap);
					else
						msec = held > 2 ? cap : std::min(msec, cap); // fast forward when more than 100 ms behind (IW4)
					if (msec < 0)
						msec = 0;
					jumpMax = std::max(jumpMax, msec);
				}
			}
			if (skip)
			{
				*reinterpret_cast<int*>(0x85BC10) = msec;
				*reinterpret_cast<int*>(0x85BC14) = 0;
				return -1;
			}
			return msec;
		}

		// SV_WaitServer before a server command: the prepared frame runs at once, outside StepCap's count. Not in a session where
		// StepCap would not let it run: the partner without the host's frame for it (it ran without input: a desync), the host
		// before the partner's level is loaded (a frame the partner never gets). It stays prepared; the command runs without it.
		// The session's own reloads (QueueReload) end this level life: as always.
		void __declspec(naked) ServerCommandWait_Stub()
		{
			__asm
			{
				pushad
				call CoopNet::HoldPendingFrame
				test al, al
				popad
				jnz without
				cmp dword ptr ds:[0x14C30AC], 0
				je without
				push 0x5305E9
				retn
			without:
				push 0x530696
				retn
			}
		}

		void __declspec(naked) Stepper_Stub()
		{
			__asm
			{
				push ecx
				push edx
				push eax
				call StepCap
				add esp, 4
				pop edx
				pop ecx
				cmp eax, -1
				je skip
				push 0x5C8360
				ret
			skip:
				ret
			}
		}

		// Server commands to one player (Phase 4). SP queues every server command in client 0's reliable buffer, and each frame
		// SV_SendClientMessages hands that buffer to the local client (CL_ParseCommandString), whatever player that client shows.
		// Most commands are the level's (configstrings "cs", sounds, level audio "reverb"/"eq" on level.player, ...): both PCs need them
		// and they stay as they are. The player-targeted ones come from SV_GameSendServerCommand(clientNum, ...) inlined in the
		// senders below, each with "TEST reg,reg; JA skip" before clients + clientNum * 0xD728, i.e. client 0 only: player 2 got none
		// of his, and the partner's client ran player 1's (his weapon switched with player 1's). For these 14 senders:
		// - the JA is NOPed (bytes checked first), so a command for client 1 is sent too;
		// - their call to SV_SendServerCommand 0x5C7F00 goes through TargetedSend_Stub, which marks the command as targeted;
		// - after formatting (0x5C7F2F, EDI = client) a targeted command for this PC's player goes to client 0's buffer (the one this
		//   PC's client reads), one for the other PC's player is dropped (his own PC sends it: same simulation).
		// Left as they were: the 5 audio senders (eq, reverb, deactivatereverb, setchannelvol, deactivatechannelvol: the levels call
		// them on level.player for the level's sound, so both PCs keep getting them) and the console print at 0x4AD607 (its branch
		// goes on into client connection code). Server commands reach only the clients: the simulation is the same on both PCs.
		constexpr DWORD TARGETED_SENDERS[][2] = { // { JA of the client-0-only guard, CALL 0x5C7F00 of the client path }
			{ 0x4AC640, 0x4AC654 }, // print
			{ 0x4AD048, 0x4AD05C }, // god
			{ 0x4AD0D8, 0x4AD0EC }, // demigod
			{ 0x4AD168, 0x4AD17C }, // notarget
			{ 0x4AD209, 0x4AD21D }, // noclip
			{ 0x4AD2A9, 0x4AD2BD }, // ufo
			{ 0x4AD367, 0x4AD37B }, // print
			{ 0x4AD581, 0x4AD599 }, // print
			{ 0x4B4BA5, 0x4B4BB9 }, // gm GAME_PICKUP_AMMO / CLIPONLY_AMMO
			{ 0x4B4E8C, 0x4B4EA0 }, // menu_show_notify
			{ 0x4A93AE, 0x4A93C2 }, // popupopen (openMenu: a script menu on its player's PC only; before, player 1's opened on both PCs and player 2's on none)
			{ 0x4B51D0, 0x4B51E4 }, // gm
			{ 0x4F1896, 0x4F18AC }, // sw (G_SelectWeapon: switchToWeapon, give)
			{ 0x4F18E6, 0x4F18FC }, // offhand (setOffhandSecondaryClass)
		};

		int targetedSend = 0;
		int routedLogged = 0;

		void __declspec(naked) TargetedSend_Stub()
		{
			__asm
			{
				mov targetedSend, 1
				push 0x5C7F00
				ret
			}
		}

		std::uint8_t* __cdecl ServerCommandTarget(std::uint8_t* cl, const char* text)
		{
			const bool targeted = targetedSend != 0;
			targetedSend = 0;
			auto* clients = *reinterpret_cast<std::uint8_t**>(0x14C2BA0);
			const auto offset = cl && clients ? cl - clients : -1;
			const int n = offset >= 0 && offset % 0xD728 == 0 ? static_cast<int>(offset / 0xD728) : -1;
			CoopSplit::ServerCommand(targeted ? n : -1, text);
			if (!targeted || !cl || Coop::Players() < 2 || !clients)
				return cl;
			const int local = CoopNet::Active() ? CoopNet::LocalClient() : 0;
			const bool mine = n == local;
			// a one-process test bot has no client: it takes the weapon the server selects for it ("sw <index>")
			if (!mine && !CoopNet::Active() && n == 1 && text && !std::strncmp(text, "sw ", 3))
				Coop::SetBotWeaponSelect(std::atoi(text + 3));
			if (routedLogged < 200)
			{
				routedLogged++;
				Coop::Log("net: command for player %d (%s) at tick %d: %.80s", n + 1, mine ? "this PC" : "the other PC", Coop::LevelTimeNow(),
					text ? text : "");
			}
			return mine ? clients : reinterpret_cast<std::uint8_t*>(-1);
		}

		void __declspec(naked) ServerCommandTarget_Stub()
		{
			__asm
			{
				pushad
				lea eax, [esp + 0x24]  // the formatted text (the sender's buffer at [esp+4] before PUSHAD)
				push eax
				push edi
				call ServerCommandTarget
				add esp, 8
				mov [esp], eax      // popad loads it into EDI (pushed last)
				popad
				cmp edi, -1
				je drop
				test edi, edi       // the replaced code: TEST EDI,EDI / JZ 0x5C7F40 / MOV EAX,[EDI+8]
				jz all
				mov eax, [edi + 8]
				push 0x5C7F36
				ret
			all:
				push 0x5C7F40
				ret
			drop:
				push 0x5C7F89       // POP EDI, free the text buffer, RET
				ret
			}
		}

		// Key command notifications (player notifyOnCommand, used by the tutorial hints of every level and by killhouse's course: keyHint,
		// the sprint to the finish): SP runs them on this PC at once and always on entity 0 — Cmd_CheckNotify 0x531300, for a command
		// this PC executes (a key: "+attack", "+sprint", ...), calls G_AddCommandNotify 0x4A8570 at 0x531365, which notifies
		// g_entities[0] (Scr_NotifyNum 0x5571D0). In a session that was a desync (the partner's keys notified player 1 on the partner's
		// PC only). Now the notification is a reliable command of this PC's player ("coopcmdn <notify>") that the frames run on both
		// PCs at one tick, on that player's entity (ExecuteInputs -> Coop::CommandNotify).
		void __cdecl CommandNotify_Hook(unsigned int notify)
		{
			if (!CoopNet::Active())
			{
				Utils::Hook::Call<void(unsigned int)>(0x4A8570)(notify);
				return;
			}
			const char* name = Game::SL_ConvertToString(notify & 0xFFFF);
			if (!name || !*name)
				return;
			int& seq = *reinterpret_cast<int*>(CL_RELSEQ);
			const int ack = *reinterpret_cast<int*>(CL_RELACK);
			if (seq - ack >= 255)
				return; // the ring is full: drop this notification rather than a command
			seq++;
			char* slot = reinterpret_cast<char*>(0x819680 + ((seq & 0xFF) << 10)); // clc.reliableCommands[256][1024]
			_snprintf_s(slot, 1024, _TRUNCATE, "coopcmdn %s", name);
		}

		// Bodies (Phase 3, maps/_coop.gsc): every player has a body entity (script model) in the simulation; this PC's own player's body
		// is left out of this PC's snapshots (svFlags SVF_NOCLIENT 0x1 at +0xA6 only while the snapshot is built), so the camera is not
		// inside it. The script publishes the entity numbers in the dvars coop_body0 / coop_body1 (same on both PCs).
		int hiddenBodyEnt = -1;
		std::uint8_t hiddenBodyFlags = 0;

		// Entities a scene shows on one player's PC only (the view-hands rig of a first-person scene: on the other PC it would hang in
		// the air): "ent coopshowonlyto( player )". Left out of the other PC's snapshots the same way as the own body.
		std::vector<std::pair<int, int>> ownedEnts;                 // entity number -> player
		std::vector<std::pair<int, std::uint8_t>> ownedHidden;      // hidden in the snapshot being built, with its svFlags

		void HideOwnedFor(int local)
		{
			ownedHidden.clear();
			for (size_t i = 0; i < ownedEnts.size();)
			{
				std::uint8_t* e = Coop::Entity(ownedEnts[i].first);
				if (!e[0xA8])
				{
					ownedEnts.erase(ownedEnts.begin() + i); // freed: forget it
					continue;
				}
				if (ownedEnts[i].second != local)
				{
					ownedHidden.emplace_back(ownedEnts[i].first, e[0xA6]);
					e[0xA6] |= 1;
				}
				i++;
			}
		}

		// A player who watches another player's camera (a level told from one player's eyes: The Coup): "player coopspectate( n )",
		// set on both PCs alike. His PC's snapshots carry player n's playerState (position, head look, shell shock, depth of field,
		// HUD) in place of his own (his clientNum and commandTime kept), player n's body left out like his own, and his cgame
		// interpolates the snapshots' view angles instead of predicting with this PC's mouse: cg_nopredict (pointer 0x7F775C, read
		// by CG_PredictPlayerState 0x426CD5 and CG_TransitionSnapshot 0x42BE61) points at a stand-in that is on, and that path's
		// CG_InterpolatePlayerState grabAngles push (0x426CE3 push 1 -> 0) takes the angles from the snapshots. The simulation keeps
		// his own playerState: it is copied back right after the snapshot.
		constexpr DWORD SPECTATE_NOPREDICT_PTR = 0x7F775C;
		constexpr DWORD SPECTATE_GRAB_ANGLES = 0x426CE4;
		int spectating[2] = { -1, -1 };
		bool spectateCodeOk = false;
		std::vector<std::uint8_t> spectateSavedPs;
		bool spectateSwapped = false;
		Game::dvar_s* spectateRealNoPredict = nullptr;
		Game::dvar_s spectateNoPredict{};
		int hiddenTargetBodyEnt = -1;
		std::uint8_t hiddenTargetBodyFlags = 0;

		void SpectateCgame(bool on)
		{
			auto** slot = reinterpret_cast<Game::dvar_s**>(SPECTATE_NOPREDICT_PTR);
			if (on && !spectateRealNoPredict && spectateCodeOk && *slot)
			{
				spectateRealNoPredict = *slot;
				std::memcpy(&spectateNoPredict, spectateRealNoPredict, sizeof(Game::dvar_s));
				spectateNoPredict.current.enabled = true;
				*slot = &spectateNoPredict;
				Utils::Hook::Set<std::uint8_t>(SPECTATE_GRAB_ANGLES, 0);
				Coop::Log("spectate: this PC shows player %d's camera", spectating[CoopNet::LocalClient()] + 1);
			}
			else if (!on && spectateRealNoPredict)
			{
				*slot = spectateRealNoPredict;
				spectateRealNoPredict = nullptr;
				Utils::Hook::Set<std::uint8_t>(SPECTATE_GRAB_ANGLES, 1);
				Coop::Log("spectate: this PC shows its own camera again");
			}
		}

		int BodyEnt(int player)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(player ? "coop_body1" : "coop_body0");
			if (!d || d->type != Game::dvar_type::string || !d->current.string)
				return -1;
			const int n = std::atoi(d->current.string);
			if (n < 2 || n >= 0x880 || !Coop::Entity(n)[0xA8])
				return -1;
			return n;
		}

		void SpectateBefore(int local)
		{
			const int target = spectating[local];
			SpectateCgame(target >= 0);
			if (target < 0 || sizeof(Game::playerState_s) != 0xB2D8)
				return;
			std::uint8_t* mine = Coop::GameClient(local);
			const std::uint8_t* theirs = Coop::GameClient(target);
			spectateSavedPs.assign(mine, mine + sizeof(Game::playerState_s));
			std::memcpy(mine, theirs, sizeof(Game::playerState_s));
			auto* ps = reinterpret_cast<Game::playerState_s*>(mine);
			const auto* own = reinterpret_cast<const Game::playerState_s*>(spectateSavedPs.data());
			ps->commandTime = own->commandTime;
			ps->clientNum = own->clientNum;
			spectateSwapped = true;
			const int n = BodyEnt(target);
			if (n >= 0)
			{
				hiddenTargetBodyFlags = Coop::Entity(n)[0xA6];
				Coop::Entity(n)[0xA6] |= 1;
				hiddenTargetBodyEnt = n;
			}
		}

		void SpectateAfter(int local)
		{
			if (spectateSwapped)
				std::memcpy(Coop::GameClient(local), spectateSavedPs.data(), spectateSavedPs.size());
			spectateSwapped = false;
			if (hiddenTargetBodyEnt >= 0)
				Coop::Entity(hiddenTargetBodyEnt)[0xA6] = hiddenTargetBodyFlags;
			hiddenTargetBodyEnt = -1;
		}

		int snapshotLocal = -1; // CoopNet::BuildSnapshotFor: the player a snapshot is built for (else the snapshotOffset's)

		void __cdecl BeforeSnapshot()
		{
			hiddenBodyEnt = -1;
			if (Coop::Players() < 2)
			{
				SpectateCgame(false);
				return;
			}
			const int local = snapshotLocal >= 0 ? snapshotLocal : (snapshotOffset ? 1 : 0);
			SpectateBefore(local);
			HideOwnedFor(local);
			const auto* d = Dvars::Functions::Dvar_FindVar(local ? "coop_body1" : "coop_body0");
			if (!d || d->type != Game::dvar_type::string || !d->current.string)
				return;
			const int n = std::atoi(d->current.string);
			if (n < 2 || n >= 0x880)
				return;
			std::uint8_t* e = Coop::Entity(n);
			if (!e[0xA8])
				return;
			hiddenBodyFlags = e[0xA6];
			e[0xA6] |= 1;
			hiddenBodyEnt = n;
		}

		void __cdecl AfterSnapshot()
		{
			SpectateAfter(snapshotLocal >= 0 ? snapshotLocal : (snapshotOffset ? 1 : 0));
			if (hiddenBodyEnt >= 0)
				Coop::Entity(hiddenBodyEnt)[0xA6] = hiddenBodyFlags;
			hiddenBodyEnt = -1;
			for (auto it = ownedHidden.rbegin(); it != ownedHidden.rend(); ++it)
				Coop::Entity(it->first)[0xA6] = it->second;
			ownedHidden.clear();
		}

		void __declspec(naked) Snapshot_Stub()
		{
			__asm
			{
				inc snapshotCalls
				cmp snapshotOffset, 0
				je go
				inc snapshotShifted
			go:
				pushad
				call BeforeSnapshot
				popad
				add ecx, snapshotOffset // a global: memory operand
				mov eax, 0x5C8A50
				call eax
				pushad
				call AfterSnapshot
				popad
				ret
			}
		}

		// ---- determinism guards (IW4-NETCODE-SPEC section 9): inputs that differ between PCs must not reach the simulation ----
		int sessionActive = 0; // mirror of CoopNet::Active() for naked stubs
		// Friendly fire between the players: the host's coop_friendlyfire (the lobby's row), taken when the session launches and
		// kept for it (a change in the console later would make the two PCs simulate different damage)
		bool sessionFriendlyFire = true;
		// The lobby's "If not revived" row, the host's coop_respawn, taken the same way: false = the mission fails (MW2's Spec Ops),
		// true = the downed player comes back beside his partner (maps\_coop.gsc downed)
		bool sessionRespawn = false;
		// The looks add-on (CoopLooks): the host's Change of looks row (0 off, 1 once a session, 2 before each mission; 3 a test's
		// choice without the room) and the choice the session starts with ("<body 1> <head 1> <body 2> <head 2>"), taken the same way
		int sessionLooksMode = 2;
		std::string sessionLooksChoice = "- - - - - -";

		// Session options (MW2 Enhanced's [gameplay]): fall damage, jump height, gravity. The host's coop_fall_damage,
		// coop_jump_height and coop_gravity, taken when the session launches and sent in coopLaunch (12th..14th fields), are written
		// into the engine's dvars on both PCs at each level start of the session (OnLevelStart, from G_InitGame after G_InitDvars,
		// which puts cheat dvars such as jump_height back when sv_cheats is 0; gravity also where the map sets its own:
		// WorldspawnGravity_Hook), so both PCs simulate the same moves. Each PC's own
		// values come back when the session ends. Fall damage on = the game's own heights (the dvars' reset values, the same on
		// both PCs), off = 9998 / 9999 (MW2 Enhanced's values).
		Game::dvar_s* coop_fall_damage = nullptr;
		Game::dvar_s* coop_name_size = nullptr; // (the menu page Enhanced: this PC's only)
		Game::dvar_s* coop_jump_height = nullptr;
		Game::dvar_s* coop_gravity = nullptr;
		struct GameOptions
		{
			int fallDamage = 1;
			float jumpHeight = 39.0f;
			float gravity = 800.0f;
		};
		GameOptions sessionOptions;
		struct OwnEngineValues
		{
			bool saved = false;
			float jump = 39.0f;
			float gravity = 800.0f;
			float fallMin = 200.0f;
			float fallMax = 350.0f;
		};
		OwnEngineValues ownEngine;

		// one decimal, so the host's value is the one the partner parses
		float OptionValue(float v)
		{
			return std::strtof(Utils::String::VA("%.1f", v), nullptr);
		}

		float EngineFloat(const char* name, float fallback, bool reset = false)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(name);
			return d ? (reset ? d->reset.value : d->current.value) : fallback;
		}

		void SetEngineFloat(const char* name, float v)
		{
			if (auto* d = Dvars::Functions::Dvar_FindVar(name))
			{
				d->current.value = v;
				d->latched.value = v;
			}
		}

		void ApplySessionOptions()
		{
			if (!ownEngine.saved)
			{
				ownEngine.saved = true;
				ownEngine.jump = EngineFloat("jump_height", 39.0f);
				ownEngine.gravity = EngineFloat("g_gravity", 800.0f);
				ownEngine.fallMin = EngineFloat("bg_fallDamageMinHeight", 200.0f);
				ownEngine.fallMax = EngineFloat("bg_fallDamageMaxHeight", 350.0f);
			}
			SetEngineFloat("jump_height", sessionOptions.jumpHeight);
			SetEngineFloat("g_gravity", sessionOptions.gravity);
			SetEngineFloat("bg_fallDamageMinHeight", sessionOptions.fallDamage ? EngineFloat("bg_fallDamageMinHeight", 200.0f, true) : 9998.0f);
			SetEngineFloat("bg_fallDamageMaxHeight", sessionOptions.fallDamage ? EngineFloat("bg_fallDamageMaxHeight", 350.0f, true) : 9999.0f);
			Coop::Log("net: session options in the engine: jump_height %g, g_gravity %g, fall damage heights %g / %g", EngineFloat("jump_height", 0.0f),
				EngineFloat("g_gravity", 0.0f), EngineFloat("bg_fallDamageMinHeight", 0.0f), EngineFloat("bg_fallDamageMaxHeight", 0.0f));
		}

		// The map's own gravity: SP_worldspawn (G_SpawnEntitiesFromString, after OnLevelStart) sets g_gravity from the worldspawn's
		// "gravity" key (default 800) with Dvar_SetFloat 0x589040, called at 0x4EA553. In a session whose gravity is not the game's
		// 800, the session's value goes there instead (both PCs spawn the world at the same point of the load).
		void __cdecl WorldspawnGravity_Hook(Game::dvar_s* dvar, float value, int source)
		{
			if (CoopNet::Active() && sessionOptions.gravity != 800.0f)
			{
				Coop::Log("net: the map's gravity %g -> the session's %g", value, sessionOptions.gravity);
				value = sessionOptions.gravity;
			}
			Utils::Hook::Call<void(Game::dvar_s*, float, int)>(0x589040)(dvar, value, source);
		}

		// Bodies: ai_corpseCount (how many stay lying, the oldest go) is each PC's own setting, saved in its config, and the engine
		// reads it every frame (G_UpdateActorCorpses, 0x4BB284; G_InitGame, 0x4B98AD) through the pointer at 0xDCF778. Two PCs with
		// different values keep different bodies: not the same entities, a desync once the smaller number is dead. IW4's co-op
		// puts a constant 10 in its place (re/iw4-net-determinism.md); so does this, with a copy of the dvar behind that pointer:
		// the player's own value stays in the dvar (menus, config). Each level start registers the dvar again, which puts the
		// pointer back, so every tick checks it.
		constexpr DWORD AI_CORPSECOUNT = 0xDCF778;
		constexpr int SESSION_CORPSES = 10;
		Game::dvar_s sessionCorpses{};
		Game::dvar_s* ownCorpses = nullptr;

		void HoldCorpseCount()
		{
			auto*& dvar = *reinterpret_cast<Game::dvar_s**>(AI_CORPSECOUNT);
			if (!dvar || dvar == &sessionCorpses)
				return;
			ownCorpses = dvar;
			sessionCorpses = *dvar;
			sessionCorpses.current.integer = SESSION_CORPSES;
			dvar = &sessionCorpses;
			Coop::Log("net: bodies: %d on both PCs (this PC's setting: %d)", SESSION_CORPSES, ownCorpses->current.integer);
		}

		void RestoreOwnEngineValues()
		{
			auto*& corpses = *reinterpret_cast<Game::dvar_s**>(AI_CORPSECOUNT);
			if (ownCorpses && corpses == &sessionCorpses)
				corpses = ownCorpses;
			if (!ownEngine.saved)
				return;
			ownEngine.saved = false;
			SetEngineFloat("jump_height", ownEngine.jump);
			SetEngineFloat("g_gravity", ownEngine.gravity);
			SetEngineFloat("bg_fallDamageMinHeight", ownEngine.fallMin);
			SetEngineFloat("bg_fallDamageMaxHeight", ownEngine.fallMax);
			Coop::Log("net: this PC's own fall damage heights, jump height and gravity are back");
		}

		// Script getdvar / getdvarint / getdvarfloat: a player's saved settings (archive / userinfo flags: cg_fov, takecoverwarnings,
		// input_invertpitch, profile progress mis_*) differ per PC; in a session scripts see their default value on both PCs (IW4 gives
		// the script default for every dvar that is not read-only / gameplay / script-saved / cheat).
		// This PC's settings that steer script branches but are not saved dvars, or that the flag test above would miss
		// (audit 2026-11-28 of every getdvar in the game's and IW3SP-MOD's scripts): the gamepad (IW3SP-MOD override_vars.gsc sets
		// level.console / xenon / ps3 from gpad_in_use, which has no flags; village_defend's minigun spins up on ADS or on fire by
		// it), graphics options read for gameplay (ragdoll_enable picks death paths in ambush, bog_b, hunted, jeepride,
		// _vehicle_aianim, _deadbody; ai_corpseCount is the stealth corpse limit; animated_trees_enabled, sm_enable, r_texturebits,
		// r_dof_enable), hint and HUD options. Lower case.
		bool IsPerPcDvar(const std::string& lower)
		{
			static const std::unordered_set<std::string> names = {
				"gpad_in_use", "gpad_style", "gpad_buttonsconfig", "gpad_aimassist", "input_autoaim", "widescreen",
				"ragdoll_enable", "ai_corpsecount", "animated_trees_enabled", "sm_enable", "r_texturebits", "r_dof_enable",
				"snd_hitsounddisabled", "compass",
			};
			return names.count(lower) != 0;
		}

		// loc_language: both PCs use the host's. IW3SP-MOD's _names.gsc picks AI names with randomint over a list per language
		// (lists of different lengths = the random stream splits); bog_a's three_coming_out picks a line by it. The host sends
		// its value in coopLaunch.
		int hostLanguage = -1;

		int OwnLanguage()
		{
			const auto* d = Dvars::Functions::Dvar_FindVar("loc_language");
			return d ? d->current.integer : 0;
		}

		template <DWORD Original>
		void __cdecl GetDvarGuard()
		{
			if (!sessionActive)
			{
				Utils::Hook::Call<void()>(Original)();
				return;
			}
			const char* name = Game::Scr_GetString(0);
			Game::dvar_s* dv = name ? Dvars::Functions::Dvar_FindVar(name) : nullptr;
			const std::string lower = Utils::String::ToLower(name ? name : "");
			if (!dv)
			{
				NoteDvRead(lower, nullptr);
				Utils::Hook::Call<void()>(Original)();
				return;
			}
			if (lower == "loc_language")
			{
				if (hostLanguage < 0 || role != CoopNet::ROLE_PARTNER || dv->type != Game::dvar_type::integer || dv->current.integer == hostLanguage)
				{
					NoteDvRead(lower, dv);
					Utils::Hook::Call<void()>(Original)();
					return;
				}
				const Game::DvarValue keepLang = dv->current;
				dv->current.integer = hostLanguage;
				NoteDvRead(lower, dv);
				Utils::Hook::Call<void()>(Original)();
				dv->current = keepLang;
				return;
			}
			if (!(dv->flags & (Game::saved | Game::user_info)) && !IsPerPcDvar(lower))
			{
				NoteDvRead(lower, dv);
				Utils::Hook::Call<void()>(Original)();
				return;
			}
			static std::unordered_set<std::string> logged;
			if (logged.insert(name).second)
				Coop::Log("net: script reads the player setting %s: default used in co-op", name);
			const Game::DvarValue keep = dv->current;
			dv->current = dv->reset;
			NoteDvRead(lower, dv);
			Utils::Hook::Call<void()>(Original)();
			dv->current = keep;
		}

		// Player method buttonPressed( key ) reads this PC's keyboard: 0 in a session (IW4 removed it; flares and
		// the debug menu use it: campaign scripts must read usercmd buttons instead).
		void __cdecl ButtonPressedGuard(Game::scr_entref_t entref)
		{
			if (!sessionActive)
			{
				Utils::Hook::Call<void(Game::scr_entref_t)>(0x4A8500)(entref);
				return;
			}
			static std::unordered_set<std::string> logged;
			const char* key = Game::Scr_GetString(0);
			if (key && logged.insert(key).second)
				Coop::Log("net: script buttonPressed(\"%s\") = 0 in co-op", key);
			Game::Scr_AddInt(0);
		}

		// FX visibility (smoke between an AI and its target, 0x473350): the smoke list comes from this PC's client FX -> 1.0 in a session
		// (IW4 0x22d160). fastcall start in ECX, end in EDI, result in ST0; one caller 0x4FA092.
		void __declspec(naked) FxVisibility_Stub()
		{
			__asm
			{
				cmp sessionActive, 0
				je stock
				fld1
				ret
			stock:
				push 0x473350
				ret
			}
		}

		// SV_Frame 0x5C8515 asks 0x570FC0 "a pausing menu is open?" and then pauses the world (cl_paused 1). In a session menus do not
		// pause once the level runs (IW4: cl_paused = !coop): the player with the menu open just stands (no moves from his client).
		// The briefing (pregame) still pauses: it is the load barrier.
		int __cdecl PausingMenuCheck()
		{
			const int open = Utils::Hook::Call<int()>(0x570FC0)();
			if (!sessionActive || !localBriefDone)
				return open;
			auto* paused = *reinterpret_cast<Game::dvar_s**>(0xF8CE50);
			if (paused && paused->current.integer)
				paused->current.integer = 0;
			return 0;
		}

		// Level exits issued by G_RunFrame state 1 (0x4B9E40 / 0x4B9DC0: spmap / spdevmap <next>, cinematic, loadgame_continue) at a tick
		// both PCs reach: the partner runs it at once; the host holds and runs it once the partner holds that tick (else the host
		// leaves the level before the partner got its last frames).
		void __cdecl DeferLevelCommand(const char* text)
		{
			pendingCmd = text ? text : "";
			if (!pendingCmd.empty() && pendingCmd.back() != '\n')
				pendingCmd += "\n";
			reloadTick = LevelTime();
			reloadPending = true;
			reloadPendingSince = GetTickCount64();
			Coop::Log("net: level exit at tick %d: %s", reloadTick, text ? text : "");
			if (role == CoopNet::ROLE_PARTNER)
			{
				QueueReload();
				reloadPending = true; // no more steps of this level life
			}
		}

		void __declspec(naked) LevelCommand_Stub()
		{
			__asm
			{
				cmp sessionActive, 0
				je stock
				pushad
				push eax
				call DeferLevelCommand
				add esp, 4
				popad
				ret
			stock:
				push 0x530320 // Cbuf_AddText(ECX local client, EAX text)
				ret
			}
		}

		// Difficulty: level.gameSkill = getdvarint("g_gameskill") (maps\_gameskill), not a saved setting for the getdvar guard, so
		// each PC read its own: different AI accuracy, damage, bleed-out time = two simulations (MW2 rule: the host's difficulty for
		// both). The host sends its g_gameskill in coopLaunch; the partner plays the session with it and gets its own back after.
		int partnerOwnSkill = -1;

		// g_gameskill is read only: the menus set it with the server commands difficultyEasy / Medium / Hard / Fu (SV_Difficulty*,
		// which also set player_damageMultiplier and player_deathInvulnerableTime for that skill)
		const char* SkillCommand(int skill)
		{
			static const char* const names[] = { "difficultyEasy", "difficultyMedium", "difficultyHard", "difficultyFu" };
			return names[skill < 0 ? 0 : skill > 3 ? 3 : skill];
		}

		int HostSkill()
		{
			const auto* d = Dvars::Functions::Dvar_FindVar("g_gameskill");
			return d ? d->current.integer : 1;
		}

		// Difficulty chosen in a menu during a session: killhouse's select_difficulty popup at the end of F.N.G. runs difficultyEasy /
		// Medium / Hard / Fu on the PC that shows it (player 1's: its onOpen runs the recommended one, its buttons the chosen one).
		// Run there alone, it changed g_gameskill and the player's damage settings on the host only, and the next level's scripts
		// read two difficulties on the two PCs (cod4_enhanced issue 1; maps\_gameskill setSkill reads g_gameskill once, at the
		// level's start). In a session the server's handlers of the four commands are hooked: on the host the choice goes through
		// the frames ("coopskill <n>", ApplySessionSkill: both PCs at that tick); on the partner's PC a menu's choice is ignored
		// (the session plays the host's difficulty). Outside a session, and for this module's own UseHostSkill / RestoreOwnSkill,
		// the stock handler runs.
		// The commands' client entries are Cbuf_AddServerText_f, a marker: Cmd_ExecuteSingleCommand sees it and runs the command
		// from the server's list (KisakCOD qcommon/cmd.cpp, Cmd_ExecuteServerString over sv_cmd_functions 0xF789E4). So the hooks
		// sit on that list's entries (a hook on the client entry broke the marker: run i5, the stock handler never ran).
		const DWORD skillHandlers[4] = { 0x5C4670, 0x5C4690, 0x5C46B0, 0x5C46D0 }; // SV_DifficultyEasy / Medium / Hard / Fu
		bool skillApplying = false; // this module's own UseHostSkill / RestoreOwnSkill: the stock handler runs

		void RunSkillCommand(int skill)
		{
			skill = skill < 0 ? 0 : skill > 3 ? 3 : skill;
			skillApplying = true;
			Command::Execute(SkillCommand(skill), true);
			skillApplying = false;
		}

		// coopskill in a frame: the server's handler (Dvar_SetInt g_gameskill, internal: the latch does not hold it; then the player's
		// damage settings for that skill, SV_SetValuesFromSkill 0x5C4530), called at that tick on both PCs
		void ApplySessionSkill(int skill, int tick)
		{
			skill = skill < 0 ? 0 : skill > 3 ? 3 : skill;
			Utils::Hook::Call<void()>(skillHandlers[skill])();
			const auto* d = Dvars::Functions::Dvar_FindVar("g_gameskill");
			Coop::Log("net: difficulty %d from tick %d on both PCs (g_gameskill %d)", skill, tick, d ? d->current.integer : -1);
		}

		template <int N>
		void __cdecl SkillCommand_Hook()
		{
			if (!sessionActive || skillApplying)
			{
				Utils::Hook::Call<void()>(skillHandlers[N])();
				if (CoopSplit::Active())
					CoopSplit::SetSkills(-1, -1); // (a level's menu: both players', instead of the split screen lobby's)
				return;
			}
			if (role == CoopNet::ROLE_HOST)
			{
				Coop::Log("net: difficulty %d chosen in a menu: both PCs set it through the frames", N);
				Command::Execute(Utils::String::VA("coopskill %d", N), false); // (an unknown command: sent as this client's command)
			}
			else
				Coop::Log("net: difficulty %d chosen in a menu on the partner's PC: ignored (the session plays the host's)", N);
		}

		// the commands are registered by the engine after this module installs: hooked from Pump once all four are in the list
		void HookSkillCommands()
		{
			static bool done = false;
			if (done)
				return;
			void(__cdecl* const hooks[4])() = { SkillCommand_Hook<0>, SkillCommand_Hook<1>, SkillCommand_Hook<2>, SkillCommand_Hook<3> };
			Game::cmd_function_s* found[4] = {};
			for (auto* c = *reinterpret_cast<Game::cmd_function_s**>(0xF789E4); c; c = c->next)
			{
				for (int k = 0; k < 4; k++)
				{
					if (c->name && !_stricmp(c->name, SkillCommand(k)) && reinterpret_cast<DWORD>(c->function) == skillHandlers[k])
						found[k] = c;
				}
			}
			for (int k = 0; k < 4; k++)
			{
				if (!found[k])
					return;
			}
			for (int k = 0; k < 4; k++)
				found[k]->function = hooks[k];
			done = true;
			Coop::Log("net: difficulty commands hooked (a menu's choice in a session goes to both PCs)");
		}

		// Restart from a menu: the pause menu's "Last Checkpoint" runs loadgame_continue and "Restart Level" fast_restart, on the PC
		// where it was clicked. Alone, that PC began a new level life: the other one's packets are of the old life and both wait
		// for each other for good. Spec Ops (IW4): the host's fast_restart sends coopRestart and both PCs restart. Here the
		// host's command goes through the frames ("cooprestart <n>": both PCs at one tick, then as the death reload); the
		// partner's only shows a line saying so, the level is the host's. The session's own reloads (QueueReload) run.
		// Hooked like the difficulty commands (HookSkillCommands): the entries of the server's command list.
		const char* const restartCommands[] = { "loadgame_continue", "fast_restart", "map_restart" };
		void(__cdecl* restartStock[std::size(restartCommands)])() = {};

		void ArmRestart(int command, int tick)
		{
			if (command < 0 || command >= static_cast<int>(std::size(restartCommands)) || reloadTick || reloadPending)
				return;
			// ("Last Checkpoint": each PC says which one it holds, SayHeld; the answers need a round trip before the load)
			reloadTick = tick + (command == 0 ? 1000 : 2 * TICK);
			pendingCmd = std::string(restartCommands[command]) + "\n";
			failTick = 0;
			if (command == 0)
				SayHeld();
			Coop::Log("net: the host's %s: both PCs at tick %d", restartCommands[command], reloadTick);
			if (role == CoopNet::ROLE_PARTNER)
				CoopChat::LocalLine(CoopTexts::Game(command == 0 ? "T_NET_HOST_LOADS_CHECKPOINT" : "T_NET_HOST_RESTARTS"));
		}

		// The split screen (no session, the game's own death reload: 0x4B9E40 adds "loadgame_continue" to the command buffer): the
		// checkpoint that leads straight back to the failure, as DecideReload's (MW2 Enhanced does it for its split screen too).
		int splitFailTick = 0, splitLastFailTick = 0;
		std::string splitLastFailTag;

		bool SplitDoomed()
		{
			const int fail = splitFailTick;
			splitFailTick = 0;
			if (!fail || !CoopSplit::Active())
				return false;
			Coop::Progress own;
			const std::string tag = Coop::ReadProgress(own) ? own.tag : "-";
			if (Doomed(tag, fail, splitLastFailTick, splitLastFailTag, splitLifeStart))
			{
				// (no line on the screen: the split screen has no chat lines; the level starting again is what the players see)
				Coop::Log("split: the mission failed again at the same moment (level time %d, before it %d), %d ms after the checkpoint %s was "
					"loaded: the checkpoint leads to the failure, the level restarts at its start point", fail, splitLastFailTick,
					fail - splitLifeStart, tag.c_str());
				splitLastFailTick = 0;
				return true;
			}
			splitLastFailTick = fail;
			splitLastFailTag = tag;
			return false;
		}

		// the command that runs in place of restartCommands[command] outside a session's frames (own: the session's own reload)
		int SplitCommand(int command, bool own)
		{
			if (command != 0)
				splitFailTick = splitLastFailTick = 0; // (a level started again has other checkpoints)
			else if (!own && SplitDoomed())
				return 1; // fast_restart
			return command;
		}

		template <int N>
		void __cdecl RestartCommand_Hook()
		{
			if (!sessionActive || ownReload)
			{
				const bool own = ownReload;
				ownReload = false;
				restartStock[SplitCommand(N, own)]();
				return;
			}
			if (role == CoopNet::ROLE_HOST)
			{
				Coop::Log("net: %s from a menu: both PCs, through the frames", restartCommands[N]);
				Command::Execute(Utils::String::VA("cooprestart %d", N), false); // (an unknown command: sent as this client's command)
				return;
			}
			Coop::Log("net: %s from a menu on the partner's PC: not run (the host restarts the level)", restartCommands[N]);
			CoopChat::LocalLine(CoopTexts::Game("T_NET_HOST_ONLY_RESTART"));
		}

		// (registered by the engine after this module installs: from Pump, once all are in the list)
		void HookRestartCommands()
		{
			static bool done = false;
			if (done)
				return;
			void(__cdecl* const hooks[])() = { RestartCommand_Hook<0>, RestartCommand_Hook<1>, RestartCommand_Hook<2> };
			Game::cmd_function_s* found[std::size(restartCommands)] = {};
			for (auto* c = *reinterpret_cast<Game::cmd_function_s**>(0xF789E4); c; c = c->next)
			{
				for (size_t k = 0; k < std::size(restartCommands); k++)
				{
					if (c->name && c->function && !_stricmp(c->name, restartCommands[k]))
						found[k] = c;
				}
			}
			for (const auto* c : found)
			{
				if (!c)
					return;
			}
			for (size_t k = 0; k < std::size(restartCommands); k++)
			{
				restartStock[k] = found[k]->function;
				found[k]->function = hooks[k];
			}
			done = true;
			Coop::Log("net: restart commands hooked (the host's restart in a session is both PCs')");
		}

		void UseHostSkill(int skill)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar("g_gameskill");
			if (!d || skill < 0 || skill > 3)
				return;
			if (partnerOwnSkill < 0)
				partnerOwnSkill = d->current.integer;
			if (d->current.integer != skill)
			{
				Coop::Log("net: difficulty %d (the host's; this PC had %d)", skill, d->current.integer);
				RunSkillCommand(skill);
			}
		}

		void RestoreOwnSkill()
		{
			if (partnerOwnSkill < 0)
				return;
			RunSkillCommand(partnerOwnSkill);
			partnerOwnSkill = -1;
		}

		// End of the session: tell the other PC, stop. reason: this PC's (sent as coopDis), or null when the other PC ended it
		// (remoteReason: the reason of its coopDis). The lobby decides what follows (CoopLobby::OnSessionEnd, LOBBY-PLAN "Back to the
		// lobby"): when it takes over, a level still running here is left with "disconnect" (the game's own Quit, no error box) and
		// the lobby or its note opens on the main menu; otherwise message is shown as an ERR_DROP error (back to the main menu).
		// (detail: what a refusal's note names, the host's version or its looks add-on's fingerprint)
		void EndSession(const char* reason, const char* message, const std::string& remoteReason = "", const std::string& detail = "")
		{
			if (reason && havePeer)
				SendOOB(Utils::String::VA("coopDis %s", reason));
			Coop::Log("net: session over (%s%s)%s%s", reason ? reason : "ended by the other player: ", reason ? "" : remoteReason.c_str(),
				message ? ": " : "", message ? message : "");
			const int endedRole = role;
			const sockaddr_in endedPeer = peer;
			const auto* mapname = Dvars::Functions::Dvar_FindVar("mapname");
			const std::string map = mapname && mapname->current.string && *mapname->current.string ? mapname->current.string : mapName;
			role = CoopNet::ROLE_OFF;
			launched = false;
			sessionActive = 0;
			RestoreOwnSkill();
			RestoreOwnEngineValues();
			sessionOptions = GameOptions();
			sessionFriendlyFire = true;
			sessionRespawn = false;
			sessionLooksMode = 2;
			sessionLooksChoice = "- - - - - -";
			sessionRewind = true;
			sessionKey.clear();
			refusedConnects = 0;
			CoopLooks::SessionEnd();
			Coop::SetFriendlyFire(true);
			hostLanguage = -1;
			havePeer = false;
			snapshotOffset = 0;
			frames.clear();
			ResetLinkTest();
			Close();
			const bool lobby = CoopLobby::OnSessionEnd(endedRole, reason ? reason : remoteReason, !reason, map, endedPeer.sin_addr.s_addr,
				endedPeer.sin_port, detail);
			if (LevelRunning())
			{
				if (lobby)
				{
					Coop::Log("net: leaving the level for the lobby");
					Command::Execute("disconnect", false);
				}
				else if (message)
					strncpy_s(dropMessage, message, _TRUNCATE);
			}
		}

		// UI_PlayerStart: the pregame menu (level film) closes on this PC: film over, skipped by a click/key, or no film.
		void __cdecl PlayerStart_Hook()
		{
			Utils::Hook::Call<void()>(UI_PlayerStart_f)();
			if (CoopNet::Active() && !localBriefDone)
			{
				localBriefDone = true;
				lastBriefSend = 0;
				Coop::Log("net: briefing done here%s", peerBriefDone ? " (after the other player)" : "");
			}
		}

		std::string LaunchMessage()
		{
			const std::string key = Coop::Playthrough();
			if (role == CoopNet::ROLE_HOST && !launched)
			{
				const auto* ff = Dvars::Functions::Dvar_FindVar("coop_friendlyfire");
				sessionFriendlyFire = !ff || ff->current.enabled;
				const auto* back = Dvars::Functions::Dvar_FindVar("coop_respawn");
				sessionRespawn = back && back->current.enabled;
				sessionOptions.fallDamage = !coop_fall_damage || coop_fall_damage->current.enabled ? 1 : 0;
				sessionOptions.jumpHeight = OptionValue(coop_jump_height ? coop_jump_height->current.value : 39.0f);
				sessionOptions.gravity = OptionValue(coop_gravity ? coop_gravity->current.value : 800.0f);
				sessionLooksMode = CoopLooks::StartMode();
				sessionLooksChoice = CoopLooks::StartChoice(true);
				sessionRewind = !coop_net_rewind || coop_net_rewind->current.enabled;
			}
			// (the host's count of the partner's upload from the link test, bits/s, 0 = not known; send limits 1 / 0; friendly fire;
			// the session options: fall damage 1 / 0, jump height, gravity; a bleed-out: 1 = back beside the partner; the looks add-on's
			// mode and the six models of its choice, each player's body, head and first-person hands, "-" each without one; the
			// host's coop_net_rewind 1 / 0)
			return Utils::String::VA("coopLaunch %s %u %d %d %d %s %s %s %d %d %d %d %.1f %.1f %d %d %s %d", mapName.c_str(), serverId, seed, HostSkill(),
				OwnLanguage(), loadSave.empty() ? "-" : loadSave.c_str(), loadTag.empty() ? "-" : loadTag.c_str(), key.empty() ? "-" : key.c_str(),
				bwDown, linkLimits ? 1 : 0, sessionFriendlyFire ? 1 : 0, sessionOptions.fallDamage, sessionOptions.jumpHeight, sessionOptions.gravity,
				sessionRespawn ? 1 : 0, sessionLooksMode, sessionLooksChoice.c_str(), sessionRewind ? 1 : 0);
		}

		void Launch()
		{
			launched = true;
			sessionActive = 1;
			levelEpoch = 0;
			ResetSession();
			// Dvars the game's scripts keep as state across reloads, which a save does not hold (killhouse.gsc's failures on the
			// course, sniperescape_code.gsc's "spooked once"): each PC had its own from its own earlier play, and the same script
			// took another branch on each. Both start a session from a fresh game's value; within it both change them alike.
			for (const char* name : { "killhouse_too_slow", "player_hasnt_been_spooked" })
				if (Dvars::Functions::Dvar_FindVar(name))
					Dvars::Functions::Dvar_SetStringByName(name, "");
			// the partner's view = player 2 from the very first snapshot (SV_SpawnServer's), else cg.clientNum stays 0 (run p2c)
			snapshotOffset = role == CoopNet::ROLE_PARTNER ? 0xD728 : 0;
			lastRecv = GetTickCount64();
			Coop::Log("net: launching %s (serverId %08x, seed %d) as %s", mapName.c_str(), serverId, seed,
				role == CoopNet::ROLE_HOST ? "host" : "partner");
			Coop::SetFriendlyFire(sessionFriendlyFire);
			Coop::Log("net: friendly fire between the players %s (the host's choice)", sessionFriendlyFire ? "on" : "off");
			Coop::Log("net: a player not revived in time: %s (the host's choice)", sessionRespawn ? "comes back beside the other" : "the mission fails");
			Coop::Log("net: session options (the host's): fall damage %s, jump height %.1f, gravity %.1f", sessionOptions.fallDamage ? "on" : "off",
				sessionOptions.jumpHeight, sessionOptions.gravity);
			if (!sessionRewind || (coop_net_rewind && !coop_net_rewind->current.enabled))
				Coop::Log("net: each player's commands against the other's body as that PC showed it: %s (the host's coop_net_rewind; this PC's is %s)",
					sessionRewind ? "on" : "off", !coop_net_rewind || coop_net_rewind->current.enabled ? "on" : "off");
			// (before the first level's zones: the bundles and the room follow from them on both PCs alike)
			CoopLooks::SessionStart(sessionLooksMode, sessionLooksChoice);
			if (!loadSave.empty())
			{
				// both PCs load their own copy of the checkpoint (the same frame of the same session: the same state); the lobby
				// starts it only when both have it (the same tag), the console path is told when this PC's progress differs
				Coop::Progress own;
				if (!Coop::ReadProgress(Coop::PlaythroughOfPath(loadSave), own) || own.tag != loadTag || own.LoadPath() != loadSave)
					Coop::Log("net: WARNING: this PC's checkpoint of that playthrough is \"%s\" (%s), the session loads \"%s\" (%s)",
						own.tag.c_str(), own.LoadPath().c_str(), loadTag.c_str(), loadSave.c_str());
				else if (!own.current)
					Coop::Log("net: WARNING: the checkpoint %s is from other co-op script files (%s, here %s): the game may refuse it",
						loadTag.c_str(), own.scripts.empty() ? "unknown" : own.scripts.c_str(), CoopScripts::FilesHash().c_str());
				Coop::Log("net: continuing from the checkpoint %s (save\\coop\\%s)", loadTag.c_str(), loadSave.c_str());
				Coop::SetSaveFolder(true); // (before the load puts the co-op save's name into sv_lastSaveGame: single player's is kept)
				Command::Execute(Utils::String::VA("loadgame coop/%s", loadSave.c_str()), false);
				return;
			}
			Command::Execute(Utils::String::VA("devmap %s", mapName.c_str()), false);
		}

		// a refusal to the address a coopConnect came from (a running session's partner stays: a stray coopConnect from a third PC
		// or another build of the mod ended it)
		void Refuse(const sockaddr_in& from, const std::string& text)
		{
			const sockaddr_in keepPeer = peer;
			const bool keepHave = havePeer;
			peer = from;
			havePeer = true;
			SendOOB(text);
			peer = keepPeer;
			havePeer = keepHave;
		}

		// The other PC's packets come from another port in mid-session: its router gave the connection a new one (the old mapping
		// ran out while that PC sent nothing over a long load, or the router started again). Every packet from there was "not the
		// other player's address" then, and the session ended at the timeout though the link worked. (MW2 Enhanced takes its
		// packets by the other PC's IP alone: "the port a NAT gives may differ".) The heartbeat names the session's id, which only
		// its two PCs know: one with the right id from the other PC's IP and another port moves the session to that port.
		int portMoves = 0;
		Game::dvar_s* coop_qa_nofollow = nullptr;
		void FollowPort(const sockaddr_in& from, std::istringstream& in)
		{
			std::uint32_t id = 0;
			in >> id;
			if (!id || id != serverId)
				return;
			// QA (a test run only, pair rebind_off): as before this function, so that the rebind test is seen to fail without it
			char qa[8];
			if (coop_qa_nofollow && coop_qa_nofollow->current.enabled && GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
				return;
			portMoves++;
			if (portMoves <= 10)
				Coop::Log("net: the other PC's packets now come from port %d (were from %d): this PC sends there from now on%s", ntohs(from.sin_port),
					ntohs(peer.sin_port), portMoves == 10 ? " (not logged again in this session)" : "");
			peer.sin_port = from.sin_port;
		}

		void HandleOOB(const sockaddr_in& from, const std::string& text)
		{
			std::istringstream in(text);
			std::string cmd;
			in >> cmd;
			if (cmd == "coopHb" && havePeer && launched && from.sin_addr.s_addr == peer.sin_addr.s_addr && from.sin_port != peer.sin_port)
				FollowPort(from, in);
			// (MW2 Enhanced's netguard) Co-op messages come from the other PC only: the partner knows the host's address from the start,
			// the host learns the partner's from its coopConnect. Any address could send coopDis (the session ends), coopLaunch or
			// coopMap (a level loads), coopDesync (a checkpoint reloads) and the rest; the game's packets already came from it only.
			if (!(havePeer && from.sin_addr.s_addr == peer.sin_addr.s_addr && from.sin_port == peer.sin_port) &&
				!(role == CoopNet::ROLE_HOST && cmd == "coopConnect"))
			{
				if (ignoredOOB++ < 10)
					Coop::Log("net: ignored \"%s\" from %s: not the other player's address", cmd.substr(0, 32).c_str(), Addr(from));
				return;
			}
			if (role == CoopNet::ROLE_HOST && cmd == "coopConnect")
			{
				int proto = 0;
				std::string files, looks, version, key;
				in >> proto >> files >> looks >> version >> key;
				// (each answer goes to the address the connect came from: Refuse. The refusals of another version name this one.)
				const std::string own = CoopNet::Version();
				if (proto != PROTOCOL)
				{
					Coop::Log("net: coopConnect from %s with protocol %d (here %d): refused", Addr(from), proto, PROTOCOL);
					Refuse(from, "coopReject COOP_WRONGPROTOCOL " + own);
					return;
				}
				// a lobby's session: its player only (sessionKey)
				if (!sessionKey.empty() && key != sessionKey)
				{
					if (refusedConnects++ < 10)
						Coop::Log("net: coopConnect from %s without this session's key (not the lobby's player): refused", Addr(from));
					Refuse(from, "coopReject COOP_NOTINVITED");
					return;
				}
				if (!CoopNet::VersionAllowed(version))
				{
					Coop::Log("net: coopConnect from %s with version %s of the mod (here %s): refused", Addr(from),
						VersionWord(version).empty() ? "unknown" : VersionWord(version).c_str(), own.c_str());
					Refuse(from, "coopReject COOP_WRONGVERSION " + own);
					return;
				}
				// both PCs run the level's scripts with the same patches, or they desync
				if (files != CoopScripts::FilesHash())
				{
					Coop::Log("net: coopConnect from %s with other co-op files (hash %s, here %s): refused", Addr(from), files.c_str(),
						CoopScripts::FilesHash().c_str());
					Refuse(from, "coopReject COOP_WRONGFILES " + own);
					return;
				}
				// the looks add-on on both PCs or on neither (the lobby refuses such a player first: CoopLobby's coopJoin)
				if (looks != CoopLooks::Fingerprint())
				{
					Coop::Log("net: coopConnect from %s with the looks add-on %s (here %s): refused", Addr(from), looks.substr(0, 16).c_str(),
						CoopLooks::Fingerprint().c_str());
					Refuse(from, Utils::String::VA("coopReject COOP_WRONGLOOKS %s", CoopLooks::Fingerprint().c_str()));
					return;
				}
				if (havePeer && (peer.sin_addr.s_addr != from.sin_addr.s_addr || peer.sin_port != from.sin_port) && (launched || bwPhase == 1))
				{
					const sockaddr_in keep = peer;
					peer = from;
					SendOOB("coopReject COOP_FULL");
					peer = keep;
					return;
				}
				if (!havePeer && VersionWord(version) != own)
					Coop::Log("net: the partner's mod is %s, this one %s: let in, coop_version_check is 0", VersionWord(version).c_str(), own.c_str());
				peer = from;
				havePeer = true;
				Coop::Log("net: coopConnect from %s", Addr(from));
				// the link test first (the last field: 1 = test), the level once it is over (Pump); a repeated coopConnect (its
				// coopAccept was lost) gets the coopAccept again
				const bool test = !launched && (bwPhase == 1 || (bwPhase == 0 && (!coop_linktest || coop_linktest->current.enabled)));
				SendOOB(Utils::String::VA("coopAccept 1 %s %u %d", mapName.c_str(), serverId, test ? 1 : 0));
				if (test)
				{
					if (bwPhase == 0)
						StartLinkTest("partner");
					return;
				}
				SendOOB(LaunchMessage());
				if (!launched)
					Launch();
				return;
			}
			if (role == CoopNet::ROLE_HOST && cmd == "coopDesync")
			{
				// (the partner sends it three times: one desync, one decision)
				std::uint32_t life = 0;
				int tick = 0, agreed = -1;
				std::string tag;
				in >> life >> tick >> tag >> agreed;
				static int seenTick = -1;
				static std::uint32_t seenLife = 0;
				static ULONGLONG seenAt = 0;
				const ULONGLONG now = GetTickCount64();
				// (one report in three copies; the same report again after 15 s is a new decision)
				if (life != LifeId() || (life == seenLife && tick == seenTick && now - seenAt < 10000))
					return;
				seenLife = life;
				seenTick = tick;
				seenAt = now;
				HostDesync(tick, tag == "-" ? "" : tag, agreed);
				return;
			}
			if (cmd == "coopDv" || cmd == "coopDvDiff")
			{
				std::uint32_t life = 0;
				int tick = 0;
				std::string rest;
				in >> life >> tick >> rest;
				if (cmd == "coopDv" && role == CoopNet::ROLE_HOST)
					HostDv(life, tick, rest.empty() ? "-" : rest);
				else if (cmd == "coopDvDiff" && role == CoopNet::ROLE_PARTNER)
					PartnerDv(life, tick, rest.empty() ? "-" : rest);
				return;
			}
			if (cmd == "coopRec" || cmd == "coopRecDiff")
			{
				std::uint32_t life = 0;
				int tick = 0;
				in >> life >> tick;
				if (cmd == "coopRec" && role == CoopNet::ROLE_HOST)
				{
					size_t part = 0, parts = 0;
					std::uint32_t rnd = 0;
					std::string hex;
					in >> part >> parts >> rnd >> hex;
					HostRec(life, tick, part, parts, rnd, hex);
				}
				else if (cmd == "coopRecDiff" && role == CoopNet::ROLE_PARTNER)
				{
					int randDiffers = 0;
					std::string list;
					in >> randDiffers >> list;
					PartnerRec(life, tick, randDiffers != 0, list.empty() ? "-" : list);
				}
				return;
			}
			if (cmd == "coopMapFiles")
			{
				std::string rest;
				std::getline(in, rest);
				CoopMapCheck::OnPacket(rest);
				return;
			}
			if (cmd == "coopNetNote")
			{
				std::uint32_t life = 0;
				std::string word;
				int secs = 0;
				in >> life >> word >> secs;
				if (life != LifeId())
					return;
				for (int k = 0; k < NOTE_COUNT; k++)
					if (word == NOTE_WORDS[k])
						ShowNote(k, secs);
				return;
			}
			if (role == CoopNet::ROLE_HOST && cmd == "coopLoaded")
			{
				std::uint32_t id = 0;
				in >> id;
				if (id == LifeId() && !partnerLoaded)
				{
					partnerLoaded = true;
					Coop::Log("net: partner loaded, simulation starts at tick %d", NextTick());
				}
				return;
			}
			if (role == CoopNet::ROLE_HOST && cmd == "coopBwRes")
			{
				// the partner's count of this PC's test packets (LinkTestCount there)
				int bits = 0;
				in >> bits;
				if (bwPhase == 1 && bits > 0 && !bwUp)
				{
					bwUp = bits;
					Coop::Log("net: link test: this PC -> partner %d kbit/s (the partner's count)", bwUp / 1000);
				}
				return;
			}
			if (role == CoopNet::ROLE_PARTNER && cmd == "coopAccept")
			{
				int one = 0, test = 0;
				std::string map;
				std::uint32_t id = 0;
				in >> one >> map >> id >> test;
				if (!accepted)
					Coop::Log("net: accepted by %s", Addr(from));
				accepted = true;
				if (test == 1 && bwPhase == 0 && !launched)
					StartLinkTest("host");
				return;
			}
			if (role == CoopNet::ROLE_PARTNER && cmd == "coopLaunch")
			{
				std::string map;
				std::uint32_t id = 0;
				int s = 0;
				int skill = -1;
				int lang = -1;
				std::string save;
				std::string tag;
				std::string key;
				int up = 0;
				int limits = 0;
				int ff = 1;
				int back = 0;
				GameOptions opts;
				int looksMode = 0;
				std::string looks[6]; // each player's body, head and first-person hands
				int rewind = 1;
				in >> map >> id >> s >> skill >> lang >> save >> tag >> key >> up >> limits >> ff >> opts.fallDamage >> opts.jumpHeight >> opts.gravity >>
					back >> looksMode >> looks[0] >> looks[1] >> looks[2] >> looks[3] >> looks[4] >> looks[5] >> rewind;
				if (!ValidMapName(map))
				{
					Coop::Log("net: coopLaunch names the map \"%s\": not a map name, ignored", map.substr(0, 64).c_str());
					return;
				}
				accepted = true;
				UseHostSkill(skill);
				if ((ff != 0) != sessionFriendlyFire && launched)
					Coop::Log("net: the host's friendly fire is now %s", ff != 0 ? "on" : "off");
				sessionFriendlyFire = ff != 0;
				Coop::SetFriendlyFire(sessionFriendlyFire);
				if (!launched)
				{
					sessionRespawn = back != 0;
					sessionLooksMode = looksMode;
					sessionLooksChoice = looks[0];
					for (int i = 1; i < 6; ++i)
						sessionLooksChoice += " " + looks[i];
					sessionRewind = rewind != 0;
				}
				// (the engine's limits: jump height 0..1000, gravity at least 1)
				if (!launched)
				{
					sessionOptions.fallDamage = opts.fallDamage != 0 ? 1 : 0;
					sessionOptions.jumpHeight = std::clamp(opts.jumpHeight, 0.0f, 1000.0f);
					sessionOptions.gravity = std::clamp(opts.gravity, 1.0f, 100000.0f);
				}
				if (lang >= 0 && lang != hostLanguage)
				{
					hostLanguage = lang;
					if (lang != OwnLanguage())
						Coop::Log("net: scripts read the host's language %d (this PC has %d)", lang, OwnLanguage());
				}
				if (launched && id == serverId)
					return;
				mapName = map;
				serverId = id;
				seed = s;
				loadSave = save == "-" ? "" : save;
				loadTag = tag == "-" ? "" : tag;
				// (the save's name goes into a console command: letters, digits, '_', '-' and '/' only)
				if (loadSave.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-/") != std::string::npos)
				{
					Coop::Log("net: coopLaunch names the save \"%s\": not a save name, the mission starts from its start", loadSave.c_str());
					loadSave.clear();
					loadTag.clear();
				}
				// both PCs keep this session's saves under the same playthrough (before the level's scripts load: SetSaveFolder)
				Coop::SetPlaythrough(key == "-" ? "" : key);
				// the link test is over (the host's count of this PC's upload; none: no test or nothing arrived)
				if (bwPhase == 1 || up > 0)
				{
					bwPhase = 2;
					bwUp = std::max(up, 0);
					linkLimits = limits == 1;
					ApplyInputLimit();
				}
				Launch();
				return;
			}
			if (cmd == "coopBriefDone")
			{
				std::uint32_t id = 0;
				in >> id;
				if (id == LifeId() && !peerBriefDone)
				{
					peerBriefDone = true;
					Coop::Log("net: the other player's briefing is done");
				}
				return;
			}
			if (cmd == "coopHb")
				return;
			if (cmd == "coopRtt")
			{
				std::string stamp;
				in >> stamp;
				SendOOB("coopRttEcho " + stamp);
				return;
			}
			if (cmd == "coopRttEcho")
			{
				unsigned long long stamp = 0;
				in >> stamp;
				const ULONGLONG now = GetTickCount64();
				// only stamps sent once both PCs ran the level (a load stops this PC's or the other's Pump for seconds: 2.5 s "round trips")
				if (rttFrom && stamp >= rttFrom && stamp <= now && now - stamp < 60000)
				{
					const int sample = static_cast<int>(now - stamp);
					rttMax = std::max(rttMax, sample);
					if (!srtt)
					{
						srtt = std::max(sample, 1);
						rttVar = sample / 2;
					}
					else
					{
						rttVar = (3 * rttVar + std::abs(srtt - sample)) / 4;
						srtt = std::max((7 * srtt + sample) / 8, 1);
					}
				}
				return;
			}
			if (cmd == "coopStat")
			{
				std::string rest;
				std::getline(in, rest);
				if (rest.size() > 300)
					rest.resize(300);
				Coop::LogQuiet("net: the other PC:%s", rest.c_str());
				return;
			}
			if (cmd == "coopReportReq" || cmd == "coopReportAgain" || cmd == "coopReportPart")
			{
				if (text.size() < 1400)
					CoopReport::OnPacket(cmd, text);
				return;
			}
			if (cmd == "coopChat")
			{
				std::string rest;
				std::getline(in, rest);
				if (rest.size() < 1200)
					CoopChat::OnPacket(rest);
				return;
			}
			if (cmd == "coopNick")
			{
				std::string rest;
				std::getline(in, rest);
				CoopNet::SetPeerNick(rest);
				return;
			}
			if (cmd == "coopMap" && role == CoopNet::ROLE_PARTNER)
			{
				std::string map;
				std::uint32_t life = 0;
				int restarted = 0;
				in >> map >> life >> restarted;
				if (!ValidMapName(map))
				{
					if (ignoredOOB++ < 10)
						Coop::Log("net: coopMap names the map \"%s\": not a map name, ignored", map.substr(0, 64).c_str());
					return;
				}
				life -= serverId; // (LifeId there: this session's id + the life's number)
				if (life > 0xFFFF)
					return; // another session's
				if (life > hostMapLife)
				{
					hostMap = map;
					hostMapLife = life;
					hostLifeRestarted = restarted != 0;
					hostMapSeen = GetTickCount64();
				}
				return;
			}
			if (cmd == "coopReject" || cmd == "coopDis")
			{
				std::string reason;
				in >> reason;
				Coop::Log("net: %s %s from %s", cmd.c_str(), reason.c_str(), Addr(from));
				if (cmd == "coopDis" && role != CoopNet::ROLE_OFF) // (before the level too: the other PC closed during the link test)
					EndSession(nullptr, "The other player left the co-op game.", reason.empty() ? "COOP_LEFT" : reason);
				else if (cmd == "coopReject" && role == CoopNet::ROLE_PARTNER && !accepted && reason == "COOP_FULL")
					EndSession(nullptr, "The host already plays with another partner.", reason);
				else if (cmd == "coopReject" && role == CoopNet::ROLE_PARTNER && !accepted && reason == "COOP_NOTINVITED")
					EndSession(nullptr, "The host's game takes only the player from its lobby: join the lobby first.", reason);
				// another version of the mod on the host: stop asking (it refuses every time) and say why, with the host's version
				// when it names it (since protocol 0x2C)
				else if (cmd == "coopReject" && role == CoopNet::ROLE_PARTNER && !accepted &&
					(reason == "COOP_WRONGFILES" || reason == "COOP_WRONGPROTOCOL" || reason == "COOP_WRONGVERSION"))
				{
					std::string hostVersion;
					in >> hostVersion;
					hostVersion = VersionWord(hostVersion);
					const std::string own = CoopNet::Version();
					const std::string message = reason == "COOP_WRONGFILES" ?
						"The host has other co-op script files: both players need the same version of the mod, installed in full." :
						hostVersion.empty() || hostVersion == own ? "The host has another version of the mod: both players need the same version." :
						"The host has version " + hostVersion + " of the mod, this PC has " + own + ": both players need the same version.";
					EndSession(nullptr, message.c_str(), reason, hostVersion);
				}
				else if (cmd == "coopReject" && role == CoopNet::ROLE_PARTNER && !accepted && reason == "COOP_WRONGLOOKS")
				{
					std::string hostLooks;
					in >> hostLooks;
					EndSession(nullptr, CoopLooks::Fingerprint() == "-" ? "The host plays with the looks add-on: both players need it." :
						hostLooks == "-" ? "This PC has the looks add-on and the host does not: both players need it, or neither." :
						"The looks add-on differs between the two PCs: both players need the same.", reason, hostLooks.substr(0, 32));
				}
				return;
			}
		}

		void HandleBinary(const std::uint8_t* d, int len)
		{
			if (len < 2 || d[0] != PROTOCOL)
				return;
			if (d[1] == 2) // a link test packet (before the level only)
			{
				if (!launched)
					LinkTestGot(len);
				return;
			}
			if (len < 6)
				return;
			const std::uint32_t id = static_cast<std::uint32_t>(d[2] | (d[3] << 8) | (d[4] << 16) | (d[5] << 24));
			if (id != LifeId())
				return; // another level life (the other PC has not reloaded yet, or late packets of the last one)
			if (role == CoopNet::ROLE_HOST && d[1] == 0 && len >= 11)
			{
				const int ack = static_cast<int>(d[6] | (d[7] << 8) | (d[8] << 16) | (d[9] << 24));
				if (ack > partnerAck)
				{
					partnerAck = ack;
					frames.erase(frames.begin(), frames.upper_bound(ack));
				}
				int at = 10;
				std::vector<Cmd> got;
				if (!GetCmds(d, len, at, got))
					return;
				if (at >= len)
					return;
				const int k = d[at++];
				if (k > 32 || at + 3 * k > len)
					return;
				for (int i = 0; i < k; i++, at += 3)
				{
					const int bit = d[at] & 31;
					// low 16 bits of a count that only grows: forward from the one held (packets may come out of order)
					const int delta = static_cast<std::uint16_t>((d[at + 1] | (d[at + 2] << 8)) - partnerPresses[bit]);
					if (delta < 0x8000)
						partnerPresses[bit] += delta;
				}
				for (const auto& c : got)
				{
					const int st = *reinterpret_cast<const int*>(c.data());
					if (st <= partnerQueuedTime)
						continue;
					partnerQueue.push_back(c);
					partnerQueuedTime = st;
				}
				if (at < len)
				{
					const int m = d[at++];
					for (int i = 0; i < m && at + 6 <= len; i++)
					{
						const int seq = static_cast<int>(d[at] | (d[at + 1] << 8) | (d[at + 2] << 16) | (d[at + 3] << 24));
						const int tl = d[at + 4] | (d[at + 5] << 8);
						at += 6;
						if (tl > MAX_REL_TEXT || at + tl > len)
							break;
						// (one after the other: a gap would lose the one between for good)
						if (seq > partnerRelQueued && (partnerRelQueued == INT_MIN || seq == partnerRelQueued + 1)
							&& static_cast<int>(partnerRelQueue.size()) < MAX_REL_PER_BLOCK)
						{
							partnerRelQueue.emplace_back(seq, std::string(reinterpret_cast<const char*>(d + at), tl));
							partnerRelQueued = seq;
						}
						at += tl;
					}
				}
				return;
			}
			if (role == CoopNet::ROLE_PARTNER && d[1] == 1 && len >= 7)
			{
				const int n = d[6];
				int at = 7;
				for (int i = 0; i < n && at + 2 <= len; i++)
				{
					const int fl = d[at] | (d[at + 1] << 8);
					at += 2;
					if (at + fl > len)
						break;
					Frame f;
					if (Deserialize(d + at, fl, f) && f.time > lastExecuted && !frames.count(f.time))
					{
						if (!hostSawFrames)
							Coop::Log("net: first frame %d", f.time);
						hostSawFrames = true;
						f.bytes.assign(d + at, d + at + fl);
						frames[f.time] = std::move(f);
					}
					at += fl;
				}
			}
		}

		void Pump()
		{
			sessionActive = CoopNet::Active() ? 1 : 0;
			HookSkillCommands();
			HookRestartCommands();
			// IW3SP-MOD's own code reads the local player's game client through Game::g_clients (stock 0xE0DA00, no longer used since
			// level.clients is a 2-entry array of ours): point it at this PC's player.
			Game::g_clients = *reinterpret_cast<void**>(0xE18E18) ? reinterpret_cast<Game::gclient_s*>(Coop::GameClient(CoopNet::LocalClient()))
				: reinterpret_cast<Game::gclient_s*>(0xE0DA00); // no level yet: the stock (zeroed) storage, as before
			snapshotOffset = (CoopNet::Active() && role == CoopNet::ROLE_PARTNER) ? 0xD728 : 0;
			if (role == CoopNet::ROLE_OFF || sock == INVALID_SOCKET)
				return;
			{
				const ULONGLONG t0 = GetTickCount64();
				if (lastPump)
					longestFrame = std::max(longestFrame, t0 - lastPump);
				lastPump = t0;
				pumpFrames++;
			}
			std::uint8_t buf[65536];
			bool steam = false; // the socket's packets first, then the session's from a Steam friend (whose address is 240.x)
			for (;;)
			{
				if (sock == INVALID_SOCKET) // (a packet ended the session)
					break;
				sockaddr_in from{};
				int fl = sizeof(from);
				int len = 0;
				if (!steam)
				{
					len = recvfrom(sock, reinterpret_cast<char*>(buf), sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &fl);
					if (len <= 0)
					{
						steam = true;
						continue;
					}
					// (an address of the Steam range never comes from a real network: nobody passes for a Steam friend)
					if (CoopSteam::NoDirect() || CoopSteam::IsVirtual(from))
						continue;
				}
				else
				{
					len = CoopSteam::Receive(CoopSteam::SESSION, buf, sizeof(buf), from);
					if (len <= 0)
						break;
				}
				if (CoopNet::LinkCut())
					continue;
				if (CoopVoice::IsPacket(buf, len)) // (before the link watch: the other PC's voice comes from a thread of its own)
				{
					if (havePeer && from.sin_addr.s_addr == peer.sin_addr.s_addr && from.sin_port == peer.sin_port)
					{
						recvBytes += static_cast<unsigned>(len);
						CoopVoice::OnPacket(buf, len);
					}
					continue;
				}
				recvBytes += static_cast<unsigned>(len);
				if (len >= 4 && *reinterpret_cast<std::uint32_t*>(buf) == 0xFFFFFFFF)
					HandleOOB(from, std::string(reinterpret_cast<char*>(buf) + 4, len - 4));
				else if (havePeer && from.sin_addr.s_addr == peer.sin_addr.s_addr && from.sin_port == peer.sin_port)
					HandleBinary(buf, len);
				// the link watch hears the other PC only (after HandleOOB: a coopConnect it took counts): before, any packet to the port
				// (a server browser's query on 28960, a scanner) kept a dead session waiting
				if (havePeer && from.sin_addr.s_addr == peer.sin_addr.s_addr && from.sin_port == peer.sin_port)
					lastRecv = GetTickCount64();
			}
			const ULONGLONG now = GetTickCount64();
			if (CoopNet::Active())
			{
				const bool running = LevelRunning();
				if (running)
				{
					wasRunning = true;
					notRunningSince = 0;
				}
				else if (wasRunning)
				{
					// a reload stops the server for a moment; gone for 3 s = this player left the level (menu, quit, another map)
					if (!notRunningSince)
						notRunningSince = now;
					else if (now - notRunningSince > 3000)
					{
						// (a game error stopped it: both go on from the last checkpoint, as after a lost connection)
						const ULONGLONG drop = CoopWatchdog::LastDrop();
						EndSession(drop && now - drop < 15000 ? "COOP_ERROR" : "COOP_LEFT", nullptr);
						return;
					}
				}
				// a level life without a briefing (save load, death reload): ready once the client runs unpaused
				if (!localBriefDone && running && *reinterpret_cast<int*>(0x85BD7C) == 4 && *reinterpret_cast<int*>(UI_MENU_TYPE) != 5 &&
					!Utils::Hook::Call<int()>(0x570FC0)() && !(*reinterpret_cast<Game::dvar_s**>(0xF8CE50))->current.integer)
				{
					localBriefDone = true;
					Coop::Log("net: ready here (no briefing in this level life)");
				}
				// shared briefing: done on one PC = skipped on the other (owner's rule from MW2)
				if (peerBriefDone && !localBriefDone && *reinterpret_cast<int*>(UI_MENU_TYPE) == 5)
				{
					Coop::Log("net: skipping the briefing here, the other player is done");
					PlayerStart_Hook();
				}
				const bool started = role == CoopNet::ROLE_HOST ? partnerLoaded : hostSawFrames;
				if (!started)
					rttFrom = 0;
				else if (!rttFrom)
					rttFrom = now;
				if (localBriefDone && !started && now - lastBriefSend > 500)
				{
					lastBriefSend = now;
					SendOOB(Utils::String::VA("coopBriefDone %u", LifeId()));
				}
				// the other PC silent: 90 s while loading (IW4 coop_maxServerLoadWaitTime), 10 s once both run (coop_hosttimeout)
				// (QA, a test run only: coop_qa_loadwait is the mutant of the slow-load test, a loading wait too short for a slow PC)
				char qaRun[8];
				const bool qaWait = coop_qa_loadwait && coop_qa_loadwait->current.integer > 0
					&& GetEnvironmentVariableA("COD4COOP_QA", qaRun, sizeof(qaRun));
				const ULONGLONG limit = started ? HOST_TIMEOUT : qaWait ? static_cast<ULONGLONG>(coop_qa_loadwait->current.integer) : 90000;
				if (lastRecv && now - lastRecv > limit)
				{
					EndSession("COOP_TIMEOUT", "The connection with the other player was lost.");
					return;
				}
				// no packet from the other PC for 3 s while both run (MW2 Enhanced's netwatch NOTE_SILENT / NOTE_BACK): a line every
				// 5 s ("No sign of your partner for N s"; the game stands at "Waiting for the other player...", and the session ends at
				// HOST_TIMEOUT), and one when his packets are back. Loads and briefings are not counted: both PCs load at once, and
				// until both run again "started" is false.
				if (started && LevelRunning() && lastRecv && now - lastRecv > 3000)
				{
					if (!silentSaid || now >= silentNext)
					{
						silentSecs = static_cast<int>((now - lastRecv) / 1000);
						if (!silentSaid)
						{
							silentFrom = lastRecv;
							Coop::Log("net: no packet from the partner for %d s while the level runs", silentSecs);
						}
						silentSaid = true;
						silentNext = now + 5000;
						CoopChat::LocalLine(Utils::String::VA(CoopTexts::GameFormat("T_NET_SILENT_FMT", "d").c_str(), silentSecs));
					}
				}
				else if (silentSaid && lastRecv && now - lastRecv < 1000)
				{
					silentSecs = static_cast<int>((now - silentFrom + 500) / 1000); // (the whole gap, not the last line's count)
					Coop::Log("net: the partner's packets are back after about %d s", silentSecs);
					CoopChat::LocalLine(Utils::String::VA(CoopTexts::GameFormat("T_NET_BACK_FMT", "d").c_str(), silentSecs));
					silentSaid = false;
				}
				else if (silentSaid && !started)
					silentSaid = false; // (a load meanwhile)
				static ULONGLONG lastHb = 0;
				if (now - lastHb >= 500)
				{
					lastHb = now;
					SendOOB(Utils::String::VA("coopHb %u", serverId)); // (the session's id: FollowPort)
					SendOOB(Utils::String::VA("coopRtt %llu", now));
					SendOOB(std::string("coopNick ") + CoopNet::OwnNickUtf8());
					// this PC's files of the mission (CoopMapCheck): every 2 s from the level's start, after 15 times every 30 s
					{
						static std::string mapSent;
						static ULONGLONG mapNext = 0;
						static int mapSends = 0;
						const std::string files = CoopMapCheck::Packet();
						const std::string map = CoopMapCheck::Map();
						if (map != mapSent)
						{
							mapSent = map;
							mapSends = 0;
							mapNext = 0;
						}
						if (!files.empty() && now >= mapNext)
						{
							SendOOB(files);
							mapNext = now + (++mapSends < 15 ? 2000 : 30000);
						}
					}
					// the host's decision on a desync waits for the partner's files of the mission
					if (role == CoopNet::ROLE_HOST && heldDesync.since && (CoopMapCheck::Differs() >= 0 || now - heldDesync.since >= 4000))
						HostDesync(heldDesync.tick, heldDesync.tag, heldDesync.agreed);
					if (role == CoopNet::ROLE_HOST)
					{
						const auto* mapname = Dvars::Functions::Dvar_FindVar("mapname");
						SendOOB(Utils::String::VA("coopMap %s %u %d", mapname ? mapname->current.string : "", LifeId(), lifeRestarted ? 1 : 0));
					}
				}
				// the host is in a newer level life of another map and this PC did not follow by itself within 3 s: load that map
				if (role == CoopNet::ROLE_PARTNER && hostMapLife > levelEpoch && !hostMap.empty() && now - hostMapSeen > 3000)
				{
					const auto* mapname = Dvars::Functions::Dvar_FindVar("mapname");
					if (mapname && hostMap != mapname->current.string)
					{
						Coop::Log("net: the host changed the map to %s: loading it", hostMap.c_str());
						const auto* cheats = Dvars::Functions::Dvar_FindVar("sv_cheats");
						Game::Cbuf_AddText(0, Utils::String::VA("%s %s\n", cheats && cheats->current.enabled ? "spdevmap" : "spmap", hostMap.c_str()));
					}
					else if (mapname && running && !reloadPending && now - hostMapSeen > 6000)
					{
						// the same map started again there, and this PC did not get to that tick (the link broke at that moment: the host
						// goes on alone after 5 s): both would wait for each other for good. A reload armed here is the one to run
						// (also with a reload armed here: the host's check of the two checkpoints, DecideReload, chose the restart)
						if (hostLifeRestarted && pendingCmd.find("_restart") == std::string::npos)
							pendingCmd = "fast_restart\n";
						Coop::Log("net: the host started %s again (its level life %u, here %u): following it", hostMap.c_str(), hostMapLife, levelEpoch);
						QueueReload(false); // (the host decided: no check of this PC's own)
						reloadPending = true; // no more steps of this level life
					}
					if (!mapname || hostMap != mapname->current.string || reloadPending)
						hostMapSeen = now; // once per 3 s at most
				}
			}
			// Before the level: the timeouts above run in a session only, so a host gone during the link test (closed, crashed,
			// a lost coopLaunch), a partner gone in the lobby's last seconds or a wrong address left this PC on "Starting..." for good,
			// with coop_port held. The lost session's way out: the lobby again (CoopRejoin).
			if (role != CoopNet::ROLE_OFF && !launched && roleSince)
			{
				const ULONGLONG heard = (std::max)(roleSince, lastRecv);
				const bool alone = role == CoopNet::ROLE_HOST && !havePeer;
				if (now - heard > static_cast<ULONGLONG>(alone ? PRELAUNCH_ALONE : PRELAUNCH_SILENT))
				{
					Coop::Log("net: before the level: %s for %llu s", alone ? "no partner came" : "nothing from the other PC",
						(now - heard) / 1000);
					EndSession("COOP_TIMEOUT", "The connection with the other player was lost.");
					return;
				}
			}
			if (role == CoopNet::ROLE_PARTNER)
			{
				if (!accepted && now - lastConnectSend > 500)
				{
					lastConnectSend = now;
					SendOOB(Utils::String::VA("coopConnect %d %s %s %s %s", PROTOCOL, CoopScripts::FilesHash().c_str(), CoopLooks::Fingerprint().c_str(),
						CoopNet::Version().c_str(), sessionKey.empty() ? "-" : sessionKey.c_str()));
				}
				// loaded = the session's level runs here with both players spawned
				const bool loaded = launched && LevelRunning() && Coop::Players() == 2 && Coop::Entity(1)[0xA8];
				if (loaded && localBriefDone && !hostSawFrames && now - lastLaunchSend > 500)
				{
					lastLaunchSend = now;
					SendOOB(Utils::String::VA("coopLoaded %u", LifeId()));
				}
				// the link test (LinkTestSend): this PC's packets, its count of the host's, sent until the host launches
				if (bwPhase == 1 && !launched)
				{
					LinkTestSend(BW_PARTNER_BYTES, now);
					LinkTestCount(now, "host");
					if (bwDown && now - lastBwRes >= 250)
					{
						lastBwRes = now;
						SendOOB(Utils::String::VA("coopBwRes %d", bwDown));
					}
				}
				if (launched && LevelRunning() && now - lastInputSend >= static_cast<ULONGLONG>(InputEvery()))
				{
					lastInputSend = now;
					SendInput();
				}
			}
			else if (role == CoopNet::ROLE_HOST && !launched && havePeer && bwPhase == 1)
			{
				// the link test: this PC's packets and its count of the partner's; the level once both counts are in (or BW_WAIT)
				LinkTestSend(BW_HOST_BYTES, now);
				LinkTestCount(now, "partner");
				if ((bwDown && bwUp) || now - bwStart >= static_cast<ULONGLONG>(BW_WAIT))
				{
					bwPhase = 2;
					ApplyHostLimits();
					SendOOB(LaunchMessage());
					Launch();
				}
			}
			else if (role == CoopNet::ROLE_HOST && launched && havePeer)
			{
				if (reloadPending && reloadTick && (partnerAck >= reloadTick || now - reloadPendingSince > 5000))
				{
					if (partnerAck < reloadTick)
						Coop::Log("net: partner did not confirm tick %d in 5 s, reloading anyway", reloadTick);
					QueueReload();
					reloadPending = true; // held until the new level life
				}
				if (!partnerLoaded && now - lastLaunchSend > 1000)
				{
					lastLaunchSend = now;
					SendOOB(LaunchMessage());
				}
				if (!frames.empty() && now - lastResend >= 30)
				{
					lastResend = now;
					SendFrames(false);
				}
			}
			if (launched && LevelRunning() && now - lastStatus >= 2000)
			{
				lastStatus = now;
				const float* o0 = reinterpret_cast<float*>(Coop::Entity(0) + 0xE0);
				const float* o1 = reinterpret_cast<float*>(Coop::Entity(1) + 0xE0);
				const auto* pps = reinterpret_cast<std::uint8_t*>(0x714BA8); // cg.predictedPlayerState
				const auto* snapP = *reinterpret_cast<std::uint8_t**>(0x6FA5B4); // cg.snap / cg.nextSnap (cg_s at 0x6FA590)
				const auto* nextP = *reinterpret_cast<std::uint8_t**>(0x6FA5B8);
				Coop::LogQuiet("net: view: skipRendering %d menuType %d cl_paused %d connState %d | cg.time %d snap %d next %d frameInterp %.2f",
					*reinterpret_cast<std::uint8_t*>(0x1E20960), *reinterpret_cast<int*>(UI_MENU_TYPE),
					(*reinterpret_cast<Game::dvar_s**>(0xF8CE50))->current.integer, *reinterpret_cast<int*>(0x85BD7C),
					*reinterpret_cast<int*>(0x714B9C), snapP ? *reinterpret_cast<const int*>(snapP + 8) : -1, nextP ? *reinterpret_cast<const int*>(nextP + 8) : -1,
					*reinterpret_cast<float*>(0x714B90));
				Coop::LogQuiet("net: view: refdef vieworg (%.0f %.0f %.0f) yaw %.0f (cg_s layout %s)", Game::cgs->refdef.vieworg[0],
					Game::cgs->refdef.vieworg[1], Game::cgs->refdef.vieworg[2], Game::cgs->refdefViewAngles[1],
					offsetof(Game::cg_s, predictedPlayerState) == 0x1A618 ? "ok" : "MISMATCH");
				Coop::LogQuiet("net: view: snapshots %d (to client 1: %d), cg.clientNum %d, offset 0x%x | cg pps clientNum %d commandTime %d origin (%.0f %.0f %.0f)",
					snapshotCalls, snapshotShifted, *reinterpret_cast<int*>(0x6FA590), snapshotOffset, *reinterpret_cast<const int*>(pps + 0xB8),
					*reinterpret_cast<const int*>(pps), reinterpret_cast<const float*>(pps + 0x1C)[0], reinterpret_cast<const float*>(pps + 0x1C)[1],
					reinterpret_cast<const float*>(pps + 0x1C)[2]);
				Coop::LogQuiet("net: %s tick %d frames %zu ack %d hold %d | hash ok %d bad %d missing %d | p1 (%.0f %.0f %.0f) hp %d p2 (%.0f %.0f %.0f) hp %d | silent %llu ms | dropped %d/%d",
					role == CoopNet::ROLE_HOST ? "host" : "partner", LevelTime(), frames.size(), role == CoopNet::ROLE_HOST ? partnerAck : lastExecuted,
					hostHolding, hashOk, hashBad, missing, o0[0], o0[1], o0[2], *reinterpret_cast<int*>(Coop::Entity(0) + 0x144),
					o1[0], o1[1], o1[2], *reinterpret_cast<int*>(Coop::Entity(1) + 0x144), lastRecv ? now - lastRecv : 0ULL, droppedPackets, sentPackets);
				static ULONGLONG statSince = 0;
				const double secs = statSince && now > statSince ? (now - statSince) / 1000.0 : 2.0;
				statSince = now;
				if (hostHolding)
				{
					heldMs += now - holdSince;
					holdSince = now;
				}
				if (waitTextSince)
				{
					waitTextMs += now - waitTextSince;
					waitTextSince = now;
				}
				const std::string stat = Utils::String::VA(" fps %.0f, longest frame %llu ms, held %llu ms, longest wait for a frame %llu ms, up %.1f kB/s, down %.1f kB/s, round trip %d ms"
					", waiting text %d time(s) %llu ms", pumpFrames / secs, longestFrame, heldMs, waitMax, sentBytes / 1024.0 / secs,
					recvBytes / 1024.0 / secs, rttMax, waitTextTimes, waitTextMs);
				waitTextTimes = 0;
				waitTextMs = 0;
				Coop::LogQuiet("net: this PC:%s | attack presses: made here %d, run p1 %d p2 %d | presses added %d", stat.c_str(),
					localPresses, execPresses[0], execPresses[1], injected);
				Coop::LogQuiet("net: own player: put elsewhere %d time(s), up to %.1f units, %.1f in all | shots shown %d",
					predictionMisses, predictionMissMax, predictionMissSum, CoopSplit::ShotsShown());
				// (and in the other PC's log: a friend's throw-backs show in the host's log too)
				const std::string misses = Utils::String::VA(", own player put elsewhere %d time(s) up to %.1f units", predictionMisses,
					predictionMissMax) + (role == CoopNet::ROLE_PARTNER ? Utils::String::VA(", own commands run %d, lost %d (%d ms), changed %d",
						ownRun, ownLost, ownLostMs, ownChanged) : std::string());
				if (role == CoopNet::ROLE_PARTNER)
					Coop::LogQuiet("net: own commands: run %d, lost %d (%d ms of game time), changed %d | elsewhere than predicted %d (%d first after"
						" a match)", ownRun, ownLost, ownLostMs, ownChanged, ownDiverged, ownDivergedFirst);
				Coop::LogQuiet("net: the other player's body: moved where a player's PC showed it %d time(s); this PC's cgame had it %.1f units"
					" from where its commands met it (most %.1f)", rewinds, poseFrames ? poseDiffSum / poseFrames : 0.0f, poseDiffMax);

				ownRun = ownLost = ownLostMs = ownChanged = ownLogged = 0;
				ownDiverged = ownDivergedFirst = divergeLogged = rewinds = poseFrames = 0;
				poseDiffMax = poseDiffSum = 0;
				predictionMisses = 0;
				predictionMissMax = predictionMissSum = 0;
				missDetails = 0;
				if (role == CoopNet::ROLE_PARTNER)
					Coop::LogQuiet("net: picture: stood %llu ms in %d wait(s), longest %llu ms, longest step %d ms, frames held %zu, cushion %d ms",
						waitTotal, waits, waitMax, jumpMax, frames.size(), CUSHION + static_cast<int>(bufferMs));
				waitTotal = 0;
				waits = jumpMax = 0;
				SendOOB("coopStat" + stat + misses);
				pumpFrames = 0;
				longestFrame = heldMs = waitMax = 0;
				sentBytes = recvBytes = 0;
				rttMax = -1;
			}
		}

		bool ParseAddr(const std::string& s, sockaddr_in& out)
		{
			std::string host = s;
			int port = 28960;
			const size_t c = s.find(':');
			if (c != std::string::npos)
			{
				host = s.substr(0, c);
				port = std::atoi(s.c_str() + c + 1);
			}
			out = {};
			out.sin_family = AF_INET;
			out.sin_port = htons(static_cast<u_short>(port));
			out.sin_addr.s_addr = inet_addr(host.c_str());
			return out.sin_addr.s_addr != INADDR_NONE;
		}
	}

	// "Waiting for the other player" over the game while this PC's simulation waits for the other PC (DrawOverlay).
	namespace
	{
		int DvarInt(const char* name)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(name);
			if (!d)
				return 0;
			if (d->type == Game::dvar_type::string)
				return d->current.string ? std::atoi(d->current.string) : 0;
			if (d->type == Game::dvar_type::integer)
				return d->current.integer;
			return 0;
		}

		void DrawCentered(const char* text, float y, float scale, const float* color, Game::ScreenPlacement* place = nullptr)
		{
			const float glow[4] = { 0.2f, 0.3f, 0.6f, 0.6f };
			auto* const placement = place ? place : Game::ScrPlace_GetUnsafeFullPlacement();
			Game::Font_s* font = Game::R_RegisterFont("fonts/objectiveFont", sizeof("fonts/objectiveFont"));
			const float width = static_cast<float>(Game::UI_TextWidth(text, 0, font, scale));
			// x from the 4:3 area's left edge (horizontal SUBLEFT), so 320 is the screen's centre on any aspect; LEFT (the viewable
			// edge) put the text left of the centre on a wide screen and at a split half's left quarter (dls3)
			Game::UI_DrawTextWithGlow(1, 0, placement, text, font, 320.0f - width / 2.0f, y, scale, color, 3, glow, 0, 0);
		}

		bool GameIsRussian();
		std::string Utf8ToGame(const std::string& u8);

		// a downed-HUD text (T_DOWN_* of cod4coop.str; 4: T_NET_WAITING) in the game's language and code page, taken once per language
		const char* DownedText(int id)
		{
			static const char* const keys[] = { "T_DOWN_BEING_REVIVED", "T_DOWN_REVIVING", "T_DOWN_BLEEDING", "T_DOWN_PARTNER_BLEEDING", "T_NET_WAITING" };
			constexpr int count = sizeof(keys) / sizeof(keys[0]);
			static std::string cache[count];
			static int cachedRussian = -1;
			const int russian = GameIsRussian() ? 1 : 0;
			if (russian != cachedRussian)
			{
				cachedRussian = russian;
				for (int i = 0; i < count; ++i)
					cache[i] = CoopTexts::Game(keys[i]);
			}
			return id >= 0 && id < count ? cache[id].c_str() : "";
		}

		// "Hold <the Use key> next to your partner to revive": the key of this view's player as the game's own hints show it (CoD4's
		// cursor hint: UI_GetKeyBindingLocalizedString of +activate, KEY_USE when unbound). In a split frame player 2's view is drawn
		// with his context live, so CoopSplit::Player2PadKey gives his pad's X button picture (Gamepad's key names).
		std::string UseKeyHint(const char* textKey)
		{
			char key[256] = {};
			if (!Game::UI_GetKeyBindingLocalizedString(0, "+activate", key, 1) && !Game::UI_GetKeyBindingLocalizedString(0, "+usereload", key, 1))
				strncpy_s(key, Game::UI_SafeTranslateString("KEY_USE"), _TRUNCATE);
			const std::string k = key[0] == '^' ? std::string(key) : "[" + std::string(key) + "]"; // a button picture stands alone
			char buf[512];
			snprintf(buf, sizeof(buf), CoopTexts::GameFormat(textKey, "s").c_str(), k.c_str());
			return buf;
		}

		std::string ReviveHint()
		{
			return UseKeyHint("T_DOWN_HOLD_USE");
		}

		// "Press <Use> to give ammo" (MW2 Enhanced's maps\_mw2coop_partner ammo_hint): maps/_coop_ping.gsc sets coop_ammohint<n> to 1
		// while player n looks at his partner close by, the partner needs ammo and n has a magazine of his own weapon to spare; his
		// Use then gives one (give_ammo). Where the revive hint goes; not while a player is down (that hint and the timer are there).
		void DrawAmmoHint(int me, Game::ScreenPlacement* place)
		{
			if (Coop::Players() < 2 || !LevelRunning() || Coop::Downed(0) || Coop::Downed(1))
				return;
			if (*reinterpret_cast<int*>(0xE19904)) // the fail screen is up
				return;
			if (!DvarInt(me ? "coop_ammohint1" : "coop_ammohint0"))
				return;
			const float white[4] = { 1.0f, 1.0f, 1.0f, 0.95f };
			DrawCentered(UseKeyHint("T_AMMO_GIVE_HINT").c_str(), 387.0f, 0.35f, white, place);
		}

		// Downed and revive texts like IW4 Spec Ops (maps\_coop.gsc player_coop_downed_hud: "Bleeding out" / partner text and a timer
		// below the centre (IW4: 75 units; here 100, under CoD4's own use hints such as "Press [Use] to swap for ..."), "Being revived..." / "Reviving partner..." while the Use button is held). maps/_coop.gsc publishes
		// coop_downtime<n> = seconds left and coop_revive<n> = revive percent; each PC shows its own player's side.
		void DrawDowned(int me, Game::ScreenPlacement* place)
		{
			if (Coop::Players() < 2 || !LevelRunning())
				return;
			if (*reinterpret_cast<int*>(0xE19904)) // level.missionFailed (GScr_MissionFailed 0x4D3080): the fail screen is up
				return;
			const float white[4] = { 1.0f, 1.0f, 1.0f, 0.95f };
			for (const int n : { me, 1 - me })
			{
				if (!Coop::Downed(n))
					continue;
				const int left = DvarInt(n ? "coop_downtime1" : "coop_downtime0");
				const int revive = DvarInt(n ? "coop_revive1" : "coop_revive0");
				// IW4 colours the text by the time left (stages: yellow, then red near the end)
				const float yellow[4] = { 1.0f, 0.85f, 0.2f, 0.95f };
				const float red[4] = { 1.0f, 0.3f, 0.25f, 0.95f };
				const float* color = left > 20 ? yellow : red;
				const bool mine = n == me;
				if (revive > 0)
				{
					DrawCentered(DownedText(mine ? 0 : 1), 340.0f, 0.45f, white, place);
					DrawCentered(Utils::String::VA("%d%%", revive), 365.0f, 0.4f, white, place);
				}
				else
				{
					DrawCentered(DownedText(mine ? 2 : 3), 340.0f, 0.45f, color, place);
					DrawCentered(Utils::String::VA("%d:%02d", left / 60, left % 60), 365.0f, 0.4f, color, place);
					if (!mine)
						DrawCentered(ReviveHint().c_str(), 387.0f, 0.35f, white, place);
				}
				return; // one downed player at a time (both down = mission failed)
			}
		}
	}

	// ---- nicknames ----
	namespace
	{
		Game::dvar_s* coop_name = nullptr;
		std::string peerNick; // the other PC's nickname (UTF-8), from coopNick
		std::string steamNick;
		bool steamNickRead = false;

		// up to 31 bytes without control characters or cut UTF-8 sequences, spaces trimmed
		std::string SanitizeNick(const std::string& in)
		{
			std::string s;
			for (const char c : in)
			{
				if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F)
					s += c;
			}
			while (!s.empty() && s.front() == ' ')
				s.erase(s.begin());
			while (!s.empty() && s.back() == ' ')
				s.pop_back();
			if (s.size() > 31)
			{
				size_t n = 31;
				while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
					n--;
				s.resize(n);
			}
			return s;
		}

		// the Steam persona name Steam keeps for the last game it ran (HKCU\Software\Valve\Steam LastGameNameUsed)
		const std::string& SteamNick()
		{
			if (!steamNickRead)
			{
				steamNickRead = true;
				wchar_t buf[256] = {};
				DWORD size = sizeof(buf);
				if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"LastGameNameUsed", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
				{
					char u8[512] = {};
					if (WideCharToMultiByte(CP_UTF8, 0, buf, -1, u8, sizeof(u8), nullptr, nullptr) > 0)
						steamNick = SanitizeNick(u8);
				}
			}
			return steamNick;
		}

		bool GameIsRussian()
		{
			const auto* loc = Dvars::Functions::Dvar_FindVar("loc_language");
			const char* name = loc ? Game::SEH_GetLanguageName(loc->current.integer) : nullptr;
			return name && !_stricmp(name, "russian");
		}

		std::string DefaultNick(int player)
		{
			const char* f = CoopTexts::Utf8Format("T_PLAYER_N", GameIsRussian(), "d"); // "Player %d", UTF-8
			if (!f)
				return std::to_string(player + 1);
			char buf[128];
			snprintf(buf, sizeof(buf), f, player + 1);
			return buf;
		}

		// UTF-8 to the game font's code page (its glyph tables are Windows-1251 in the Russian game, 1252 otherwise)
		std::string Utf8ToGame(const std::string& u8)
		{
			wchar_t wide[256] = {};
			if (MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, wide, 256) <= 0)
				return u8;
			char out[512] = {};
			if (WideCharToMultiByte(GameIsRussian() ? 1251 : 1252, 0, wide, -1, out, sizeof(out), "?", nullptr) <= 0)
				return u8;
			return out;
		}

		// The other player's nickname over his head, the way IW3 MP / IW4 draw overhead names (KisakCOD cgame_mp/cg_draw_mp.cpp
		// CG_DrawOverheadNames, CG_CalcNamePosition; SP's own WorldPosToScreenPos for waypoints does the same projection):
		// - the point: his body's j_head, then 10 up: maps\_coop links an invisible tag_origin model to the bone (coop_tagent<n>), whose
		//   cgame-interpolated position is read here (cg_entitiesArray 0x72B6E8, 0x180 bytes per entity, pose.origin at +0x14:
		//   the exe indexes it as n * 3 << 7; IW3SP-MOD's Game::CG_GetEntity indexes it twice over);
		// - the projection: the view axes (refdef.viewaxis) over tanHalfFov, on 640 x 480 (the full-screen placement);
		// - shown while his head is in sight of this PC's player (maps\_coop traces it every server frame: coop_tagvis<n>) and his
		//   body is shown (coop_tag<n>), faded in 250 ms and out 1000 ms (CG_FadeCrosshairNameAlpha); smaller with distance (near
		//   256 units: full size, from 1024 on: 0.6 of it); not while this PC watches another player's camera.
		struct TagFade
		{
			bool visible = false;
			ULONGLONG start = 0;
			ULONGLONG last = 0;
		};
		TagFade tagFade[2];

		float TagAlpha(ULONGLONG now, const TagFade& f, ULONGLONG fadeIn, ULONGLONG fadeOut)
		{
			if (!f.last || now - f.last >= fadeOut)
				return 0.0f;
			if (f.last - f.start < fadeIn && f.visible)
				return static_cast<float>(f.last - f.start) / static_cast<float>(fadeIn);
			if (f.visible)
				return 1.0f;
			return static_cast<float>(fadeOut - (now - f.last)) / static_cast<float>(fadeOut);
		}

		void DrawNameTags(int me, Game::ScreenPlacement* place)
		{
			if (Coop::Players() < 2 || !LevelRunning() || !Game::cgs)
				return;
			// a level change (the next mission, a reload) frees level.clients while sv_running stays on and the loading screen is
			// drawn: GameClient() is then an offset from null (QA: both PCs crashed at the end of Blackout, the partner's head in
			// sight, reading his ps.origin for the log line below)
			if (!Coop::GameClient(0))
				return;
			if (*reinterpret_cast<int*>(0xE19904)) // the mission failed screen is up
				return;
			if (spectating[me] >= 0)
				return;
			const int other = 1 - me;
			const int anchor = DvarInt(other ? "coop_tagent1" : "coop_tagent0");
			if (anchor < 2 || anchor >= 0x880)
				return;
			const ULONGLONG now = GetTickCount64();
			TagFade& fade = tagFade[other];
			const bool visible = DvarInt(other ? "coop_tag1" : "coop_tag0") && DvarInt(other ? "coop_tagvis1" : "coop_tagvis0");
			if (visible)
			{
				if (!fade.visible)
					fade.start = now;
				fade.last = now;
			}
			fade.visible = visible;
			const float alpha = TagAlpha(now, fade, 250, 1000) * 0.9f;
			{
				static int lastState[2] = { -1, -1 };
				const int state = (DvarInt(other ? "coop_tag1" : "coop_tag0") ? 1 : 0) + (DvarInt(other ? "coop_tagvis1" : "coop_tagvis0") ? 2 : 0);
				if (state != lastState[other])
				{
					lastState[other] = state;
					Coop::LogQuiet("tag: player %d's body shown %d, head in sight %d", other + 1, state & 1, (state >> 1) & 1);
				}
			}
			if (alpha <= 0.0f)
				return;
			const float* org = reinterpret_cast<const float*>(0x72B6E8 + 0x180 * anchor + 0x14);
			if (org[0] == 0.0f && org[1] == 0.0f && org[2] == 0.0f)
				return; // not in this PC's snapshots yet
			const auto& rd = Game::cgs->refdef;
			const float d[3] = { org[0] - rd.vieworg[0], org[1] - rd.vieworg[1], org[2] + 10.0f - rd.vieworg[2] }; // j_head + 10 up (IW)
			float proj[3];
			for (int i = 0; i < 3; i++)
				proj[i] = d[0] * rd.viewaxis[i][0] + d[1] * rd.viewaxis[i][1] + d[2] * rd.viewaxis[i][2];
			if (proj[0] < 1.0f || rd.tanHalfFovX <= 0.0f || rd.tanHalfFovY <= 0.0f)
				return;
			// the engine's own mapping: real pixels of the view (CG_CalcNamePosition), then this placement's units for left / top
			// aligned text (ScrPlace_ApplyX/Y: real = virtual * scaleVirtualToReal + realViewableMin)
			auto* const placement = place ? place : Game::ScrPlace_GetUnsafeFullPlacement();
			if (!placement || placement->scaleVirtualToReal[0] <= 0.0f || placement->scaleVirtualToReal[1] <= 0.0f)
				return;
			const float realX = placement->realViewportSize[0] * 0.5f * (1.0f - proj[1] / rd.tanHalfFovX / proj[0]);
			const float realY = placement->realViewportSize[1] * 0.5f * (1.0f - proj[2] / rd.tanHalfFovY / proj[0]);
			const float sx = (realX - placement->realViewableMin[0]) / placement->scaleVirtualToReal[0];
			const float sy = (realY - placement->realViewableMin[1]) / placement->scaleVirtualToReal[1];
			const float virtualW = placement->realViewportSize[0] / placement->scaleVirtualToReal[0];
			const float virtualH = placement->realViewportSize[1] / placement->scaleVirtualToReal[1];
			{
				static ULONGLONG lastLog = 0;
				if (now - lastLog >= 500)
				{
					lastLog = now;
					const float* pos = reinterpret_cast<const float*>(Coop::GameClient(other) + 0x1C); // ps.origin
					Coop::LogQuiet("tag: view (%.0f %.0f %.0f) axes f (%.2f %.2f %.2f) l (%.2f %.2f %.2f) u (%.2f %.2f %.2f) tan %.3f %.3f | head point (%.0f %.0f %.0f) "
						"player (%.0f %.0f %.0f) | proj %.0f %.0f %.0f -> (%.0f, %.0f) alpha %.2f | place size %.0f %.0f min %.0f %.0f v2r %.3f %.3f",
						rd.vieworg[0], rd.vieworg[1], rd.vieworg[2], rd.viewaxis[0][0], rd.viewaxis[0][1], rd.viewaxis[0][2], rd.viewaxis[1][0],
						rd.viewaxis[1][1], rd.viewaxis[1][2], rd.viewaxis[2][0], rd.viewaxis[2][1], rd.viewaxis[2][2], rd.tanHalfFovX, rd.tanHalfFovY,
						org[0], org[1], org[2], pos[0], pos[1], pos[2], proj[0], proj[1], proj[2], sx, sy, alpha, placement->realViewportSize[0],
						placement->realViewportSize[1], placement->realViewableMin[0], placement->realViewableMin[1], placement->scaleVirtualToReal[0],
						placement->scaleVirtualToReal[1]);
				}
			}
			if (sx < -50.0f || sx > virtualW + 50.0f || sy < -20.0f || sy > virtualH + 20.0f)
				return;
			const float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			float distScale = 1.0f;
			if (dist > 256.0f)
				distScale = dist >= 1024.0f ? 0.6f : 1.0f - 0.4f * (dist - 256.0f) / (1024.0f - 256.0f);
			const std::string text = CoopNet::NickForDraw(other);
			const float color[4] = { 0.6f, 0.85f, 0.45f, alpha }; // the friendly name green of the IW games
			const float glow[4] = { 0.0f, 0.0f, 0.0f, alpha * 0.7f };
			const float scale = 0.32f * distScale * (coop_name_size ? coop_name_size->current.value : 1.0f);
			Game::Font_s* font = Game::R_RegisterFont("fonts/normalFont", sizeof("fonts/normalFont"));
			const float width = static_cast<float>(Game::UI_TextWidth(text.c_str(), 0, font, scale));
			Game::UI_DrawTextWithGlow(1, 1, placement, text.c_str(), font, sx - width / 2.0f, sy, scale, color, 3, glow, 0, 0);
		}
	}

	std::string CoopNet::OwnNickUtf8()
	{
		std::string s = coop_name && coop_name->current.string ? SanitizeNick(coop_name->current.string) : "";
		if (s.empty())
			s = SteamNick();
		if (s.empty())
			s = DefaultNick(Active() ? LocalClient() : 0);
		return s;
	}

	void CoopNet::SendChat(const std::string& payload)
	{
		if (havePeer)
			SendOOB("coopChat " + payload);
	}

	void CoopNet::SendText(const std::string& text)
	{
		if (havePeer)
			SendOOB(text);
	}

	void CoopNet::SendPacket(const void* data, int len)
	{
		if (havePeer)
			SendRaw(data, len);
	}

	std::string CoopNet::TextForGame(const std::string& utf8)
	{
		return Utf8ToGame(utf8);
	}

	bool CoopNet::GameRussian()
	{
		return GameIsRussian();
	}

	std::string CoopNet::CleanNick(const std::string& utf8)
	{
		return SanitizeNick(utf8);
	}

	void CoopNet::SetPeerNick(const std::string& utf8)
	{
		const std::string s = SanitizeNick(utf8);
		if (s.empty() || s == peerNick)
			return;
		peerNick = s;
		Coop::Log("net: the other player's nickname: %s", s.c_str());
	}

	std::string CoopNet::PeerNickUtf8()
	{
		return peerNick;
	}

	std::string CoopNet::Version()
	{
		// QA (a test run only): this copy's version by the dvar coop_qa_version, so that the two copies of one build can differ
		char qa[8];
		if (coop_qa_version && coop_qa_version->current.string && *coop_qa_version->current.string &&
			GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
		{
			const std::string word = VersionWord(coop_qa_version->current.string);
			if (!word.empty())
				return word;
		}
		static const std::string own = VersionWord(GIT_DESCRIBE).empty() ? std::string("dev") : VersionWord(GIT_DESCRIBE);
		return own;
	}

	bool CoopNet::VersionAllowed(const std::string& theirs)
	{
		return VersionWord(theirs) == Version() || (coop_version_check && !coop_version_check->current.enabled);
	}

	void CoopNet::SetSessionKey(const std::string& key)
	{
		// (a word of hex digits, as the lobby makes it: it goes into a packet's text)
		pendingKey = key.size() <= 32 && key.find_first_not_of("0123456789abcdef") == std::string::npos ? key : "";
		pendingKeyAt = GetTickCount64();
	}

	bool CoopNet::PeerAddress(std::uint32_t& ip, std::uint16_t& port)
	{
		if (!havePeer)
			return false;
		ip = peer.sin_addr.s_addr;
		port = peer.sin_port;
		return true;
	}

	void CoopNet::DrawViewOverlay(int player, Game::ScreenPlacement* placement, Game::ScreenPlacement* textPlacement)
	{
		DrawNameTags(player, placement);
		DrawDowned(player, textPlacement ? textPlacement : placement);
		DrawAmmoHint(player, textPlacement ? textPlacement : placement);
		CoopPing::DrawView(player, placement);
		CoopLooksRoom::Draw(player, textPlacement ? textPlacement : placement);
	}

	void CoopNet::RunClientCommand(int player, const std::string& text)
	{
		ClientCommandFor(player, text);
	}

	std::string CoopNet::NickForDraw(int player)
	{
		const int me = Active() ? LocalClient() : 0;
		std::string u8;
		if (CoopSplit::Active())
		{
			// the lobby's split screen: the console's call signs over the players (MW2 Enhanced: Alpha, Bravo; COOP_SPLIT_PLAYER1/2)
			const char* key = player == 0 ? "COOP_SPLIT_PLAYER1" : "COOP_SPLIT_PLAYER2";
			const char* t = CoopTexts::Utf8(key, GameIsRussian());
			u8 = t ? t : key;
		}
		else if (player == me)
			u8 = OwnNickUtf8();
		else
			u8 = Active() && !peerNick.empty() ? peerNick : DefaultNick(player);
		return Utf8ToGame(u8);
	}

	// QA (coop_qa_viewlog 1): this PC's view while its player is down, for the shaking downed view (owner,
	// 13 December: "the screen shakes up and down very fast"): the first 90 frames one line each, then a line a second with
	// how often the eye over the feet (refdef vieworg z - origin z) and the pitch turned between rising and falling
	Game::dvar_s* coop_qa_viewlog = nullptr;

	void QaViewLog()
	{
		if (!coop_qa_viewlog || !coop_qa_viewlog->current.enabled || !Game::cgs)
			return;
		const auto* ps = reinterpret_cast<const Game::playerState_s*>(0x714BA8); // cg.predictedPlayerState
		static bool wasDown = false;
		static int frame = 0, turns = 0, pitchTurns = 0, viewFrames = 0;
		static float lastEye = 0, lastStep = 0, lastPitch = 0, lastPitchStep = 0, eyeMin = 0, eyeMax = 0, pitchMin = 0, pitchMax = 0;
		static ULONGLONG periodAt = 0;
		static int upFrame = 0, upDownSteps = 0; // getting up: frames since, and how many of them took the eye down
		static float upFrom = 0, upLowest = 0;
		static ULONGLONG upAt = 0;
		const bool down = Coop::Downed(CoopNet::Active() ? CoopNet::LocalClient() : 0); // (the server's mark: the client's copy of pm_flags lacks bit 27)
		const float eye = Game::cgs->refdef.vieworg[2] - ps->origin[2];
		const float pitch = Game::cgs->refdefViewAngles[0];
		const ULONGLONG now = GetTickCount64();
		static ULONGLONG beatAt = 0;
		if (now - beatAt >= 2000)
		{
			beatAt = now;
			Coop::LogQuiet("viewlog: on, this PC's player: pm_flags 0x%x eye target %d current %.2f", ps->pm_flags, ps->viewHeightTarget,
				ps->viewHeightCurrent);
		}
		if (down != wasDown)
		{
			Coop::Log("viewlog: player %s (eye %.2f target %d current %.2f pm_flags 0x%x)", down ? "down" : "up", eye, ps->viewHeightTarget,
				ps->viewHeightCurrent, ps->pm_flags);
			wasDown = down;
			upFrame = down ? 0 : 1;
			upDownSteps = 0;
			upFrom = upLowest = eye;
			upAt = now;
			frame = turns = pitchTurns = viewFrames = 0;
			lastStep = lastPitchStep = 0;
			eyeMin = eyeMax = eye;
			pitchMin = pitchMax = pitch;
			periodAt = now;
		}
		else if (down)
		{
			const float step = eye - lastEye, pitchStep = pitch - lastPitch;
			if (std::fabs(step) > 0.01f)
			{
				if (lastStep != 0 && (step > 0) != (lastStep > 0))
					turns++;
				lastStep = step;
			}
			if (std::fabs(pitchStep) > 0.01f)
			{
				if (lastPitchStep != 0 && (pitchStep > 0) != (lastPitchStep > 0))
					pitchTurns++;
				lastPitchStep = pitchStep;
			}
			viewFrames++;
			eyeMin = (std::min)(eyeMin, eye);
			eyeMax = (std::max)(eyeMax, eye);
			pitchMin = (std::min)(pitchMin, pitch);
			pitchMax = (std::max)(pitchMax, pitch);
			if (++frame <= 90)
				Coop::LogQuiet("viewlog: frame %d cg time %d eye %.2f (target %d current %.2f lerp %d) pitch %.2f (player %.2f, prone torso"
					" %.2f, damage %.2f, kick %.2f) pm_flags 0x%x eFlags 0x%x bob %d", frame, ps->commandTime, eye, ps->viewHeightTarget,
					ps->viewHeightCurrent, ps->viewHeightLerpTime, pitch, ps->viewangles[0], ps->proneTorsoPitch, Game::cgs->v_dmg_pitch,
					Game::cgs->kickAngles[0], ps->pm_flags, ps->eFlags, ps->bobCycle);
			if (now - periodAt >= 1000)
			{
				Coop::Log("viewlog: %d frames, eye %.2f..%.2f turned %d times, pitch %.2f..%.2f turned %d times (target %d current %.2f)",
					viewFrames, eyeMin, eyeMax, turns, pitchMin, pitchMax, pitchTurns, ps->viewHeightTarget, ps->viewHeightCurrent);
				periodAt = now;
				turns = pitchTurns = viewFrames = 0;
				eyeMin = eyeMax = eye;
				pitchMin = pitchMax = pitch;
			}
		}
		else if (upFrame > 0)
		{
			// getting up: the eye from the downed 22 to the new stance's height; where it went down on the way (13 December: 22, ~12, 60)
			if (eye < lastEye - 0.01f)
				upDownSteps++;
			upLowest = (std::min)(upLowest, eye);
			if (upFrame <= 60)
			{
				const auto* sn = Game::cgs->snap; // the snapshot this prediction starts from
				Coop::LogQuiet("viewlog: up frame %d eye %.2f (target %d current %.2f lerp %d) pm_flags 0x%x cmd %d | snapshot %d: target %d"
					" current %.2f pm_flags 0x%x cmd %d", upFrame, eye, ps->viewHeightTarget, ps->viewHeightCurrent, ps->viewHeightLerpTime,
					ps->pm_flags, ps->commandTime, sn ? sn->serverTime : 0, sn ? sn->ps.viewHeightTarget : 0, sn ? sn->ps.viewHeightCurrent : 0.0f,
					sn ? sn->ps.pm_flags : 0, sn ? sn->ps.commandTime : 0);
			}
			upFrame++;
			if (now - upAt >= 1500)
			{
				Coop::Log("viewlog: getting up: eye %.2f, lowest %.2f, %.2f after 1.5 s; %d of %d frames took it down (target %d)", upFrom,
					upLowest, eye, upDownSteps, upFrame - 1, ps->viewHeightTarget);
				upFrame = 0;
			}
		}
		lastEye = eye;
		lastPitch = pitch;
	}

	// QA (coop_qa_ridelog 1): how smoothly this PC's view moves while its player rides (pm_type 1, linked to a vehicle), for the
	// partner "thrown back" in rides (12 December: his prediction misses came in runs during the helicopter rides). A line a
	// second: the view's mean speed, the frames whose step was under a third of the mean one (stalls), over twice it (jumps) or
	// against the travel (back), the snapshots that came and the spread of their spacing in cg time, and how often the client
	// drew past the newest snapshot (frameInterpolation 1: it waits for the next one, the view stands).
	Game::dvar_s* coop_qa_ridelog = nullptr;

	void QaRideLog()
	{
		if (!coop_qa_ridelog || !coop_qa_ridelog->current.enabled || !Game::cgs || !Game::cgs->nextSnap)
			return;
		const auto* ps = reinterpret_cast<const Game::playerState_s*>(0x714BA8); // cg.predictedPlayerState
		static bool riding = false;
		static LARGE_INTEGER last{}, periodStart{}, freq{};
		static float lastOrg[3]{}, vel[3]{};
		static std::vector<std::pair<float, float>> steps; // (step along the travel, frame seconds)
		static int snaps = 0, lastSnapTime = 0, gapMin = 0, gapMax = 0, atEnd = 0;
		if (!freq.QuadPart)
			QueryPerformanceFrequency(&freq);
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		const float* org = Game::cgs->refdef.vieworg;
		const bool ride = ps->pm_type == 1;
		if (ride != riding)
		{
			riding = ride;
			Coop::Log("ridelog: %s at (%.0f %.0f %.0f)", ride ? "riding" : "not riding", org[0], org[1], org[2]);
			steps.clear();
			snaps = atEnd = 0;
			lastSnapTime = Game::cgs->nextSnap->serverTime;
			gapMin = gapMax = 0;
			periodStart = now;
			vel[0] = vel[1] = vel[2] = 0;
		}
		else if (ride)
		{
			const float dt = static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart);
			const float d[3] = { org[0] - lastOrg[0], org[1] - lastOrg[1], org[2] - lastOrg[2] };
			if (dt > 0.0f && dt < 0.2f)
			{
				const float speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
				const float along = speed > 1.0f ? (d[0] * vel[0] + d[1] * vel[1] + d[2] * vel[2]) / speed
					: std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
				steps.emplace_back(along, dt);
				const float k = (std::min)(1.0f, dt / 0.25f); // the travel: the view's velocity over about a quarter second
				for (int i = 0; i < 3; i++)
					vel[i] += (d[i] / dt - vel[i]) * k;
			}
			const int st = Game::cgs->nextSnap->serverTime;
			if (st != lastSnapTime)
			{
				const int gap = st - lastSnapTime;
				gapMin = snaps ? (std::min)(gapMin, gap) : gap;
				gapMax = snaps ? (std::max)(gapMax, gap) : gap;
				snaps++;
				lastSnapTime = st;
			}
			if (Game::cgs->frameInterpolation >= 1.0f)
				atEnd++;
			const float period = static_cast<float>(now.QuadPart - periodStart.QuadPart) / static_cast<float>(freq.QuadPart);
			if (period >= 1.0f && !steps.empty())
			{
				float path = 0, time = 0;
				for (const auto& [a, t] : steps)
				{
					path += a;
					time += t;
				}
				const float mean = time > 0 ? path / time : 0;
				int stalls = 0, jumps = 0, back = 0;
				float worstBack = 0;
				for (const auto& [a, t] : steps)
				{
					const float expected = mean * t;
					if (a < 0)
					{
						back++;
						worstBack = (std::min)(worstBack, a);
					}
					if (expected > 0.5f)
					{
						if (a < expected / 3)
							stalls++;
						else if (a > expected * 2)
							jumps++;
					}
				}
				Coop::Log("ridelog: %zu frames, speed %.0f u/s, stalls %d, jumps %d, back %d (worst %.1f units), snapshots %d (gap %d..%d ms),"
					" past the newest %d", steps.size(), mean, stalls, jumps, back, worstBack, snaps, gapMin, gapMax, atEnd);
				steps.clear();
				snaps = atEnd = 0;
				periodStart = now;
			}
		}
		last = now;
		std::memcpy(lastOrg, org, sizeof(lastOrg));
	}

	void CoopNet::DrawOverlay()
	{
		QaViewLog();
		QaRideLog();
		if (!CoopSplit::TwoViews())
		{
			const int me = Active() ? LocalClient() : 0;
			DrawNameTags(me, nullptr);
			DrawDowned(me, nullptr);
			DrawAmmoHint(me, nullptr);
			CoopLooksRoom::Draw(me, nullptr);
		}
		CoopPing::Draw();
		CoopChat::Draw();
		const ULONGLONG now = GetTickCount64();
		// The wait is the time without a tick in which this PC drew its frames: from the last tick, or in a new level life from
		// the end of its briefing. A frame of this PC's own that took long (the level's first one, a checkpoint's save) counts
		// 100 ms at most: nobody was waited for. Before 0.1.5 the text stood at every start of a level until the first tick, and
		// flashed whenever either PC stood for half a second.
		const bool running = Active() && localBriefDone && LevelRunning();
		if (!running || lastTickTime != waitTick)
			waitReal = 0;
		else
			waitReal += (std::min)(now - waitDrawn, 100ULL);
		waitTick = lastTickTime;
		waitDrawn = now;
		if (!running || waitReal < WAIT_TEXT_AFTER)
		{
			if (waitTextSince)
				waitTextMs += now - waitTextSince;
			waitTextSince = 0;
			return;
		}
		if (!waitTextSince)
		{
			waitTextSince = now;
			waitTextTimes++;
		}
		const float color[4] = { 1.0f, 1.0f, 1.0f, 0.9f };
		DrawCentered(DownedText(4), 250.0f, 0.45f, color);
	}

	// G_InitGame in a session: a new level life (launch, death reload, loadgame, map_restart). Both PCs run it for the same reasons
	// (same simulation), so their epochs agree; the lockstep restarts with a new load barrier.
	void CoopNet::OnLevelStart()
	{
		CoopPing::OnLevelStart();
		if (!Active())
			return;
		// QA (a test run only; MW2 Enhanced's mw2coop_qa_loaddelay): a slow disk on this PC. The game's thread stands as in a real
		// load, so this PC sends nothing meanwhile; the other one must wait for it (90 s while loading) and both must then agree.
		char qaRun[8];
		if (coop_qa_loaddelay && coop_qa_loaddelay->current.integer > 0 && GetEnvironmentVariableA("COD4COOP_QA", qaRun, sizeof(qaRun)))
		{
			Coop::Log("net: QA: this PC's load takes %d ms longer", coop_qa_loaddelay->current.integer);
			Sleep(static_cast<DWORD>(coop_qa_loaddelay->current.integer));
		}
		levelEpoch++;
		Coop::ApplyHiddenStaticModels(); // (a checkpoint load: the map's world again)
		ApplySessionOptions();
		reloadTick = 0;
		reloadPending = false;
		failTick = 0;
		lifeFirstTick = -1;
		dvNow.clear();
		dvRun = 2166136261u;
		dvBad = dvSent = 0;
		dvLastSent = dvHandled = INT_MIN;
		heldAsked = heldKnown[0] = heldKnown[1] = false;
		ownReload = false;
		lifeRestarted = restartQueued;
		restartQueued = false;
		pendingCmd = "loadgame_continue\n";
		frames.clear();
		partnerQueue.clear();
		partnerQueuedTime = INT_MIN;
		partnerRelQueue.clear();
		partnerRelQueued = INT_MIN;
		// the client's reliable command numbers start again with each level (a load reconnects the client): with the old
		// newest-executed numbers kept, every client command of both PCs after a death reload, a resync or the next mission was
		// skipped until its number passed the old one (run cmds reload_cmds: none of 4 + 4 commands in 16 s after a death reload;
		// weapon switches, grenades, key notifications included)
		execRelSeq[0] = execRelSeq[1] = INT_MIN;
		partnerAck = 0;
		hostHolding = false;
		bufferMs = catchUpCarry = 0;
		lastWaitEnd = bufferAt = waitSince = 0;
		partnerLoaded = false;
		hostSawFrames = false;
		lastExecuted = 0;
		lastTickTime = 0;
		localBriefDone = peerBriefDone = false;
		lastBriefSend = 0;
		lastLocalCmd = *reinterpret_cast<int*>(CL_CMDNUMBER);
		lastRecv = GetTickCount64();
		firstBad = -1; // (each level life reports its own first desync: a resync, a reload; the counters stay for the session)
		recAnswered = false;
		recGot = RecGot{};
		lifeOk = 0;
		firstAgreed = -1;
		lastDesyncSend = 0;
		Coop::Log("net: level life %u starts (%s)", levelEpoch, role == ROLE_HOST ? "host" : "partner");
	}

	// Player 1 died and 0x4A6050 armed the SP death reload with a real-time timer (0xE19878, read by 0x4B9E40): in a session the timer
	// is cleared and the reload happens at the same simulation tick on both PCs (death + g_deathDelay).
	void CoopNet::OnDeathReloadArmed()
	{
		if (!Active())
		{
			// (SplitDoomed reads it when the game's own reload runs; a dead player 1 arms the reload in every frame: the first counts)
			if (!CoopSplit::Active())
				splitFailTick = 0;
			else if (!splitFailTick)
				splitFailTick = LevelTime();
			return;
		}
		*reinterpret_cast<int*>(0xE19878) = 0;
		if (reloadTick || reloadPending)
			return;
		const int delay = (*reinterpret_cast<Game::dvar_s**>(0xDCF7A0))->reset.integer; // (g_deathDelay is saved in each PC's own config)
		reloadTick = LevelTime() + delay;
		failTick = LevelTime();
		Coop::Log("net: death reload armed at tick %d (player 1 died or mission failed), reload at tick %d", LevelTime(), reloadTick);
		SayHeld();
	}

	int CoopNet::LevelLife()
	{
		return static_cast<int>(levelEpoch);
	}

	int CoopNet::Role()
	{
		return role;
	}

	void CoopNet::ShowOnlyTo(int ent, int player)
	{
		for (size_t i = 0; i < ownedEnts.size(); i++)
		{
			if (ownedEnts[i].first == ent)
			{
				ownedEnts.erase(ownedEnts.begin() + i);
				break;
			}
		}
		if (player >= 0 && ent >= 2 && ent < 0x880)
			ownedEnts.emplace_back(ent, player);
	}

	void CoopNet::ClearShowOnly()
	{
		ownedEnts.clear();
		spectating[0] = spectating[1] = -1;
		SpectateCgame(false);
	}

	void CoopNet::Spectate(int player, int target)
	{
		if (player < 0 || player > 1)
			return;
		spectating[player] = (target >= 0 && target < 2 && target != player) ? target : -1;
		if (spectating[player] < 0 && player == LocalClient())
			SpectateCgame(false);
	}

	bool CoopNet::Respawn()
	{
		if (Active())
			return sessionRespawn;
		const auto* back = Dvars::Functions::Dvar_FindVar("coop_respawn"); // the split screen, a test in one process
		return back && back->current.enabled;
	}

	bool CoopNet::Watching(int player)
	{
		return player >= 0 && player < 2 && spectating[player] >= 0;
	}

	int CoopNet::LocalClient()
	{
		return role == ROLE_PARTNER ? 1 : 0;
	}

	bool CoopNet::Active()
	{
		return role != ROLE_OFF && launched;
	}

	// CL_CreateNewCommands has put this frame's usercmd into the client's ring (CoopSplit's hook in CG_DrawActiveFrame).
	// The engine makes one for every picture drawn, and its ring holds 64. The client shows its own player ahead of the host by
	// running again every command the host's frames do not have yet (CG_PredictPlayerState): over a network that is the round
	// trip's worth. A friend at 790 fps over a 150-600 ms link had 64 commands in 80 ms: the rest were gone, the player was shown
	// elsewhere than the frames then put him (thrown back at each move), and a shot the ring had forgotten was shown again when
	// its frame came (11 December). So one command covers CMD_MSEC of game time or more: until then a newer one replaces the last
	// (its view and movement the newest, the buttons of both), the ring reaches back a second at any frame rate, and the host
	// gets no more of them than it runs. IW4's ring holds 128 and its partner sends 3 to 32 of them a packet.
	// One miss of this PC's prediction in the log: the error, the predicted player (type, flags, ground entity, speed), how many
	// ms of commands the client ran again past the snapshot's (the window: round trip, the host's queue, the playout cushion),
	// the newest command's moves and buttons, the other player's distance and the frames this PC holds.
	void LogMiss(const float* e, float length)
	{
		const auto* pps = reinterpret_cast<const std::uint8_t*>(0x714BA8); // cg.predictedPlayerState
		const auto* ps = reinterpret_cast<const Game::playerState_s*>(pps);
		const auto* snapP = *reinterpret_cast<std::uint8_t**>(0x6FA5B4);   // cg.snap: serverTime +8, its playerState +0xC
		const int snapTime = snapP ? *reinterpret_cast<const int*>(snapP + 4) : -1; // snapshot_s: snapFlags, serverTime, ps
		const int snapCmd = snapP ? *reinterpret_cast<const int*>(snapP + 8) : -1;  // ps.commandTime
		const int number = *reinterpret_cast<int*>(CL_CMDNUMBER);
		const std::uint8_t* cmd = RingCmd(number);
		const auto* uc = reinterpret_cast<const Game::usercmd_s*>(cmd);
		const float* me = reinterpret_cast<float*>(Coop::Entity(CoopNet::LocalClient()) + 0xE0);
		const float* other = reinterpret_cast<float*>(Coop::Entity(1 - CoopNet::LocalClient()) + 0xE0);
		const float dx = me[0] - other[0], dy = me[1] - other[1], dz = me[2] - other[2];
		const float speed = std::sqrt(ps->velocity[0] * ps->velocity[0] + ps->velocity[1] * ps->velocity[1]);
		Coop::LogQuiet("net: miss %.1f units (%.1f %.1f %.1f) at cmd %d | pm_type %d pm_flags 0x%x eFlags 0x%x ground %d speed %.0f"
			" vz %.0f stance %s | window %d ms (snapshot %d, its cmd %d) | move f %d r %d u %d buttons 0x%x | other player %.0f"
			" units | frames held %zu", length, e[0], e[1], e[2], ps->commandTime, ps->pm_type, ps->pm_flags, ps->eFlags,
			ps->groundEntityNum, speed, ps->velocity[2], (ps->pm_flags & 1) ? "prone" : (ps->pm_flags & 2) ? "crouch" : "stand",
			uc->serverTime - snapCmd, snapTime, snapCmd, uc->forwardmove, uc->rightmove, uc->upmove, uc->buttons,
			std::sqrt(dx * dx + dy * dy + dz * dz), frames.size());
	}

	void CoopNet::NewCommand()
	{
		if (Active())
		{
			if (role == ROLE_PARTNER)
			{
				const auto* pps = reinterpret_cast<const Game::playerState_s*>(0x714BA8); // cg.predictedPlayerState
				Predicted& pr = predicted[static_cast<unsigned>(pps->commandTime) % predicted.size()];
				pr.time = pps->commandTime;
				pr.ps = { { pps->origin[0], pps->origin[1], pps->origin[2] }, { pps->velocity[0], pps->velocity[1], pps->velocity[2] },
					pps->pm_flags, pps->pm_time, pps->groundEntityNum, pps->speed, pps->viewangles[1] };
			}
			std::memcpy(cgOtherPose, reinterpret_cast<const std::uint8_t*>(0x72B6E8) + (1 - LocalClient()) * 0x180 + 0x14, sizeof(cgOtherPose));
		}
		// A player linked to a vehicle (pm_type 1, dead 6) is not predicted: CG_PredictPlayerState interpolates his snapshots, so the
		// game's miss check finds the ride's own motion of each frame, and CG_CalcViewValues leaves the error out of his view. Those
		// are not counted (14 December: 224 of 226 "misses" in an Armada helicopter ride over a 150-200 ms link were pm_type 1, while
		// the view moved on evenly: coop_qa_ridelog, no step back, a snapshot every 50 ms).
		static int errorTime = 0;
		const int pmType = reinterpret_cast<const Game::playerState_s*>(0x714BA8)->pm_type; // cg.predictedPlayerState
		if (const int at = *reinterpret_cast<int*>(0x72005C); at != errorTime) // cg.predictedErrorTime; predictedError after it
		{
			errorTime = at;
			if (pmType != 1 && pmType != 6)
			{
				const float* e = reinterpret_cast<float*>(0x720060);
				const float length = std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
				predictionMisses++;
				predictionMissSum += length;
				predictionMissMax = std::max(predictionMissMax, length);
				if (Active() && length >= MISS_DETAIL_UNITS && missDetails < MISS_DETAIL_MAX)
				{
					missDetails++;
					LogMiss(e, length);
				}
			}
		}
		if (!Active() || (coop_net_merge && !coop_net_merge->current.enabled))
		{
			openCmd = 0;
			mergeStarted = false;
			return;
		}
		int& number = *reinterpret_cast<int*>(CL_CMDNUMBER);
		if (number < 2)
			return;
		std::uint8_t* cmd = RingCmd(number);
		const int time = *reinterpret_cast<int*>(cmd);
		const int buttons = *reinterpret_cast<int*>(cmd + 4);
		if (!mergeStarted)
		{
			mergeStarted = true;
			openCmd = 0;
			rawButtons = keptButtons = buttons;
			std::fill(std::begin(rawPresses), std::end(rawPresses), 0);
			std::fill(std::begin(keptPresses), std::end(keptPresses), 0);
			std::fill(std::begin(mergedPresses), std::end(mergedPresses), 0);
		}
		const int down = buttons & ~rawButtons;
		rawButtons = buttons;
		for (int bit = 0; bit < 32; bit++)
			rawPresses[bit] += down >> bit & 1;
		// A command that asks for another weapon (or offhand) than the open one starts a command of its own. Merged, the open one's
		// press went with the new weapon: the press of a one-shot weapon (the Stinger: his game drew the launch, ran out of it in
		// its prediction and chose the pistol a frame later) ran as "fire + pistol", and the game changes weapons before it fires:
		// no shot (12 December, two PCs: "the Stinger does not fire, only its effect"; QA hunted_sti2, at 300+ fps: the press's
		// command asked for weapon 15, the Colt, while the Stinger was in his hands, 1 run of 3).
		const std::uint8_t* open = openCmd ? RingCmd(openCmd) : nullptr;
		if (open && openCmd == number - 1 && time >= *reinterpret_cast<const int*>(open) && cmd[20] == open[20] && cmd[21] == open[21])
		{
			*reinterpret_cast<int*>(cmd + 4) |= *reinterpret_cast<int*>(RingCmd(openCmd) + 4);
			std::memcpy(RingCmd(openCmd), cmd, USERCMD);
			number = openCmd;
		}
		else if (openCmd) // the ring or the game time started again (a load), or another weapon
			CloseCmd();
		openCmd = number;
		const int since = time - *reinterpret_cast<int*>(RingCmd(number - 1));
		if (since < 0 || since >= CMD_MSEC)
			CloseCmd();
	}

	bool CoopNet::HoldPendingFrame()
	{
		if (!CoopNet::Active() || ownReload || reloadPending || !*reinterpret_cast<int*>(0x14C30AC) || *reinterpret_cast<int*>(0x14B110C))
			return false;
		return role == ROLE_HOST ? !partnerLoaded || hostHolding : !frames.count(LevelTime());
	}

	bool CoopNet::LinkCut()
	{
		return cutUntil && GetTickCount64() < cutUntil;
	}

	// (IW4 adds 1000 on every restart, on both PCs: a level played again after a reload does not draw the same numbers)
	int CoopNet::Seed()
	{
		return static_cast<int>(static_cast<unsigned>(seed) + 1000u * levelEpoch);
	}

	// A snapshot of svs.clients[local] (SV_BuildAndSendClientSnapshot 0x5C8A50) with that player's own body and owned
	// entities hidden, as Snapshot_Stub does for this PC's player (CoopSplit: player 2's on a split screen).
	void CoopNet::BuildSnapshotFor(int local)
	{
		snapshotLocal = local;
		BeforeSnapshot();
		std::uint8_t* client = Coop::ServerClient(local);
		__asm
		{
			mov ecx, client
			mov eax, 0x5C8A50
			call eax
		}
		AfterSnapshot();
		snapshotLocal = -1;
	}

	void CoopNet::Install()
	{
		// spectate (see SpectateCgame): the cgame code it relies on, byte for byte (mov ecx,[cg_nopredict]; cmp byte [ecx+0Ch],0;
		// jz; push 1; push 1; call CG_InterpolatePlayerState)
		{
			static const std::uint8_t expect[] = { 0x8B, 0x0D, 0x5C, 0x77, 0x7F, 0x00, 0x80, 0x79, 0x0C, 0x00, 0x74, 0x13, 0x6A, 0x01, 0x6A, 0x01, 0xE8 };
			spectateCodeOk = std::memcmp(reinterpret_cast<const void*>(0x426CD5), expect, sizeof(expect)) == 0;
			if (!spectateCodeOk)
				Coop::Log("spectate: cgame code at 0x426CD5 differs from the known exe: spectating off");
		}

		Events::OnDvarInit([]
		{
			coop_port = Dvars::Register::Dvar_RegisterInt("coop_port", "UDP port of the co-op session (host 28960; partner 0 = any)", 28960, 0, 65535, Game::none);
			coop_localbot = Dvars::Register::Dvar_RegisterString("coop_localbot", "Test: a bot drives this PC's player in a session (follow, front, walk, stand; empty = off)", "", Game::none);
			coop_localbotfire = Dvars::Register::Dvar_RegisterBool("coop_localbotfire", "Test: this PC's bot fires every 4 s", false, Game::none);
			coop_net_smooth = Dvars::Register::Dvar_RegisterBool("coop_net_smooth",
				"Co-op partner: catch up smoothly after a wait for the host, and keep a little behind it while the link is bad", true, Game::none);
			coop_net_rewind = Dvars::Register::Dvar_RegisterBool("coop_net_rewind", "Co-op, test (the same on both PCs, else the moves "
				"differ): each player's commands run against the other's body where that player's PC showed it", true, Game::none);
			coop_net_merge = Dvars::Register::Dvar_RegisterBool("coop_net_merge",
				"Co-op: one player command per 16 ms of game time at any frame rate, and every one of the partner's runs", true, Game::none);
			coop_qa_ridelog = Dvars::Register::Dvar_RegisterBool("coop_qa_ridelog", "Test: log how smoothly this PC's view moves in rides", false, Game::none);
			coop_qa_viewlog = Dvars::Register::Dvar_RegisterBool("coop_qa_viewlog", "Test: log this PC's view while its player is down", false, Game::none);
			coop_droptest = Dvars::Register::Dvar_RegisterInt("coop_droptest", "Test: percent of outgoing game packets to drop", 0, 0, 90, Game::none);
			coop_linktest = Dvars::Register::Dvar_RegisterBool("coop_linktest", "Host: a 0.5 s link speed test before a session's level, its counts in coop.log (0 = no test)", true, Game::none);
			coop_linklimits = Dvars::Register::Dvar_RegisterBool("coop_linklimits", "Host, test: send limits on a link the link test finds slow (frame resend budget, the partner's input pacing); off: no gain in QA", false, Game::none);
			Utils::Hook(0x4EA553, WorldspawnGravity_Hook, HOOK_CALL).install()->quick();
			coop_fall_damage = Dvars::Register::Dvar_RegisterBool("coop_fall_damage", "Co-op session option (the host's, for both PCs): "
				"players take damage from falls", true, Game::saved);
			coop_name_size = Dvars::Register::Dvar_RegisterFloat("coop_name_size", "The size of the partner's name over his head (1 = as it was; "
				"only on this PC)", 1.0f, 0.5f, 2.0f, Game::saved);
			coop_jump_height = Dvars::Register::Dvar_RegisterFloat("coop_jump_height", "Co-op session option (the host's, for both PCs): "
				"the jump's height (the game's: 39)", 39.0f, 0.0f, 1000.0f, Game::saved);
			coop_gravity = Dvars::Register::Dvar_RegisterFloat("coop_gravity", "Co-op session option (the host's, for both PCs): gravity "
				"(the game's: 800)", 800.0f, 1.0f, 10000.0f, Game::saved);
			coop_testgod = Dvars::Register::Dvar_RegisterBool("coop_testgod", "Test, set on both PCs: both players keep full health", false, Game::none);
			coop_name = Dvars::Register::Dvar_RegisterString("coop_name", "Your nickname in co-op (empty: your Steam name, else Player 1 / Player 2)", "", Game::saved);
			coop_version_check = Dvars::Register::Dvar_RegisterBool("coop_version_check", "Co-op host: only a player with the same version of the mod "
				"joins (0: any version with the same protocol and co-op files)", true, Game::saved);
			coop_qa_version = Dvars::Register::Dvar_RegisterString("coop_qa_version", "Test: this copy's version of the mod for the join check", "", Game::none);
			coop_qa_nofollow = Dvars::Register::Dvar_RegisterBool("coop_qa_nofollow", "Test: this PC does not follow the other PC's packets to another port", false, Game::none);
			coop_qa_faketag = Dvars::Register::Dvar_RegisterBool("coop_qa_faketag", "Test: this PC says it holds another checkpoint before a reload", false, Game::none);
			coop_qa_noguard = Dvars::Register::Dvar_RegisterBool("coop_qa_noguard", "Test: a reload does not compare the two PCs' checkpoints", false, Game::none);
			coop_qa_loaddelay = Dvars::Register::Dvar_RegisterInt("coop_qa_loaddelay", "Test: every level load of a session takes this many ms longer on this PC",
				0, 0, 80000, Game::none);
			coop_qa_loadwait = Dvars::Register::Dvar_RegisterInt("coop_qa_loadwait", "Test: this PC waits this many ms for the other one's load (0: the usual 90 s)",
				0, 0, 90000, Game::none);
		});

		Command::Add("coop_host", [](Command::Params* params)
		{
			if (params->size() < 2)
			{
				Coop::Log("usage: coop_host <map> [<checkpoint save>|- <tag>|- [<playthrough>]]");
				return;
			}
			const std::string key = TakeSessionKey();
			CoopLobby::OnSessionSetup(); // (a lobby left open would hold coop_port)
			if (!Open(coop_port ? coop_port->current.integer : 28960))
				return;
			sessionKey = key;
			refusedConnects = 0;
			portMoves = 0;
			role = ROLE_HOST;
			roleSince = GetTickCount64();
			lastRecv = 0;
			mapName = params->get(1);
			loadSave = params->size() > 3 && std::strcmp(params->get(2), "-") ? params->get(2) : "";
			loadTag = params->size() > 3 && !loadSave.empty() ? params->get(3) : "";
			// the playthrough the session saves into: the one named (the lobby's), else the checkpoint's, else save\coop itself
			Coop::SetPlaythrough(params->size() > 4 ? params->get(4) : Coop::PlaythroughOfPath(loadSave));
			peerNick.clear();
			seed = static_cast<int>(timeGetTime());
			serverId = static_cast<std::uint32_t>(seed) * 2654435761u | 1;
			launched = false;
			havePeer = false;
			ResetLinkTest();
			Coop::Log("net: hosting %s, waiting for %s (seed %d)", mapName.c_str(), sessionKey.empty() ? "a partner" : "the lobby's player", seed);
		});

		// QA (cheats only): coop_qa_desync <player> [always]: this PC alone takes 10 health off that player, outside the frames: a desync on
		// purpose (the resync test)
		Command::Add("coop_qa_desync", [](Command::Params* params)
		{
			const auto* cheats = Dvars::Functions::Dvar_FindVar("sv_cheats");
			if (!Active() || !cheats || !cheats->current.enabled || params->size() < 2)
				return;
			const int n = std::atoi(params->get(1)) & 1;
			if (params->size() >= 3 && std::string(params->get(2)) == "always")
			{
				// (MW2 Enhanced's QA DROPQUIET: games that differ from each level start and each load, whatever is loaded)
				qaHashSalt = 0x5A17C0DEu;
				Coop::Log("net: QA desync: this PC's state hash differs from now on, through every load");
				return;
			}
			*reinterpret_cast<int*>(Coop::Entity(n) + 0x144) -= 10;
			Coop::Log("net: QA desync: player %d's health changed on this PC only", n + 1);
		});

		// QA: coop_smodels <x> <y> <radius>: the map's static models (the BSP's misc_models, which no script or entity list shows)
		// within radius of (x, y), to coop.log: model, origin, yaw / pitch / roll from the placement axes, scale. The world is the
		// GfxWorld asset "maps/<mapname>.d3dbsp" (DB_FindXAssetHeader type 0x10); its dpvs (GfxWorldDpvsStatic) at 0x244:
		// smodelCount +0, smodelDrawInsts +0x58; a GfxStaticModelDrawInst is 0x4C bytes: placement (origin, axis[3][3], scale) at
		// +4, XModel* at +0x38, the XModel's name first (KisakCOD gfx_d3d/r_bsp.h, r_gfx.h). Read only.
		Command::Add("coop_smodels", [](Command::Params* params)
		{
			const auto* mapname = Dvars::Functions::Dvar_FindVar("mapname");
			if (!mapname || !mapname->current.string || params->size() < 4)
				return;
			const float cx = static_cast<float>(std::atof(params->get(1)));
			const float cy = static_cast<float>(std::atof(params->get(2)));
			const float r = static_cast<float>(std::atof(params->get(3)));
			const std::string name = std::string("maps/") + mapname->current.string + ".d3dbsp";
			auto* world = static_cast<std::uint8_t*>(Game::DB_FindXAssetHeader(static_cast<Game::XAssetType>(0x10), name.c_str()).data);
			if (!world)
				return;
			const std::uint32_t count = *reinterpret_cast<std::uint32_t*>(world + 0x244);
			const std::uint8_t* insts = *reinterpret_cast<std::uint8_t**>(world + 0x244 + 0x58);
			Coop::Log("smodels: %s: %u static models", name.c_str(), count);
			if (!insts || count > 100000)
				return;
			for (std::uint32_t i = 0; i < count; i++)
			{
				const std::uint8_t* inst = insts + i * 0x4C;
				const float* o = reinterpret_cast<const float*>(inst + 4);
				const float* ax = o + 3; // forward, left, up
				const float scale = o[12];
				const float dx = o[0] - cx, dy = o[1] - cy;
				if (dx * dx + dy * dy > r * r)
					continue;
				const auto* model = *reinterpret_cast<const char* const* const*>(inst + 0x38);
				const char* mname = model && *model ? *model : "?";
				const float yaw = std::atan2(ax[1], ax[0]) * 57.29578f;
				const float pitch = std::atan2(-ax[2], std::sqrt(ax[0] * ax[0] + ax[1] * ax[1])) * 57.29578f;
				const float roll = std::atan2(ax[5], ax[8]) * 57.29578f;
				Coop::Log("smodels: %u %s (%.1f %.1f %.1f) yaw %.1f pitch %.1f roll %.1f scale %.2f", i, mname, o[0], o[1], o[2], yaw,
					pitch, roll, scale);
			}
		});

		// coop_resume: host a session that continues this PC's newest playthrough from its last co-op checkpoint
		// (save\coop\<playthrough>\progress.txt)
		Command::Add("coop_resume", []
		{
			const std::vector<Coop::Progress> all = Coop::ListProgress(1);
			if (all.empty())
			{
				Coop::Log("net: coop_resume: no co-op checkpoint on this PC");
				return;
			}
			const Coop::Progress& p = all[0];
			const std::string key = p.key.empty() ? "-" : p.key;
			if (!p.current)
			{
				Coop::Log("net: coop_resume: the checkpoint %s is from other co-op script files (%s, here %s): %s from its start", p.tag.c_str(),
					p.scripts.empty() ? "unknown" : p.scripts.c_str(), CoopScripts::FilesHash().c_str(), p.map.c_str());
				Command::Execute(Utils::String::VA("coop_host %s - - %s", p.map.c_str(), key.c_str()), true);
				return;
			}
			Command::Execute(Utils::String::VA("coop_host %s %s %s %s", p.map.c_str(), p.LoadPath().c_str(), p.tag.c_str(), key.c_str()), true);
		});

		Command::Add("coop_connect", [](Command::Params* params)
		{
			const std::string key = TakeSessionKey();
			if (params->size() < 2 || !ParseAddr(params->get(1), peer))
			{
				Coop::Log("usage: coop_connect <ip>[:port]");
				return;
			}
			CoopLobby::OnSessionSetup();
			if (!Open(coop_port ? coop_port->current.integer : 0))
				return;
			if (CoopSteam::IsVirtual(peer) && !CoopSteam::Start())
				Coop::Log("net: the host's address is a Steam friend's and Steam is not there for this game");
			sessionKey = key;
			portMoves = 0;
			role = ROLE_PARTNER;
			roleSince = GetTickCount64();
			lastRecv = 0;
			havePeer = true;
			accepted = false;
			launched = false;
			lastConnectSend = 0;
			peerNick.clear();
			ResetLinkTest();
			Coop::Log("net: connecting to %s", Addr(peer));
		});

		// QA / menus: close this PC's briefing (as a click on it would)
		Command::Add("coop_skipbriefing", []
		{
			if (*reinterpret_cast<int*>(UI_MENU_TYPE) == 5)
				PlayerStart_Hook();
			else
				Coop::Log("net: coop_skipbriefing: no briefing open (menu type %d)", *reinterpret_cast<int*>(UI_MENU_TYPE));
		});

		Command::Add("coop_stop", []
		{
			EndSession("COOP_STOPPED", nullptr);
		});

		// QA (test runs only): coop_qa_nudge [units]: this PC alone moves one entity that never moves (the hash's next tick differs in
		// that one entity: the recorder must name it on both PCs)
		Command::Add("coop_qa_nudge", [](Command::Params* params)
		{
			char qa[8];
			if (!GetEnvironmentVariableA("COD4COOP_QA", qa, sizeof(qa)))
				return;
			qaNudge = params->size() > 1 ? std::atoi(params->get(1)) : 16;
		});

		// QA: this PC's session socket moves to another port, as when its router gives the connection a new one in mid-session
		// (the other PC follows it: FollowPort)
		Command::Add("coop_qa_rebind", []
		{
			if (role == ROLE_OFF || sock == INVALID_SOCKET)
				return;
			Close();
			Coop::Log("net: QA: this PC's session socket moves to another port");
			Open(0);
		});

		// QA: a pulled cable on this PC for <ms> (session and lobby packets lost both ways), e.g. for the drop back to the lobby
		Command::Add("coop_qa_cut", [](Command::Params* params)
		{
			const int ms = params->size() > 1 ? std::atoi(params->get(1)) : 15000;
			cutUntil = GetTickCount64() + static_cast<ULONGLONG>(ms > 0 ? ms : 0);
			Coop::Log("net: QA: co-op link cut for %d ms", ms);
		});

		Utils::Hook(0x4A3F6A, HandOver1, HOOK_CALL).install()->quick();     // G_RunFrame state 1 input hand-over
		Utils::Hook(0x4BB11D, HandOver7, HOOK_CALL).install()->quick();     // G_RunFrame state 7 input hand-over
		Utils::Hook(0x5C85BD, Stepper_Stub, HOOK_CALL).install()->quick();  // SV_Frame -> 50 ms stepper
		Utils::Hook(0x5305DC, ServerCommandWait_Stub, HOOK_JUMP).install()->quick(); // Cbuf_SV_Execute's SV_WaitServer
		Utils::Hook(0x5C74EA, Snapshot_Stub, HOOK_CALL).install()->quick(); // SV_SpawnServer
		Utils::Hook(0x5C82E7, Snapshot_Stub, HOOK_CALL).install()->quick(); // per server frame
		Utils::Hook(0x5C6773, Snapshot_Stub, HOOK_CALL).install()->quick(); // SV_CheckLoadLevel

		clientCommandSitesOk = true;
		for (const DWORD at : clientCommandEnt0)
		{
			const BYTE op = *reinterpret_cast<BYTE*>(at);
			if ((op != 0x68 && op != 0xB8 && op != 0xBF) || *reinterpret_cast<DWORD*>(at + 1) != 0xC81418)
				clientCommandSitesOk = false;
		}
		Coop::Log("net: ClientCommand entity sites %s", clientCommandSitesOk ? "OK" : "DO NOT MATCH (player 2 commands off)");

		// determinism guards: script function table entries {name, function, developer} and the FX visibility call
		Utils::Hook::Set<void*>(0x6DDE80, reinterpret_cast<void*>(GetDvarGuard<0x4C85C0>)); // getdvar
		Utils::Hook::Set<void*>(0x6DDE8C, reinterpret_cast<void*>(GetDvarGuard<0x4C8630>)); // getdvarint
		Utils::Hook::Set<void*>(0x6DDEB0, reinterpret_cast<void*>(GetDvarGuard<0x4C8630>)); // (developer alias)
		Utils::Hook::Set<void*>(0x6DDE98, reinterpret_cast<void*>(GetDvarGuard<0x4C86D0>)); // getdvarfloat
		Utils::Hook::Set<void*>(0x6DDEBC, reinterpret_cast<void*>(GetDvarGuard<0x4C86D0>)); // (developer alias)
		Utils::Hook::Set<void*>(0x6818F4, reinterpret_cast<void*>(ButtonPressedGuard));    // player method buttonpressed
		Utils::Hook(0x4FA092, FxVisibility_Stub, HOOK_CALL).install()->quick();
		Utils::Hook(0x5C8515, PausingMenuCheck, HOOK_CALL).install()->quick();  // menus do not pause a session
		Utils::Hook(0x531365, CommandNotify_Hook, HOOK_CALL).install()->quick(); // key command notifications through the frames
		// player-targeted server commands for player 2 too, each to the PC of its player
		{
			// all or nothing: guards opened without the routing would fill client 1's buffer until "Server command overflow"
			int matched = 0;
			for (const auto& t : TARGETED_SENDERS)
			{
				const auto* ja = reinterpret_cast<const std::uint8_t*>(t[0]);
				const auto* call = reinterpret_cast<const std::uint8_t*>(t[1]);
				if (ja[0] == 0x77 && call[0] == 0xE8 && t[1] + 5 + *reinterpret_cast<const std::int32_t*>(call + 1) == 0x5C7F00)
					matched++;
			}
			const auto* t = reinterpret_cast<const std::uint8_t*>(0x5C7F2F);
			if (matched == static_cast<int>(std::size(TARGETED_SENDERS)) && t[0] == 0x85 && t[1] == 0xFF && t[2] == 0x74)
			{
				Utils::Hook(0x5C7F2F, ServerCommandTarget_Stub, HOOK_JUMP).install()->quick();
				for (const auto& s : TARGETED_SENDERS)
				{
					Utils::Hook(s[1], TargetedSend_Stub, HOOK_CALL).install()->quick();
					Utils::Hook::Nop(s[0], 2);
				}
			}
			else
				Coop::Log("net: server command routing NOT installed (%d of %zu senders matched)", matched, std::size(TARGETED_SENDERS));
		}
		for (const DWORD at : { 0x4B9E9Du, 0x4B9EDBu }) // level exit Cbuf_AddText calls in 0x4B9E40
			Utils::Hook(at, LevelCommand_Stub, HOOK_CALL).install()->quick();
		for (const DWORD at : { 0x4B9DD0u, 0x4B9E1Au, 0x4B9E33u }) // tail JMPs to Cbuf_AddText in 0x4B9DC0 (a CALL there fell through: run p2q)
			Utils::Hook(at, LevelCommand_Stub, HOOK_JUMP).install()->quick();

		// every caller of UI_PlayerStart: Com_Error path, UI_Refresh (film over), uiScript playerstart (skip), SV_SpawnServer, UI_SetActiveMenu
		for (const DWORD at : { 0x533657u, 0x5653A0u, 0x5671DAu, 0x5C76C4u, 0x567F70u })
			Utils::Hook(at, PlayerStart_Hook, HOOK_CALL).install()->quick();

		Scheduler::Loop(Pump, Scheduler::Pipeline::MAIN);

		// the game quits: tell the other PC at once (else it notices after coop_hosttimeout)
		Scheduler::OnGameShutdown([]
		{
			if (role == CoopNet::ROLE_OFF) // (before the level too: the other PC stops waiting at once)
				return;
			if (CoopWatchdog::Fatal()) // (the game stops with an error: the record of the session stays, CoopRejoin)
				SendOOB("coopDis COOP_ERROR");
			else
				EndSession("COOP_QUIT", nullptr);
		});
	}
}
