// Mile High Club (airplane) for two players (plan: stage 3, row 21).
//
// The game ran the level on level.player: the intro view, the start teleports, the cabin roll (ground reference), the move
// speed, the human shield (view rig, USP, heartbeat), the exit-door jump and freefall, the hull-breach death and the timer fail.
// Text patches in airplane.gsc call this module in a session:
// - intro: player 2 looks through the same ceiling hole (bodies hidden: one eye point), then stands beside player 1 on every
//   start (he was left at his spawn, facing a white wall, for the whole level);
// - both views roll with the cabin (the shared level.org_view_roll), both move at the level's speed, both ignored in the
//   stealth intro, the patrollers see either player, the bathroom door waits for both;
// - human shield: the doors open when every player stands at them (the VIP timer keeps running); each player has his own view
//   rig (player 2: 40-48 units beside player 1 or a step back, a clear shot at the terrorist's head past the hostage, chosen
//   once the doors are open) and his own USP; slow motion is shared;
// - exit door: each player jumps by himself (own white flash, wind, freefall view); the bomb timer and the explosion wait for
//   the last one; a player still inside at expiry fails the mission as in the game;
// - the hull-breach jump kills the player who went out (the mission fails as in the game);
// - timer fail: every player frozen, the explosion at every player still inside; the countdown beep and the heartbeat on each
//   player's own PC.

coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

players()
{
	if ( isdefined( level.players ) )
		return level.players;
	list = [];
	list[ 0 ] = level.player;
	return list;
}

is_up( p )
{
	return isalive( p ) && !isdefined( p.coop_isdown );
}

// main (before player_breach_jump): flag triggers whose activator matters, kept with their origins (a trigger_once frees itself)
init()
{
	level.coop_breach_trigs = flag_triggers( "player_breach_jump" );
	level.coop_breach_origin = undefined;
	if ( level.coop_breach_trigs.size )
		level.coop_breach_origin = level.coop_breach_trigs[ 0 ].origin;
	level.coop_shield_trigs = flag_triggers( "player_approach_human_shield" );
	level.coop_shield_doorfx = undefined;
	parts = getentarray( "door_bar", "targetname" );
	for ( i = 0; i < parts.size; i++ )
	{
		if ( isdefined( parts[ i ].script_noteworthy ) && parts[ i ].script_noteworthy == "door_fx" )
			level.coop_shield_doorfx = parts[ i ].origin;
	}
	setdvar( "coop_qa_air_trigs", level.coop_breach_trigs.size + " " + level.coop_shield_trigs.size ); // (QA)
	level thread qa_air();
}

// _load flag_set_trigger: the flag is the trigger's script_flag, else its script_noteworthy
flag_triggers( name )
{
	out = [];
	classes = [];
	classes[ 0 ] = "trigger_multiple";
	classes[ 1 ] = "trigger_once";
	classes[ 2 ] = "trigger_radius";
	for ( c = 0; c < classes.size; c++ )
	{
		list = getentarray( classes[ c ], "classname" );
		for ( i = 0; i < list.size; i++ )
		{
			t = list[ i ];
			if ( ( isdefined( t.script_flag ) && t.script_flag == name ) || ( isdefined( t.script_noteworthy ) && t.script_noteworthy == name ) )
				out[ out.size ] = t;
		}
	}
	return out;
}

touching_any( p, trigs )
{
	if ( !isdefined( trigs ) )
		return false;
	for ( i = 0; i < trigs.size; i++ )
	{
		if ( isdefined( trigs[ i ] ) && p istouching( trigs[ i ] ) )
			return true;
	}
	return false;
}

any_player_touching( vol )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( isalive( list[ i ] ) && list[ i ] istouching( vol ) )
			return true;
	}
	return false;
}

players_ground_ref( ent )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] playerSetGroundReferenceEnt( ent );
}

players_speed( scale )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] SetMoveSpeedScale( scale );
}

// a level-wide beep or breath: each PC hears its own player's local sound once
players_local_sound( alias )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] playlocalsound( alias );
}

players_shellshock( shock, seconds )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] shellshock( shock, seconds, false );
}

// ---- intro ----

