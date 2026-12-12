// Helpers shared by the co-op patches of many levels.


// level.player playLocalSound( alias ) for every other player too. A local sound is an event in that player's playerState,
// which only his own PC plays, so each PC hears it once. For radio and level-wide events (ac130 / bog_b playAliasOverRadio,
// airlift nuke, airplane seatbelt and final explosion); not for one player's own beeps (javelin / stinger locks).
local_sound_partners( alias )
{
	if ( !isdefined( level.players ) )
		return;
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] playlocalsound( alias );
}

// _utility's view lerps (lerp_player_view_to_tag / _position, their _oldstyle and _and_hit_geo forms) for any player: the
// same steps with "player" in place of level.player. The scene modules use them to put player 2 on his own rig the way the
// level puts player 1 on his. self = the entity whose tag is used.
lerp_view_to_tag( player, tag, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc )
{
	self lerp_view_to_tag_internal( player, tag, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc, false );
}

lerp_view_to_tag_and_hit_geo( player, tag, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc )
{
	self lerp_view_to_tag_internal( player, tag, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc, true );
}

lerp_view_to_tag_internal( player, tag, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc, hit_geo )
{
	if ( isdefined( self.first_frame_time ) && self.first_frame_time == gettime() )
		wait( 0.10 ); // a model put in its first frame this frame has its tags in place one server frame later
	origin = self gettagorigin( tag );
	angles = self gettagangles( tag );
	lerp_view_to_position( player, origin, angles, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc, hit_geo );
	if ( hit_geo )
		return;
	player playerlinkto( self, tag, fraction, right_arc, left_arc, top_arc, bottom_arc, false );
}

lerp_view_to_position( player, origin, angles, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc, hit_geo )
{
	linker = spawn( "script_origin", ( 0, 0, 0 ) );
	linker.origin = player.origin;
	linker.angles = player getplayerangles();
	if ( isdefined( hit_geo ) )
		player playerlinkto( linker, "", fraction, right_arc, left_arc, top_arc, bottom_arc, hit_geo );
	else if ( isdefined( right_arc ) )
		player playerlinkto( linker, "", fraction, right_arc, left_arc, top_arc, bottom_arc );
	else if ( isdefined( fraction ) )
		player playerlinkto( linker, "", fraction );
	else
		player playerlinkto( linker );
	linker moveto( origin, lerptime, lerptime * 0.25 );
	linker rotateto( angles, lerptime, lerptime * 0.25 );
	wait( lerptime );
	linker delete();
}

lerp_view_to_tag_oldstyle( player, tag, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc )
{
	if ( isdefined( self.first_frame_time ) && self.first_frame_time == gettime() )
		wait( 0.10 );
	origin = self gettagorigin( tag );
	angles = self gettagangles( tag );
	lerp_view_to_position_oldstyle( player, origin, angles, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc, true );
	player playerlinktodelta( self, tag, fraction, right_arc, left_arc, top_arc, bottom_arc, false );
}

lerp_view_to_position_oldstyle( player, origin, angles, lerptime, fraction, right_arc, left_arc, top_arc, bottom_arc, hit_geo )
{
	linker = spawn( "script_origin", ( 0, 0, 0 ) );
	linker.origin = player_feet_from_view( player );
	linker.angles = player getplayerangles();
	if ( isdefined( hit_geo ) )
		player playerlinktodelta( linker, "", fraction, right_arc, left_arc, top_arc, bottom_arc, hit_geo );
	else if ( isdefined( right_arc ) )
		player playerlinktodelta( linker, "", fraction, right_arc, left_arc, top_arc, bottom_arc );
	else if ( isdefined( fraction ) )
		player playerlinktodelta( linker, "", fraction );
	else
		player playerlinktodelta( linker );
	linker moveto( origin, lerptime, lerptime * 0.25 );
	linker rotateto( angles, lerptime, lerptime * 0.25 );
	wait( lerptime );
	linker delete();
}

// _utility get_player_feet_from_view for any player
player_feet_from_view( player )
{
	tagorigin = player.origin;
	upvec = anglestoup( player getplayerangles() );
	height = player getplayerviewheight();
	player_eye = tagorigin + ( 0, 0, height );
	player_eye_fake = tagorigin + maps\_utility::vector_multiply( upvec, height );
	return tagorigin + ( player_eye - player_eye_fake );
}

