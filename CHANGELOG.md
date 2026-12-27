# Changelog

Call of Duty 4: Modern Warfare Enhanced. The newest version first; each version's notes are also on its GitHub release page.

## v0.1.7-beta (2026-12-27)

Videos, the gas mask and the Javelin's sight on screens wider than 16:9 and in split screen, and a fix for character models without a left wrist.

**Both players need 0.1.7-beta:** it does not play with 0.1.6-beta. Co-op checkpoints made with 0.1.6-beta start their mission from the beginning.

### Fixed

- **Screens wider than 16:9** (21:9, 32:9): films keep their shape, with black at the sides; before, they were stretched over the whole width. The gas mask in Crew Expendable and Mile High Club covers the whole picture instead of ending at 16:9, and so does the Javelin's sight, which let the street show beside it.
- **Split screen:** each half shows the whole film at the start of a mission (as in Modern Warfare 2 Enhanced); before, both halves had its upper part only. The Javelin's sight fits in its half, with its lamps on their buttons.
- **Choose your character:** wearing a character without a left wrist (`Zakhaev (artificial arm)`) no longer raises a script error at a mission's start or after leaving the fitting room.

## v0.1.6-beta (2026-12-25)

Each player has their own hints, markers and gamepad options, the options marked with \* work, the first mission starts in a game that is not in English, and player 2 rides inside the truck in Game Over.

**Both players need 0.1.6-beta:** it does not play with 0.1.5-beta. Co-op checkpoints made with 0.1.5-beta start their mission from the beginning.

### New

