# Automated co-op tests

Bot tests for the co-op module, run on two copies of the game on one PC. Each test is a step file per copy
(`<name>_host.txt` and `<name>_partner.txt`, or one `<name>.txt` for a single copy): the mod's QA runner
(`src/Components/Modules/Coop/CoopQA.cpp`) reads the file named by the environment variable `COD4COOP_QA` and runs one
step per line. Everything a test does and finds goes to `cod4coop\coop.log` of each copy.

Never point these tools at your own game folder: they run only copies under the test root, and every run checks that
nothing in your real install was written.

## Setup (once)

Windows, PowerShell 5.1, Git Bash for the `.sh` helpers.

1. Unpack IW3SP-MOD v4.1.5 (release zip from <https://gitea.com/JerryALT/iw3sp_mod/releases>, SHA-256
   `94f07553b3b2b037dc424aa6bd439ca098a4bce833111a29ce06d3ae02774ec7`) into an empty folder.
2. Make two test copies (about 6.6 GB each; your install is only read, its `players` folder with your saves is not copied):

   ```
   powershell -ExecutionPolicy Bypass -File tools\qa\make_copies.ps1 -IW3SPMod <unpacked IW3SP-MOD folder>
   ```

   Defaults: the install `D:\SteamLibrary\steamapps\common\Call of Duty 4` (env `COD4_INSTALL`), the copies in
   `D:\coop-test\cod4-a` and `cod4-b` (env `COD4COOP_TESTROOT`).
3. Build the mod (see the main README), then copy it into both copies:

   ```
   COD4COOP_DIRS="/d/coop-test/cod4-a /d/coop-test/cod4-b" sh tools/qa/deploy.sh
   ```

## Running

One pair test, or several one after the other (two windows side by side; a run ends when both games quit or at the
timeout):

```
powershell -ExecutionPolicy Bypass -File tools\qa\run_batch.ps1 -Pairs save_down,reload_cmds -Tag mytest
```

Other agents or tools running games on the same PC: `-PortBase 28980` moves both copies off the usual UDP 28960/28961,
and `COD4COOP_QA_LOCK=<a folder path>` makes every pair take that folder as a lock (the folder is created, someone else's is
waited for and taken over only when it is older than 3 hours and none of the games in `COD4COOP_QA_OTHER_GAMES`, default
`iw4x-sp,iw4sp`, ran for 2 minutes: another tool may hold it over a long queue). Use the same folder as the other tools' lock.

Evidence goes to `qa-out\logs\batch\<tag>\` (each copy's `coop.log` and `console.log`) and `qa-out\shots\batch\<tag>\`
(the frames the test took). `run_test.ps1` runs one copy or one pair directly (`-Dirs a,b -QA host.txt,partner.txt`).
After each run it prints:

- `real install untouched` (or the files that were written there),
- `SCRIPT ERROR in <copy>` for every script runtime or compile error (the tests run with `developer 1`, where the first one
  stops every script),
- `CRASH DUMP <file>` for a new minidump.

The partner's `coop.log` has hash lines, `hash ok <n> bad <m>`: in the last one `bad` must be 0, except in the resync tests,
which force their desyncs.

The mission survey runs every campaign mission from its start (21 pairs `survey_<map>`), takes frames and player positions
at 5, 20 and 45 s, then quits. The fitting room is off in them (`coop_looks_mode 0`, saved in the test copy's profile): it holds
the level, and nothing of the mission would run:

```
powershell -ExecutionPolicy Bypass -File tools\qa\run_batch.ps1 -Pairs (Get-ChildItem qa\survey_*_host.txt | ForEach-Object { $_.Name -replace '_host.txt$' }) -Tag survey
python -I tools\qa\survey_report.py qa-out\logs\batch\survey
```

`sh tools/qa/savestate.sh` lists the save files of the copies' profile; run it before and after a test: a co-op session
may change files under `save/coop` only.

## The script patches without the game

`python -I tools/qa/check_patches.py` checks `cod4coop/patches` in a second: the file format, every `maps\_coop*::function`
that a patch or a co-op script calls, and the co-op side of every `@replace`. With the game's scripts it checks every anchor
too: run any test with `COD4COOP_DUMP=1` set (the survey loads every level), then
`python -I tools/qa/check_patches.py --original D:\coop-test\cod4-a\cod4coop\original --compare D:\coop-test\cod4-a\cod4coop\patched`
(the second folder proves the checker patched exactly what the game did). Details: [cod4coop/patches/README.md](../cod4coop/patches/README.md).

## The menus without the game

`python -I tools/qa/check_menus.py` reads the mod's menu files (`cod4coop/ui_raw`, the ones `ui/coop_menus.txt` lists, with
their includes) and reports every name in capitals that no `#define` of the file gives: the game leaves such a name in a
script as an unknown command, which takes the next command with it (so the main menu once drew Resume over New game).
It also reports `!( a && b )` in an expression: the game negates only `a` there (write `a == 0 || b == 0`).
Run it after `tools/menus/gen_main_text.py` and after any change of a menu file.