// A gate that closes once the level's AI are inside (War Room blast door, elevator): it also waits for every living player
// inside the trigger. Safety net after wait_s seconds of waiting: a player still outside is put on a free spot beside
// near_ent, so nobody is shut out (MW2 rule: waits for both always have a timeout). Called in the gate's own loop.
players_in_or_brought( trigger, near_ent, wait_s )
{
	if ( !isdefined( level.players ) || level.players.size < 2 )
		return true;
	if ( all_players_touching( trigger ) )
	{
		trigger.coop_wait_start = undefined;
		return true;
	}
	if ( !isdefined( trigger.coop_wait_start ) )
		trigger.coop_wait_start = gettime();
	if ( gettime() - trigger.coop_wait_start < wait_s * 1000 )
		return false;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || p istouching( trigger ) )
			continue;
		spot = undefined;
		if ( isdefined( near_ent ) )
			spot = coopspotnear( near_ent.origin, near_ent.angles[ 1 ] );
		if ( isdefined( spot ) )
		{
			p setorigin( spot );
			setdvar( "coop_gate_brought" + i, int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) );
		}
	}
	trigger.coop_wait_start = undefined;
	return true;
}

all_players_touching( trigger )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && !( level.players[ i ] istouching( trigger ) ) )
			return false;
	}
	return true;
}

// _c4.gsc: the player holding the detonator of a C4 target (who planted its last charge), else level.player
c4_detonator_of( c4_target )
{
	if ( isdefined( c4_target ) && isdefined( c4_target.coop_detonator ) )
		return c4_target.coop_detonator;
	return level.player;
}

// _c4.gsc handle_detonation in a session (self = the player holding the detonator): his "detonate". Where a level module gave
// the target a safe radius (c4_target.coop_safe_radius: The Bog's ZPU, whose own blast kills), a press while another living
// player is inside it does nothing (press again once he is out); his own risk stays as in the game.
c4_wait_detonate( c4_target )
{
	setdvar( "coop_qa_c4armed", self getentitynumber() ); // (QA)
	for ( ;; )
	{
		self waittill( "detonate" );
		if ( !isdefined( c4_target.coop_safe_radius ) || !c4_partner_inside( c4_target, self ) )
			return;
		if ( !isdefined( level.coop_c4_blocked ) )
			level.coop_c4_blocked = 0;
		level.coop_c4_blocked++;
		setdvar( "coop_qa_c4blocked", level.coop_c4_blocked ); // (QA)
	}
}

c4_partner_inside( c4_target, detonator )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p != detonator && isalive( p ) && distance( p.origin, c4_target.origin ) <= c4_target.coop_safe_radius )
			return true;
	}
	return false;
}

// _utility radio_dialogue plays the line with play_sound_on_tag on level.player_radio_emitter (linked to level.player), and
// play_sound_on_tag plays it on a new script_origin it spawns for the line: the partner's PC heard that one too (twice with his
// own copy, run radio3). radio_line replaces that call in a session: player 1's line is play_sound_on_tag( alias, undefined,
// true ) with its script_origin kept out of the other PCs' snapshots (coopshowonlyto 0), and every other player hears the line
// from his own emitter, seen by his PC only. One line, one subtitle per PC. self = level.player_radio_emitter.
radio_line( alias )
{
	radio_partners( alias );
	org = spawn( "script_origin", ( 0, 0, 0 ) );
	org endon( "death" );
	thread maps\_utility::delete_on_death_wait_sound( org, "sounddone" );
	org.origin = self.origin;
	org.angles = self.angles;
	org linkto( self );
	org coopshowonlyto( 0 );
	org playsound( alias, "sounddone" );
	// ends_on_death: the line stops if the emitter goes (radio_dialogue_stop)
	maps\_utility_code::wait_for_sounddone_or_death( org );
	org stopsounds();
	wait( 0.05 ); // stopsounds does not work on an entity deleted in the same frame
	org delete();
}

// each other player's radio emitter, linked to him and seen only by his PC (coopshowonlyto is cleared at level start, and a
// save load restores the entities without it: set again before every line)
radio_partners( alias )
{
	if ( !isdefined( level.players ) || level.players.size < 2 )
		return;
	if ( !isdefined( level.coop_radio_emitters ) )
		level.coop_radio_emitters = [];
	for ( i = 1; i < level.players.size; i++ )
	{
		e = level.coop_radio_emitters[ i ];
		if ( !isdefined( e ) )
		{
			e = spawn( "script_origin", ( 0, 0, 0 ) );
			e linkto( level.players[ i ], "", ( 0, 0, 0 ), ( 0, 0, 0 ) );
			level.coop_radio_emitters[ i ] = e;
		}
		e coopshowonlyto( i );
		e playsound( alias );
	}
}

