# Call of Duty 4: Modern Warfare Enhanced

Campaign co-op for two players in Call of Duty 4: Modern Warfare (2007, PC). Both PCs run the whole level in lockstep (the way the
Modern Warfare 2 Spec Ops co-op works): only the players' input crosses the network, so the world, the AI and the scripted scenes
are the same on both screens.

Built on [IW3SP-MOD](https://gitea.com/JerryALT/iw3sp_mod), the single-player client modification for CoD4 (its own README:
[docs/IW3SP-MOD.md](docs/IW3SP-MOD.md)). Sister projects by the same author:
[Modern Warfare 2 Enhanced](https://github.com/stxlvn/mw2_enhanced), [Shrek 2 Enhanced](https://github.com/stxlvn/shrek2-enhanced).

Русская версия: [README.ru.md](README.ru.md).

> **Status: beta.** The first release: [0.1.0-beta](https://github.com/stxlvn/cod4_enhanced/releases/tag/v0.1.0-beta). The
> newest code: the rolling [nightly](https://github.com/stxlvn/cod4_enhanced/releases/tag/nightly) pre-release (tested only by
> compiling it), or build it from source (below). The mod is tested by bots with two game copies on one PC
> ([qa/](qa/README.md)). On two real PCs only older builds and a few missions have been played so far; nobody is known to have
> played the whole campaign through.

## What works

- **Two players in one campaign**: host and partner, lockstep with a state hash check every tick, a load barrier per level,
  "waiting for the other player" when one PC stalls, the next level for both. On a bad connection (jitter, bursts of loss) the
  partner's picture catches up smoothly instead of standing and jumping; it keeps up to 0.35 s behind the host while the waits
  go on, so his own moves show that much later (`coop_net_smooth 0` turns it off).
- **Co-op menus** in MW2 Enhanced's layout: "Two-player online" (host: pick the act and mission, every mission open whatever the
  campaign progress, optional password) and "Join a game" (games found on the network, or an address) on the main menu; a lobby
  with both players, Ready and Start. When a session ends (a player left the mission or closed the game, the connection was lost) both land back in the lobby with a note
  saying why, and the partner rejoins the host's lobby automatically.
- **Back in the game after a break**: when the connection was lost or a game error stopped the mission, both are ready by
  themselves and the host's lobby goes on from the last checkpoint after 5 seconds (Not ready stops the count). When a game
  crashed, the next start asks on the main menu whether to go on (up to 30 minutes after it); meanwhile the other player's game
  waits in the lobby (host) or tries to join again for 10 minutes (partner).
- **Bodies**: each player sees the other as a soldier with stances, movement, firing, reloads, throws, ladders, mantling, jumps
  and deaths (CoD4's AI animations).
- **Last stand and revive** in the IW4 Spec Ops style (pistol on the ground, bleed-out timer, hold Use next to the partner).
  The red low-health overlay is on the hurt player's own screen only.
- **Checkpoints and saves for two** (the MW2 Enhanced way): the game's own checkpoints, taken on both PCs in the same frame, only
  when it is safe for both players (health, ammo, nobody under fire, nobody down). Co-op saves live apart from your own
  (`players/profiles/<you>/save/coop`): a session never overwrites a single-player save, and the main menu's Resume keeps
  loading your own game. A death or mission failure reloads the checkpoint on both PCs; a desync makes both load the last
  common checkpoint by themselves. The game loads a save only with the scripts it was taken with: after an update that changes
  the co-op scripts, a checkpoint reads "Mission from the start: <mission>" and starts that mission again.
- **A save for each playthrough** (the MW2 Enhanced way): each playthrough keeps its own saves (`save/coop/<key>`) and the
  names of the partners who played it, so playing with someone else never overwrites it. "Two-player online" offers "From the
  checkpoint: <mission>" (the newest playthrough; when a partner who never played it joins, the lobby moves to the newest one
  you played together) and "Pick a save..." (the newest four, "<mission> - <partners>"). Both PCs load their own copy of the checkpoint,
  so a playthrough continues only with a partner who played it; anyone else gets "your partner did not play this save" and
  you start a new campaign or a mission. New campaign, Continue and Mission select start a new playthrough. After a session
  ends (a lost connection, a player who left), the host's lobby stays on its playthrough, from its last checkpoint.
- **Markers, chat and voice** (from MW2 Enhanced): tap Z to mark what the cross hair is on for your partner, hold it for a
  wheel of eight signals; T opens a chat line; CapsLock held talks (the microphone opens at the first press only).
- **For the host**: the Friendly fire row in the lobby; `coop_fall_damage`, `coop_jump_height`, `coop_gravity`; a Windows
  Firewall check that offers to let the game through; and, while you host, the router is asked over UPnP to forward the co-op
  port to your PC (`coop_upnp 0` turns it off).
- **Report a bug** (pause menu, or `coop_report` in the console): a zip in `cod4coop\reports` with the logs of both PCs, a
  screenshot and the newest crash dump. User names and folders are taken out of it; the logs still hold the IP addresses the
  two PCs connected by.
- **Nicknames** over the partner's head the way IW3 MP / IW4 draw overhead names (shown while the partner's head is in sight, faded,
  smaller with distance). `coop_name` sets yours; empty = your Steam name, else Player 1 / Player 2.