// intro_fade_in, right after player 1's linkto( org_pos ): the others on the same spot, linked, frozen, no weapons; one eye
// point, so no player body is drawn
intro_partners_link( org_pos )
{
	if ( !coop_on() )
		return;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ].coop_scene_hide = true;
	angles = level.player getplayerangles();
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p == level.player )
			continue;
		p disableweapons();
		p freezecontrols( true );
		p setorigin( org_pos.origin );
		p setplayerangles( angles );
		p linkto( org_pos );
	}
	setdvar( "coop_qa_air_intro", "linked" ); // (QA)
}

// intro_fade_in under the black, the frame player 1 is unlinked and given his controls back
intro_partners_unlink()
{
	if ( !coop_on() )
		return;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ].coop_scene_hide = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p == level.player )
			continue;
		p unlink();
		p freezecontrols( false );
		p enableweapons();
	}
	setdvar( "coop_qa_air_intro", "unlinked" ); // (QA)
}

// initFriendlies, after player 1 is on his start node (every start): the others on a free spot beside him, facing his way;
// none free: on player 1 (_coop unstack_spawn moves him at 3 s)
place_partners()
{
	if ( !coop_on() )
		return;
	angles = level.player getplayerangles();
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p == level.player )
			continue;
		p unlink();
		spot = coopspotnear( level.player.origin, angles[ 1 ] );
		if ( !isdefined( spot ) )
			spot = level.player.origin;
		p setorigin( spot );
		p setplayerangles( angles );
		setdvar( "coop_qa_air_start" + i, int( distance( spot, level.player.origin ) ) ); // (QA)
	}
}

// ---- human shield ----

// humanshield, before the doors burst: every player at the doors (the VIP timer keeps running)
humanshield_gate()
{
	if ( !coop_on() )
		return;
	setdvar( "coop_qa_shield_gate", "wait" ); // (QA)
	while ( !players_at_shield_doors() )
		wait( 0.05 );
	setdvar( "coop_qa_shield_gate", "open" ); // (QA)
}

// every player up (a downed one is revived first: the scene puts level.player on a rig) and at the doors
players_at_shield_doors()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) )
			continue; // a dead player (spectating) is not waited for
		if ( !is_up( p ) || !at_shield_doors( p ) )
			return false;
	}
	return true;
}

at_shield_doors( p )
{
	if ( touching_any( p, level.coop_shield_trigs ) )
		return true;
	if ( !isdefined( level.coop_shield_doorfx ) )
		return distance( p.origin, level.player.origin ) < 160; // no door entity found: beside player 1
	d = ( p.origin[ 0 ] - level.coop_shield_doorfx[ 0 ], p.origin[ 1 ] - level.coop_shield_doorfx[ 1 ], 0 );
	dz = p.origin[ 2 ] - level.coop_shield_doorfx[ 2 ];
	return length( d ) < 256 && dz < 96 && dz > -96;
}

// humanshield, once the doors are open: every other player turns to the terrorist on his own rig beside player 1. The game
// lerps player 1's view in 0.5 s and frees him when the slow motion starts (0.55 s); the doors swing open for 0.6 s
// (door_open_double), so the spot is chosen after that (QA d10: the left door ends where the spots on the left were) and the
// partner's turn takes 0.25 s (slowed down with the rest)
partner_shield_views( lerptime )
{
	if ( !coop_on() )
		return;
	wait( 0.65 );
	if ( !isdefined( level.terrorist ) || !isalive( level.terrorist ) )
		return;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p != level.player && is_up( p ) )
			p thread partner_shield_view( i, 0.25 );
	}
}

partner_shield_view( idx, lerptime )
{
	head = level.terrorist gettagorigin( "TAG_EYE" );
	spot = shield_spot( head, idx, self );
	if ( !isdefined( spot ) )
	{
		spot = self.origin; // no clear spot beside player 1: his view turns where he stands
		setdvar( "coop_qa_shield_spot" + idx, "own" ); // (QA)
	}
	else
		setdvar( "coop_qa_shield_spot" + idx, int( distance( spot, level.player.origin ) ) ); // (QA)
	eye = spot + ( 0, 0, 60 );
	rig = maps\_utility::spawn_anim_model( "player_view" );
	rig hide();
	rig.origin = spot;
	rig.angles = ( 0, vectortoangles( head - eye )[ 1 ], 0 );
	rig maps\_coop_common::lerp_view_to_tag( self, "tag_player", lerptime, 1, 35, 35, 45, 45 );
	self unlink();
	rig delete();
}

