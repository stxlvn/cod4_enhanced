#include "STDInc.hpp"
#include "CoopScripts.hpp"

// Load-time patches of the game's own scripts (no game script is shipped): the text of a rawfile is changed when the script
// compiler asks for it. Scr_ReadFile_FastFile 0x54A620 looks the script up with DB_FindXAssetHeader(ASSET_TYPE_RAWFILE 0x1F, name)
// at 0x54A653 and parses rawfile->buffer in place; the hook returns a patched copy instead.
// Only for a level with two players (Coop::LoadingTwoPlayers): alone the game runs its own scripts, so its saves keep the
// stock script checksum (a save made with other scripts is refused: "Save game saved with different script files"; the
// owner's plain-game save did not load under the mod, 2026-11-27).

namespace Components
{
	namespace
	{
		struct RawFile
		{
			const char* name;
			int len;
			const char* buffer;
		};

		struct Patched
		{
			std::string name;
			std::string text;
			RawFile raw;
		};

		std::unordered_map<std::string, std::unique_ptr<Patched>> cache;

		bool IsSpace(char c)
		{
			return c == ' ' || c == '\t' || c == '\r' || c == '\n';
		}

		// Matches lit (a token sequence where ' ' means optional whitespace) at s[i]; returns the end or npos.
		size_t MatchLoose(const std::string& s, size_t i, const char* lit)
		{
			for (const char* p = lit; *p; p++)
			{
				if (*p == ' ')
				{
					while (i < s.size() && IsSpace(s[i]))
						i++;
					continue;
				}
				if (i >= s.size() || std::tolower(static_cast<unsigned char>(s[i])) != *p)
					return std::string::npos;
				i++;
			}
			return i;
		}

		// getent( "player", "classname" ) -> getentarray( "player", "classname" )[0]: the same for one player, and no
		// "getent used with more than one entity" error once player 2 exists.
		int PatchGetEntPlayer(std::string& text)
		{
			int n = 0;
			size_t pos = 0;
			while ((pos = text.find("etent", pos)) != std::string::npos)
			{
				const size_t start = pos - 1;
				if (pos == 0 || std::tolower(static_cast<unsigned char>(text[start])) != 'g' ||
					(start > 0 && (std::isalnum(static_cast<unsigned char>(text[start - 1])) || text[start - 1] == '_')))
				{
					pos++;
					continue;
				}
				const size_t end = MatchLoose(text, start, "getent ( \"player\" , \"classname\" )");
				if (end == std::string::npos)
				{
					pos++;
					continue;
				}
				const std::string repl = "getentarray( \"player\", \"classname\" )[0]";
				text.replace(start, end - start, repl);
				pos = start + repl.size();
				n++;
			}
			return n;
		}

		// The GSC function around pos: the last line before it that starts (column 0) with an identifier followed by "(".
		std::string EnclosingFunction(const std::string& text, size_t pos)
		{
			size_t ls = text.rfind('\n', pos);
			while (ls != std::string::npos)
			{
				const size_t b = ls + 1;
				if (b < text.size() && (std::isalpha(static_cast<unsigned char>(text[b])) || text[b] == '_'))
				{
					size_t e = b;
					while (e < text.size() && (std::isalnum(static_cast<unsigned char>(text[e])) || text[e] == '_'))
						e++;
					size_t q = e;
					while (q < text.size() && (text[q] == ' ' || text[q] == '\t'))
						q++;
					if (q < text.size() && text[q] == '(')
						return text.substr(b, e - b);
				}
				if (ls == 0)
					break;
				ls = text.rfind('\n', ls - 1);
			}
			return "";
		}

		bool IsIdentChar(char c)
		{
			return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.';
		}

		// attacker == level.player / attacker != level.player -> isplayer( attacker ) (isplayer is 0 for anything but a player
		// entity, undefined included): player 2's damage counts like player 1's for progress counters (launchfacility_a's kills),
		// friendly-fire and hostage fails (killhouse, icbm Griggs, airplane VIP, village_assault air support), vehicles and parts
		// that take only the player's damage (launchfacility_a BMPs and truck, bog_a bridge BMP, destructibles, jeepride tires),
		// AI reactions to "the player" (_gameskill, _spawner, _vehicle_aianim). Left as player 1's: achievements and the arcade
		// score (the game's and IW3SP-MOD's stats are player 1's), and the files whose checks text patches handle already.
		int PatchAttackerChecks(const char* name, std::string& text)
		{
			static const char* const skipFiles[] = { "maps/_ac130.gsc", "maps/ac130_code.gsc", "maps/_friendlyfire.gsc",
				"maps/_damagefeedback.gsc" /* the hit marker HUD element is player 1's */,
				"scripts/_player_stats.gsc" /* IW3SP-MOD's career stats (kills, accuracy) are player 1's profile */ };
			for (const char* f : skipFiles)
			{
				if (!_stricmp(name, f))
					return 0;
			}
			static const char* const keepFunctions[] = { "achieve_three_of_kind", "achieve_four_of_kind",
				"achieve_enemy_killed_by_flash_banged", "achieve_carkilled_by_player", "player_score_think", "helicopter_crash",
				"achievement", "macmillan_proud_hook" };
			static const std::pair<const char*, const char*> patterns[] = {
				{ "attacker == level.player", "isplayer( attacker )" },
				{ "attacker != level.player", "!isplayer( attacker )" },
			};
			int n = 0;
			for (const auto& pattern : patterns)
			{
				const size_t len = std::strlen(pattern.first);
				size_t pos = 0;
				while ((pos = text.find(pattern.first, pos)) != std::string::npos)
				{
					// whole words only: not eAttacker / self.attacker, not level.player.foo / level.player_radio_emitter
					if ((pos > 0 && IsIdentChar(text[pos - 1])) || (pos + len < text.size() && IsIdentChar(text[pos + len])))
					{
						pos += len;
						continue;
					}
					const std::string fn = EnclosingFunction(text, pos);
					bool keep = false;
					for (const char* k : keepFunctions)
						keep = keep || fn == k;
					if (keep)
					{
						pos += len;
						continue;
					}
					text.replace(pos, len, pattern.second);
					pos += std::strlen(pattern.second);
					n++;
				}
			}
			return n;
		}

		// level.player setthreatbiasgroup( g ) -> every player (maps/_coop_common.gsc players_setthreatbiasgroup): the threat
		// relations a level sets for "the player" (bog_a, hunted, ambush's "oblivious", village_defend, ...) hold for player 2 too
		int PatchThreatBiasGroups(std::string& text)
		{
			static const char* const from = "level.player setthreatbiasgroup(";
			static const char* const to = "maps\\_coop_common::players_setthreatbiasgroup(";
			int n = 0;
			for (size_t pos = 0; (pos = text.find(from, pos)) != std::string::npos; pos += std::strlen(to))
			{
				text.replace(pos, std::strlen(from), to);
				n++;
			}
			return n;
		}