radio_partners_stop()
{
	if ( !isdefined( level.coop_radio_emitters ) )
		return;
	keys = getarraykeys( level.coop_radio_emitters );
	for ( i = 0; i < keys.size; i++ )
	{
		if ( isdefined( level.coop_radio_emitters[ keys[ i ] ] ) )
			level.coop_radio_emitters[ keys[ i ] ] delete();
	}
	level.coop_radio_emitters = undefined;
}

// level.player setthreatbiasgroup( group ) in the game's scripts (11 levels: "player", "oblivious", "allies", ...) for every
// player (CoopScripts.cpp PatchThreatBiasGroups): the threat relations a level sets between AI groups and "the player" hold for
// player 2 too (he was in no group: AI that ignore or hunt the player group treated him like any ally)
players_setthreatbiasgroup( group )
{
	if ( !isdefined( level.players ) )
	{
		level.player setthreatbiasgroup( group );
		return;
	}
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] setthreatbiasgroup( group );
}

// every player threads func, a level's function written for level.player whose body uses self (scoutsniper's
// player_noprone_water)
players_thread( func )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread [[ func ]]();
}

// "level.player.ignoreme = <value>" in a level's script (War Pig: its first 6 s and the dark building before the T-72): every
// player. A downed player keeps the last stand's own value; get_up (_coop.gsc) gives him level.coop_players_ignoreme.
players_ignoreme( value )
{
	level.coop_players_ignoreme = value;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !isdefined( level.players[ i ].coop_isdown ) )
			level.players[ i ].ignoreme = value;
	}
	setdvar( "coop_qa_ignoreme", value + " " + gettime() ); // (QA)
}

// a developer start point that moves level.player (setorigin): the other players on free spots beside him, facing his way
partners_beside_player1()
{
	if ( !isdefined( level.players ) )
		return;
	angles = level.player getplayerangles();
	for ( i = 1; i < level.players.size; i++ )
	{
		spot = coopspotnear( level.player.origin, angles[ 1 ] );
		if ( !isdefined( spot ) )
			continue;
		level.players[ i ] setorigin( spot );
		level.players[ i ] setplayerangles( angles );
		setdvar( "coop_qa_start", int( distance( spot, level.player.origin ) ) ); // (QA)
	}
}

// _helicopter_globals getEnemyTarget: every living player added to a target list (the game added level.player)
add_players( list )
{
	if ( !isdefined( level.players ) )
	{
		list[ list.size ] = level.player;
		return list;
	}
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) )
			list[ list.size ] = level.players[ i ];
	}
	return list;
}

// "level.player SetActionSlot( ... )" in _loadout.gsc and _nightvision.gsc: every player. Player 2 had no night vision, C4 or
// claymore slot in any level (nothing gave him one; SetActionSlot only needs a valid weapon name, not the weapon in hand, KisakCOD
// PlayerCmd_SetActionSlot). (_nightvision's main can run before _load's players_init: the players by class then.)
players_actionslot( slot, kind, weapon )
{
	players = level.players;
	if ( !isdefined( players ) )
		players = getentarray( "player", "classname" );
	for ( i = 0; i < players.size; i++ )
	{
		if ( isdefined( weapon ) )
			players[ i ] SetActionSlot( slot, kind, weapon );
		else
			players[ i ] SetActionSlot( slot, kind );
	}
}

// every player (a level's main can run before _load's players_init: the players by class then)
all_players()
{
	if ( isdefined( level.players ) )
		return level.players;
	return getentarray( "player", "classname" );
}

