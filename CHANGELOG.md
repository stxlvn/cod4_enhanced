# Changelog

Call of Duty 4: Modern Warfare Enhanced. The newest version first; each version's notes are also on its GitHub release page.

## Unreleased

- **Co-op through Steam (first version).** With the Steam client running, the lobby of a Steam friend shows up in "Join a game" with `[Steam]` after it, and joining it needs no open port and no address: the game's packets go through Steam (Valve's relays when the two PCs cannot reach each other). Steam friends only. A host that also answers by its address is joined by the address. "Join Game" in Steam's friends list works too while the game is at its main menu. For Steam the mod runs as Spacewar, so that is what your Steam status shows. `coop_steam 0` turns it off, `coop_steam_status` writes what the mod sees of Steam into the log. Not yet played by two players: checked with one Steam account and a stand-in for the other.
- **The looks add-on: choose your character** (as in MW2 Enhanced). Heads, bodies and first-person hands of the game's characters (108 models from 12 missions) for both players. At a mission's start both stand in a fitting room, each before his own character, a menu at the left: W/S the row (head, body, first-person hands), A/D change it, Use when done. On the hands' row you see your own hands, empty, as you will see them on your weapons. Two more rows choose your starting weapons, a primary and a secondary one, from the weapons of that mission (with "Change of looks: each mission"): your character holds the chosen one, and you start the mission with them. The mission waits until both are done; then each wears his choice, also on his partner's screen. On the head's row the view moves up to your character's face, and the character lowers its weapon while you choose the head and the body. While the room is open the game's own interface (the compass, the subtitles, the objective's text) is not drawn. A mission that starts in a helicopter or in a scene (Crew Expendable, Charlie Don't Surf, Hunted, Shock and Awe) opens the room at its first checkpoint, once both are on foot. F.N.G. has no fitting room: with "once a session" it opens at the next mission. A body that has its own head (Gaz, Price, Al-Asad and the like) keeps it: the head's row says so. A body without a head gets the head that goes with it when you choose none and the mission's own soldiers have no separate head to keep (Blackout, Crew Expendable). With a gamepad the menu shows its stick and button instead of the keys. The host's lobby has the row "Change of looks: each mission / once a session / off", and the next session starts with the last choice. The models are made once from your own copy of the game, in a few seconds at the first mission (nothing of the game is shipped). Both players need the add-on: the lobby says which PC lacks it.
- **Do both PCs have the same mission files?** Each PC checks the mission's map and scripts and tells the other. If a desync comes from different files (an old mod's leftover file, a changed map), both players see "you and your partner have different files of this mission" instead of loads that cannot help.
- **What happened to the network game, in plain words:** "out of sync", "both PCs load the common checkpoint", "no common checkpoint: restart the level", "back in sync" come as chat lines on both PCs, as in MW2 Enhanced.
- **"No sign of your partner for N s"** when no packet comes for 3 s while you play, and "your partner is back" when packets come again.
- **Both PCs load the same checkpoint, or the level starts again** (as in MW2 Enhanced). Before a failed mission, or "Last Checkpoint" in the host's pause menu, loads the checkpoint, each PC names the checkpoint it holds. If they differ (a save failed on one PC, or one PC has none), both PCs start the level again and a chat line says so. Before, one PC loaded and the other did not. "Last Checkpoint" takes a second now.
- **A checkpoint that leads straight to the failure no longer loops.** If the mission fails again at the same moment, within 2 s after the same checkpoint was loaded (a checkpoint taken a moment before something that cannot be undone), the level starts again instead of loading that checkpoint for ever. In network games and in the split screen. A level's timer that runs out again does not count: those tries are yours.
- **A desync names what differed.** The game keeps the last 16 s of what its sync check compares. At a desync `cod4coop\coop.log` on both PCs lists the entities whose position or health differed, with each PC's values and the values a moment before, and says whether the game's random numbers differed. `tools/qa/desync_compare.py` puts the two logs side by side. Before, the log held a tick and two numbers.
- **A setting the level scripts read differently on the two PCs is named.** Each frame of a network game now also carries a sum of the dvars the level scripts read. When the sums differ, `cod4coop\coop.log` on both PCs names the dvar and the value each PC's scripts were given. It is not a desync and loads no checkpoint: it shows what is about to steer the two games apart before anything else differs (MW2 Enhanced found such a case this way). The session's protocol changed: both players need this version.
- **The log says how a mission failed:** player 1 died or a level script failed it, the level time, the death quote and both players' health.
- **Wrong lobby passwords are limited:** after 6 different wrong passwords in a minute from one address the host does not answer that address for the rest of the minute.
- **"Need ammo" in the marker wheel.** A marker appears over you on your partner's screen; when your partner looks at you up close and has a magazine to spare, "Press [Use] to give ammo" appears, and Use gives you up to a magazine.
- **Skip the intro films:** a row in the Enhanced options (on by default). The game shows them only at a profile's first start.
- **Wide screens:** on a screen wider than 16:9 the menus and the HUD keep to a 16:9-wide strip instead of the far corners (`coop_safearea_auto 0` turns it off).
- **The game starts a little faster:** the mod's fonts are drawn once and kept in `cod4coop\cache` (about 0.2 s less at each start after that).
- **Which version does the host have?** A player with another version of the mod is refused at the join, and the note names both: "The host runs version ... of the mod", "You run ...". Before, only a number changed by hand and the script files were compared, so two different builds could join and then go out of sync. The files are checked at the join too, not only at Start. `coop_version_check 0` on the host lets in another version whose co-op files are the same.
- **A lobby's game takes the lobby's player only.** The game that the host's Start sets up lets in the player who was in the lobby (with the password, if there is one) and nobody else. Before, another PC with the same mod could connect in that moment, and the partner was told the game is full.
- **The partner's lobby shows the host's "Change of looks"** under the Nickname row: the session plays with the host's.
- **ENHANCED in the game's logo** (as in MW2 Enhanced), in the main menu and on the "Press START" screen before it. Under MODERN WARFARE the logo has a third line, ENHANCED, in the same letters, glow and scan lines and on the same width. The game's own logo is not changed: the word is the mod's picture (`cod4coop\logo-enhanced.tga`), drawn from measurements of the logo.
- **A new start picture.** The small window shown while the game starts has the mod's own picture (a map with two players' markers and one objective) instead of IW3SP-MOD's.
- A player the host's game refused now reads why (another version, other files, the looks add-on, a full game) instead of "The host went back to the lobby" and a minute of joining again.
- If a router gives the connection another port in the middle of a game, the game follows it instead of ending the session after 10 s of "No sign of your partner".
- Fixed: `coop_net_rewind` set differently on the two PCs put the game out of sync. Both play with the host's now.
- Fixed: in the Russian game the two lines of the "Achievement unlocked" box were several times too large and ran out of the box.
- Fixed: in a profile with no last save the main menu drew "Resume Game" over "New Game" in the same row (a line of the menu file was lost when the co-op buttons were added, and the menu's open script skipped its first command). The same line also resets Arcade mode when a mission is started from the main menu; it does that again.
- IW3SP-MOD's "Check for updates" button is gone from the main menu: IW3SP-MOD's own updater is not part of this mod, so the button only opened a window that waited forever. The mod's check is on the "About the mod" page, as before. The list has one row less and ends above the background's bright strip.
- **The first screen names your device.** "Press START" is for a gamepad: with the keyboard the screen now reads "Press ENTER" (with a gamepad plugged in and the keyboard used last, "Press ENTER or START"). Fixed with it: Enter did nothing on that screen once the mouse had moved (the keys belonged to the text and worked only while it was in focus). Enter, the numeric pad's Enter, Space, a click on the text and a gamepad's START or A all pass it now.
- Fixed: "Waiting for the other player..." was in English in the Russian game.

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
