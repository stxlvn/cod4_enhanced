# Settings reference

Made by `tools/gen_settings_reference.py` from the sources; do not edit it by hand.

Most of these have a row on the **Enhanced** page (Options → Enhanced) or in the lobby; that is the easy way. In the console (`~`) type
the name to see the value, or `set <name> <value>` to change it. The saved ones are kept in
`players\profiles\<your profile>\iw3sp_mod_config.cfg` in the game folder. Many are read when the game or a level starts, so restart
the game if a change does not show.

## Saved between starts

| Setting | Default | Values | What it does |
|---|---|---|---|
| `coop_borderless` | `1` | 0, 1 | Full screen as a borderless window of the monitor's size (Alt+Tab loses no graphics device; at the next vid_restart) |
| `coop_cinematic` | `0` | 0 to 100 | A cinematic colour grade of the world's picture (0 = off, 100 = the strongest; only on this PC) |
| `coop_discord_overlay` | `0` | 0, 1 | Let Discord's overlay into the game (its hook froze or crashed the game on a change of the screen settings) |
| `coop_dxw_aniso` | `0` | 0 to 16 | Anisotropic filtering forced on every texture by dxwrapper: 0 the game's own, 2, 4, 8, 16 (next start) |
| `coop_dxw_flip` | `0` | 0, 1 | Flip-model presentation through Direct3D 9Ex (dxwrapper's D3d9to9Ex and FlipEx; experimental; next start) |
| `coop_dxw_fpscounter` | `0` | 0, 1 | dxwrapper's frame rate counter in the corner (next start) |
| `coop_dxw_fpslimit` | `0` | 0 to 1000 | Frame rate limit by dxwrapper, exact frame pacing (0 off; the game's com_maxfps still limits too; next start) |
| `coop_dxw_gamma` | `1` | 0, 1 | Brightness (r_gamma) in a window and in borderless full screen, drawn by dxwrapper's shader (next start) |
| `coop_dxwrapper` | `1` | 0, 1 | dxwrapper (cod4coop\dxwrapper) for the game's Direct3D 9: brightness in a window and borderless, the coop_dxw_* options (next start) |
| `coop_fall_damage` | `1` | 0, 1 | Co-op session option (the host's, for both PCs): players take damage from falls |
| `coop_friendlyfire` | `1` | 0, 1 | Co-op: the players can hurt each other (the host's lobby choice, for both PCs; taken when the session starts) |
| `coop_gpu_ask` | `1` | 0, 1 | Ask once in the main menu when the PC has a faster video card than the one the game runs on (0 after an answer) |
| `coop_gravity` | `800` | 1 to 10000 | Co-op session option (the host's, for both PCs): gravity (the game's: 800) |
| `coop_hud_subtitles` | `1` | 0, 1 | The HUD (compass, ammunition, stance) stays on the screen while a subtitle shows (0: the game's way, hidden) |
| `coop_jump_height` | `39` | 0 to 1000 | Co-op session option (the host's, for both PCs): the jump's height (the game's: 39) |
| `coop_looks_mode` | `2` | 0 to 2 | The looks add-on: the host's lobby row Change of looks, 0 off, 1 once a session, 2 before each mission (for both PCs; taken when the session starts) |
| `coop_name` | `""` |  | Your nickname in co-op (empty: your Steam name, else Player 1 / Player 2) |
| `coop_name_size` | `1` | 0.5 to 2 | The size of the partner's name over his head (1 = as it was; only on this PC) |
| `coop_p2_aimassist` | `1` | 0, 1 | Split screen: player 2's aim assist (slowdown on a target, lock-on while moving, the snap when aiming down the sights) |
| `coop_p2_invert` | `0` | 0, 1 | Split screen: player 2's look up and down inverted |
| `coop_p2_rumble` | `1` | 0, 1 | Split screen: player 2's gamepad vibration |
| `coop_p2_sensitivity` | `1` | 0.25 to 3 | Split screen: player 2's look sensitivity |
| `coop_p2_southpaw` | `0` | 0, 1 | Split screen: player 2's sticks swapped (the left one looks, the right one moves) |
| `coop_p2_tactical` | `0` | 0, 1 | Split screen: player 2's tactical layout (crouch on the right stick's click, the knife on B) |
| `coop_partner_marker` | `1` | 0, 1 | Co-op: the marker that shows where your partner is, with the distance |
| `coop_respawn` | `0` | 0, 1 | Co-op: a player who is not revived in time comes back beside his partner, 0 = the mission fails (the host's lobby choice, for both PCs; taken when the session starts) |
| `coop_rumble` | `1` | 0, 1 | Gamepad vibration (the console's rumbles: damage, explosions, tanks...) |
| `coop_safearea_auto` | `1` | 0, 1 | On a screen wider than 16:9 the menus and the HUD keep to a strip as wide as on 16:9 (the safe area's share lowered by 16:9 / the screen's ratio) |
| `coop_sdl_pads` | `1` | 0, 1 | Gamepads that are not Xbox pads (PlayStation, Switch, 8BitDo and others) through SDL 3 (next start) |
| `coop_skipintro` | `1` | 0, 1 | Skip the intro films at start (the Infinity Ward and Activision logos, the game's intro); 0: the game plays them at a profile's first start (at the next start) |
| `coop_split_boxes` | `0` | 0, 1 | Split screen: the players' views as two boxes in opposite corners, as on the consoles, instead of the top and the bottom half |
| `coop_split_fovscale` | `0.75` | 0.2 to 2 | Split screen: field of view scale of both players (MW2 Enhanced: 0.75) |
| `coop_split_hudscale` | `1.5` | 1 to 2 | Split screen: size of each half's HUD (1: half of single player's; MW2 Enhanced and the Xbox 360: 1.5) |
| `coop_split_pad` | `-1` | -1 to 3 | Split screen: player 2's XInput pad port (-1: the first pad player 1 does not use) |
| `coop_steam` | `1` | 0, 1 | Co-op: play through Steam with a Steam friend who cannot be reached by address (needs cod4coop\steam_api.dll and the Steam client running) |
| `coop_sunshadow` | `0` | 0 to 2 | The sun's shadow map: 0 = 1024 (the game's), 1 = 2048, 2 = 4096 texels a side (from the next start; only on this PC) |
| `coop_upnp` | `1` | 0, 1 | Co-op: while hosting, ask the router (UPnP) to forward the co-op port to this PC |
| `coop_version_check` | `1` | 0, 1 | Co-op host: only a player with the same version of the mod joins (0: any version with the same protocol and co-op files) |
| `coop_voice` | `1` | 0, 1 | Co-op: push-to-talk voice (CapsLock held) |
| `coop_voice_mic` | `""` |  | Co-op: a part of the microphone's name (empty: Windows' default) |
| `coop_voice_volume` | `100` | 0 to 200 | Co-op: the other player's voice volume, % |
| `coop_window_fit` | `1` | 0, 1 | A window that does not fit in the screen's work area is made smaller (the same shape; at the next vid_restart) |

## For one run of the game

They are back at the default after the next start, or the lobby sets them.

| Setting | Default | Values | What it does |
|---|---|---|---|
| `coop_crawlscale` | `0.2` | 0 to 1 | Downed player's crawl speed scale (IW4 player_lastStandCrawlSpeedScale) |
| `coop_linktest` | `1` | 0, 1 | Host: a 0.5 s link speed test before a session's level, its counts in coop.log (0 = no test) |
| `coop_looks_room` | `""` |  | The looks add-on: "1" loads the fitting room's zones (every bundle, the slots) with the next level |
| `coop_looks_slots` | `""` |  | The looks add-on: "1" when this level has the fitting room's slots |
| `coop_net_merge` | `1` | 0, 1 | Co-op: one player command per 16 ms of game time at any frame rate, and every one of the partner's runs |
| `coop_net_smooth` | `1` | 0, 1 | Co-op partner: catch up smoothly after a wait for the host, and keep a little behind it while the link is bad |
| `coop_partner_flash` | `1` | 0, 1 | The other player's muzzle flash and spent cases |
| `coop_players` | `1` | 1 to 2 | Players in the next level (1 or 2; 2 = co-op test: player 2 is a bot) |
| `coop_port` | `28960` | 0 to 65535 | UDP port of the co-op session (host 28960; partner 0 = any) |
| `coop_split` | `0` | 0, 1 | Split screen: two players on this PC (set by the split screen lobby; player 1 in the top half, player 2 on his pad in the bottom half) |
| `coop_split_animonce` | `1` | 0, 1 | Split screen: each character's animation taken over from the server once per server frame (0: also in player 2's snapshot, as before) |
| `coop_split_skelfresh` | `1` | 0, 1 | Split screen: bones worked out for one player's view are not used after the other's is in (0: as before) |
| `coop_split_snaphold` | `1` | 0, 1 | Split screen: the server's next frame waits until both players have their snapshot (0: as before) |
| `coop_split_soundonce` | `1` | 0, 1 | Split screen: one sound frame for both players' views (0: one after each, as before) |
| `coop_steam_appid` | `480` |  | Co-op: the Steam app the mod's Steam link runs as (480: Spacewar, which every account owns); both players need the same |
| `r_screenshotBackBuffer` | `1` | 0, 1 | Screenshots from the game's own frame (0: read the screen, the stock way) |

## IW3SP-MOD's own, saved

| Setting | Default | Values | What it does |
|---|---|---|---|
| `allowCompactFolderForMod` | `0` | 0, 1 | Enable/Disable compact loading of the mod files. |
| `cg_drawBrandingInfo` | `1` | 0, 1 | Show/Hide the branding text on the top-left screen |
| `cg_drawDamageFeedbackOption` | `0` | 0, 1 | Display a marker when hitting enemies |
| `cg_drawViewpos` | `0` | 0, 1 | Draw viewpos |
| `cg_fov` | `65` | 1 to 160 | The field of view angle in degrees |
| `cg_fovMin` | `10` | 1 to 160 | The minimum possible field of view |
| `cg_fovScale` | `1` | 0.2 to 2 | Scale applied to the field of view |
| `cg_weaponFov` | `65` | 0 to 160 | The weapon's own field of view in degrees (65 is the game's default view; 0: the weapon follows cg_fov) |
| `console_menu_style` | `0` | 0, 1 | Enable/Disable menu style from console version |
| `external_console` | `0` | 0, 1 | Turn on/off the external console |
| `fonts_enable` | `1` | 0, 1 | Russian game: draw the text with the mod's fonts (cod4coop\fonts) |
| `gpad_aimassist` | `1` | 0, 1 | Gamepad aim assist |
| `gpad_autoaim_enabled` | `1` | 0, 1 | Gamepad auto aim |
| `gpad_buttonConfig` | `""` |  | Game pad button configuration |
| `gpad_enabled` | `0` | 0, 1 | Game pad enabled |
| `gpad_lockon_enabled` | `1` | 0, 1 | Game pad lockon aim assist enabled |
| `gpad_slowdown_enabled` | `1` | 0, 1 | Game pad slowdown aim assist enabled |
| `gpad_sticksConfig` | `""` |  | Game pad stick configuration |
| `gpad_style` | `0` | 0, 1 | Switch between Xbox and PS HUD |
| `input_invertPitch` | `0` | 0, 1 | Invert gamepad pitch |
| `input_viewSensitivity` | `1` | 0.0001 to 5 | View Sensitivity |
| `iw3sp_auto_update` | `1` | 0, 1 | Enable automatic update checks on launch. |
| `m_rawinput` | `1` | 0, 1 | Use raw mouse input, Improves accuracy & has better support for higher polling rates |
| `p_allowFire` | `1` | 0, 1 | Enables/Disables player fire |
| `paintball_mode` | `0` | 0, 1 | Enable/Disable the paintball cheat |
| `player_sprintUnlimited` | `0` | 0, 1 | Whether player can sprint forever or not |
| `profile_unlock_all` | `0` | 0, 1 |  |
| `r_d3d9ex` | `0` | 0, 1 | extended d3d9 interface |
| `r_increaseRenderBuffers` | `0` | 0, 1 | Enables/Disables increasing rendering buffers ^1Warning:^7 If you enable this dvar, next dvars 'r_fastSkin' and 'r_skinCache' will be turned off after start the local server/map ^1NOT RECOMMEND CHANGE VALUE WHILE IN-GAME! |
| `r_noborder` | `0` | 0, 1 | Do not use a border in windowed mode |
| `r_videomode` |  |  | Video mode |
| `safeArea_horizontal` | `1` | 0.85 to 1 | Horizontal safe area as a fraction of the screen width |
| `safeArea_vertical` | `1` | 0.85 to 1 | Vertical safe area as a fraction of the screen height |
| `snd_hitsoundDisabled` | `1` | 0, 1 | Disable the hit indicator sound |
| `snd_musicVolume` | `0.8` | 0 to 1 | options menu music |
| `snd_voiceVolume` | `0.8` | 0 to 1 | options voice music |
| `sv_allowCheats` | `0` | 0, 1 | Enable/Disable the game cheats |
| `ui_nativeCursor` | `0` | 0, 1 | Display native cursor |

## For testing

Not meant for playing: they drive bots, write more into `coop.log` or break something on purpose. In a network game leave them alone, the
two PCs would no longer agree.

| Setting | Default | Values | What it does |
|---|---|---|---|
| `coop_bot` | `"follow"` |  | Test bot for player 2: follow, front, walk, stand |
| `coop_botfire` | `0` | 0, 1 | Test bot fires every 4 s |
| `coop_botgod` | `0` | 0, 1 | Test: player 2 cannot die |
| `coop_botkit` | `0` | 0, 1 | Test: player 2 gets player 1's weapons as soon as player 1 has one |
| `coop_botpose` | `""` |  | Test: bot actions on top of its mode (forward back left right slow sprint crouch prone ads fire reload melee frag jump copyweapon lookup lookdown pitch=<deg> use) |
| `coop_droptest` | `0` | 0 to 90 | Test: percent of outgoing game packets to drop |
| `coop_linklimits` | `0` | 0, 1 | Host, test: send limits on a link the link test finds slow (frame resend budget, the partner's input pacing); off: no gain in QA |
| `coop_localbot` | `""` |  | Test: a bot drives this PC's player in a session (follow, front, walk, stand; empty = off) |
| `coop_localbotfire` | `0` | 0, 1 | Test: this PC's bot fires every 4 s |
| `coop_looks_qa_depth` | `""` |  | QA: "1" logs how deep each character model lies in a source zone's file |
| `coop_looks_qa_fullread` | `""` |  | QA: "1" reads every source zone of the looks add-on whole |
| `coop_looks_qa_gun` | `""` |  | QA: "<forward> <sideways> <up>" moves the view's weapon on the room's hands row |
| `coop_looks_qa_room` | `""` |  | QA: "<player> <head> <body> <ready> [<hands> [<row> [<primary> <secondary>]]]" sets a player's choice in the room |
| `coop_looks_qa_weapons` | `""` |  | QA: "1" logs every weapon of the level and whether the fitting room offers it |
| `coop_net_rewind` | `1` | 0, 1 | Co-op, test (the same on both PCs, else the moves differ): each player's commands run against the other's body where that player's PC showed it |
| `coop_qa_borderless_any` | `0` | 0, 1 | QA: a full screen of any size made borderless |
| `coop_qa_faketag` | `0` | 0, 1 | Test: this PC says it holds another checkpoint before a reload |
| `coop_qa_fxlog` | `0` | 0, 1 | QA: the effects started, to the log every 5 s |
| `coop_qa_jitlog` | `0` | 0, 1 | QA: each view's camera and characters per frame into cod4coop\jitlog.csv |
| `coop_qa_loaddelay` | `0` | 0 to 80000 | Test: every level load of a session takes this many ms longer on this PC |
| `coop_qa_loadwait` | `0` | 0 to 90000 | Test: this PC waits this many ms for the other one's load (0: the usual 90 s) |
| `coop_qa_nodown` | `0` | 0, 1 | Test: players die without going down first |
| `coop_qa_nofollow` | `0` | 0, 1 | Test: this PC does not follow the other PC's packets to another port |
| `coop_qa_noguard` | `0` | 0, 1 | Test: a reload does not compare the two PCs' checkpoints |
| `coop_qa_nokey` | `0` | 0, 1 | Test: this PC connects to the host's session without the lobby's key |
| `coop_qa_pad2` | `""` |  | QA: player 2's pad state on a split screen ("lx ly rx ry lt rt buttons", buttons in hex XInput bits; empty: the real pad) |
| `coop_qa_ridelog` | `0` | 0, 1 | Test: log how smoothly this PC's view moves in rides |
| `coop_qa_shaderstats` | `0` | 0, 1 | QA: count the Direct3D shaders the game makes and those it made before (coop.log) |
| `coop_qa_soundlog` | `0` | 0, 1 | QA: each ambient sound this PC starts, with its distance from this PC's player, to the log |
| `coop_qa_split` | `0` | 0, 1 | QA: split screen test (player 1 in the top half; player 2's own view in the bottom half when he is in the level, else player 1's again) |
| `coop_qa_version` | `""` |  | Test: this copy's version of the mod for the join check |
| `coop_qa_viewlog` | `0` | 0, 1 | Test: log this PC's view while its player is down |
| `coop_rumble_log` | `0` | 0, 1 | QA: log every rumble a script plays |
| `coop_testgod` | `0` | 0, 1 | Test, set on both PCs: both players keep full health |