// 44 / 40 / 48 units right or left of player 1 across his line to the terrorist's eye, else a step back on either side: the
// hull fits, no wall from player 1, floor below, not on Price's / Griggs' node, and a clear shot at the terrorist's head past
// the hostage
shield_spot( head, idx, who )
{
	base = level.player.origin;
	yaw = vectortoangles( head - base )[ 1 ];
	right = anglestoright( ( 0, yaw, 0 ) );
	fwd = anglestoforward( ( 0, yaw, 0 ) );
	// ( forward, right ): beside him first; then a step back on either side (QA d5: in front of the doors the cabin is too
	// narrow for 40 units to a side on one of them)
	offs = [];
	offs[ offs.size ] = ( 0, 44, 0 );
	offs[ offs.size ] = ( 0, -44, 0 );
	offs[ offs.size ] = ( 0, 40, 0 );
	offs[ offs.size ] = ( 0, -40, 0 );
	offs[ offs.size ] = ( 0, 48, 0 );
	offs[ offs.size ] = ( 0, -48, 0 );
	offs[ offs.size ] = ( -32, 36, 0 );
	offs[ offs.size ] = ( -32, -36, 0 );
	offs[ offs.size ] = ( -48, 28, 0 );
	offs[ offs.size ] = ( -48, -28, 0 );
	offs[ offs.size ] = ( -64, 24, 0 );
	offs[ offs.size ] = ( -64, -24, 0 );
	nodes = getnodearray( "nodeStart_vip", "targetname" );
	// (QA) the distance and height of the eye, player 1's own shot (ok or what blocks it), then per candidate: w wall from
	// player 1, f no floor, h hull, n an AI node; the shot blocked by W the world, H the hostage, P a player, E an entity
	level.coop_shield_block = "ok";
	shot_clear( base + ( 0, 0, 60 ), head, right, level.player );
	why = int( distance( base, head ) ) + " " + int( head[ 2 ] - base[ 2 ] ) + " p1:" + level.coop_shield_block + " ";
	for ( k = 0; k < offs.size; k++ )
	{
		cand = base + maps\_utility::vector_multiply( fwd, offs[ k ][ 0 ] ) + maps\_utility::vector_multiply( right, offs[ k ][ 1 ] );
		if ( !bullettracepassed( base + ( 0, 0, 30 ), cand + ( 0, 0, 30 ), false, undefined ) )
		{
			why += "w";
			continue;
		}
		floor = bullettrace( cand + ( 0, 0, 16 ), cand + ( 0, 0, -32 ), false, undefined );
		if ( floor[ "fraction" ] >= 1 )
		{
			why += "f";
			continue;
		}
		cand = floor[ "position" ];
		fit = playerphysicstrace( cand + ( 0, 0, 18 ), cand + ( 0, 0, 1 ) );
		if ( distancesquared( fit, cand + ( 0, 0, 1 ) ) > 1 )
		{
			why += "h";
			continue;
		}
		if ( near_actor_node( cand, nodes ) )
		{
			why += "n";
			continue;
		}
		if ( !shot_clear( cand + ( 0, 0, 60 ), head, right, who ) )
		{
			why += level.coop_shield_block;
			continue;
		}
		setdvar( "coop_qa_shield_why" + idx, why + "+" + k ); // (QA)
		return cand;
	}
	setdvar( "coop_qa_shield_why" + idx, why ); // (QA)
	return undefined;
}

near_actor_node( spot, nodes )
{
	for ( i = 0; i < nodes.size; i++ )
	{
		n = nodes[ i ];
		if ( !isdefined( n.script_noteworthy ) || ( n.script_noteworthy != "nodePrice" && n.script_noteworthy != "nodeGrigsby" ) )
			continue;
		if ( distance( ( spot[ 0 ], spot[ 1 ], 0 ), ( n.origin[ 0 ], n.origin[ 1 ], 0 ) ) < 48 )
			return true;
	}
	return false;
}