- **Hints for each player** (as in Modern Warfare 2 Enhanced): "Press ... to ..." comes up on the screen of each player who has not done it yet, with their own keys, and goes away when they do it. Before, both players saw player 1's hint, and it went away when player 1 did it: night vision, claymores and the rifle in Blackout, the three lessons in Crew Expendable, going prone in All Ghillied Up, the flashbang in Charlie Don't Surf, the whole training mission. A hint about something one player does is shown to that player only: the detonator in The Bog, the wounded pilot in Shock and Awe, small arms on armour.
- **Cinematic look** on the Enhanced options page, off to 100 %: more contrast, cooler shadows, warmer light in the world's picture; the HUD and the menus stay as they are. Only on your PC (`coop_cinematic`).
- **Sun shadow detail** on the same page: the sun's shadow map with 2048 or 4096 texels a side in place of the game's 1024, so shadows in the sun have finer edges over the same distance. From the next start of the game, only on your PC (`coop_sunshadow`).
- **Our Discord server** has a button on the page "About the mod".
- **The Enhanced options page scrolls** (as in Modern Warfare 2 Enhanced): the mouse wheel, Page Up / Page Down, the arrow keys and a gamepad, with a bar at the right. The arrow keys work there with the mouse pointer over a row too.
- **The size of your partner's name** over the head: a row on that page, 75 % to 200 %, only on your PC (`coop_name_size`).
- **"Restart the game now?"** is asked when you leave the page after changing an option marked with \*. Yes starts the game again.
- **Better logs for bug reports:** `coop.log` names an error in the game's scripts with the functions that led to it, the script function that failed a mission and, for friendly fire, who hit whom with what. Its last line says how the game ended.
- **Split screen, players in opposite corners** (as on the consoles and in Modern Warfare 2 Enhanced): a row on the Enhanced options page puts the two views as boxes at the top left and the bottom right, black around them, in place of the top and the bottom half (`coop_split_boxes`).
- **Split screen, player 2's gamepad has two more options:** the sticks swapped (southpaw) and the tactical layout (crouch on the right stick's click, the knife on B).
- **Markers for your partner on a gamepad and for both players of the split screen** (as in Modern Warfare 2 Enhanced): Back marks what you look at, held it opens the wheel, and the look stick picks in it. In split screen player 2 can mark too, with their gamepad or their own keyboard; each half shows the markers, the wheel and the partner's marker for its own player. Before, only player 1 could mark, and the markers were drawn once over both halves. In co-op Back no longer opens the scoreboard; if you bound it to something else, it keeps that.
- **The split screen lobby shows what each player plays with:** a picture of a gamepad or of a keyboard and mouse beside the name.
- **Linux and Steam Deck (first version):** [a script](README.md#linux) finds the game, installs or updates the mod and takes it out again; the game runs in Steam's Proton. Under Wine the mod does not ask about the Windows Firewall, and a bug report names the Wine and Linux versions and leaves your Linux user name out.
- **Forms for bug reports and ideas** on GitHub, and [a page](docs/reporting-issues.md) about what a good report has.
- **[A list of every setting](docs/settings-reference.md)** with its default and what it does.
- **A start that fails does not fail forever:** if the game crashed or hung before its first pictures, the next start turns off the options that can do it (less frame delay, anisotropic filtering, large sun shadows and a few more; after a second failure in a row dxwrapper and the gamepads through SDL too) and the main menu says which.
- **Two video cards** (most gaming laptops): if Windows gave the game the slower one, the main menu asks once whether to use the faster one. Yes sets it in Windows' graphics settings for this game and starts it again (Windows 10 1803 or newer).
- **`coop_fps` in the console** measures the frame rate for 10 seconds (`coop_fps 30`: for 30) and writes the average, the slowest 1 % and 0.1 % of the frames and the longest one into the console and `coop.log`.
- **Every download says where it comes from:** from this version on GitHub signs which commit an archive was built from, the nightlies too, and [one command](README.md#verify) checks it.

### Fixed

- **A game that is not in English:** the very first start with the mod came up in English, and the first mission ended with "Could not load default asset ... vidsubtitles.csv". Now the mod takes the game's own language at once. (In the versions before: start the game again.)
- Shock and Awe: "Hold ... to take the Mark 19" no longer stays on the second player's screen for the rest of the mission when the ride ends while it is up.
- F.N.G.: the co-op lines on the range and the ship course ("Player 1: station one...", "your turn") are translated into Russian.
- The Bog: the hint to take out the detonator no longer stays on the screen if the anti-aircraft gun is blown up while it is up.
- Charlie Don't Surf: in the black intro player 2's weapon is put away too, as player 1's.
- **The options marked with \* (dxwrapper, brightness in a window, anisotropic filtering, frame rate limit, frame counter, less frame delay) never took effect,** also after a restart: the game asks for the video card's name before it reads your settings, and dxwrapper was loaded right there with the default values. An option you had changed earlier takes effect with this version.
- A player who is held in something the game does not see as solid (a part of a scene) and gets nowhere after trying every direction is moved to the nearest free spot.
- The mod's own questions (the firewall, an update) no longer cover the game's error message; they wait until it is closed.
- Split screen: your partner's name over the head was missing in the bottom half for the first 15 seconds or so of a mission, while its title lines were on the screen.
- Split screen: sounds that go on (engines, fires, alarms) near only one of the two players were stopped and started again in every frame.
- Split screen: player 2 could still look around while a scene holds both players, and turned at full speed while shell-shocked; now as player 1.
- Split screen: player 2 looks around slower through the sight of a mounted gun, as player 1 does.
- A stuck player, or one who comes back beside the partner, is no longer put at the edge of a drop.
- Over Remote Desktop, in a virtual machine and with a drawing tablet the mouse threw the view about; for player 2 of the split screen it did nothing.
- What the mouse moved while another window was in front (Alt+Tab) no longer turns the view all at once when you come back (as in Modern Warfare 2 Enhanced).
- Game Over: on the ride player 2 stood outside the truck. Now they have the free half of the rear bench. And neither player's body runs on the spot any more while a vehicle carries it.

## v0.1.5-beta (2026-12-23)

Choose your character and starting weapons, play with a Steam friend without opening a port, and a network game that tells you what happened and finds its way back.

**Both players need 0.1.5-beta:** it does not play with 0.1.4-beta. Co-op checkpoints made with 0.1.4-beta start their mission from the beginning.

### New

- **Choose your character** (as in Modern Warfare 2 Enhanced): heads, bodies and first-person hands of the game's characters, 108 models from 12 missions, and your starting weapons, a primary and a secondary one, from the mission's own. At a mission's start both players stand in a fitting room, each before their own character; the mission begins when both are done, and your partner sees your choice. Works online and in split screen, with keys or a gamepad. The host's lobby has the row "Change of looks: each mission / once a session / off". The models are made once from your own copy of the game, in a few seconds at the first mission; nothing of the game is in the download.
- **Co-op through Steam (first version):** with Steam running on both PCs, a Steam friend's lobby shows up in "Join a game" with `[Steam]` after it, and joining it needs no open port and no address. For Steam the mod runs as Spacewar, and that is what your Steam status shows. `coop_steam 0` in the console turns it off.
- **The network game says what happened:** "out of sync", "both PCs load the common checkpoint", "back in sync", "No sign of your partner for N s" come as chat lines on both PCs. If the two PCs have different files of a mission (an old mod's leftover, a changed map), both players read that too.
- **"Need ammo" in the marker wheel:** a marker shows over you on your partner's screen, and a partner with a magazine to spare gives you one with Use.
- **Which version does the host have?** A player with another version is refused at the join, and the note names both versions.
- **Skip the intro films:** a row in the Enhanced options, on by default. The game shows them only at a profile's first start.
- **Wide screens:** on a screen wider than 16:9 the menus and the HUD keep to a 16:9-wide strip instead of the far corners (`coop_safearea_auto 0` turns it off).
- **ENHANCED in the game's logo,** in the main menu and on the first screen, and the mod's own picture in the small window shown while the game starts.
- **Better logs for bug reports:** `coop.log` names what differed when the two games drifted apart, and how a mission failed.

### Fixed

Online:
- "Waiting for the other player..." stood on the screen at every start and reload of a level, and flashed whenever either PC stopped for half a second. Now it comes only after a second of real waiting.
- After a failed mission or "Last Checkpoint" one PC could load a checkpoint and the other not. Now both load the same one, or both start the level again.
- A checkpoint taken a moment before a failure that could not be avoided loaded for ever (in split screen too). Now the level starts again.
- When the host pressed Start, another PC with the mod could take the partner's place in the game.
- A player the host's game refused read "The host went back to the lobby" and kept trying for a minute. Now the reason is shown.
- A router that gave the connection another port in the middle of a game ended the session.
- A different `coop_net_rewind` on the two PCs put the game out of sync.
- Lobby passwords could be guessed without a limit.

The game:
- The main menu of a profile without a last save drew "Resume Game" over "New Game".
- Enter did nothing on the first screen once the mouse had moved, and the screen asked for START on a keyboard too. It names the device you use now.
- IW3SP-MOD's "Check for updates" button in the main menu opened a window that waited for ever. It is gone; the mod's own check is on the "About the mod" page.
- In the Russian game the "Achievement unlocked" box was drawn with letters several times too large, and "Waiting for the other player..." was in English.

## v0.1.4-beta (2026-12-14)

Each player hears his own surroundings, and fixes for getting up, the Stinger, the AC-130 and places where player 2 got stuck.

**Both players need 0.1.4-beta:** it does not play with 0.1.3-beta. Co-op checkpoints made with 0.1.3-beta start their mission from the beginning.

### New

- **Your own surroundings:** the ambient sounds (wind, insects, distant gunfire, jets flying over) play around your own player on your PC, and the room echo is the one of the place where you are. Before, both PCs heard player 1's, from where player 1 stood.
- **Texts in the game's own format:** the mod's English and Russian texts are `.str` files in `cod4coop/localizedstrings`, as the game keeps its own.

### Fixed

Missions:
- Hunted: the Stinger sometimes did not fire at the helicopter, only its effect showed. The same could happen with any launcher that is put away after its last round.
- Death From Above: both gunners sit in the same place in the AC-130, and each one's shells hurt the other.
- War Pig: in some places player 2 got stuck and could not move until he died. A player stuck like that is now moved to the nearest free spot.
- F.N.G.: after the last timed round player 2's last target stayed up.
- The Bog and other levels: while a player stood in some sound zones, no ambient sounds played and the room echo was switched on and off 20 times a second (the game itself did this).

The game:
- Getting up after a revive, the view first dipped towards the floor, and player 2 online could lie down again for a moment. Now the player stands up in one movement.
- A downed player's screen shook up and down very fast.
- A player who crouched with a pistol out could stand in a T-pose on the other player's screen.
- Each start of the game emptied `coop.log`, so the log of a game that went wrong was lost after a restart. Now every start adds to it under a dated line, and a log over 8 MB becomes `coop.log.old`.

## v0.1.3-beta (2026-12-12)

Smoother online play for player 2, and fixes from a review of the whole mod.

**Both players need 0.1.3-beta:** it does not play with 0.1.2-beta. Co-op checkpoints made with 0.1.2-beta start their mission from the beginning.

### New

- **The range for two (F.N.G.):** each player's targets and plywood go down after his own hits, player 2's target drops at once, and the timed round asks one hit less of player 2 each time he fails it (at least 4).
- **`coop_log` in the console** opens the folder with the co-op log, also when Windows keeps the game's files somewhere else (a game in Program Files).

### Fixed

Online:
- Player 2 was pulled back when he walked into the host, and at high frame rates his moves snapped back and his shots showed twice. Both players still collide.
- A short stall of the connection stopped the game. Now the game slows down for a moment instead.
- Many long commands at once (cheats, console) made network packets too big for some connections to pass.
- "Starting..." stayed for good when the other PC was gone before the level began. Now the lobby comes back after 45 seconds (60 for a host left alone).
- A connection attempt from a third PC, or a server browser's query, could take the partner away or keep a finished session waiting.
- A host name (not an address) typed in the lobby froze the menu while it was looked up.
- A bug report sent during a game came in with pieces missing, and could slow the game down.
- The partner's copy of a checkpoint is written safely: a failed write no longer leaves half a file.

Split screen:
- A game error while player 2's view was drawn left the next level standing still.

Missions:
- Aftermath crashed at its start, with one player too.
- Crew Expendable: with one player on deck and the other below, the game slowed to a crawl and stopped with "G_Spawn: no free entities".
- Nearly every mission: when the players stood in different zones, friendlies were sent back and forth between two positions every frame and got nowhere. The same for the fog of War Pig and All Ghillied Up, Hunted's visibility, the minimap floors of No Fighting in the War Room and the fairground of One Shot, One Kill.
- Charlie Don't Surf: the TVs started and stopped every frame. Crew Expendable's water-leak blur, its no-prone zones and All Ghillied Up's Geiger counter followed player 1 only.
- The Bog: the apartment MGs kept firing at a downed player and his rescuer.
- The Sins of the Father: once the MG nests had put one player down, the other could stand in their field of fire unharmed.
- Heat: a downed player was put on the Sea Knight only after 30 seconds, still down. Now as soon as the other boards, and he stands up.
- Heat and Safehouse: calling the air support while the other player put his designator away could end the level with a script error. Heat's mortars on the southern hill could stop the level when every shell would have landed near a player.
- Hunted: the AC-130 zones put a revived player down again a second later, wherever he stood. The same for War Pig's T-72 MG and the Mi-28 wreck in One Shot, One Kill. After a dog put a player down, the friendlies kept treating dogs as during the attack for the rest of the level.
- All Ghillied Up: a player revived after the radiation put him down kept the radiation's death for the rest of the level.
- One Shot, One Kill: only player 1 could stop the Mi-28 by aiming at it. The first dog to bite the player carrying MacMillan ended the level with a script error. The player carrying MacMillan could revive the other and got his weapons back with MacMillan still on his shoulder.
- Game Over: on Veteran a downed player could bleed out while he was dragged in the ending, and the mission failed.
- Heat and Charlie Don't Surf: continuing from a checkpoint could forget who had boarded or roped down. F.N.G. and One Shot, One Kill could carry a state of an earlier run into a new session.

The game:
- IW3SP-MOD's achievement pop-ups, its developer menu (DevGui) and its Windows cursor option did nothing (since 0.1.0-beta).
- Voice: on a PC that had run for more than 24.9 days since its last restart, push-to-talk kept the microphone on.
- From this version on, the in-game update puts its files in place while the game waits at the menu, so it cannot clash with a mission that starts.

## v0.1.2-beta (2026-12-11)

A new console, and Russian text as sharp as the English game's.

**Both players need 0.1.2-beta:** it does not play with 0.1.1-beta. Co-op checkpoints made with 0.1.1-beta still work.

### New

- **A new console,** the one of Modern Warfare 2 Enhanced. The `~` key opens a window over the game that you can move, resize and make see-through. It has autocomplete, search and sliders for the values, in English and Russian. "Enable console" in the game's options turns it off.
- **Cheats for both:** `sv_cheats 1` in the console turns cheats on. In a network game the host does it, for both players at once.

### Fixed

Missions:
- The Bog: a part of the scenery was missing for a moment at the start.

The game:
- The Russian text was blurred, and its letters did not look like the English game's. It is sharp now, with the shapes, weight and spacing of the English fonts.
- The glow of the Russian text in missions showed hard-edged copies of the letters. It looks like the English game's now.
- The weapon's name and a long subtitle were drawn over each other.

## v0.1.1-beta (2026-12-11)

What the first players ran into is fixed, and the co-op learned a few new things.

**Both players need 0.1.1-beta:** it does not play with 0.1.0-beta. A co-op checkpoint made with 0.1.0-beta starts its mission from the beginning.

### New

- **Updates from the game.** From this version on, the mod tells you about a new release and installs it if you say yes. 0.1.0-beta cannot do that yet, so this one has to be installed by hand.
- **Partner marker:** where your partner is and how far, whenever you do not see each other.
- **If not revived:** a row of the lobby. The mission fails, as before, or the player comes back beside their partner after 45 seconds.
- **"On me"** in the wheel of signals (hold Z) brings a partner who is far away or stuck to your side.
- **Go on with a new partner:** if the one who joins does not have your checkpoint, the lobby offers to send it over. Only take a save from somebody you know.

### Fixed

Split screen:
- Player 2 stood still without a weapon in the next mission.
- Enemies and weapons vanished in crowded places, and shots came from nobody.
- Shadows turned with the other player's view. The gas mask did not cover the whole half.
- F.N.G. stopped at a question that player 2 could not answer.
- A change of the picture or sound settings in a mission threw you to the title screen.
- Player 1's gamepad did nothing if it had never been turned on in the settings.

Online:
- "Last Checkpoint" and "Restart Level" in the pause menu ran on one PC only. The host's now restarts both.
- A click in the partner's pause menu could stop the game for both.
- The partner could load the previous session's mission when the host hosted again.

Missions:
- Charlie Don't Surf, Crew Expendable, Hunted, Blackout and Shock and Awe: you see each other seated in the helicopter, or at the gun.
- Crew Expendable: the rope stays until player 2 is down it.
- Blackout: Price and Gaz come to Kamarov whichever way you went in.

The game:
- Smoke, tracers and sprites no longer vanish in big fights.
- Full screen: the game could hang after many Alt+Tabs, or on one while a level loads.
- The game could hang as it quit, after the gamepad was set up for the first time.
- Gamepad: aiming out of a sprint works.

## v0.1.0-beta (2026-12-10)

The first release. The campaign for two, over the network or in split screen.

**Updated 2026-12-10:** in the lobby the Password button no longer hides behind the mission card. Nothing else changed, so a partner with the earlier files can still play with you.

### What is in it

- **The campaign for two over the network.** A lobby, and every mission open from the start. You see your partner's body, name and shots, and you can revive each other.
- **Missions reworked for two.** Two AC-130 gunners, a range for each player in F.N.G., helicopters that wait for both, stealth that watches both players, and more: the [README](https://github.com/stxlvn/cod4_enhanced/blob/v0.1.0-beta/README.md) has the list.
- **Checkpoints and saves for two**, kept apart from your single-player saves. After a lost connection or an error, the session goes on from the last checkpoint by itself.
- **Split screen** on one PC, with each player's own weapons, HUD and difficulty.
- **Gamepads:** Xbox, and PlayStation, Switch or 8BitDo through SDL 3.
- **Talking to your partner:** tap Z to mark a spot (hold it for more signals), T opens the chat, hold CapsLock to speak.
- **Report a bug** in the pause menu packs the logs of both PCs into a zip.