		// maps\_debug / _createfxmenu / _arcademode -> maps\_coop_stub_<name> (calls and #include, any case): two players push a
		// level's script compile over the VM's child-variable limit (65536 entries; sniperescape alone peaks within ~2500 of it, the
		// co-op scripts add more: "exceeded maximum number of script variables" while loading, QA 2026-11-29). These developer
		// scripts (debug drawing, the createfx editor's menu, arcade scoring) are not needed in co-op; their stubs
		// (tools/scripts/gen_stubs.py: same functions, empty bodies) cost far less to compile.
		int PatchDevScripts(std::string& text)
		{
			static const char* const names[] = { "_debug", "_createfxmenu", "_arcademode" };
			int n = 0;
			for (const char* nm : names)
			{
				const std::string from = std::string("maps\\") + nm;
				const std::string to = std::string("maps\\_coop_stub") + nm;
				size_t pos = 0;
				while (pos < text.size())
				{
					// case-insensitive find (the game writes maps\_arcadeMode:: too)
					auto it = std::search(text.begin() + pos, text.end(), from.begin(), from.end(),
						[](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
					if (it == text.end())
						break;
					const size_t at = static_cast<size_t>(it - text.begin());
					const size_t end = at + from.size();
					// whole name only: followed by "::" or ";" (an include), after spaces
					size_t k = end;
					while (k < text.size() && (text[k] == ' ' || text[k] == '\t'))
						k++;
					const bool ok = k < text.size() && (text[k] == ';' || (text[k] == ':' && k + 1 < text.size() && text[k + 1] == ':'));
					if (!ok || (at > 0 && IsIdentChar(text[at - 1])))
					{
						pos = end;
						continue;
					}
					text.replace(at, from.size(), to);
					pos = at + to.size();
					n++;
				}
			}
			return n;
		}

		// Text patches of one script: the anchor must occur exactly once (else the patch is not applied and the log says so);
		// with all = true every occurrence is replaced (at least one).
		struct TextPatch
		{
			const char* file;
			const char* anchor;
			const char* replacement;
			bool all = false;
		};

		const TextPatch textPatches[] =
		{
			// level.players / level.player2 next to level.player (IW4 SP has them natively)
			{ "maps/_load.gsc", "level.player.a = spawnStruct();",
				"level.player.a = spawnStruct();\n"
				"\tlevel.players = getentarray( \"player\", \"classname\" );\n"
				"\tif ( level.players.size > 1 )\n"
				"\t{\n"
				"\t\tlevel.player2 = level.players[ 1 ];\n"
				"\t\tlevel.player2.a = spawnStruct();\n"
				"\t}\n"
				"\tsetdvar( \"coop_script_players\", level.players.size );\n"
				"\tif ( level.players.size > 1 )\n"
				"\t\tthread maps\\_coop::main();" },

			// the slam-zoom intro (killhouse, blackout, bog_a, bog_b, village_assault, icbm, launchfacility_a) for every player
			// (maps/_coop_intro.gsc): the partner drops onto a spot beside player 1 at the same time
			{ "maps/_introscreen.gsc", "\tlevel.player linkto( ent );",
				"\tlevel.player linkto( ent );\n"
				"\tif ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t\tthread maps\\_coop_intro::flying_partners( origin, zoomHeight, extra_delay, ent.angles );" },
			// radio for every player (maps/_coop_common.gsc): radio_dialogue's emitter is linked to level.player; each player gets
			// his own, each seen by its own PC only (one line, one subtitle per PC)
			{ "maps/_utility.gsc", "level.player_radio_emitter play_sound_on_tag( level.scr_radio[ msg ], undefined, true );",
				"if ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t{\n"
				"\t\tlevel.player_radio_emitter maps\\_coop_common::radio_line( level.scr_radio[ msg ] );\n"
				"\t\treturn;\n"
				"\t}\n"
				"\tlevel.player_radio_emitter play_sound_on_tag( level.scr_radio[ msg ], undefined, true );" },
			{ "maps/_utility.gsc", "level.player_radio_emitter delete();",
				"level.player_radio_emitter delete();\n"
				"\tmaps\\_coop_common::radio_partners_stop();" },
			// local sounds of level.player that are radio or level-wide events: the other players' PCs play them too
			{ "maps/_ac130.gsc", "level.player playLocalSound( soundAlias, \"playSoundOverRadio_done\" );",
				"maps\\_coop_common::local_sound_partners( soundAlias );\n"
				"\tlevel.player playLocalSound( soundAlias, \"playSoundOverRadio_done\" );" },
			{ "maps/bog_b.gsc", "level.player playLocalSound( soundAlias, \"playSoundOverRadio_done\" );",
				"maps\\_coop_common::local_sound_partners( soundAlias );\n"
				"\tlevel.player playLocalSound( soundAlias, \"playSoundOverRadio_done\" );" },
			{ "maps/airlift.gsc", "level.player playlocalsound( \"airlift_nuke_impact\" );",
				"maps\\_coop_common::local_sound_partners( \"airlift_nuke_impact\" );\n"
				"\tmaps\\_coop_common::local_sound_partners( \"airlift_nuke\" );\n"
				"\tlevel.player playlocalsound( \"airlift_nuke_impact\" );" },
			{ "maps/airplane.gsc", "level.player playLocalSound( \"airplane_seatbelt\", \"airplane_seatbelt_done\" );",
				"maps\\_coop_common::local_sound_partners( \"airplane_seatbelt\" );\n"
				"\tlevel.player playLocalSound( \"airplane_seatbelt\", \"airplane_seatbelt_done\" );" },
			{ "maps/airplane.gsc", "level.player playLocalSound( \"airplane_final_explosion\" );",
				"maps\\_coop_common::local_sound_partners( \"airplane_final_explosion\" );\n"
				"\tlevel.player playLocalSound( \"airplane_final_explosion\" );" },
			// C4 (_c4.gsc: killhouse, bog_a, icbm, launchfacility_a/b, village_assault): the player who plants the last charge of a
			// target gets the detonator, and the charges go off on his "detonate" (was level.player's whoever planted)
			{ "maps/_c4.gsc", "self.trigger waittill( \"trigger\" );",
				"self.trigger waittill( \"trigger\", coop_planter );\n"
				"\tif ( !isdefined( coop_planter ) || !isplayer( coop_planter ) )\n"
				"\t\tcoop_planter = level.player;\n"
				"\tc4_target.coop_planter = coop_planter;" },
			{ "maps/_c4.gsc", "level.player switch_to_detonator();",
				"{\n"
				"\t\tc4_target.coop_detonator = c4_target.coop_planter;\n"
				"\t\tc4_target.coop_detonator switch_to_detonator();\n"
				"\t}" },
			// (a target with a safe radius, The Bog's ZPU: no blast while the other player is inside it, maps/_coop_common.gsc)
			{ "maps/_c4.gsc", "level.player waittill( \"detonate\" );",
				"while ( !isdefined( c4_target.coop_detonator ) )\n"
				"\t\twait 0.05;\n"
				"\tc4_target.coop_detonator maps\\_coop_common::c4_wait_detonate( c4_target );" },
			{ "maps/_c4.gsc", "level.player thread remove_detonator();",
				"coop_det = maps\\_coop_common::c4_detonator_of( c4_target );\n"
				"\tcoop_det thread remove_detonator();", true },
			// ambient sound triggers (_ambient.gsc, three loops): player 2 touching one ran the loop for level.player, who was not in
			// it: "progress" stayed undefined, "progress > cap" was a script error (run bog3 bog_tank: with developer 1 every script
			// stopped). In a session they follow player 1 alone, as before for player 1 (each PC's own ambience: TODO).
			// (the game's _ambient.gsc has no assertEx after the waittill, unlike the dumped dev copy: anchor on the waittill; and
			// "progress" undefined, a player who left the trigger in the frame it fired (a teleport), takes the outer ambience)
			{ "maps/_ambient.gsc", "self waittill( \"trigger\", other );",
				"self waittill( \"trigger\", other ); if ( isdefined( level.players ) && level.players.size > 1 && other != level.player ) continue;", true },
			{ "maps/_ambient.gsc", "if ( progress > cap )",
				"if ( isdefined( progress ) && progress > cap )" },
			// checkpoints for two (maps/_coop_saves.gsc, as IW4's _autosave): the autosave's health, ammo, threat and player-state
			// checks run for every player, and nobody may be down (the game looked at level.player only)
			{ "maps/_autosave.gsc", "healthFraction = level.player.health / level.player.maxhealth;",
				"if ( maps\\_coop_saves::coop_split() )\n"
				"\t\treturn maps\\_coop_saves::all_players0( ::autoSaveHealthCheck, \"health\" );\n"
				"\thealthFraction = level.player.health / level.player.maxhealth;" },
			{ "maps/_autosave.gsc", "weapons = level.player GetWeaponsListPrimaries();",
				"if ( maps\\_coop_saves::coop_split() )\n"
				"\t\treturn maps\\_coop_saves::all_players0( ::autoSaveAmmoCheck, \"ammo\" );\n"
				"\tweapons = level.player GetWeaponsListPrimaries();" },
			{ "maps/_autosave.gsc", "enemies = getaispeciesarray( \"axis\", \"all\" );",
				"if ( maps\\_coop_saves::coop_split() )\n"
				"\t\treturn maps\\_coop_saves::all_players1( ::autoSaveThreatCheck, doPickyChecks, \"threat\" );\n"
				"\tenemies = getaispeciesarray( \"axis\", \"all\" );" },
			// a committed checkpoint (and the level-start save) names itself in save\coop\progress.txt (maps/_coop_saves.gsc
			// committed, Coop.cpp coopcheckpoint): the lobby continues from it
			// (every commitSave( saveId ), on its own line: _autosave_game_now's, tryAutoSave's and a commented one, which stays a
			// comment; the game's script text has CRLF line ends, so an anchor over two lines never matched, run bog2 resume1)
			{ "maps/_autosave.gsc", "commitSave( saveId );",
				"commitSave( saveId ); maps\\_coop_saves::committed();", true },
			{ "maps/_autosave.gsc", "saveGame( \"levelstart\", &\"AUTOSAVE_LEVELSTART\", imagename, true );",
				"saveGame( \"levelstart\", &\"AUTOSAVE_LEVELSTART\", imagename, true );\n"
				"\tmaps\\_coop_saves::committed();" },
			{ "maps/_autosave.gsc", "if ( level.player isMeleeing() && doPickyChecks )",
				"if ( maps\\_coop_saves::coop_split() )\n"
				"\t\treturn maps\\_coop_saves::all_players1( ::autoSavePlayerCheck, doPickyChecks, \"player\" );\n"
				"\tif ( level.player isMeleeing() && doPickyChecks )" },
			// radiation for every player (maps/_coop_radiation.gsc; scoutsniper, sniperescape): own dose, shock, Geiger, black-out, death
			{ "maps/_radiation.gsc", "\tflag_init( \"_radiation_poisoning\" );",
				"\tif ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t{\n"
				"\t\tmaps\\_coop_radiation::main();\n"
				"\t\treturn;\n"
				"\t}\n"
				"\tflag_init( \"_radiation_poisoning\" );" },
			{ "maps/scoutsniper.gsc", "array_thread( getentarray( \"fake_radiation\", \"targetname\" ), ::fake_radiation );",
				"if ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t\tarray_thread( getentarray( \"fake_radiation\", \"targetname\" ), maps\\_coop_radiation::fake_radiation );\n"
				"\telse\n"
				"\t\tarray_thread( getentarray( \"fake_radiation\", \"targetname\" ), ::fake_radiation );" },
			// Heat's rescue Sea Knight for two (maps/_coop_board.gsc): each boards on his own, the take-off waits for both
			{ "maps/village_defend.gsc", "trigger.radius = 27.731134;",
				"trigger.radius = 27.731134;\n"
				"\tif ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t{\n"
				"\t\tmaps\\_coop_board::heat_rescue( trigger );\n"
				"\t\treturn;\n"
				"\t}" },
			{ "maps/village_defend_code.gsc", "flag_wait( \"all_real_friendlies_on_board\" );",
				"flag_wait( \"all_real_friendlies_on_board\" );\n"
				"\t\tif ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t\t\tmaps\\_coop_board::heat_wait_all_boarded();" },
			// The Bog's Javelin for two (maps/_coop_bog.gsc): a second Javelin beside the first, "has / fires the Javelin" for any
			// player, the objective on the roof while anyone carries one, each player hands his in at the shanty run
			{ "maps/bog_a.gsc", "jav thread add_jav_glow( \"overpass_baddies_flee\" );",
				"jav thread add_jav_glow( \"overpass_baddies_flee\" );\n"
				"\tif ( maps\\_coop_bog::coop_on() )\n"
				"\t\tjav maps\\_coop_bog::second_javelin();" },
			// (QA steps of the Javelin scene, maps/_coop_bog.gsc qa_bog: idle unless a test sets coop_qa_bog)
			{ "maps/bog_a.gsc", "maps\\_javelin::init();",
				"maps\\_javelin::init();\n"
				"\tlevel thread maps\\_coop_bog::qa_bog();" },
			{ "maps/bog_a.gsc", "shanty_run_trigger thread shanty_run_drop_weapon();",
				"if ( maps\\_coop_bog::coop_on() )\n"
				"\t\tshanty_run_trigger thread maps\\_coop_bog::shanty_run_drop_weapons();\n"
				"\telse\n"
				"\t\tshanty_run_trigger thread shanty_run_drop_weapon();" },
			{ "maps/bog_a.gsc", "level.player.threatbias = -450;",
				"level.player.threatbias = -450;\n"
				"\tif ( isdefined( level.player2 ) )\n"
				"\t\tlevel.player2.threatbias = -450;" },
			{ "maps/bog_a_code.gsc", "weaponList = level.player GetWeaponsListPrimaries();",
				"if ( maps\\_coop_bog::coop_on() )\n"
				"\t\treturn maps\\_coop_bog::any_player_has_javelin();\n"
				"\tweaponList = level.player GetWeaponsListPrimaries();" },
			{ "maps/bog_a_code.gsc", "return level.player isFiring() && issubstr( level.player getcurrentweapon(), \"avelin\" );",
				"if ( maps\\_coop_bog::coop_on() )\n"
				"\t\treturn maps\\_coop_bog::any_player_fires_javelin();\n"
				"\treturn level.player isFiring() && issubstr( level.player getcurrentweapon(), \"avelin\" );" },
			{ "maps/bog_a_code.gsc", "assertex( weapons.size < 2, \"Somehow level had 2 javelins\" );",
				"if ( maps\\_coop_bog::coop_on() )\n"
				"\t\t{\n"
				"\t\t\tmaps\\_coop_bog::dropped_javelin_objective( org );\n"
				"\t\t\treturn;\n"
				"\t\t}" },
			// The Bog's other scenes for two (maps/_coop_bog.gsc): the rush punishment kills the player who rushed, the ZPU's
			// detonator does nothing while the other player is inside its blast and "do it" waits for both out, the C4 hint follows
			// the detonator's holder, the final building's MGs aim at the nearest standing player, the tank briefing waits for both
			{ "maps/bog_a.gsc", "flag_wait( \"ambush_player\" );",
				"flag_wait( \"ambush_player\" );\n"
				"\tif ( maps\\_coop_bog::coop_on() )\n"
				"\t{\n"
				"\t\tmaps\\_coop_bog::player_gets_ambushed();\n"
				"\t\treturn;\n"
				"\t}" },
			{ "maps/bog_a_backhalf.gsc", "zpu maps\\_c4::c4_location( \"tag_c4\", (0,0,0), (0,0,0) );",
				"if ( maps\\_coop_bog::coop_on() )\n"
				"\t\tzpu maps\\_coop_bog::zpu_safe_radius();\n"
				"\tzpu maps\\_c4::c4_location( \"tag_c4\", (0,0,0), (0,0,0) );" },
			{ "maps/bog_a_backhalf.gsc", "while ( dist <= ( level.zpuBlastRadius * 1.05 ) )",
				"while ( maps\\_coop_bog::zpu_unsafe( zpu, dist ) )" },
			{ "maps/bog_a_backhalf.gsc", "return ( weapon == \"c4\" );",
				"if ( maps\\_coop_bog::coop_on() )\n"
				"\t\treturn maps\\_coop_bog::detonator_in_hand();\n"
				"\treturn ( weapon == \"c4\" );" },
			{ "maps/bog_a_backhalf.gsc", "self settargetentity( level.player );",
				"self settargetentity( maps\\_coop_bog::mg_target_player( self ) );" },
			{ "maps/bog_a_backhalf.gsc", "while ( distance( level.player.origin, org.origin ) > 220 )",
				"while ( maps\\_coop_bog::ending_wait( org ) )" },
			// the Javelin's lock-on for every player (maps/_coop_javelin.gsc; bog_a, launchfacility_a, village_assault, village_defend)
			{ "maps/_javelin.gsc", "thread JavelinToggleLoop();",
				"thread maps\\_coop_javelin::start_players();" },
			// the Stinger's lock-on and "stinger_fired" for every player (maps/_coop_stinger.gsc; hunted, scoutsniper): Hunted's
			// endless Stinger comes back after anyone's shot, the helicopters react to anyone's
			{ "maps/_stinger.gsc", "thread StingerToggleLoop();",
				"thread maps\\_coop_stinger::start_players();\n"
				"\treturn;" },
			{ "maps/hunted.gsc", "level.player waittill( \"stinger_fired\" );",
				"maps\\_coop_stinger::any_fired();", true },
			{ "maps/hunted.gsc", "stinger = spawn( \"weapon_stinger\", stinger_origin );",
				"stinger = spawn( \"weapon_stinger\", stinger_origin );\n"
				"\t\tsetdvar( \"coop_qa_infspawn\", gettime() ); // (QA: the endless Stinger lies there again)" },
			{ "maps/hunted.gsc", "stinger waittill( \"trigger\", dude, oldweapon );",
				"stinger waittill( \"trigger\", dude, oldweapon );\n"
				"\t\tsetdvar( \"coop_qa_infstinger\", \"taken\" ); // (QA: the endless Stinger was taken)" },
			{ "maps/hunted.gsc", "level.player endon( \"stinger_fired\" );",
				"level endon( \"coop_stinger_fired\" );" },
			{ "maps/scoutsniper_code.gsc", "level.player waittill( \"stinger_fired\" );",
				"maps\\_coop_stinger::any_fired();", true },
			// All In's rope at the end for two (maps/_coop_allin.gsc): each player hooks up himself (the second on a second rope
			// beside the first), the fade waits for both, a late one is hooked up after 20 s
			{ "maps/launchfacility_a.gsc", "trigRappel waittill(\"trigger\");",
				"if ( maps\\_coop_allin::coop_on() )\n"
				"\t{\n"
				"\t\tmaps\\_coop_allin::rappel_all( trigRappel, rappelObjModel, player_node, eRope );\n"
				"\t\treturn;\n"
				"\t}\n"
				"\ttrigRappel waittill(\"trigger\");" },
			// Blackout's rope down the cliff for two (maps/_coop_blackout.gsc): each player hooks up himself (the second on a second
			// rope along the cliff), nobody is stranded on top (hooked up 30 s after the first landed)
			{ "maps/blackout_code.gsc", "rappel_trigger waittill( \"trigger\" );",
				"if ( maps\\_coop_blackout::coop_on() )\n"
				"\t{\n"
				"\t\tmaps\\_coop_blackout::rappel_all( rappel_trigger, node, rope, rope_glow, model );\n"
				"\t\treturn;\n"
				"\t}\n"
				"\trappel_trigger waittill( \"trigger\" );" },
			// Blackout's evac Blackhawk for two (maps/_coop_blackout.gsc): each player jumps in on his own (second rig beside the
			// first), the take-off waits for both (at most 30 s, then the late one is seated)
			{ "maps/blackout.gsc", "thread player_jumps_into_heli();",
				"if ( maps\\_coop_blackout::coop_on() )\n"
				"\t{\n"
				"\t\tmaps\\_coop_blackout::evac( blackhawk, model, heli_rescue_trigger, blackhawk_node );\n"
				"\t\treturn;\n"
				"\t}\n"
				"\tthread player_jumps_into_heli();" },
			// Blackout's farmhouse and overlook for two (maps/_coop_blackout.gsc): the lights go out when both are at the door
			// (at most 60 s), the flashlight guy fires at the nearest player he can hit, the overlook's mortars follow any
			// player's scope, the chess guys notice the nearer player, the sleeping guy's light check and the damage flag take
			// any player, the enemies sent at the player go for the nearer one
			{ "maps/blackout.gsc", "flag_wait( \"player_at_blackout_door\" );",
				"flag_wait( \"player_at_blackout_door\" );\n"
				"\tmaps\\_coop_blackout::door_wait();" },
			{ "maps/blackout_code.gsc", "if ( !BulletTracePassed( self gettagorigin( \"tag_flash\" ), level.player geteye(), false, undefined ) )",
				"coop_target = maps\\_coop_blackout::flashlight_target( self );\n"
				"\t\tif ( !isdefined( coop_target ) )" },
			{ "maps/blackout_code.gsc", "magicbullet( self.weapon, self gettagorigin( \"tag_flash\" ), level.player geteye() );",
				"magicbullet( self.weapon, self gettagorigin( \"tag_flash\" ), coop_target geteye() );" },
			{ "maps/blackout_code.gsc", "return level.player PlayerAds() > 0.5;",
				"return maps\\_coop_blackout::any_player_ads();" },
			{ "maps/blackout_code.gsc", "eye = level.player geteye();",
				"coop_viewer = maps\\_coop_blackout::ads_viewer();\n"
				"\t\t\teye = coop_viewer geteye();" },
			{ "maps/blackout_code.gsc", "angles = level.player getplayerangles();",
				"angles = coop_viewer getplayerangles();" },
			{ "maps/blackout_code.gsc", "trace = bullettrace( eye, end, true, level.player );",
				"trace = bullettrace( eye, end, true, coop_viewer );" },
			{ "maps/blackout_code.gsc", "if ( level.player istouching( sleep_alert_trigger ) )",
				"if ( maps\\_coop_blackout::any_touching( sleep_alert_trigger ) )" },
			{ "maps/blackout_code.gsc", "if ( distance( level.player.origin, self.origin ) < 46 )",
				"if ( maps\\_coop_blackout::nearest_player_dist( self.origin ) < 46 )" },
			{ "maps/blackout_code.gsc", "if ( entity != level.player )",
				"if ( !isplayer( entity ) )" },
			{ "maps/blackout.gsc", "level.player.threatbias = -350;",
				"maps\\_coop_blackout::players_threatbias( -350 );" },
			{ "maps/blackout.gsc", "level.player.threatbias = 0;",
				"maps\\_coop_blackout::players_threatbias( 0 );" },
			{ "maps/blackout.gsc", "level.player.maxvisibledist = 2048;",
				"maps\\_coop_blackout::players_maxvisibledist( 2048 );" },
			{ "maps/blackout_code.gsc", "self setgoalpos( level.player.origin );",
				"self setgoalpos( maps\\_coop_blackout::nearest_player_origin( self.origin ) );", true },
			// Shock and Awe for two (maps/_coop_airlift.gsc): the other player rides in the cabin while the gunner is on the
			// Mark 19, stands on the floor when he dismounts, the helicopter leaves only when both are out, the LZ gun and the
			// last take-off wait for both (30 s)
			{ "maps/airlift.gsc", "level.seaknight thread seaknight_fire_turret();",
				"level.seaknight thread seaknight_fire_turret();\n"
				"\tmaps\\_coop_airlift::ride_start();" },
			{ "maps/airlift.gsc", "level notify ( \"player_dismounted_from_gun\" );",
				"maps\\_coop_airlift::ride_end();\n"
				"\tlevel notify ( \"player_dismounted_from_gun\" );" },
			{ "maps/airlift.gsc", "while ( level.playerInSeaknight == true )",
				"while ( maps\\_coop_airlift::anyone_in_seaknight() )", true },
			{ "maps/airlift.gsc", "flag_set ( \"obj_get_on_mark_19_given\" );",
				"flag_set ( \"obj_get_on_mark_19_given\" );\n"
				"\tmaps\\_coop_airlift::wait_all_near( 400, 30 );" },
			{ "maps/airlift.gsc", "flag_set( \"pilot_put_down_in_seaknight\" );",
				"flag_set( \"pilot_put_down_in_seaknight\" );\n"
				"\tmaps\\_coop_airlift::final_boarding();" },
			// Game Over's ride for two (maps/_coop_jeepride.gsc): the other player rides on a seat beside player 1's, linked
			// whenever player 1 is, and is put beside player 1 on the bridge
			{ "maps/jeepride_code.gsc", "level.playerlinkmodel = model;",
				"level.playerlinkmodel = model;\n"
				"\t\tmaps\\_coop_jeepride::partner_seat( model );" },
			{ "maps/jeepride_code.gsc", "level.player playerlinkto( level.playerlinkmodel, \"polySurface1\", influence );",
				"level.player playerlinkto( level.playerlinkmodel, \"polySurface1\", influence );\n"
				"\tmaps\\_coop_jeepride::partner_link( influence, false );" },
			{ "maps/jeepride_code.gsc", "level.player playerlinktodelta( level.playerlinkmodel, \"polySurface1\", influence );",
				"level.player playerlinktodelta( level.playerlinkmodel, \"polySurface1\", influence );\n"
				"\tmaps\\_coop_jeepride::partner_link( influence, true );" },
			{ "maps/jeepride_code.gsc", "level.player playerlinktodelta( level.playerlinkmodel, \"polySurface1\", level.playerlinkinfluence );",
				"level.player playerlinktodelta( level.playerlinkmodel, \"polySurface1\", level.playerlinkinfluence );\n"
				"\t\tmaps\\_coop_jeepride::partner_link( level.playerlinkinfluence, true );" },
			{ "maps/jeepride.gsc", "clear_all_vehicles_but_heros_and_hind();",
				"clear_all_vehicles_but_heros_and_hind();\n"
				"\tmaps\\_coop_jeepride::partner_to_bridge( bridge_startspot );" },
			// Charlie Don't Surf's ride in (maps/_coop_armada.gsc): the other players ride the same Blackhawk and rope down
			{ "maps/armada.gsc", "level.player_heli thread loadplayer( 3 );",
				"level.player_heli thread loadplayer( 3 );\n"
				"\tlevel.player_heli thread maps\\_coop_armada::ride_partners();" },
			{ "maps/armada_anim.gsc", "rope unlink();",
				"thread maps\\_coop_armada::rope_release( rope, tag, idleanim );" },
			// the checkpoint after the drop once every player is down (the second match is in a commented-out block)
			{ "maps/armada.gsc", "autosave_by_name( \"on_the_ground\" );",
				"thread maps\\_coop_armada::autosave_on_ground();", true },
			// the TV's broadcast while any player is near it; the trigger that ends the enemies' ignoring takes any player; the
			// flashbang hint and its flag take any player's throw
			{ "maps/armada_code.gsc", "while ( level.player istouching ( self ) )",
				"while ( maps\\_coop_armada::any_touching( self ) )" },
			{ "maps/armada.gsc", "thread flag_on_flash();",
				"thread flag_on_flash();\n"
				"\tlevel thread maps\\_coop_armada::level_qa();" },
			{ "maps/armada.gsc", "if( other == level.player )",
				"if( isplayer( other ) )" },
			{ "maps/armada.gsc", "level.player notifyOnCommand( notifyName, command );",
				"maps\\_coop_armada::players_notifyoncommand( notifyName, command );" },
			{ "maps/armada_code.gsc", "level.player notifyOnCommand( \"player_flash\", \"-smoke\" );",
				"maps\\_coop_armada::players_notifyoncommand( \"player_flash\", \"-smoke\" );" },
			// Hunted for two (maps/_coop_hunted.gsc): the cellar door's clip waits for every player inside, the doorway pusher and
			// the squad's wait take any player, the straggler attack starts when any player is still outside; walking speed for
			// every player; the AC-130 strike's kill zones per player; the dazed enemies react to the nearest player
			{ "maps/hunted.gsc", "while ( level.player istouching( volume ) )",
				"while ( maps\\_coop_hunted::cellar_door_wait( volume ) )" },
			{ "maps/hunted.gsc", "if ( !level.player istouching( volume ) )",
				"if ( !maps\\_coop_hunted::any_player_touching( volume ) )" },
			{ "maps/hunted.gsc", "tmp_array = array_add( tmp_array, level.player );",
				"tmp_array = array_combine( tmp_array, level.players );" },
			{ "maps/hunted.gsc", "if ( loop_count > ( 12 / 0.05 ) && !level.player istouching(volume) && !level.player istouching(volume2) )",
				"if ( loop_count > ( 12 / 0.05 ) && maps\\_coop_hunted::any_player_outside( volume, volume2 ) )" },
			{ "maps/hunted.gsc", "base_speed = 190;",
				"if ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t{\n"
				"\t\tmaps\\_coop_hunted::set_players_speed( player_speed, transition_time );\n"
				"\t\treturn;\n"
				"\t}\n"
				"\tbase_speed = 190;" },
			{ "maps/hunted.gsc", "level thread ac130_kill_player();",
				"level thread maps\\_coop_hunted::ac130_kill_players();" },
			{ "maps/hunted.gsc", "while( distance2d( level.player.origin, self.origin ) > 350 )",
				"while( maps\\_coop_hunted::nearest_player_dist2d( self.origin ) > 350 )" },
			// War Room (maps/_coop_warroom.gsc): the blast door and the elevator wait for every player; the tubes kill any player
			{ "maps/launchfacility_b.gsc", "if ( count == allies.size )",
				"if ( count == allies.size && maps\\_coop_common::players_in_or_brought( trigger, level.price, 30 ) )" },
			{ "maps/launchfacility_b.gsc", "if ( level.price istouching( trigger ) && level.grigsby istouching( trigger ) )",
				"if ( level.price istouching( trigger ) && level.grigsby istouching( trigger ) && maps\\_coop_common::players_in_or_brought( trigger, level.price, 60 ) )" },
			{ "maps/launchfacility_b.gsc", "if ( level.player istouching( volume ) )",
				"if ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t{\n"
				"\t\tmaps\\_coop_warroom::tubes_kill( volume );\n"
				"\t\treturn;\n"
				"\t}\n"
				"\tif ( level.player istouching( volume ) )" },
			// the training level for two (maps/_coop_killhouse.gsc): Gaz's range at two stations at once
			{ "maps/killhouse.gsc", "level notify ( \"rifleTraining_start\" );",
				"level notify ( \"rifleTraining_start\" );\n"
				"\tif ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t{\n"
				"\t\tthread maps\\_coop_killhouse::rifle_training();\n"
				"\t\treturn;\n"
				"\t}" },
			// station one's targets take only player 1's hits (player 2 has his own at station two)
			{ "maps/killhouse_code.gsc", "if ( ! ( level.player istouching ( stall ) ) )",
				"if ( isdefined( level.players ) && level.players.size > 1 && ( !isdefined( attacker ) || attacker != level.player ) )\n"
				"\t\t\t{\n"
				"\t\t\t\tself.health = 1000;\n"
				"\t\t\t\tcontinue;\n"
				"\t\t\t}\n"
				"\t\t\tif ( ! ( level.player istouching ( stall ) ) )" },
			// Price's ship: one player after the other (the course loop runs each run for level.player), started from
			// report_to_price right before its "thread cargoship_training();". The loop that runs is not killhouse.gsc's:
			// IW3SP-MOD's scripts/killhouse/best_squad_record.gsc ReplaceFunc's it with its own copy (Gaz's squad record), so
			// the loop's patches target that file; the same patches on killhouse.gsc keep a build without the override right
			{ "maps/killhouse.gsc", "level.price animscripts\\shared::placeWeaponOn( level.price.weapon, \"right\" );",
				"level.price animscripts\\shared::placeWeaponOn( level.price.weapon, \"right\" );\n"
				"\tif ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t\tthread maps\\_coop_killhouse::cargoship_turns();" },
			{ "scripts/killhouse/best_squad_record.gsc", "\t\t\tthread maps\\killhouse::debrief();",
				"\t\t\tthread maps\\_coop_killhouse::debrief_gate();" },
			{ "scripts/killhouse/best_squad_record.gsc", "level.player UploadTime( 19, final_time );",
				"if ( !isdefined( level.players ) || level.player == level.players[ 0 ] )\n"
				"\t\t\t\tlevel.player UploadTime( 19, final_time );" },
			{ "maps/killhouse.gsc", "\t\t\tthread debrief();",
				"\t\t\tthread maps\\_coop_killhouse::debrief_gate();" },
			// Death from Above for two gunners (maps/_coop_ac130.gsc): each _ac130 function that is one player's (the gun, its HUD, FOV,
			// thermal, ammo, fire, impacts) hands over to the co-op version when two players play it (not in the end credits)
			{ "maps/_ac130.gsc", "level.player.ignoreme = true;",
				"level.player.ignoreme = true;\n\tif ( maps\\_coop_ac130::coop_on() )\n\t\tmaps\\_coop_ac130::coop_init();" },
			{ "maps/_ac130.gsc", "level.HUDItem = [];",
				"if ( maps\\_coop_ac130::coop_on() )\n\t{\n\t\tmaps\\_coop_ac130::coop_overlay();\n\t\treturn;\n\t}\n\tlevel.HUDItem = [];" },
			{ "maps/_ac130.gsc", "level.player playerLinkToDelta (level.ac130, \"tag_player\", 1.0, 65, 65, 40, 40 );",
				"if ( maps\\_coop_ac130::coop_on() )\n\t{\n\t\tmaps\\_coop_ac130::coop_attach();\n\t\treturn;\n\t}\n\tlevel.player playerLinkToDelta (level.ac130, \"tag_player\", 1.0, 65, 65, 40, 40 );" },
			{ "maps/_ac130.gsc", "level.ac130_weapon = [];",
				"if ( maps\\_coop_ac130::coop_on() )\n\t{\n\t\tmaps\\_coop_ac130::coop_change_weapons();\n\t\treturn;\n\t}\n\tlevel.ac130_weapon = [];" },
			{ "maps/_ac130.gsc", "level.player waittill( \"weapon_fired\" );",
				"if ( maps\\_coop_ac130::coop_on() )\n\t\t{\n\t\t\tmaps\\_coop_ac130::coop_weapon_fired();\n\t\t\treturn;\n\t\t}\n\t\tlevel.player waittill( \"weapon_fired\" );" },
			{ "maps/_ac130.gsc", "level notify( \"setting_ammo\" );",
				"if ( maps\\_coop_ac130::coop_on() )\n\t{\n\t\tmaps\\_coop_ac130::coop_set_ammo();\n\t\treturn;\n\t}\n\tlevel notify( \"setting_ammo\" );" },
			{ "maps/_ac130.gsc", "level.player notifyOnCommand( \"switch thermal\", \"+usereload\" );",
				"if ( maps\\_coop_ac130::coop_on() )\n\t{\n\t\tmaps\\_coop_ac130::coop_thermal();\n\t\treturn;\n\t}\n\tlevel.player notifyOnCommand( \"switch thermal\", \"+usereload\" );" },
			{ "maps/_ac130.gsc", "level.ac130_nofire = newHudElem();",
				"if ( maps\\_coop_ac130::coop_on() )\n\t{\n\t\tmaps\\_coop_ac130::coop_nofire();\n\t\treturn;\n\t}\n\tlevel.ac130_nofire = newHudElem();" },
			{ "maps/_ac130.gsc", "level.player waittill( \"projectile_impact\", weaponName, position, radius );",
				"if ( maps\\_coop_ac130::coop_on() )\n\t\t{\n\t\t\tmaps\\_coop_ac130::coop_shot_fired();\n\t\t\treturn;\n\t\t}\n\t\tlevel.player waittill( \"projectile_impact\", weaponName, position, radius );" },
			{ "maps/_ac130.gsc", "level.player shellshock( \"ac130\", duration );",
				"if ( maps\\_coop_ac130::coop_on() )\n\t\t\tmaps\\_coop_ac130::coop_shellshock( duration );\n\t\telse\n\t\t\tlevel.player shellshock( \"ac130\", duration );" },
			{ "maps/_ac130.gsc", "thread blink_crosshairs_stop();",
				"if ( maps\\_coop_ac130::coop_on() )\n\t\tthread maps\\_coop_ac130::coop_crosshairs_stop();\n\telse\n\t\tthread blink_crosshairs_stop();" },
			// kills, friendly fire, the church and the civilians count for both gunners
			{ "maps/_ac130.gsc", "attacker != level.player",
				"!isplayer( attacker )", true },
			{ "maps/_ac130.gsc", "attacker == level.player",
				"isplayer( attacker )", true },
			{ "maps/ac130_code.gsc", "attacker != level.player",
				"!isplayer( attacker )", true },
			{ "maps/ac130_code.gsc", "attacker == level.player",
				"isplayer( attacker )", true },
			// every level: player 2's kills and team kills count like player 1's (friendly fire fails the mission for both)
			{ "maps/_friendlyfire.gsc", "if ( attacker == level.player )",
				"if ( isplayer( attacker ) )" },
			{ "maps/_friendlyfire.gsc", "( owner == level.player )",
				"( isplayer( owner ) )" },
			// shared trigger loops that assumed level.player touched them (player 2 fires triggers now): ambience and fog follow player 1
			// (a trigger player 2 enters left "progress" undefined: script error); lookat / cansee triggers test the player who entered
			// (_load.gsc has CRLF line ends: a two-line anchor needs CR LF)
			{ "maps/_ambient.gsc", "assertEx( other == level.player, \"Non - player entity touched an ambient trigger.\" );",
				"if ( other != level.player )\n\t\t\tcontinue;", true },
			{ "maps/_load.gsc", "assertEx( other == level.player, \"Non-player entity touched a trigger_fog.\" );",
				"if ( other != level.player )\n\t\t\tcontinue;" },
			{ "maps/_load.gsc", "assertEx( other == level.player, \"trigger_lookat currently only supports looking from the player\" );\r\n\t\twhile ( level.player istouching( trigger ) )",
				"while ( other istouching( trigger ) )" },
			{ "maps/_load.gsc", "assertEx( other == level.player, \"trigger_cansee currently only supports looking from the player\" );\r\n\t\t\r\n\t\twhile ( level.player istouching( trigger ) )",
				"while ( other istouching( trigger ) )" },
			// The Coup for two (maps/_coop_coup.gsc): player 2 a second captive whose PC shows player 1's camera all level (coopspectate),
			// linked to the same rigs; blackouts, hit, rumble and depth of field on both
			{ "maps/coup.gsc", "level.player EnableInvulnerability();",
				"level.player EnableInvulnerability();\n\tmaps\\_coop_coup::coop_captives();" },
			{ "maps/coup.gsc", "level.player playerlinkto( playerview, \"tag_player\", 1, 45, 45, 30, 30 );",
				"level.player playerlinkto( playerview, \"tag_player\", 1, 45, 45, 30, 30 );\n\tmaps\\_coop_coup::coop_share_view( playerview, 45, 45, 30, 30 );", true },
			{ "maps/coup.gsc", "level.player playerlinkto( playerview, \"tag_player\", 1, 0, 0, 0, 0 );",
				"level.player playerlinkto( playerview, \"tag_player\", 1, 0, 0, 0, 0 );\n\tmaps\\_coop_coup::coop_share_view( playerview, 0, 0, 0, 0 );", true },
			{ "maps/coup.gsc", "level.player playerlinktodelta( playerview, \"tag_player\", 1, 150, 150, 45, 45 );",
				"level.player playerlinktodelta( playerview, \"tag_player\", 1, 150, 150, 45, 45 );\n\tmaps\\_coop_coup::coop_share_view_delta( playerview, 150, 150, 45, 45 );" },
			{ "maps/coup.gsc", "origin.angles = level.player GetPlayerAngles();",
				"origin.angles = level.player GetPlayerAngles();\n\tmaps\\_coop_coup::coop_carexit_partners( origin );" },
			{ "maps/coup.gsc", "level.player shellshock( \"coup_blackout1\", 8 );",
				"maps\\_coop_coup::coop_shellshock_all( \"coup_blackout1\", 8 );" },
			{ "maps/coup.gsc", "level.player shellshock( \"coup_blackout2\", 8 );",
				"maps\\_coop_coup::coop_shellshock_all( \"coup_blackout2\", 8 );" },
			{ "maps/coup.gsc", "level.player shellshock( \"coup_blackout3\", 8 );",
				"maps\\_coop_coup::coop_shellshock_all( \"coup_blackout3\", 8 );" },
			{ "maps/coup.gsc", "level.player freezeControls( true );",
				"maps\\_coop_coup::coop_freeze_all( true );" },
			{ "maps/coup.gsc", "level.player freezeControls( false );",
				"maps\\_coop_coup::coop_freeze_all( false );" },
			{ "maps/coup.gsc", "level.player PlayRumbleOnEntity( \"grenade_rumble\" );",
				"maps\\_coop_coup::coop_rumble_all( \"grenade_rumble\" );" },
			{ "maps/coup.gsc", "level.player PlayRumbleOnEntity( \"damage_light\" );",
				"maps\\_coop_coup::coop_rumble_all( \"damage_light\" );", true },
			{ "maps/coup_anim.gsc", "level.player PlayRumbleOnEntity( \"grenade_rumble\" );",
				"maps\\_coop_coup::coop_rumble_all( \"grenade_rumble\" );", true },
			{ "maps/coup_anim.gsc", "level.player shellshock( \"coup_death\", 10 );",
				"maps\\_coop_coup::coop_shellshock_all( \"coup_death\", 10 );" },
			{ "maps/coup_anim.gsc", "level.player doDamage( damage, level.player.origin );",
				"maps\\_coop_coup::coop_hit_damage_all();" },
			{ "maps/coup_code.gsc", "level.player setDepthOfField(",
				"maps\\_coop_coup::coop_dof_partners();\n\tlevel.player setDepthOfField(" },
			// Crew Expendable for two (maps/_coop_cargoship.gsc): the package, the explosion, the run on the sinking ship, the jump
			// the Blackhawk ride and fast-rope: player 2 rides and ropes down with player 1
			{ "maps/mo_fastrope.gsc", "playerWeaponTake();",
				"playerWeaponTake();\n\tthread maps\\_coop_cargoship::coop_fastrope_partners( self );" },
			{ "maps/cargoship.gsc", "jumptoInit();",
				"jumptoInit();\n\tmaps\\_coop_cargoship::coop_cs_init();" },
			{ "maps/cargoship.gsc", "while( distance( guy.origin, level.player.origin ) > 700 )",
				"while( distance( guy.origin, maps\\_coop_cargoship::coop_nearest( guy.origin ).origin ) > 700 )" },
			{ "maps/cargoship.gsc", "array_thread( level.heroes3, ::escape_heroes2 );",
				"maps\\_coop_cargoship::coop_heroes2();" },
			{ "maps/cargoship.gsc", "while( distance( level.player.origin, price.origin ) > 490 )",
				"while( distance( maps\\_coop_cargoship::coop_nearest( price.origin ).origin, price.origin ) > 490 )" },
			{ "maps/cargoship.gsc", "level.player freezeControls(true);",
				"if ( maps\\_coop_cargoship::coop_on() )\n\t{\n\t\tmaps\\_coop_cargoship::coop_end_rescue();\n\t\treturn;\n\t}\n\tlevel.player freezeControls(true);" },
			{ "maps/cargoship.gsc", "if( distance( level.player.origin, price.origin ) < 512 )",
				"if( maps\\_coop_cargoship::coop_last_quakes( price ) )" },
			{ "maps/cargoship.gsc", "jump = getent( \"escape_player_jump\", \"targetname\" );",
				"if ( maps\\_coop_cargoship::coop_on() )\n\t{\n\t\tmaps\\_coop_cargoship::coop_end_jump();\n\t\treturn;\n\t}\n\tjump = getent( \"escape_player_jump\", \"targetname\" );" },
			{ "maps/cargoship.gsc", "nojump = getent( \"escape_player_nojump\", \"targetname\" );",
				"if ( maps\\_coop_cargoship::coop_on() )\n\t{\n\t\tmaps\\_coop_cargoship::coop_end_nojump();\n\t\treturn;\n\t}\n\tnojump = getent( \"escape_player_nojump\", \"targetname\" );" },
			{ "maps/cargoship_code.gsc", "if( distance(level.player.origin, self.origin) < 700 )",
				"if( maps\\_coop_cargoship::coop_escape_event_players( self ) )" },
			{ "maps/cargoship_code.gsc", "earthquake(0.25, .75, level.player.origin, 1024);",
				"maps\\_coop_cargoship::coop_quake_all( 0.25, .75, 1024 );", true },
			{ "maps/cargoship_code.gsc", "level.player PlayRumbleOnEntity( \"tank_rumble\" );",
				"maps\\_coop_cargoship::coop_rumble_all( \"tank_rumble\" );", true },
			{ "maps/cargoship_code.gsc", "level.player allowsprint( false );",
				"maps\\_coop_cargoship::coop_allowsprint_all( false );" },
			{ "maps/cargoship_code.gsc", "level.player thread escape_quake();",
				"maps\\_coop_cargoship::coop_escape_quakes();" },
			{ "maps/cargoship_code.gsc", "thread escape_shellshock_vision();",
				"if ( maps\\_coop_cargoship::coop_on() )\n\t{\n\t\tmaps\\_coop_cargoship::coop_escape_shellshock();\n\t\treturn;\n\t}\n\tthread escape_shellshock_vision();" },
			{ "maps/cargoship_code.gsc", "while( level.player istouching( trig ) )",
				"while( maps\\_coop_cargoship::coop_any_touching( trig ) )" },
			// a hero in the Seaknight (escape_heroes_rescue done): Gaz catches player 2 only once he is aboard
			{ "maps/cargoship.gsc", "heli thread anim_generic_loop(self, idle, \"tag_detach\", stop );",
				"self.coop_boarded = true;\n\t\theli thread anim_generic_loop(self, idle, \"tag_detach\", stop );" },
			// the heroes hold the line by the nearest player; their single-file order needs self.position, which the level's own "end"
			// start point never sets (script error also with one player, fatal with developer 1): skipped until it is set
			{ "maps/cargoship_code.gsc", "self.dist = distance( self.origin, level.player.origin );",
				"self.dist = distance( self.origin, maps\\_coop_cargoship::coop_nearest( self.origin ).origin );" },
			{ "maps/cargoship_code.gsc", "self escape_heroes_holdtheline_run_or_walk_asone( order );",
				"if ( !isdefined( self.position ) )\n\t\t\tcontinue;\n\t\tself escape_heroes_holdtheline_run_or_walk_asone( order );" },
			// the dog takedown (maps/_coop_dog.gsc): a dog after player 2 runs the game's player sequence with him (his own view rig,
			// hint and melee window); player 1's rig, hint and HUD-off are his PC's only; both bodies play the AI's attacked anims
			{ "animscripts/dog_combat.gsc", "self meleeStruggleVsAI();",
				"{\n\t\tif ( isplayer( self.enemy ) )\n\t\t\tself maps\\_coop_dog::coop_dog_attack_player();\n\t\telse\n\t\t\tself meleeStruggleVsAI();\n\t}" },
			{ "animscripts/dog_combat.gsc", "playerView hide();",
				"playerView hide();\n\tplayerView coopshowonlyto( 0 );" },
			{ "animscripts/dog_combat.gsc", "level.player_view PlayerView_Show();",
				"level.player_view PlayerView_Show();\n\tlevel.player thread maps\\_coop_dog::coop_dog_body( level.player_view );" },
			{ "animscripts/dog_combat.gsc", "setsaveddvar( \"hud_drawhud\", 0 );",
				"level.player coopsetsaveddvar( \"hud_drawhud\", 0 );" },
			{ "animscripts/dog_combat.gsc", "setsaveddvar( \"hud_drawhud\", 1 );",
				"level.player coopsetsaveddvar( \"hud_drawhud\", 1 );" },
			{ "animscripts/dog_combat.gsc", "level.dogHintElem = maps\\_hud_util::createFontString( \"default\", 2 );",
				"level.player coophudnext();\n\tlevel.dogHintElem = maps\\_hud_util::createFontString( \"default\", 2 );" },
			{ "animscripts/dog_combat.gsc", "thread dog_death_hud();",
				"if ( level.player coopdowned() )\n\t{\n\t\tlevel.player.specialDeath = undefined;\n\t\tlevel.player enableHealthShield( true );\n\t\treturn;\n\t}\n\tthread dog_death_hud();" },
			{ "animscripts/dog_combat.gsc", "self clearanim( %player_view_dog_knockdown, 0.1 );",
				"if ( level.player coopdowned() )\n\t\t{\n\t\t\tlevel.player setcandamage( true );\n\t\t\tlevel.player unlink();\n\t\t\tlevel.player showViewModel();\n\t\t\tlevel.player.syncedMeleeTarget = undefined;\n\t\t\tlevel.player allowLean( true );\n\t\t\tlevel.player freezeControls( false );\n\t\t\tlevel.player.attacked_by_dog = undefined;\n\t\t\tsetdvar( \"coop_dog_seq0\", \"down\" );\n\t\t\tself.inSeq = undefined;\n\t\t\tlevel.player_view delete();\n\t\t\treturn;\n\t\t}\n\t\tself clearanim( %player_view_dog_knockdown, 0.1 );" },
			{ "animscripts/dog_combat.gsc", "self.melee_able_timer = gettime();",
				"self.melee_able_timer = gettime();\n\tsetdvar( \"coop_dog_window0\", \"open\" ); // QA trace" },
			{ "animscripts/dog_init.gsc", "if ( isdefined( self.enemy ) && self.enemy == level.player )",
				"if ( isdefined( self.enemy ) && isplayer( self.enemy ) )" },
			// stealth (maps/_coop_stealth.gsc): both players under the same detection rules as the host
			{ "maps/_stealth_logic.gsc", "return level.player getstance();",
				"return self getstance();" },
			{ "maps/_stealth_logic.gsc", "if( other == level.player ||",
				"if( isplayer( other ) ||" },
			{ "maps/_stealth_logic.gsc", "enemy = level.player;",
				"enemy = maps\\_coop_stealth::coop_nearest( self.origin );" },
			{ "maps/_stealth_behavior.gsc", "self.favoriteenemy = level.player;",
				"self.favoriteenemy = maps\\_coop_stealth::coop_nearest( self.origin );", true },
			{ "maps/_stealth_behavior.gsc", "target = level.player;",
				"target = maps\\_coop_stealth::coop_nearest( self.origin );" },
			{ "maps/blackout_code.gsc", "level.player thread stealth_ai();",
				"maps\\_coop_stealth::coop_stealth_players();" },
			{ "maps/icbm.gsc", "level.player thread stealth_ai();",
				"maps\\_coop_stealth::coop_stealth_players();" },
			{ "maps/scoutsniper.gsc", "level.player thread stealth_ai();",
				"maps\\_coop_stealth::coop_stealth_players();" },
			{ "maps/blackout_code.gsc", "level.player._stealth_move_detection_cap = 100;",
				"maps\\_coop_stealth::coop_detection_cap( 100 );" },
			{ "maps/scoutsniper.gsc", "level.player stealth_friendly_movespeed_scale_set(",
				"maps\\_coop_stealth::coop_movespeed_scale_set(", true },
			{ "maps/scoutsniper.gsc", "level.player stealth_friendly_movespeed_scale_default()",
				"maps\\_coop_stealth::coop_movespeed_scale_default()", true },
			{ "maps/scoutsniper_code.gsc", "level.player stealth_friendly_movespeed_scale_set(",
				"maps\\_coop_stealth::coop_movespeed_scale_set(", true },
			{ "maps/scoutsniper_code.gsc", "level.player stealth_friendly_movespeed_scale_default()",
				"maps\\_coop_stealth::coop_movespeed_scale_default()", true },
			{ "maps/scoutsniper.gsc", "level.player._stealth_move_detection_cap = 0;",
				"maps\\_coop_stealth::coop_detection_cap( 0 );" },
			{ "maps/scoutsniper.gsc", "level.player._stealth_move_detection_cap = undefined;",
				"maps\\_coop_stealth::coop_detection_cap( undefined );" },
			{ "maps/scoutsniper.gsc", "trig = getent( \"graveyard_inside_church_trig\", \"targetname\" );",
				"if ( isdefined( level.players ) && level.players.size > 1 )\n\t{\n\t\tself maps\\_coop_stealth::coop_hind_spot_enemy();\n\t\treturn;\n\t}\n\ttrig = getent( \"graveyard_inside_church_trig\", \"targetname\" );" },
			{ "maps/scoutsniper.gsc", "level.player thread player_noprone_water();",
				"if ( isdefined( level.players ) )\n\t{\n\t\tfor ( coop_i = 0; coop_i < level.players.size; coop_i++ )\n\t\t\tlevel.players[ coop_i ] thread player_noprone_water();\n\t}\n\telse\n\t\tlevel.player thread player_noprone_water();" },
			// scoutsniper player_noprone_water runs on each player (threaded per player above): its body on self
			{ "maps/scoutsniper_code.gsc", "level.player allowprone( false );",
				"self allowprone( false );" },
			{ "maps/scoutsniper_code.gsc", "while( level.player istouching( water ) )",
				"while( self istouching( water ) )" },
			{ "maps/scoutsniper_code.gsc", "level.player allowprone( true );",
				"self allowprone( true );" },
			{ "maps/scoutsniper_code.gsc", "distancesquared( level.player.origin, level.price.origin )",
				"distancesquared( maps\\_coop_stealth::coop_nearest( level.price.origin ).origin, level.price.origin )", true },
			// QA helpers of the co-op training level (dvars only: idle unless a test sets coop_qa_kh)
			{ "maps/killhouse.gsc", "thread clear_hints_on_mission_fail();",
				"thread clear_hints_on_mission_fail();\n"
				"\tif ( isdefined( level.players ) && level.players.size > 1 )\n"
				"\t\tthread maps\\_coop_killhouse::coop_kh_qa();" },
			{ "maps/killhouse.gsc", "level.player UploadTime( 19, final_time );",
				"if ( !isdefined( level.players ) || level.player == level.players[ 0 ] )\n"
				"\t\t\t\tlevel.player UploadTime( 19, final_time );" },
		};

		// The mod's own scripts: cod4coop/scripts/<name> in the game folder (e.g. maps/_coop.gsc), served before the fastfiles.
		std::unordered_map<std::string, std::unique_ptr<Patched>> ownScripts;

		const RawFile* OwnScript(const char* name)
		{
			auto it = ownScripts.find(name);
			if (it != ownScripts.end())
				return it->second ? &it->second->raw : nullptr;
			std::ifstream f(std::string("cod4coop/scripts/") + name, std::ios::binary);
			if (!f)
			{
				ownScripts.emplace(name, nullptr);
				return nullptr;
			}
			auto p = std::make_unique<Patched>();
			p->name = name;
			p->text.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
			p->raw = RawFile{ p->name.c_str(), static_cast<int>(p->text.size()), p->text.c_str() };
			Coop::Log("own script %s (%zu bytes)", name, p->text.size());
			const RawFile* r = &p->raw;
			ownScripts.emplace(name, std::move(p));
			return r;
		}

		int ApplyTextPatches(const char* name, std::string& text)
		{
			int n = 0;
			for (const auto& p : textPatches)
			{
				if (std::strcmp(p.file, name))
					continue;
				const size_t at = text.find(p.anchor);
				if (p.all && at != std::string::npos)
				{
					for (size_t pos = at; pos != std::string::npos; pos = text.find(p.anchor, pos + std::strlen(p.replacement)))
						text.replace(pos, std::strlen(p.anchor), p.replacement);
					n++;
					continue;
				}
				if (at == std::string::npos || text.find(p.anchor, at + 1) != std::string::npos)
				{
					Coop::Log("script patch %s: anchor \"%s\" %s, patch NOT applied", name, p.anchor, at == std::string::npos ? "not found" : "found twice");
					continue;
				}
				text.replace(at, std::strlen(p.anchor), p.replacement);
				n++;
			}
			return n;
		}

		int CountFreeVars(DWORD base);

		Game::XAssetHeader __cdecl FindScriptRawfile(Game::XAssetType type, const char* name)
		{
			// QA: COD4COOP_SCRVARS=1 logs the script VM's free variables at each script load (the compile's peak use)
			{
				char on[4] = {};
				if (name && GetEnvironmentVariableA("COD4COOP_SCRVARS", on, sizeof(on)) && on[0] == '1')
					Coop::Log("scrvars at %s: parent %d child %d", name, CountFreeVars(0x10E4990), CountFreeVars(0x11649A0));
			}
			// co-op saves apart from the profile's own (Coop::SetSaveFolder), decided with the scripts, before the level's first save
			Coop::SetSaveFolder(Coop::LoadingTwoPlayers());
			if (!Coop::LoadingTwoPlayers())
			{
				static int logged = -1;
				if (logged != 0)
				{
					logged = 0;
					Coop::Log("scripts: one player: the game's own scripts (no co-op patches)");
				}
				return Game::DB_FindXAssetHeader(type, name);
			}
			if (name)
			{
				if (const RawFile* own = OwnScript(name))
				{
					Game::XAssetHeader h;
					h.data = const_cast<RawFile*>(own);
					return h;
				}
			}
			Game::XAssetHeader header = Game::DB_FindXAssetHeader(type, name);
			if (!header.data || !name)
				return header;
			// QA bisection: COD4COOP_NOPATCH=<part>[,<part>...]: the scripts whose names contain a part get only the getent(player)
			// patch (without it two players stop every level at the first getent)
			bool onlyGetEnt = false;
			{
				char skip[512] = {};
				if (GetEnvironmentVariableA("COD4COOP_NOPATCH", skip, sizeof(skip)) && skip[0])
				{
					std::istringstream parts(skip);
					std::string part;
					while (std::getline(parts, part, ','))
					{
						if (!part.empty() && std::strstr(name, part.c_str()))
							onlyGetEnt = true;
					}
				}
			}
			auto it = cache.find(name);
			if (it != cache.end())
			{
				if (it->second)
					header.data = &it->second->raw;
				return header;
			}

			const auto* raw = static_cast<const RawFile*>(header.data);
			std::string text(raw->buffer ? raw->buffer : "");
			const int n = PatchGetEntPlayer(text);
			// before the text patches: their replacements may hold player-1-only checks on purpose (killhouse station one)
			const int a = onlyGetEnt ? 0 : PatchAttackerChecks(name, text);
			const int b = onlyGetEnt ? 0 : PatchThreatBiasGroups(text);
			const int d = onlyGetEnt ? 0 : PatchDevScripts(text);
			const int t = onlyGetEnt ? 0 : ApplyTextPatches(name, text);
			if (onlyGetEnt)
				Coop::Log("script %s: only the getent(player) patch (COD4COOP_NOPATCH)", name);
			if (!n && !a && !b && !d && !t)
			{
				cache.emplace(name, nullptr);
				return header;
			}
			auto p = std::make_unique<Patched>();
			p->name = name;
			p->text = std::move(text);
			p->raw = RawFile{ p->name.c_str(), static_cast<int>(p->text.size()), p->text.c_str() };
			Coop::Log("script patch %s: %d getent(player) -> getentarray(player)[0], %d attacker check(s) -> isplayer, %d threat bias "
				"group(s) for every player, %d developer script(s) -> stub, %d text patch(es)", name, n, a, b, d, t);
			// QA: the patched text in cod4coop/patched/<name> when COD4COOP_DUMP is set
			char dump[8] = {};
			if (GetEnvironmentVariableA("COD4COOP_DUMP", dump, sizeof(dump)) && dump[0] == '1')
			{
				std::string out = std::string("cod4coop/patched/") + name;
				std::filesystem::create_directories(std::filesystem::path(out).parent_path());
				std::ofstream(out, std::ios::binary) << p->text;
			}
			header.data = &p->raw;
			cache.emplace(name, std::move(p));
			return header;
		}
	}

	// Free entries of the script VM's two variable pools ("exceeded maximum number of script variables": the allocators at
	// 0x54E940 for the parent pool, entries of 16 bytes at 0x10E4990, and 0x54EA10 for the child pool at 0x11649A0). Each pool
	// keeps a free list: the head is the next-free field (+4) of entry 0; an entry's first ushort maps it to the entry that holds
	// its next-free field; 0 ends the list (the allocator fails when the head is 0).
	namespace
	{
		int CountFreeVars(DWORD base);
	}

	static int CountFree(DWORD base)
	{
		int n = 0;
		std::uint16_t idx = *reinterpret_cast<std::uint16_t*>(base + 4);
		while (idx && n < 70000)
		{
			n++;
			const std::uint16_t map = *reinterpret_cast<std::uint16_t*>(base + idx * 16);
			idx = *reinterpret_cast<std::uint16_t*>(base + 4 + map * 16);
		}
		return n;
	}

	void CoopScripts::Install()
	{
		Utils::Hook(0x54A653, FindScriptRawfile, HOOK_CALL).install()->quick();

		// QA: how close a level is to the script VM's variable limits (sniperescape in co-op stopped loading on them)
		Command::Add("coop_scrvars", []
		{
			Coop::Log("script variables free: parent %d of 32767, child %d of 65535", CountFree(0x10E4990), CountFree(0x11649A0));
		});
	}

	namespace
	{
		int CountFreeVars(DWORD base)
		{
			return CountFree(base);
		}
	}
}