// a clear line to one of five points of the terrorist's head (his eye, 4 units up, down or to either side): from the front the
// hostage's head covers the eye itself (QA d10: player 1's own line to the eye met the hostage)
shot_clear( eye, head, right, who )
{
	pts = [];
	pts[ 0 ] = head;
	pts[ 1 ] = head + ( 0, 0, 4 );
	pts[ 2 ] = head + maps\_utility::vector_multiply( right, 4 );
	pts[ 3 ] = head - maps\_utility::vector_multiply( right, 4 );
	pts[ 4 ] = head - ( 0, 0, 4 );
	for ( i = 0; i < pts.size; i++ )
	{
		if ( line_to_terrorist( eye, pts[ i ], who ) )
			return true;
	}
	return false;
}

// the line reaches the terrorist (or his eye) past nothing but the VIP doors and the player who is to stand there: the spot is
// chosen 0.1 s into the scene, while the doors still swing open (0.6 s; QA d6: every spot's line met a door), and they are open
// long before anyone can shoot; the player is moved onto the spot (QA d8: the left side's lines met his body where he stood)
line_to_terrorist( from, to, who )
{
	step = maps\_utility::vector_multiply( vectornormalize( to - from ), 2 );
	ignore = level.terrorist;
	for ( n = 0; n < 6; n++ )
	{
		tr = bullettrace( from, to, true, ignore );
		if ( tr[ "fraction" ] >= 1 )
			return true;
		e = tr[ "entity" ];
		if ( !isdefined( e ) )
		{
			level.coop_shield_block = "W"; // (QA) world
			return false;
		}
		if ( e == level.terrorist )
			return true;
		if ( isdefined( who ) && e == who )
		{
			ignore = e;
			from = tr[ "position" ] + step;
			continue;
		}
		if ( !isdefined( e.targetname ) || e.targetname != "door_bar" )
		{
			level.coop_shield_block = "E"; // (QA) another entity
			if ( isdefined( level.hostage ) && e == level.hostage )
				level.coop_shield_block = "H";
			else if ( isplayer( e ) )
				level.coop_shield_block = "P";
			return false;
		}
		ignore = e;
		from = tr[ "position" ] + step;
	}
	return false;
}

// humanshield_player_weapon (@replace): every player loses the weapon in his hands and gets the USP 1 s later
humanshield_player_weapon()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( list[ i ] == level.player || is_up( list[ i ] ) )
			list[ i ] thread swap_to_usp();
	}
}

swap_to_usp()
{
	currentweapon = self getCurrentWeapon();
	self takeweapon( currentweapon );
	wait( 1 );
	self giveweapon( "usp_silencer" );
	self giveMaxAmmo( "usp_silencer" );
	self switchtoWeapon( "usp_silencer" );
	setdvar( "coop_qa_usp" + self getentitynumber(), "1" ); // (QA)
}

// player_hearbeat (@replace): each player's heartbeat on his own PC
player_hearbeat()
{
	level endon( "stop_player_heartbeat" );
	while ( true )
	{
		players_local_sound( "breathing_heartbeat" );
		wait( .5 );
	}
}

// headshot_fx (@replace): the blood along the view of the player who fired
headshot_fx()
{
	shooter = level.player;
	if ( isdefined( level.coop_shield_shooter ) && isplayer( level.coop_shield_shooter ) )
		shooter = level.coop_shield_shooter;
	forward = anglestoforward( shooter.angles );
	start = shooter geteye();
	end = start + maps\_utility::vector_multiply( forward, 5000 );
	trace = bullettrace( start, end, false, undefined );
	playfx( level._effect[ "flesh_hit" ], trace[ "position" ], ( 0, 0, 1 ) );
	playfx( level._effect[ "headshot1" ], trace[ "position" ], ( 0, 0, 1 ) );
	playfx( level._effect[ "headshot1" ], trace[ "position" ], ( -25, 10, -10 ) );
	playfx( level._effect[ "headshot2" ], trace[ "position" ], ( 0, 0, 1 ) );
	playfx( level._effect[ "headshot3" ], trace[ "position" ], ( 0, 0, 1 ) );
	thread maps\_utility::play_sound_in_space( "bullet_large_flesh", shooter.origin );
	thread maps\airplane::suitcase_splatter();
}