// ---- zones that set and clear a level's flag (_load.gsc) ----
// other walks into a zone that clears the flag: is another player in one that sets it?
flag_held( flag, other )
{
	if ( !isdefined( other ) || !isplayer( other ) || !isdefined( level.players ) )
		return false;
	if ( !isdefined( level.coop_flag_zones ) )
		level.coop_flag_zones = [];
	if ( !isdefined( level.coop_flag_zones[ flag ] ) )
	{
		zones = [];
		list = getentarray( "flag_set", "targetname" );
		for ( i = 0; i < list.size; i++ )
		{
			if ( list[ i ] maps\_utility::get_trigger_flag() == flag )
				zones[ zones.size ] = list[ i ];
		}
		level.coop_flag_zones[ flag ] = zones;
	}
	zones = level.coop_flag_zones[ flag ];
	for ( i = 0; i < zones.size; i++ )
	{
		for ( k = 0; isdefined( zones[ i ] ) && k < level.players.size; k++ )
		{
			p = level.players[ k ];
			if ( p != other && isalive( p ) && p istouching( zones[ i ] ) )
				return true;
		}
	}
	return false;
}

// a player came into this zone, and one of them is still in it
zone_held( zone, other )
{
	return isdefined( other ) && isplayer( other ) && any_touching( zone );
}

// a living player in this zone (undefined: none)
player_touching( zone )
{
	players = all_players();
	for ( i = 0; i < players.size; i++ )
	{
		if ( isalive( players[ i ] ) && players[ i ] istouching( zone ) )
			return players[ i ];
	}
	return undefined;
}

any_touching( zone )
{
	return isdefined( player_touching( zone ) );
}

// ---- zones that fight over one shared state (12 December audit) ----
// In single player one player stands in one zone at a time. Two players can stand in two zones that set the same state to
// different values (a vision, a fog, the minimap, which effects run, the friendlies' orders): each zone fired every frame, the
// state changed twice a frame and everything behind it ran again (Crew Expendable's effects: "G_Spawn: no free entities").
// The rule everywhere: a zone takes the state over only when no other living player stands in a zone that gave the state now
// in force, so the last player to leave it decides. coop_qa_nohold 1 turns the rule off (QA: the game's way, for a before run).

// QA: a zone changed the state (coop_qa_cmd zoneswitches)
zone_switched()
{
	if ( !isdefined( level.coop_zone_switches ) )
		level.coop_zone_switches = 0;
	level.coop_zone_switches++;
}

// a living player other than "other" stands in this zone
held_by_other( zone, other )
{
	if ( !isdefined( zone ) || !isdefined( other ) || !isplayer( other ) || getdvar( "coop_qa_nohold" ) == "1" )
		return false;
	players = all_players();
	for ( i = 0; i < players.size; i++ )
	{
		p = players[ i ];
		if ( p != other && isalive( p ) && p istouching( zone ) )
			return true;
	}
	return false;
}

// any living player in any of these zones
any_touching_any( zones )
{
	for ( i = 0; i < zones.size; i++ )
	{
		if ( isdefined( zones[ i ] ) && any_touching( zones[ i ] ) )
			return true;
	}
	return false;
}

// two zones that take turns (The Bog's and Scout Sniper's fog): wait until a player fires "zone" while no other player stands in
// "now_zone", the zone whose state is in force
zone_wait_free( zone, now_zone )
{
	for ( ;; )
	{
		zone waittill( "trigger", other );
		if ( !held_by_other( now_zone, other ) )
		{
			zone_switched();
			return other;
		}
	}
}

// zones each give a state (zone.coop_key); "other" fired one that gives "mine" while "now" is in force: is another player in a
// zone that gives "now"?
zone_state_held( zones, now, mine, other )
{
	if ( !isdefined( now ) || ( isdefined( mine ) && now == mine ) )
		return false;
	for ( i = 0; i < zones.size; i++ )
	{
		z = zones[ i ];
		if ( isdefined( z ) && isdefined( z.coop_key ) && z.coop_key == now && held_by_other( z, other ) )
			return true;
	}
	return false;
}