- **Missions reworked for two so far**:
  - F.N.G. (killhouse): Gaz's range for two stations (the second station is a copy of the first: the level's own targets, plywood
    sheet and concrete target bases), the knife on your own watermelon, the course by turns.
  - Crew Expendable (cargoship): either player opens the container, the explosion knocks both down, the slow run, the jump to
    the helicopter in either order, the fast-rope with both players.
  - The Coup: the partner is a captive too and watches the host's camera for the whole level (native spectate).
  - Death from Above (ac130): two gunners, each on their own gun (a gun the other player uses cannot be taken), own HUD, FOV,
    thermal and the 105 mm shell's dark flash; kills of either gunner count, and the radio's lines answer either gunner's view.
  - Stealth (Blackout, All Ghillied Up, Ultimatum): the enemies detect each player by that player's own stance, movement and distance.
  - The attack-dog takedown for both players (each with their own first-person scene and melee window).
  - Charlie Don't Surf: the partner rides player 1's Blackhawk in the intro and ropes down the same rope after player 1.
  - The Bog: a second Javelin, each player locks on with their own (Javelin and Stinger lock-on per player; tested in The Bog
    and Hunted); the rush punishment hits the player who ran ahead; the ZPU's C4 detonator belongs to the player who planted
    it and does nothing while the other player is in the blast; the final building's guns pick the nearer player; the tank
    briefing waits for both (30 s, then the late one is brought).
  - War Pig: both players are hidden from the enemies at the start and in the dark building; the tank's crush and the
    dumpster push start on either player's look, the tank never shells a building a player stands in, the T-72's machine
    gun hits whoever walks into its zone, enemies chase the nearer player; the T-72 scene waits for both (45 s); the Sea Knight waits for both (60 s, then the
    late one is put in the cabin).
  - Blackout and All In: each player ropes down on their own rope; both jump into Blackout's evac helicopter, which waits for both.
  - Hunted: the partner flies in the same Blackhawk on a seat beside player 1; after the crash both lie in the grass, Price
    pulls player 1 up and Gaz pulls player 2 up; a second G36C lies at the crash site; the quiet parts (the helicopters'
    spotlights, the road guards, a shot that gives you away) watch both players; the cellar door waits for both, the AC-130
    strike zones follow each player.
  - Shock and Awe: whoever uses the Mark 19 first is the gunner, the other player rides in the Sea Knight's cabin and takes
    the gun by holding Use for 1 s (they swap places); the helicopter waits for both.
    Whoever takes the wounded pilot carries her and puts her down (the other player keeps his weapons and speed); the last
    take-off waits for both and seats the other player on the bench across the cabin; the street's kill zones hit whoever
    walks in, enemies chase the nearer player.
  - Aftermath: both wake up in the crashed Sea Knight; each player crawls, limps, stumbles and falls on his own (his own
    tilt, blur, shell shock, heartbeat), both see each other, and the radiation kills both at the same moment; no last stand
    on this map.
  - Safehouse: the squad goes to Al-Asad's door while either player is in the area; Price starts once both look at him (or
    8 s later on either one's look); under the black screen both lose their weapons and are moved, the second one right
    behind the first, facing the chair; enemies chase the nearer player. Air support: either player calls it, one at a time
    (the other one is told his partner is calling), with the game's cooldown shared by both.
  - All Ghillied Up: MacMillan moves on only when both players have caught up and runs at the farther one's pace; his
    "stay right behind me" easy mode holds only while both are behind him; the church door and the hotel wait for both;
    the patrol bump, the guards, the sleeper, the dog and the dash sniper react to either player; the Hind hunts the player
    it spotted; the field's "left behind" fail only when both are left behind; the BMPs' and helicopters' turrets aim at
    either player; each player carries his own weapons on to One Shot, One Kill.
  - Game Over: the partner rides in the back of the truck and is carried onto the bridge beside player 1.
  - One Shot, One Kill: who takes the Barrett is chosen in a menu at the start of the level, on both screens (Use: me, Melee:
    my partner; the first answer wins, the host after 15 s); only the chosen player can get on the Barrett, the other
    crouches behind MacMillan and watches through his own scope, his hits do not count; both rappel out of the hotel on their own ropes and it
    blows after the second (a player still on the roof 10 s after the first goes down his rope); whoever uses MacMillan
    carries him, only the carrier can put him down, a carrier who goes down drops him where he lies, and the other player
    sees MacMillan leaning on the carrier (the level's unused carry walk: the game has no third-person carry over the
    shoulders); at the fairground each player gets the claymore or C4 hint for what he carries on his own screen, MacMillan
    waits for both to get ready, the enemies see each player by his own stance, and "you left your spotter" fails only when
    nobody is near MacMillan; at the Sea Knight the carrier puts MacMillan down and the other player sits on the bench
    across the cabin for the flight out; the 20-minute timer is on both screens. (The level loads in co-op: the arcade mode
    is off in co-op, and the co-op scripts no longer #include the game's utility scripts, about 520 variables each.)
- **Engine fixes for two players**: the other player's weapon events (an empty weapon) no longer switch this PC's weapon, player 2 fires triggers, the actor pool keeps room for the second player's sentient,
  per-player HUD elements, hints, vision sets and saved dvars, entities shown on one PC only, the enemies' threat bias groups
  for both players, player 2 never spawns inside player 1.
- **Split screen** (in development; main menu row "Split screen"): two players on one PC, the screen cut in a top and a bottom
  half as in MW2 Enhanced. Player 1 plays on keyboard and mouse or a pad; player 2 on a gamepad, on a second keyboard
  and mouse (raw input tells the devices apart: `CoopInput.cpp`; tested with simulated devices only), or on the keyboard
  and mouse while player 1 is on a pad. Both use the same key bindings.
  Each half has its own HUD at 1.5x, the subtitles and game messages are drawn once, the menus once over the whole screen;
  player 2's Start opens the pause menu and his pad works the menus; his buttons also answer the scripts' key prompts (the
  AC-130's gun and thermal switches). Full-screen overlays (the gas mask) cover each half. A half gets the console's split
  screen filter, no glow, depth of field or blur (as the Xbox 360's split screen). Bot test: all 21 missions load from the
  split lobby. Saves work as in the network game: the row opens the same popup ("From the checkpoint", "Pick a save...",
  "Continue", "New campaign", "Mission select"), each playthrough keeps its own checkpoints, and split screen and network saves
  are listed apart. As in MW2 Enhanced, player 2 has the game's aim assist (slowdown, lock-on, the snap when aiming down the
  sights) on what his own half shows, both pads vibrate (CoD4 PC's empty rumble script calls now play MW2 Enhanced's rumble
  profiles), the popup name of a friendly is each player's own, the split lobby has the Friendly fire row and a difficulty for
  each player (the enemies play the higher one; each player's health, protection and the enemies' aim at him are his own), and
  Options -> IW3SP-MOD -> Enhanced opens player 2's gamepad page (look sensitivity, invert, aim assist, vibration).
  Each player has their own weapons, ammunition, pickups, weapon animations, shell shock, sun flare and night vision goggles,
  and what the levels watch "the player" for (enemies, turrets, triggers, kills) counts both. Grass and trees no longer go
  missing when the two look different ways (the engine's room for lit models is doubled: `CoopModelLight.cpp`).
- **Gamepads other than Xbox pads** (PlayStation, Switch, 8BitDo in its own mode), through SDL 3 as in MW2 Enhanced, in single
  player, the network game and split screen. Checked with a simulated pad only, not yet with a real PlayStation pad. Without
  `cod4coop/SDL3.dll` only Xbox (XInput) pads work.
- **The partner's muzzle flash**: his shots show at his gun, on the other PC and in the other half of the split screen.
- **Enhanced options** (Options -> IW3SP-MOD, as MW2 Enhanced's Enhanced page): borderless full screen, the HUD kept during
  subtitles, the split screen HUD size, gamepad vibration and dxwrapper's rows (brightness in a window, anisotropic
  filtering, frame limit, frame counter, lower frame latency; these after a restart).
- **Russian game**: the text drawn with fonts closer to the English original (port of MW2 Enhanced's font module).
- Screenshots (`screenshotJPEG`) are taken from the game's own frame, not from the screen.

The other missions (Heat, The Sins of the Father, All In, No Fighting in the War Room, Mile High Club) have their co-op changes
too; a scripted scene that is not described here may still follow player 1 only.

## Playing

1. A copy of CoD4 1.0 (Steam).
2. Take `cod4_enhanced-0.1.0-beta-full.zip` from the [release](https://github.com/stxlvn/cod4_enhanced/releases/tag/v0.1.0-beta)
   (it holds IW3SP-MOD 4.1.5 too) and copy its contents into the game folder; or, with
   [IW3SP-MOD](https://gitea.com/JerryALT/iw3sp_mod/releases) 4.1.5 already there, the one without `-full`. Both players need
   the same build. The [nightly](https://github.com/stxlvn/cod4_enhanced/releases/tag/nightly) archives install the same way;
   or build this repository (below) and copy `build/bin/Release/game.dll` over IW3SP-MOD's `game.dll`, and the `cod4coop`
   folder next to it.
3. Start `iw3sp_mod.exe` on both PCs. Host: main menu, "Two-player online", pick the mission. Partner: "Join a game", pick
   the host's game or type the host's address (UDP port 28960). In the console the same is `coop_host killhouse` (or any campaign
   map) and `coop_connect <host IP>` (`coop_port` changes the port); `coop_stop` ends the session; `coop_resume` hosts the
  newest playthrough's last co-op checkpoint (console sessions without a playthrough save into `save/coop` itself).
4. If the game freezes, wait 30 seconds before you close it. `cod4coop\coop.log` gets the main thread's stack after 3 s
   without a frame and every thread's after 15 s ("hang:" lines). At 30 s a dump goes to
   `iw3sp_data\minidumps\hang-<time>.dmp`. Send both with the bug report. The game's errors go to coop.log too ("error:"
   lines). A fatal error minimizes a fullscreen game, so that its message shows instead of a frozen frame. A crash ("Fatal
   error (0xC0000005)...") writes its "crash:" lines and `iw3sp_data\minidumps\iw3sp_mod-<version>-<time>.dmp` before its
   message appears, so the game can be closed right away; send coop.log and that dump.
5. Discord puts its overlay hook into the games it knows, even with the overlay switched off, and with an NVIDIA card that
   hook froze or crashed the game when the screen settings changed. The mod keeps the hook out (coop.log: "discord: kept
   Discord's overlay hook ... out"), so Discord's overlay does not show in the game. `coop_discord_overlay 1` lets it in
   again, with that risk.

## Building

Windows, Visual Studio 2022 Build Tools (C++ x86) and the Windows SDK:

```
tools\premake5.exe vs2022
msbuild build\iw3sp_dev.sln -p:Configuration=Release -p:Platform=Win32
```

The result is `build\bin\Release\game.dll`. The archives (the mod, and the mod with IW3SP-MOD 4.1.5) come from
`python -I tools/release/make_release.py <version> <commit> --iw3sp <iw3sp_mod_v4.1.5.zip>` into `dist/`. GitHub Actions
compiles every push (`.github/workflows/build.yml`) and publishes every push to `main` that changes code as the rolling
`nightly` pre-release (`.github/workflows/nightly.yml`, also by hand: Actions, "Nightly build", Run workflow).

## Where the co-op code is

- `src/Components/Modules/Coop/`: the session and lockstep (`CoopNet`), players, bodies, last stand, engine hooks (`Coop`), the
  text patches of the game's scripts (`CoopScripts`), the QA runner (`CoopQA`).
- `cod4coop/scripts/maps/_coop*.gsc`: the co-op scripts (bodies, last stand, one module per reworked mission or system).
- `cod4coop/patches/<script>.patch`: what a session changes in the game's own scripts, one file per game script: anchors with
  one-line hooks into the co-op scripts, and `@replace` lines for game functions that run a co-op version (format and
  checking: [cod4coop/patches/README.md](cod4coop/patches/README.md)). `tools/qa/check_patches.py` checks them without the
  game (CI runs it on every push), and against the game's own scripts on a PC that has the game.
- `src/Components/Modules/Fonts.cpp`: the Russian fonts (`tools/fonts/subset_win1251.py` cuts a font for `cod4coop/fonts`).

No game files are in this repository: the mod patches the game's scripts in memory as they load, in a co-op session only.

## Tests

Bot tests on two copies of the game on one PC: the step files are in [qa/](qa/README.md), the tools that make the test copies,
deploy the mod into them and run the tests in `tools/qa/`. How to set them up and run them: [qa/README.md](qa/README.md).

## Licence and credits

GPL-3.0, as IW3SP-MOD ([LICENSE](LICENSE)). IW3SP-MOD and its credits: [docs/IW3SP-MOD.md](docs/IW3SP-MOD.md). The fonts in
`cod4coop/fonts` are h1-mod's, SIL Open Font License ([cod4coop/fonts/H1MOD-FONTS.txt](cod4coop/fonts/H1MOD-FONTS.txt)).
dxwrapper by Elisha Riedlinger ([elishacloud/dxwrapper](https://github.com/elishacloud/dxwrapper), zlib licence for its own code; its
`License.txt`, with the notices of the code it includes, ships next to it in `cod4coop/dxwrapper`) gives brightness in a window and in borderless full screen, the frame
limit, forced anisotropic filtering and the flip model; the release takes its pinned v1.9.8700.25 build (`tools/dxwrapper.sh`).
[SDL](https://libsdl.org) 3 (Sam Lantinga and contributors, zlib licence) reads the pads that are not Xbox pads: `cod4coop/SDL3.dll`
is its official 3.4.20 build, unchanged (`tools/sdl3.sh`), with its licence next to it.
References used while building it: KisakCOD (the CoD4 decompilation), IW4x, the IW4 Spec Ops design.

Call of Duty and Modern Warfare are trademarks of Activision. This is a fan project, not affiliated with Activision or Infinity
Ward; you need your own copy of the game.