// ---- hull breach ----

kill_breach_jumper()
{
	who = breach_jumper();
	setdvar( "coop_qa_breach_jumper", who getentitynumber() ); // (QA)
	who dodamage( who.health + 1000, who.origin );
}

breach_jumper()
{
	if ( !coop_on() )
		return level.player;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( touching_any( level.players[ i ], level.coop_breach_trigs ) )
			return level.players[ i ];
	}
	best = level.player;
	if ( !isdefined( level.coop_breach_origin ) )
		return best;
	bestd = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		d = distancesquared( level.players[ i ].origin, level.coop_breach_origin );
		if ( !isdefined( bestd ) || d < bestd )
		{
			best = level.players[ i ];
			bestd = d;
		}
	}
	return best;
}

// ---- exit door and freefall ----

// players who must jump: every living one (a jumper stays alive in the sky)
jumpers_needed()
{
	n = 0;
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( isalive( list[ i ] ) )
			n++;
	}
	return n;
}

// freefall (@replace): the same steps; each player jumps by himself, the timer and the explosion wait for the last
freefall()
{
	common_scripts\utility::flag_wait( "human_shield_over" );
	thread maps\airplane::friendly_blows_door();
	wait( 1 );
	maps\_utility::musicplaywrapper( "airplane_freefall_prep_music" );
	level thread maps\airplane::timer_logic( 30, &"AIRPLANE_TIME_TILL_EXPLOSION", true );
	thread maps\airplane::bomb_think();
	common_scripts\utility::flag_wait( "exit_door_blown" );
	common_scripts\utility::flag_set( "obj_freefall_given" );
	thread maps\airplane::exit_door_fx();
	level.coop_jumped = 0;
	level.coop_out = 0;
	thread partner_wind_cleanup();
	thread jump_watch( getent( "trig_exit_door", "targetname" ) );
	while ( level.coop_out < jumpers_needed() )
		wait( 0.05 );
	common_scripts\utility::flag_set( "white_done" );
	thread maps\airplane::plane_explodes(); // 1.8 s after the last jumper's teleport, as after player 1's in the game
}

jump_watch( trig )
{
	list = players();
	all = false;
	while ( !all )
	{
		trig waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || isdefined( who.coop_jumped ) || isdefined( who.coop_isdown ) )
			continue;
		who.coop_jumped = true;
		level.coop_jumped++;
		idx = 0;
		for ( i = 0; i < list.size; i++ )
		{
			if ( list[ i ] == who )
				idx = i;
		}
		who thread player_jump( idx );
		if ( level.coop_jumped == 1 )
			thread maps\airplane::freefall_camerashake();
		if ( level.coop_jumped >= jumpers_needed() )
		{
			all = true;
			common_scripts\utility::flag_set( "player_jumped_out" );
			thread maps\airplane::killtimer();
			thread maps\airplane::saveTime();
			AmbientStop( 1 );
		}
	}
}

player_jump( idx )
{
	setdvar( "coop_qa_air_jump" + idx, "1" ); // (QA)
	self thread white_flash_own();
	self disableweapons();
	self.ignoreme = true;
	self thread maps\_utility::play_sound_on_entity( "airplane_jump_whoosh" );
	wait( .5 );
	org = spawn( "script_origin", self.origin + ( 0, 0, 32 ) );
	org linkto( self );
	if ( coop_on() )
		org coopshowonlyto( idx );
	org playLoopSound( "airplane_wind_loop" );
	self.coop_wind = org;
	if ( self == level.player )
		level.player_sound_org = org; // exit_door_fx / plane_explodes stop and delete it
	self waittill( "coop_white_done" );
	start = getent( "org_player_freefall", "targetname" );
	end = getent( start.target, "targetname" );
	self.coop_scene_hide = true; // no standing body in the sky
	self SetPlayerAngles( start.angles );
	self SetOrigin( start.origin );
	level.coop_out++;
	if ( self == level.player )
		maps\_utility::lerp_player_view_to_position( end.origin, end.angles, 4, 1, 1, 1, 1, 1 );
	else
		maps\_coop_common::lerp_view_to_position( self, end.origin, end.angles, 4, 1, 1, 1, 1, 1 );
	self linkto( end );
	setdvar( "coop_qa_air_fall" + idx, "1" ); // (QA)
}