// _colors.gsc trigger_issues_orders: a color trigger sends the friendlies (or enemies) of each of its colors to its nodes. In
// single player the player in one trigger sent the same order every frame (dropped as the order already in force). A player in
// a trigger of "b1" and the other in one of "b2": blue went from b1 to b2 and back every frame, the soldiers never got
// anywhere. A color's order now changes only when no other player stands in a trigger that gave the order in force; the
// trigger's other colors still go through.
color_trigger_orders( color_team, team )
{
	array = maps\_colors::get_colorcodes_from_trigger( color_team, team );
	colorCodes = array[ "colorCodes" ];
	colorCodesByColorIndex = array[ "colorCodesByColorIndex" ];
	colors = array[ "colors" ];

	if ( !isdefined( self.coop_color ) )
		self.coop_color = [];
	self.coop_color[ team ] = colorCodesByColorIndex;
	if ( !isdefined( level.coop_color_triggers ) )
		level.coop_color_triggers = [];
	if ( !isdefined( level.coop_color_triggers[ team ] ) )
		level.coop_color_triggers[ team ] = [];
	level.coop_color_triggers[ team ][ level.coop_color_triggers[ team ].size ] = self;
	if ( !isdefined( level.coop_color_orders ) )
		level.coop_color_orders = 0;

	for ( ;; )
	{
		self waittill( "trigger", other );

		if ( isdefined( self.activated_color_trigger ) )
		{
			// activated by an activate_trigger() call, so the orders went out already (as the game)
			self.activated_color_trigger = undefined;
			continue;
		}

		codes = [];
		cols = [];
		for ( i = 0; i < colors.size; i++ )
		{
			if ( color_held( team, colors[ i ], colorCodes[ i ], self, other ) )
				continue;
			codes[ codes.size ] = colorCodes[ i ];
			cols[ cols.size ] = colors[ i ];
			now = level.currentColorForced[ team ][ colors[ i ] ];
			if ( !isdefined( now ) || now != colorCodes[ i ] )
				level.coop_color_orders++;	// QA: orders that change something (coop_qa_cmd colorpair)
		}
		if ( cols.size )
			maps\_colors::activate_color_trigger_internal( codes, cols, team, colorCodesByColorIndex );
	}
}

// is another living player in a color trigger (not this one) that gave this color's order now in force?
color_held( team, color, code, zone, other )
{
	now = level.currentColorForced[ team ][ color ];
	if ( !isdefined( now ) || now == code )
		return false;
	list = level.coop_color_triggers[ team ];
	for ( i = 0; i < list.size; i++ )
	{
		t = list[ i ];
		if ( !isdefined( t ) || t == zone )
			continue;
		cc = t.coop_color[ team ];
		if ( !isdefined( cc ) || !isdefined( cc[ color ] ) || cc[ color ] != now )
			continue;
		if ( held_by_other( t, other ) )
			return true;
	}
	return false;
}

// _load.gsc friendly_respawn_trigger / friendly_respawn_clear (The Sins of the Father, The Bog, War Pig, Charlie Don't Surf,
// Blackout, Ultimatum): a zone that lets dead friendlies come back at once from its spawner, and a zone that stops it, both
// every half second while a player stands in them. A player in each (or in two of the first kind) changed it every half second.
friendly_respawn_trigger( trigger )
{
	spawners = getentarray( trigger.target, "targetname" );
	spawner = spawners[ 0 ];
	spawners = undefined;

	spawner endon( "death" );

	for ( ;; )
	{
		trigger waittill( "trigger", other );
		if ( !respawn_zone_held( trigger, other ) )
		{
			if ( !isdefined( level.coop_respawn_zone ) || level.coop_respawn_zone != trigger )
				zone_switched();
			level.coop_respawn_zone = trigger;
			level.respawn_spawner = spawner;
			common_scripts\utility::flag_set( "respawn_friendlies" );
		}
		wait( 0.5 );
	}
}

friendly_respawn_clear( trigger )
{
	for ( ;; )
	{
		trigger waittill( "trigger", other );
		if ( !respawn_zone_held( trigger, other ) )
		{
			if ( !isdefined( level.coop_respawn_zone ) || level.coop_respawn_zone != trigger )
				zone_switched();
			level.coop_respawn_zone = trigger;
			common_scripts\utility::flag_clear( "respawn_friendlies" );
		}
		wait( 0.5 );
	}
}

// the zone of either kind that had the last say: is another player in it?
respawn_zone_held( trigger, other )
{
	return isdefined( level.coop_respawn_zone ) && level.coop_respawn_zone != trigger && held_by_other( level.coop_respawn_zone, other );
}

// nothing solid between a living player's eyes and this point
any_player_sees( point )
{
	players = all_players();
	for ( i = 0; i < players.size; i++ )
	{
		if ( isalive( players[ i ] ) && bullettracepassed( players[ i ] geteye(), point, false, undefined ) )
			return true;
	}
	return false;
}

// self (an AI) sees a living player
sees_any_player()
{
	players = all_players();
	for ( i = 0; i < players.size; i++ )
	{
		if ( isalive( players[ i ] ) && self cansee( players[ i ] ) )
			return true;
	}
	return false;
}