## The hooks without the game

`python -I tools/qa/check_hooks.py D:\coop-test\cod4-a\iw3sp_mod.exe` reads every `Utils::Hook(` in `src` and reports a
`HOOK_CALL` over a function's tail jump: the stub would return into the bytes after the jump and run them on the caller's
frame (Aftermath crashed that way on 12 December). Run it after adding a call hook.

`python tools/qa/check_asm_calls.py build/bin/Release/game.dll` reads the built DLL's machine code (Visual Studio's dumpbin). The
game's functions that take their arguments in registers are called in `__asm` blocks, and the compiler does not know that such a
call destroys the SSE registers: a float or a copied structure it held there comes back as rubbish (24 December: no name tag and
no markers in the split screen's bottom half while an intro's titles were up; it came and went with unrelated changes of the
code). For each place it names, put `ASM_CALL_LOSES_SSE` (Utils/Hooking.hpp) after the call. GitHub runs it on every push.

## The scripts and the repository without the game

`python -I tools/qa/check_repo.py` reads the co-op scripts and the new text of the patches for what the game's script compiler
does not take (it does not say where, the level just does not load): a keyword used as a variable, `?`, `foreach`, `float(`,
brackets that do not balance, a function defined twice. It also looks for game files, files over 20 MB and private paths or
addresses in our files, those not committed yet too. All of these checks but the hooks' one also run on GitHub (`build.yml`).

## Co-op through Steam without Steam

A test run never loads `steam_api.dll` and never touches the Steam account of the PC. The Steam link
(`src/Components/Modules/Coop/CoopSteam.cpp`) has a stand-in for it, set by the environment of both test copies:

| Variable | What it does |
|---|---|
| `COD4COOP_FAKESTEAM=41970,41971` | the two copies swap their "Steam" packets over 127.0.0.1 on these ports; each has a made-up account and the other copy as its only Steam friend, who is "hosting" |
| `COD4COOP_QA_UNREACHABLE=1` | packets to and from real addresses are dropped, as with a router that lets nothing in: what works then works through the stand-in |
| `COD4COOP_QA_STEAMDELAY=4000` | a session takes this many ms from the first packet of the copy that writes first (what it sends until then is lost) |
| `COD4COOP_QA_STEAMSTRANGER=1` | the other copy is no Steam friend: its packets are left unanswered (the mutant of "friends only") |

Pairs: `steam` (the Join search finds the host through the stand-in, lobby, session) and `steamjoin` ("Join Game" in Steam's
friends list, by the QA command `coop_qa_steamjoin`). With `COD4COOP_FAKESTEAM` alone the host answers both ways and the
address must win. `COD4COOP_QA_UNREACHABLE=1` without the stand-in, and the stranger run, must find no game.

`python -I tools/qa/check_steam.py` checks the names the mod asks the real DLL for against its export table, without loading it
(`sh tools/steam_api.sh` fetches the pinned DLL into `build/`). The calls themselves need two PCs with two Steam accounts.

## Checkpoints, desyncs, the lobby password

Before a reload each PC names its checkpoint through the session's frames, and both decide at the reload's tick
(`CoopNet.cpp` `SayHeld`, `DecideReload`). The tests' switches work in a test run only:

| Pair or switch | What it checks |
|---|---|
| `ckptdiff` | the partner says another checkpoint (`coop_qa_faketag 1`): both logs have "the checkpoints differ (host ..., partner qa_fake): both PCs restart the level at its start point" and `fast_restart` at the same tick |
| `ckptnoguard` | the mutant of it (`coop_qa_noguard 1` on both): no "differ" line, both load |
| `ckptdoom` | a checkpoint that leads straight to the failure. The script command `savefail 0 800` (through `coop_qa_cmd`) takes a checkpoint and fails the mission 0.8 s after it; its thread is in the save, so every load fails again by itself. The second failure at the same level time within 2 s of the load must restart the level on both PCs |
| `ckptnodoom` | the same with `savefail 0 5000`: a level's timer that runs out (Mile High Club saves at the start of its 5 s hostage timer). Three failures, three loads, never a restart |
| `splitdoom_one` | `ckptdoom` in the split screen, one copy (the game's own death reload) |
| `logo_one` | ENHANCED as the third line of the game's logo (`cod4coop\logo-enhanced.tga`, `CoopLogo.cpp`), one copy: `coop.log` has "logo: the ENHANCED line is under the logo of 2 menu item(s)"; the frame of the "Press START" screen, the main menu's frame and the main menu's frame after `vid_restart` all show the word under MODERN WARFARE, on the logo's columns. Without the file the log has "logo: no cod4coop/logo-enhanced.tga" and the frames show the game's logo alone |
| `mainmenu_one` | the "Press START" screen and the main menu's first row, one copy: the first frame reads "Press ENTER" (no gamepad in use); after "qa: key enter pressed" `coop.log` has "items of main_text: ..., the menu's flags 0x6" (Enter passes the screen whatever has the focus); with the profile's last save it lists "newgame" hidden and "resume" shown, after "qa: lastsave clear" "newgame" shown and "resume" hidden (also after the profile screen was opened and closed); the frames show one text in that row, no "Check for updates" row, and Quit above the background's bright strip; `iw3sp_data\console.log` has no "unknown UI script" and no "setFocus:" line. Before the fixes: Enter did nothing (IW3SP-MOD's keys on the button, the focus gone), and without a last save both texts were shown, one over the other (the menu file without its `LOCAL_ARCADE_RESET` line) |
| `recdiff` | what differed at a desync: `coop_qa_nudge 16` on the partner moves one still entity by 16 units on that PC alone. The host's log must name that entity alone ("what differed: 1 entities ..."), both logs must have its values, and the checkpoint resync that follows must bring the games together |
| `pwguess` | six wrong lobby passwords from one address: the host's log has "6 wrong passwords in a minute ...: no answer to it for the rest of the minute" once, the right password right after it gets no answer, and a minute later it gets in |
| `dvdiff` | a script's dvar read that differs between the PCs: the partner alone sets `coop_qa_cmd` to a word no test command knows. Both logs must have "the scripts' dvar reads differ at tick N" once and "net: dv t N coop_qa_cmd: this PC read ..." with each PC's value; no "STATE HASH DIFFERS", no checkpoint load, and no "dvar reads differ" line before the step |
| `waittext` | "Waiting for the other player..." only after a second of real waiting: a level's start and restart and a cable out for 0.7 s must not show it, a cable out for 2.5 s shows it once on the partner's PC. The status lines' "waiting text N time(s) M ms" ("this PC") add up to 1 time(s) on the partner, hash bad 0 |
| `slowload` | one PC loads 20 s slower than the other (`coop_qa_loaddelay 20000` on the partner), at the level's start and at a death reload: no COOP_TIMEOUT, no "STATE HASH DIFFERS", "100 frames agreed in this level life" after each load |
| `slowload_mut` | the mutant of it: the host waits 8 s for a load instead of 90 (`coop_qa_loadwait 8000`), so its log must have "session over (COOP_TIMEOUT" while the partner loads |

## Hints: each player's own (maps\_coop_hints)

`coop_qa_hint0` / `coop_qa_hint1` hold what the player's last hint did: `on_<name>`, then `off_<name>`; `coop_qa_cmd hint 0 <name>` gives one of the level's hints (`add_hint_string`) as its script does, `lessons 0 <a> <b>` two one after the other, `armorhit <n>` a bullet of player n on a vehicle with the armour hint.

| Pair | What it checks |
|---|---|
| `hints_nvg` | Blackout: "put on your night vision" for both, player 2's goes with his own goggles, player 1's stays until his; "take them off" the other way round; a hint nobody needs comes up for nobody; the claymore lesson's two steps for each player by the claymore in his hands |
| `hints_cargo` | Crew Expendable's crouch, stand and grenade lessons: none to a player who has already done it, each gone by the player's own key or after 8 s |
| `hints_prone` | All Ghillied Up: "go prone" only to the player who has not lain down yet, gone when he lies |
| `hints_flash` | Charlie Don't Surf: the flashbang lesson, gone for the one who throws |
| `hints_armor` | All In: "small arms do nothing" only to the player who fired at the armour |
| `hints_split_one`, `hints_split2_one` | the same in split screen (one copy): player 2 answers with his pad, his half's hint goes, player 1's stays |
| `se_fair`, `airlift_pilot`, `bog_zpu`, `kh_range`, `kh_ship` | the hints of these scenes, with the rest of the scene |

## Script errors, stuck players, the options page

| Pair or step file | What it checks |
|---|---|
| `scrstack` | the log names a script error with its chain of functions (`CoopScriptStack.cpp`): `scripterror 25` through `coop_qa_cmd` gives lines for the times 1, 2, 3 and 10 at that place, on both PCs alike; `ffhit 1` fails the mission for friendly fire: "mission failed in maps/_utility::missionfailedwrapper ..., called from ..." and "mission failed after friendly fire: player 2 hurt ..."; the errors have names after the reload too. `developer 0`: with 1 the game stops at the first script error |
| `scrres` | after `resume1`: the same names in a game continued from the main menu ("script functions: ... looked for in a savegame") |
| `push` | a player held in a free place (`pushhold` through `coop_qa_cmd`, as a scene's solid part holds him) who pushes in all four directions is moved, on both PCs alike; the other one, held too, who pushes one way only is not. Frames 1 and 2: the partner's name at 100 % and 200 % |
| `stuck` | a player inside something solid is moved after 2 s |
| `options_one` | the options page scrolls (`coop_qa_page` logs the row at its top and the focused row, `coop_qa_page pgdn`, `wheeldown` ... are the keys), the question "Restart the game now?" comes once, only after a change |
| `cinema_one` | the "Cinematic look" (`coop_cinematic`): `coop_qa_cinema` logs how many views were drawn and how many graded; frames of the same view with the look off and at 100, also where the level has no film of its own |
| `sunshadow_one` | the "Sun shadow detail" (`coop_sunshadow`), run three times with `+set coop_sunshadow 0`, `1`, `2`: the same views in the sun, in a room lit by spot lights only, in split screen; the log's "the sun's shadow map is N x 2N" |
| `about_one` | the page "About the mod" with its GitHub and Discord buttons (a QA run opens no browser) |
| `errpopup_one` | that question waits while the game's error popup is open; then a single-player level: the log has its script functions and no error |
| `optrestart_one` | Yes in that question, with the environment variable `COD4COOP_QA_NEXT=<qa\optrestart_next.txt>`: the second game's log has "dxwrapper: loaded; ... frame counter 1" and "the sun's shadow map is 2048 x 4096" |

## Split screen: layouts, devices, boxes

| Step file | What it checks |
|---|---|
| `split_layout_one` | player 2's pad: the sticks swapped, the tactical layout, his view held while a script has frozen him ("QA p2look" lines), the turn limit of shell shock; one sound frame for both views ("looping sounds taken for ended" with `coop_split_soundonce` 0 and 1) |
| `split_ping_one` | the markers of both players on a split screen: player 2's taps and wheel by his pad's Back (`split: player 2's command: mr -1 coop_ping_...`), his view still while his wheel is open, `coop_ping_last`; frames: every marker in both halves, each wheel in its own |
| `leak_one` | memory over ten loads in the split screen; run `tools\qa\leak_watch.ps1 -Out leak.csv` beside it (one line of private bytes, handles, GDI objects every 5 s): after each load about the same height, no staircase |
| `split_devices_one` | frames: the pictures of each player's device in the split screen lobby, before and after a `vid_restart`, with the halves and with the boxes (`coop_split_boxes`: the cards name the corner); player 2's options page |
| `shapes_one` | frames, in a window of any shape (`r_customMode`): the main menu, films with black at the sides on a screen wider than 16:9, the gas mask over the whole picture, the Javelin's sight without the world beside it |
| `split_film_one` | frames: a whole film in each half and box, the gas mask, the Javelin's sight in a half with its lamps on their buttons |
| `split_javlock_one` | frames: the Javelin's sight in player 1's half while it locks on a target, its boxes inside the sight's window |
| `split_boxes_one` | frames: the console's two boxes (`coop_split_boxes`): the title, both views, shell shock of each player, the pause menu, the halves again, the failed mission's quote |
| `logo_back_one` | frames: the word under the menu's logo is still there after a level and after a `vid_restart` |
| `abs_mouse_one` | a mouse that gives places instead of movement (Remote Desktop, a virtual machine, a tablet), by made-up events (`coop_qa_raw mouse 1 abs <x> <y>`): small steps turn the view, a leap across the screen does not, nor what a mouse moved while the game did not read it (Alt+Tab); then `coop_fps 8` |
| `first_start_one` | the mod's first start on a game that is not in English: take `iw3sp_data\settings.json` out of the test copy before it. The game's own language from the start, and the first mission loads |
| `ride_probe_one` | the truck of "Game Over": where its loose things, its riders and both players are in the truck's own axes ("ride:" lines in coop.log), and frames of it from above, from behind and from both sides (`coop_qa_jeep where` / `cam`) |
| `ride_seat` (pair) | the ride of "Game Over" for two: each player's view of the other at 13 and 41 seconds and a camera behind the truck on each PC: both are inside it and stand still (`coop_pose0`, `coop_pose1` "stand") |
| `sh tools/qa/startguard.sh` | the guard of a failed start (`CoopStartGuard.cpp`), six starts of copy A, some of which die on purpose (`COD4COOP_QA_STARTFAIL=kill:<dvar>`): the options that go off after one failure and after two, the note in the main menu, no mark left after a good start. Puts the copy's config file back |
| `gpu_one`, `gpu_next` | the question about the faster video card, with `COD4COOP_QA_SLOWCARD=1` (the game takes its card for another one) and `COD4COOP_QA_NEXT=<qa\gpu_next.txt>`; Yes writes the exe's line into `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`: take it out after the run |

## Without the game

| Test | What it checks |
|---|---|
| `python -I tools/qa/updcore_test.py` | the updater's core (`CoopUpdateCore.hpp`) compiled on its own: zip reading against Python's on made-up archives and on release archives given as arguments, a fuzz of damaged ones |
| `sh tools/qa/test_linux_install.sh` | the Linux install script on made-up Steam libraries: install, update, uninstall, a damaged archive, a manifest that points outside the game, Flatpak; with `COD4COOP_TEST_NET=1` also the newest release from GitHub |

The last line of `coop.log` says how the process ended: "process: the game has ended (quit)", or "ends without a quit" with
the addresses that asked for it. No such line: the game was killed.

`python -I tools/qa/desync_compare.py <host coop.log> <partner coop.log>` prints each entity a desync named with both PCs'
values and what differs (exit code 0 when both logs hold a desync with entity lines).

A failed mission logs one line a level life: `mission failed (player 1 died | a level script's missionfailed) at level time
N: quote "...", player 1's health N, player 2's health N`.

## Step files

| Step | Meaning |
|---|---|
| `wait <ms>` | real time |
| `waitlevel <ms>` | until a level runs and its time is at least `ms` |
| `waitreload [timeout ms]` | until the level's time is lower than it was: a checkpoint was loaded or the level started again (default timeout 60 s, the log says if it timed out) |
| `waitdvar <name> <value> [timeout ms]` | until the dvar has that value (one word; default timeout 120 s, the log says if it timed out) |
| `waitmenu <type>` | until the game's current menu type is `type`, at most 120 s (5 = the briefing or "press to continue" screen) |
| `logdvar <name>` | the dvar's value into `coop.log` |
| `# ...` | a comment |
| anything else | a console command |

Console commands the tests use (the QA ones need `sv_allowCheats 1`, which the step files set first):

- `coop_host <map> [save tag]`, `coop_connect <address>`, `coop_resume`, `coop_stop`: the session.
- `coop_lobby <action> [arg]`: the actions of the co-op menus and the lobby (`hostmenu`, `pick`, `resume`, `join`, ...), for the
  menu tests.
- `coop_skipbriefing`: closes the briefing or "press to continue" screen (the pair tests send it on both PCs).
- `coop_status`: both players' state (origin, health, down) into `coop.log`.
- `coopqaset coop_qa_<name> <value>`: sets a QA dvar on both PCs at the same tick, through the session's frames. The mission
  modules (`cod4coop/scripts/maps/_coop_*.gsc`) read `coop_qa_cmd` for test commands (teleports, bot modes, probes) and set
  `coop_qa_*` dvars with what they found, which `waitdvar` and `logdvar` then check.
- `coopexit <map>` (the level's own exit to the next map), `coophurt <damage>`, `coop_qa_desync <n>` (this PC alone takes
  10 health off player n: a forced desync), `coop_scrvars` (free script variables).

The comment at the top of each step file says what the test checks and what counts as a pass.