// airplane.gsc white_flash for this player's screen only
white_flash_own()
{
	if ( coop_on() )
		self coophudnext();
	ov = maps\jake_tools::create_overlay_element( "white", 0 ); // its newHudElem is this player's
	ov fadeOverTime( .5 );
	ov.alpha = 1;
	wait( 1 );
	self notify( "coop_white_done" );
	ov fadeOverTime( 1 );
	ov.alpha = 0;
	wait( 1 );
	ov destroy();
}

// the other players' wind loops (player 1's is level.player_sound_org, handled by the game)
partner_wind_cleanup()
{
	common_scripts\utility::flag_wait( "plane_explodes" );
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( list[ i ] != level.player && isdefined( list[ i ].coop_wind ) )
			list[ i ].coop_wind stopLoopSound( "airplane_wind_loop" );
	}
	common_scripts\utility::flag_wait( "cut_to_black" );
	for ( i = 0; i < list.size; i++ )
	{
		if ( list[ i ] != level.player && isdefined( list[ i ].coop_wind ) )
			list[ i ].coop_wind StopSounds();
	}
	wait( .1 );
	for ( i = 0; i < list.size; i++ )
	{
		if ( list[ i ] != level.player && isdefined( list[ i ].coop_wind ) )
			list[ i ].coop_wind delete();
	}
}

// ---- timer fail ----

// mission_failed_out_of_time (@replace): every player frozen; the explosion at every player still in the plane
mission_failed_out_of_time( deadquote )
{
	level.player endon ( "death" );
	level endon ( "kill_timer" );
	level notify ( "mission failed" );
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p freezeControls( true );
		if ( isdefined( p.coop_jumped ) )
			continue;
		playfx( level._effect[ "player_death_explosion" ], p.origin );
		earthquake( 1, 1, p.origin, 100 );
		p thread maps\_utility::play_sound_on_entity( "airplane_final_explosion" );
	}
	musicstop( 1 );
	setDvar( "ui_deadquote", deadquote );
	maps\_utility::missionFailedWrapper();
	level notify ( "kill_timer" );
}

// ---- stealth intro ----

// AI_patroller (@replace): the patrollers see and hear every player
AI_patroller()
{
	self endon ( "death" );
	self thread maps\airplane::AI_patroller_damage();
	self thread maps\airplane::AI_patroller_death();
	level endon ( "enemies_alerted" );
	while ( !common_scripts\utility::flag( "enemies_alerted" ) )
	{
		wait ( 0.05 );
		if ( common_scripts\utility::flag( "enemies_alerted" ) )
			break;
		waittill_any_player_in_range( self.origin, level.sightDetectDistance );
		if ( common_scripts\utility::flag( "enemies_alerted" ) )
			break;
		list = players();
		for ( i = 0; i < list.size; i++ )
		{
			p = list[ i ];
			alert = self CanSee( p );
			if ( !alert && distance( self.origin, p.origin ) <= level.alertDistance )
				alert = bullettracepassed( p getEye(), self.origin + ( 0, 0, 48 ), false, undefined );
			if ( alert && !common_scripts\utility::flag( "enemies_alerted" ) )
				common_scripts\utility::flag_set( "enemies_alerted" );
		}
	}
}

// jake_tools waittill_player_in_range for any player
waittill_any_player_in_range( origin, range )
{
	while ( true )
	{
		list = players();
		for ( i = 0; i < list.size; i++ )
		{
			if ( distance( origin, list[ i ].origin ) <= range )
				return;
		}
		wait .5;
	}
}