// ---- night vision (_nightvision.gsc, animscripts\shared.gsc) ----
// Each player has his own goggles. The friendlies' lasers and reflectors are in the world, so they are lit from the first
// player's goggles on to the last player's off ("nightvision_on" the same: The Bog's tutorial waits for it). beacon and effects_off
// are _nightvision's own functions (few levels have that script, so this one cannot name it).
players_nightvision( beacon, effects_off )
{
	players = all_players();
	for ( i = 0; i < players.size; i++ )
		players[ i ] thread nightvision_goggles( beacon, effects_off );
}

nightvision_goggles( beacon, effects_off )
{
	self endon( "death" );
	while ( true )
	{
		self waittill( "night_vision_on" );
		self.nightVision_Started = true;
		wait 1; // down over the eyes
		lit = any_nightvision();
		self.nightVision_Enabled = true;
		if ( !lit )
		{
			common_scripts\utility::flag_set( "nightvision_on" );
			common_scripts\utility::array_thread( getaiarray( "allies" ), beacon );
			maps\_utility::add_global_spawn_function( "allies", beacon );
		}
		self waittill( "night_vision_off" );
		wait 0.5; // off the eyes
		self.nightVision_Started = undefined;
		self.nightVision_Enabled = undefined;
		self notify( "nightvision_shellshock_off" );
		if ( !any_nightvision() )
		{
			maps\_utility::remove_global_spawn_function( "allies", beacon );
			level notify( "night_vision_off" );
			common_scripts\utility::flag_clear( "nightvision_on" );
			level thread [[ effects_off ]]();
		}
		wait 0.05;
	}
}

any_nightvision()
{
	players = all_players();
	for ( i = 0; i < players.size; i++ )
	{
		if ( isdefined( players[ i ].nightVision_Enabled ) )
			return true;
	}
	return false;
}

any_nightvision_started()
{
	players = all_players();
	for ( i = 0; i < players.size; i++ )
	{
		if ( isdefined( players[ i ].nightVision_Started ) )
			return true;
	}
	return false;
}

// ---- depth of field (_art.gsc) ----
players_ads_dof()
{
	players = all_players();
	for ( i = 0; i < players.size; i++ )
		players[ i ] thread maps\_art::adsDoF();
}

// _art::setdefaultdepthoffield on a player: the level's, with the near blur of a player who lies prone in All Ghillied Up
default_dof()
{
	near = level.dofDefault;
	if ( isdefined( self.coop_dof_near ) )
		near = self.coop_dof_near;
	self setDepthOfField( near[ "nearStart" ], near[ "nearEnd" ], level.dofDefault[ "farStart" ], level.dofDefault[ "farEnd" ], near[ "nearBlur" ], level.dofDefault[ "farBlur" ] );
}

// a line of text on this player's screen for a while (one at a time per player)
hint_for( text, seconds )
{
	self notify( "coop_hint_for" );
	self endon( "coop_hint_for" );
	if ( isdefined( self.coop_hint_for ) )
		self.coop_hint_for destroy();
	self coophudnext();
	h = newHudElem();
	h.x = 0;
	h.y = -80; // above the crosshair: at +70 it covered the game's use prompt (Ultimatum frame, QA d2)
	h.alignX = "center";
	h.alignY = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.fontScale = 1.4;
	h.sort = 10;
	h.foreground = true;
	h.hidewheninmenu = true;
	h settext( text );
	h.alpha = 1;
	self.coop_hint_for = h;
	wait( seconds );
	h fadeovertime( 0.5 );
	h.alpha = 0;
	wait 0.5;
	h destroy();
	self.coop_hint_for = undefined;
}

// jake_tools AI_delete_when_out_of_sight (@replace; All In, Shock and Awe): an AI goes once it is farther than fDist from every
// living player and no player has a clear line to it (the game: player 1's distance and line only: an enemy in front of player 2
// vanished)
AI_delete_when_out_of_sight( aAI_to_delete, fDist )
{
	if ( !isdefined( aAI_to_delete ) )
		return;
	while ( aAI_to_delete.size > 0 )
	{
		wait( 1 );
		keep = [];
		for ( i = 0; i < aAI_to_delete.size; i++ )
		{
			ai = aAI_to_delete[ i ];
			if ( !isdefined( ai ) || !isalive( ai ) )
				continue;
			if ( ai_near_or_seen( ai, fDist ) )
			{
				keep[ keep.size ] = ai;
				continue;
			}
			if ( isdefined( ai.magic_bullet_shield ) )
				ai maps\_utility::stop_magic_bullet_shield();
			ai delete();
		}
		aAI_to_delete = keep;
	}
}

