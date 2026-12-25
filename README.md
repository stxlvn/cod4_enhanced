<p align="center"><b>English</b> · <a href="README.ru.md">Русский</a></p>

<p align="center">
  <img src="docs/banner.jpg" alt="Call of Duty 4: Modern Warfare Enhanced" width="100%">
</p>

<p align="center">
  <a href="https://github.com/stxlvn/cod4_enhanced/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/stxlvn/cod4_enhanced?label=release&color=78c020"></a>
  <img alt="Status: beta" src="https://img.shields.io/badge/status-beta-d98f40">
  <img alt="Players: 2" src="https://img.shields.io/badge/players-2-4a4a4a">
  <img alt="Windows" src="https://img.shields.io/badge/Windows-4a4a4a">
  <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-4a4a4a"></a>
</p>

<h3 align="center">Call of Duty 4: Modern Warfare (2007), made better. Play the whole campaign with a friend.</h3>

<p align="center">
  <b>Call of Duty 4: Modern Warfare Enhanced</b> is a mod for the original 2007 game on PC, built on <a href="https://gitea.com/JerryALT/iw3sp_mod">IW3SP-MOD</a>. It adds what the game lacks most: <b>two-player co-op for the whole campaign</b>, over the network or on one PC in <b>split screen</b>, and fixes and improves the game itself along the way. From the author of <a href="https://github.com/stxlvn/mw2_enhanced">Modern Warfare 2 Enhanced</a>.<br>
  <a href="https://github.com/stxlvn/cod4_enhanced/releases/latest"><b>⬇ Download the latest release</b></a> · <a href="#install">Install</a> · <a href="#known-issues">Known issues</a>
</p>

<p align="center">
  <a href="https://discord.gg/5cyCznrVw"><img alt="Join our Discord server" src="https://img.shields.io/badge/Join_our_Discord_server-5865F2?style=for-the-badge&logo=discord&logoColor=white" height="52"></a>
</p>

---

## ✨ Features

### 🤝 Co-op campaign