// ---- QA (idle unless a test sets coop_qa_air) ----
//   "away <n>"     player n back at the intro's start spot (far from the VIP room)
//   "tpdoors <n>"  player n on a free spot near the human shield's doors
//   "tpshield <n>" player n where the gate counts him at the doors (the first nearest the doors, the others beside player
//                  1), clear of the others, facing the doors
//                  (coop_qa_air_tp "shield <distance to the doors>" / "shield none")
qa_air()
{
	setdvar( "coop_qa_air", "" );
	setdvar( "coop_qa_shield_gate", "" );
	for ( i = 0; i < 4; i++ )
	{
		setdvar( "coop_qa_usp" + i, "" );
		setdvar( "coop_qa_air_jump" + i, "" );
		setdvar( "coop_qa_air_fall" + i, "" );
	}
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_air" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_air", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || int( w[ 1 ] ) >= players().size )
			continue;
		p = players()[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "away" )
		{
			e = getent( "player_intro_start", "targetname" );
			p setorigin( e.origin );
			setdvar( "coop_qa_air_tp", "away" );
		}
		else if ( w[ 0 ] == "tpdoors" && isdefined( level.coop_shield_doorfx ) )
		{
			ground = bullettrace( level.coop_shield_doorfx + ( 0, 0, 32 ), level.coop_shield_doorfx + ( 0, 0, -200 ), false, undefined );
			spot = coopspotnear( ground[ "position" ], 0 );
			if ( !isdefined( spot ) )
				spot = ground[ "position" ];
			p setorigin( spot );
			setdvar( "coop_qa_air_tp", "doors " + int( distance( spot, level.coop_shield_doorfx ) ) );
		}
		else if ( w[ 0 ] == "tpshield" && level.coop_shield_trigs.size )
		{
			// where a player walks in (QA d3: tpdoors' spot had player 1 facing a wall): on the floor where the gate counts him
			// at the doors (at_shield_doors: inside the approach trigger, or once player 1 has set off that trigger_once and
			// freed it, within 256 units of the doors; QA d4), 40 units clear of the other players, facing the doors; the
			// first player at the spot nearest the doors, the others at the spot nearest player 1 (his side of the doors)
			t = level.coop_shield_trigs[ 0 ];
			target = level.coop_shield_doorfx;
			if ( isdefined( t ) )
				center = t.origin;
			else
				center = target;
			if ( !isdefined( target ) )
				target = center;
			if ( !isdefined( center ) )
			{
				setdvar( "coop_qa_air_tp", "shield none" );
				continue;
			}
			near = target;
			if ( p != level.player )
				near = level.player.origin;
			from = p.origin;
			best = undefined;
			for ( dx = -240; dx <= 240; dx += 24 )
			{
				for ( dy = -240; dy <= 240; dy += 24 )
				{
					cand = center + ( dx, dy, 0 );
					ground = bullettrace( cand + ( 0, 0, 48 ), cand + ( 0, 0, -160 ), false, undefined );
					spot = ground[ "position" ];
					p setorigin( spot );
					if ( !at_shield_doors( p ) )
						continue;
					fit = playerphysicstrace( spot + ( 0, 0, 18 ), spot + ( 0, 0, 1 ) );
					if ( distancesquared( fit, spot + ( 0, 0, 1 ) ) > 1 )
						continue;
					clear = true;
					for ( k = 0; k < players().size; k++ )
					{
						q = players()[ k ];
						if ( q != p && distance( ( q.origin[ 0 ], q.origin[ 1 ], 0 ), ( spot[ 0 ], spot[ 1 ], 0 ) ) < 40 )
							clear = false;
					}
					if ( !clear )
						continue;
					if ( !isdefined( best ) || distancesquared( spot, near ) < distancesquared( best, near ) )
						best = spot;
				}
			}
			if ( !isdefined( best ) )
			{
				p setorigin( from );
				setdvar( "coop_qa_air_tp", "shield none" );
			}
			else
			{
				p setorigin( best );
				p setplayerangles( ( 0, vectortoangles( target - best )[ 1 ], 0 ) );
				setdvar( "coop_qa_air_tp", "shield " + int( distance( best, target ) ) );
			}
		}
	}
}