ai_near_or_seen( ai, fDist )
{
	list = level.players;
	if ( !isdefined( list ) )
	{
		list = [];
		list[ 0 ] = level.player;
	}
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( !isalive( p ) )
			continue;
		if ( distance( ai.origin, p.origin ) <= fDist )
			return true;
		if ( bullettracepassed( p geteye(), ai.origin + ( 0, 0, 48 ), false, undefined ) )
			return true;
	}
	return false;
}

// ---- The game's level objects that served level.player only ----

nearest_player( org )
{
	best = level.player;
	if ( !isdefined( level.players ) )
		return best;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isdefined( p.coop_isdown ) || p.health <= 0 )
			continue;
		if ( isdefined( best.coop_isdown ) || best.health <= 0 || distancesquared( p.origin, org ) < distancesquared( best.origin, org ) )
			best = p;
	}
	return best;
}

// maps\_load::ammo_pickup (self: a box of launcher rounds, a rocket, C4 or a claymore lying in the level): for any player who
// carries the weapon and has room for it; player 2 walked over them in vain
ammo_pickup( type )
{
	trig = spawn( "trigger_radius", self.origin, 0, 25, 32 );
	weapon = undefined;
	p = undefined;
	while ( !isdefined( weapon ) )
	{
		trig waittill( "trigger", p );
		if ( isdefined( p ) && isplayer( p ) && !isdefined( p.coop_isdown ) )
			weapon = p ammo_weapon( type );
	}
	p setweaponammostock( weapon, p getweaponammostock( weapon ) + 1 );
	p playlocalsound( "grenade_pickup" );
	setdvar( "coop_qa_ammo", p.coop_index + " " + weapon ); // (QA)
	trig delete();
	self delete();
}

ammo_weapon( type )
{
	names = [];
	if ( type == "grenade_launcher" )
		names = strtok( "m203_m4 m203 gp25 m4m203_silencer_reflex m203_m4_silencer_reflex", " " );
	else if ( type == "rpg" )
		names = strtok( "rpg rpg_player rpg_straight", " " );
	else
		names[ 0 ] = type;
	list = self getweaponslist();
	for ( i = 0; i < list.size; i++ )
	{
		for ( k = 0; k < names.size; k++ )
		{
			if ( list[ i ] == names[ k ] && self getfractionmaxammo( list[ i ] ) < 1 )
				return list[ i ];
		}
	}
	return undefined;
}

// maps\_load::no_prone_think / no_crouch_or_prone_think: each player by where he is (in it player 1 alone was kept up, and by
// whoever had walked in)
no_prone_think( trigger )
{
	trigger stance_limit( false );
}

no_crouch_or_prone_think( trigger )
{
	trigger stance_limit( true );
}

stance_limit( crouch_too )
{
	for ( ;; )
	{
		self waittill( "trigger" );
		kept = [];
		any = true;
		while ( any )
		{
			any = false;
			for ( i = 0; i < level.players.size; i++ )
			{
				p = level.players[ i ];
				inside = p istouching( self );
				if ( inside )
					any = true;
				if ( !inside && !isdefined( kept[ i ] ) )
					continue;
				p allowprone( !inside );
				if ( crouch_too )
					p allowcrouch( !inside );
				kept[ i ] = undefined;
				if ( inside )
					kept[ i ] = true;
			}
			wait 0.05;
		}
	}
}

// a tank that fires by him (maps\_vehicle, self: the tank): its shock for the other players
tank_shock_partners( shock_distance )
{
	if ( !isdefined( level.players ) )
		return;
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		dist = distance( self.origin, p.origin );
		if ( dist > shock_distance || isdefined( p.coop_isdown ) )
			continue;
		if ( isdefined( p.flashendtime ) && p.flashendtime - gettime() > 200 )
			continue;
		p shellshock( level.vehicle_shoot_shock[ self.model ], 4 - 3 * dist / shock_distance );
	}
}

// level.player giveweapon( name ) in a level's script: every player
players_giveweapon( name )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] giveweapon( name );
}
