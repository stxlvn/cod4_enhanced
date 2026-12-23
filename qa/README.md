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