- 🤝 **The real campaign, for two.** Both PCs run the same level in lockstep, so the world, the enemies and every scripted scene are shared, not faked.
- 🎬 **Missions reworked for two players**: vehicles, turrets, ropes, stealth and scripted scenes. The [list](#missions) is below.
- 🎯 **Enemies fight both of you**, and the stealth missions watch each player's own stance, movement and distance.
- 🧍 **You see each other**: your partner's body with its stances, reloads, ladders, jumps and muzzle flash, and the nickname over it.
- 👤 **Choose your character**, as in Modern Warfare 2 Enhanced: heads, bodies, first-person hands and starting weapons from the game's own characters and missions. At a mission's start both players stand in a fitting room; the lobby's "Change of looks" row sets it to each mission, once a session or off. The models are made from your own copy of the game.
- 🩹 **Downs and revives** in the style of Modern Warfare 2's Spec Ops: a pistol on the ground, a bleed-out timer, and your partner holds Use next to you.
- 🔄 **If not revived**: a row of the lobby. The mission fails, as before, or the player comes back beside their partner after 45 seconds. With both down the mission fails either way.
- 🚩 **The game's own checkpoints**, taken on both PCs in the same frame and only when it is safe for both. A death or a failed mission takes both back to the last one.
- 💾 **A save for each playthrough**, kept apart from your single-player saves. It remembers who played it: "From the checkpoint" goes on with that partner, "Pick a save..." lists the rest.
- 📦 **Go on with a new partner**: when the one who joins does not have your checkpoint, the lobby offers to send it over. A save runs inside the game, so only take one from somebody you know.
- 🔁 **Back after a broken connection**: when the link breaks or a game error stops the mission, both land back in the lobby and go on from the last checkpoint after 5 seconds. A game that crashed asks at its next start, within 30 minutes, whether to go on.
- 🧭 **Hosting and joining in the game's menus**: a lobby with Ready and Start, every mission open from the start, an optional password, a list of games on the network, joining by address.
- 🎚 **Difficulty**: online, the host picks one for both; in split screen each player picks their own.
- 🔫 **Friendly fire switch** in the lobby (on by default).
- 📍 **Markers for your partner**: tap Z to mark what you look at: an enemy, a vehicle, a grenade, a weapon or a place. Twice quickly marks danger. Hold Z for a wheel of signals. Its "On me" also brings a partner who is far away or stuck to your side, and "Need ammo" asks for a magazine. On a gamepad it is Back, with the look stick in the wheel. In split screen each player has their own.
- 🧭 **Partner marker**: where your partner is and how far, whenever you do not see each other, and where they lie when they are down (Options → IW3SP-MOD → Partner marker).
- 💬 **Text chat**: T opens a line, Enter sends it.
- 🎙 **Push-to-talk voice**: hold CapsLock to talk. The microphone opens at the first press only.
- 🌐 **Made for real connections**: a Windows Firewall prompt and UPnP port forwarding for the host; on a bad link the picture catches up smoothly instead of freezing and jumping, and your shots still count.
- 🔗 **Through Steam without an open port** (first version): the lobby of a Steam friend shows up in "Join a game". [How](#internet).
- 🖥 **Split screen on one PC**: two players in one window, cut top and bottom or in opposite corners as on the consoles, as in Modern Warfare 2 Enhanced. Each has their own weapons, HUD and difficulty, and their own aim assist and vibration on a gamepad. Saves and the mission select work as online.
- 🐞 **Report a bug**: a row in the pause menu packs the logs of both PCs, a screenshot and the last crash dump into a zip in `cod4coop\reports`.

### 🛠 Fixes and improvements of the game

- 🎮 **Gamepads**: Xbox, and PlayStation, Switch or 8BitDo through SDL 3, with vibration, in single player and in co-op.
- 🖼 **Borderless full screen by default**: at your monitor's own resolution full screen is a borderless window, so Alt+Tab does not lose the graphics device. In windowed mode the window fits on the screen.
- 🔫 **cg_weaponFov**: the weapon keeps its normal size however wide you set the view.
- ☀️ **Picture options** (Options → IW3SP-MOD): brightness that works in a window, anisotropic filtering, a frame limit and a frame counter, through dxwrapper.
- ⬆️ **Updates from the game**: at its start the mod asks GitHub whether a newer release is out, and installs it only if you say yes. Options → IW3SP-MOD has the switch; the About page checks by hand.
- ⌨ **A new console** (`~`), the one of Modern Warfare 2 Enhanced: a window you move, resize and make see-through, with autocomplete, search, pinned variables and sliders for their values, in English or Russian. `sv_cheats 1` turns cheats on; in a network game the host does it for both.
- 🧾 **The HUD stays on the screen** while a subtitle shows.
- 🔤 **Fonts closer to the English original** in the Russian game.
- 🧯 **Fewer crashes, better reports**: Discord's overlay hook, which froze or crashed the game, is kept out; a freeze or a crash leaves its trace in `cod4coop\coop.log`.
- 🧩 **All of IW3SP-MOD inside**: achievements, gamepad support, higher asset limits, a mods menu. No file of the game itself is replaced, and without a co-op session the co-op scripts stay off.

<a id="missions"></a>
## 🎮 Missions

| Mission | Reworked for two |
|---|---|
| F.N.G. | a firing range for each player, with the same targets and plywood; a melon each; the obstacle course in turns |
| Crew Expendable | either player opens the container; the explosion knocks both down; both jump to the helicopter, in any order |
| The Coup | your partner is a captive too and sees the ride through the host's eyes |
| Blackout | a rope each; the helicopter at the end waits for both |
| Charlie Don't Surf | your partner flies in the same helicopter and ropes down after you |
| The Bog | a second Javelin, each player locks on with their own; the C4 does nothing while your partner is in the blast; the talk by the tank waits for both |
| Hunted | both fly in the Blackhawk and are pulled out of the grass after the crash; searchlights and guards notice either player; the cellar door waits for both |
| Death from Above | two gunners, each on their own gun with their own sight and thermal view |
| War Pig | both stay hidden at the start and in the dark building; the T-72 scene and the Sea Knight wait for both |
| Shock and Awe | the first at the Mark 19 is the gunner, the other rides in the cabin and can take over; whoever picks up the wounded pilot carries her; the last take-off waits for both |
| Aftermath | both wake up in the wreck; each crawls, limps and falls on their own, and you see each other |
| Safehouse | Al-Asad's scene starts once both look at Price; either player calls the air support |
| All Ghillied Up | MacMillan waits for both; patrols, the dog and the sniper react to either player |
| One Shot, One Kill | you choose who takes the shot, the other watches through their own scope; a rope each out of the hotel; either player carries MacMillan; both fly out |
| Heat | whoever takes the minigun runs it; each player has their own detonators; either player calls the air support |
| The Sins of the Father | both stand on the guard tower and fall with it; the chase on the roofs waits for both |
| Ultimatum | a leg of the power tower each, and no blast while your partner is close; the missile launch waits for both |
| All In | a rope each; the silo lids, helicopters and armour are dangerous to both |
| No Fighting in the War Room | either player types the abort codes while the other covers; whoever is late at the doors is brought in |
| Mile High Club | both start above the same hatch, both aim at the hostage taker, each jumps out on their own |
| Game Over | your partner rides in the back of the truck, with an RPG of their own for the Hind; the end on the bridge is for both |

A scripted scene that is not listed may still follow player 1 only. Tell us when you meet one.

## 🧭 Plans

The mod follows [Modern Warfare 2 Enhanced](https://github.com/stxlvn/mw2_enhanced): what works well there is carried over here. First come the bugs that people find in real games, and the scenes that still follow player 1. There are no dates. Ideas and bug reports go to [Issues](https://github.com/stxlvn/cod4_enhanced/issues) or [Discord](https://discord.gg/5cyCznrVw).

<a id="install"></a>
## 📦 Install

> You both need **Call of Duty 4: Modern Warfare 1.0 (Steam)** and **the same build of the mod**. Make a copy of the game folder first.

1. Download `cod4_enhanced-<version>-full.zip` from [Releases](https://github.com/stxlvn/cod4_enhanced/releases/latest). It already holds IW3SP-MOD 4.1.5; if you have that installed, the archive without `-full` is enough.
2. Steam → Library → Call of Duty 4 → ⚙ Manage → **Browse local files** (the folder with `iw3sp.exe`).
3. Copy everything from the archive there and start `iw3sp_mod.exe`.
4. **Host:** Two-player online, then a save, a new campaign or a mission. The lobby has the difficulty and the password.
5. **Partner:** Join a game. Pick the host's game from the list or type the host's address.
6. Both press **Ready**, the host presses **Start**.

**Split screen on one PC:** main menu → Split screen. The first device pressed plays the top half (a keyboard or a gamepad), the next one the bottom half: a gamepad, a second keyboard and mouse, or the keyboard and mouse when player 1 is on a gamepad. Player 2's gamepad options: Options → IW3SP-MOD.

<a id="nightly"></a>

> **Nightly builds:** every change of the code is published as the pre-release [nightly](https://github.com/stxlvn/cod4_enhanced/releases/tag/nightly). It is only compiled, not played: expect bugs. A checkpoint made with other co-op scripts starts its mission from the beginning.

<a id="verify"></a>

<details>
<summary>🔏 <b>Check that a download was built from this code</b></summary>

GitHub signs the archives of each release (from 0.1.6-beta on) and of each nightly, and the `game.dll` in them: which commit it was built from, and by which run. With [GitHub's command line tool](https://cli.github.com) (signed in):

```
gh attestation verify cod4_enhanced-<version>.zip --repo stxlvn/cod4_enhanced
```

An archive without a signature (every release up to 0.1.5-beta and the nightlies before this was added) gives an error there; its SHA-256 is in the `.sha256` file next to it.

</details>

**To uninstall:** delete `game.dll` and the `cod4coop` folder. To keep playing IW3SP-MOD, put its own `game.dll` back (the full archive keeps it as `game.dll.iw3sp_mod-4.1.5`). The plain game starts with `iw3sp.exe` as before.

<a id="linux"></a>
### 🐧 Linux and Steam Deck

The mod is the same one; the game runs in Steam's Proton. Start the game once without the mod, quit, then in a terminal (Steam Deck: Desktop Mode → Konsole):

```sh
curl -fsSLO https://raw.githubusercontent.com/stxlvn/cod4_enhanced/main/tools/release/cod4coop-linux.sh
sh cod4coop-linux.sh
```

The script finds the game (also with Steam from Flatpak or Snap, or on an SD card), downloads the newest release, checks its SHA-256 and copies the files. It needs no root. Run it again to update, or with `--uninstall` to take the mod out.

Steam has to start `iw3sp_mod.exe` in place of `iw3sp.exe`. Steam → the game's Properties → Launch Options, once:

```
bash -c 'exec "${@/iw3sp.exe/iw3sp_mod.exe}"' _ %command%
```

The mod does not look at a Linux firewall. If yours is on (ufw, firewalld), let UDP port 28960 in when you host.

**What was tested:** the script, and the game with the mod in GE-Proton 11 in a Linux virtual machine without a video card: it starts, plays the briefing and gets into The Bog, for two players on one PC. **Not tested yet:** Steam itself on Linux, a Steam Deck, a real video card, gamepads and a network game. [Tell us](docs/reporting-issues.md) how it goes for you.

<a id="internet"></a>
## 🌐 Playing over the internet

The host needs UDP port **28960** reachable from outside. While you host, the mod asks your router to open it (UPnP; `coop_upnp 0` in the console turns that off) and checks the Windows Firewall. If the router does not do UPnP, forward the port by hand.

No way to forward the port? Play **through Steam**: with the Steam client running on both PCs, the lobby of a Steam friend shows up in the partner's "Join a game" list with `[Steam]` after it, and joining it needs no port and no address. The two players must be Steam friends. For Steam the mod runs as Spacewar (Valve's free test app), so that is what your Steam status shows from the first co-op menu on. `coop_steam 0` in the console turns it off.

Or use a shared VPN such as Radmin VPN: the host's game shows up in the partner's list, or the partner types the host's VPN address.

Something wrong? Open the pause menu → **Report a Bug** (or type `coop_report` in the console) and attach the zip to an [issue](https://github.com/stxlvn/cod4_enhanced/issues) ([what a good report has](docs/reporting-issues.md)). User names and folders are taken out of it, but the logs hold the IP addresses you connected by: remove those before you post it in public.

<a id="known-issues"></a>
## ⚠️ Known issues

- **This is a beta.** Bots test it with two copies of the game on one PC. Between two real PCs only older builds and a few missions have been played, and nobody is known to have finished the campaign with it. Tell us how far you got.
- Not tried for real yet: a PlayStation pad, two keyboards and mice in split screen, voice, the Windows Firewall fix, UPnP port forwarding, an update from the game.
- Co-op through Steam has not been played by two players yet: it was checked with one Steam account and a stand-in for the other.
- Split screen: both players use the same key bindings.
- Arcade mode is off in co-op.
- Split screen: the ambient sounds (wind, distant fire, room echo) are player 1's.
- On a very bad connection your partner sees the world up to a third of a second late (`coop_net_smooth 0` brings the old, jumpy picture back).

## 🧪 How it's tested

Two copies of the game on one PC (host and partner), or one copy in split screen, driven by in-game bots from step files. A network test compares the state of both games on every tick, so it notices when the two drift apart by a single value. A relay between the copies plays a bad connection: delay, loss, thin bandwidth. On GitHub every push checks the script patches and builds the mod. The tests are in [qa/](qa/README.md).

---

<details>
<summary>🛠 <b>For developers: how it works</b></summary>

- The mod is a fork of [IW3SP-MOD](docs/IW3SP-MOD.md): `iw3sp_mod.exe` loads `game.dll`, which patches the running game in memory.
- **Lockstep**, the way Modern Warfare 2's Spec Ops does it: both PCs run the whole level from the same inputs and only the inputs cross the network. The host and the partner exchange a hash of the game's state; when the two differ, both load the last common checkpoint.
- **Split screen** runs two client contexts in one process and draws each player into their own half.
- `src/Components/Modules/Coop/`: the session and lockstep (`CoopNet`), the lobby (`CoopLobby`), the save sent to a partner (`CoopSaveShare`), updates (`CoopUpdate`), players, bodies and engine hooks (`Coop`), split screen (`CoopSplit`), the text patches of the game's scripts (`CoopScripts`), the link through Steam for two Steam friends (`CoopSteam`, through `cod4coop\steam_api.dll`), the test runner (`CoopQA`).
- `cod4coop/scripts/maps/_coop*.gsc`: the co-op scripts, one module per reworked mission or system.
- `cod4coop/patches/<script>.patch`: what a session changes in the game's own scripts: anchors with one-line hooks into the co-op scripts, and `@replace` lines for functions that run a co-op version ([format](cod4coop/patches/README.md)). They apply in memory as the scripts load, in a co-op session only. No script of the game is in this repository.
- `src/Components/Modules/Fonts.cpp`: the Russian fonts (`tools/fonts/make_objective.py` and `make_menu.py` make the files of `cod4coop/fonts`).
- `cod4coop/splash.bmp`: the picture in the window shown while the game starts, drawn by `tools/splash/make_splash.py` (no picture of the game is in it).
- `cod4coop/logo-enhanced.tga`: ENHANCED, the third line of the game's logo in the main menu and on the first screen, drawn by `tools/logo/make_logo_word.py` from measurements of the game's logo (nothing of the logo is in it); `CoopLogo` lays it under the game's logo.

</details>

<details>
<summary>⌨ <b>Hosting and joining by hand (console)</b></summary>

Open the console with `~`. A right click in it hides the mod's own messages, changes its size and how see-through it is; `help` lists the rest. Options → Enable console turns it off. Every setting of the mod with its default: [docs/settings-reference.md](docs/settings-reference.md).

| Command | What it does |
|---|---|
| `coop_host <map>` | host a mission, for example `coop_host killhouse` |
| `coop_connect <host IP>` | join it |
| `coop_resume` | host the newest playthrough from its last checkpoint |
| `coop_stop` | end the session |
| `coop_name <nickname>` | your nickname (empty: your Steam name) |
| `coop_port <port>` | the UDP port, 28960 by default |
| `coop_fall_damage`, `coop_jump_height`, `coop_gravity` | the host's session options, for both PCs |
| `coop_version_check 0` | the host lets in a player with another version of the mod, if the co-op files are the same |
| `coop_steam 0` | no Steam: co-op by address only |
| `coop_steam_status` | writes what the mod sees of Steam into `cod4coop\coop.log` (no names, no account numbers) |
| `coop_report` | make a bug report |
| `coop_fps` | measures the frame rate for 10 seconds (or `coop_fps <seconds>`): the average, the slowest 1 % and 0.1 % of the frames, the longest one |
| `coop_gpu_ask 1` | asks about the faster video card again |

</details>

<details>
<summary>🧯 <b>If the game freezes or crashes</b></summary>

- **At the start, before the main menu:** start the game again. It turns off the options that take effect at the start and can cause this, and names them in the main menu; after two failures in a row dxwrapper and SDL too. Turn them on again one at a time.
- **Freeze:** wait 30 seconds before you close the game. `cod4coop\coop.log` gets the threads' stacks ("hang:" lines), and a dump goes to `iw3sp_data\minidumps\hang-<time>.dmp`.
- **Crash:** the "crash:" lines in `coop.log` and the dump in `iw3sp_data\minidumps` are written before the message appears, so the game can be closed right away.
- **Error:** the game's own errors go to `coop.log` too ("error:" lines). A fatal one minimizes a full-screen game, so that you can read its message.
- **Discord's overlay** does not show in the game: its hook froze or crashed it with an NVIDIA card when the screen settings changed. `coop_discord_overlay 1` lets it in again, with that risk.

`coop.log` keeps the earlier starts too (each begins with a "==== <date>: the game starts ====" line); at a start past 8 MB it becomes `coop.log.old` and a new one begins, so the last session is in one of the two. Not in the `cod4coop` folder? Windows keeps the files of a game in a protected folder (Program Files, for one) elsewhere: type `coop_log` in the console (`~`), and Explorer opens on it.

</details>

<details>
<summary>🔧 <b>Build</b></summary>

Windows, Visual Studio 2022 Build Tools (C++ x86) and the Windows SDK. Clone with the submodules, then:

```
tools\premake5.exe vs2022
msbuild build\iw3sp_dev.sln -p:Configuration=Release -p:Platform=Win32
```

The result is `build\bin\Release\game.dll`; copy it over IW3SP-MOD's, with the `cod4coop` folder next to it. `tools/dxwrapper.sh` and `tools/sdl3.sh` fetch the two libraries of the release (pinned by SHA-256), and the archives come from `python -I tools/release/make_release.py <version> <commit> --iw3sp <iw3sp_mod_v4.1.5.zip>` into `dist/`. GitHub Actions compiles every push and publishes the nightly. Its workflow run by hand with a version builds the archives of that version's tag, signed and not published: a release takes those.

</details>

<details>
<summary>🧪 <b>Testing</b></summary>

The step files are in [qa/](qa/README.md); the tools that make the test copies, put the mod into them and run the tests are in `tools/qa/`. Use a **copy** of the game folder, never your own install: [qa/README.md](qa/README.md) explains how to set it up. `tools/qa/check_patches.py` checks the script patches without the game, and against the game's own scripts on a PC that has it.

</details>

## 🙏 Credits

Call of Duty 4: Modern Warfare Enhanced stands on other people's work:

- **[IW3SP-MOD](https://gitea.com/JerryALT/iw3sp_mod)** by JerryALT and contributors: the single-player client this mod is a fork of. Its own credits: [docs/IW3SP-MOD.md](docs/IW3SP-MOD.md).
- **[KisakC4](https://github.com/SwagSoftware/KisakC4)** (formerly KisakCOD), the decompilation of Call of Duty 4: read for how the engine works.
- **[IW4x](https://github.com/iw4x/iw4x-client)**: the base of IW3SP-MOD, and a reference for the engine.
- **[h1-mod](https://github.com/auroramod/h1-mod)**: the fonts of the Russian game's new look, SIL Open Font License ([details](cod4coop/fonts/FONTS.txt)).
- **[dxwrapper](https://github.com/elishacloud/dxwrapper)** by Elisha Riedlinger (zlib license for its own code): the picture options. Shipped unchanged (v1.9.8700.25), its `License.txt` next to it.
- **[SDL](https://libsdl.org)** 3 by Sam Lantinga and contributors (zlib license): the gamepads that are not Xbox pads. Shipped unchanged (3.4.20), its license next to it.
- **[Steamworks](https://partner.steamgames.com/doc/sdk)** by Valve: `steam_api.dll`, the way to a Steam friend's game without an open port. Shipped unchanged. Steam is a trademark of Valve Corporation.
- **Infinity Ward**: the Spec Ops co-op of Modern Warfare 2, the model for this one.
- **[Co-op Anything](https://github.com/cranebeaker/coop-anything)**: the playbook and test tools this mod was built with.
- Tools: [Ghidra](https://github.com/NationalSecurityAgency/ghidra) (NSA), [shields.io](https://shields.io) badges.

More by the same author: [Modern Warfare 2 Enhanced](https://github.com/stxlvn/mw2_enhanced), [Shrek 2 Enhanced](https://github.com/stxlvn/shrek2-enhanced).

## ⚖️ Legal

- **Single player only.** The mod works in the single-player game (`iw3sp_mod.exe`) and does not touch multiplayer.
- **Not a cheat.** The co-op is between two players who agree to play together; no anti-cheat is touched or bypassed.
- **No game files.** You need your own copy of the game.
- Not affiliated with or endorsed by Activision or Infinity Ward. Call of Duty and Modern Warfare are trademarks of Activision; the banner uses the game's Steam artwork and logo as a fan work. The mod is free software under the [GNU GPL, version 3](LICENSE), as IW3SP-MOD.
- If you hold rights to something here and want it changed or removed, open an issue: it will be dealt with promptly.
