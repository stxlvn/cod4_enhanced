// Hunted for two players.
//
// Text patches of hunted.gsc call this in a session:
// - Flight (hunted 2): the other player rides the same Blackhawk on a seat of their own beside player 1's (the game linked
//   only level.player; player 2 stood at the crash site for the 26 s flight), with the same view limits, no weapon, no crouch
//   or prone, invulnerable, the rumble of the crash for both. Each one sees the other's double on the front bench
//   (flight_seated; the standing _coop bodies, which would stand through the cabin, are hidden).
// - Wake-up (hunted 3): the other player lies in the grass beside player 1 on a second anim origin, on the same hidden view rig
//   and animations (hunted_opening_player_idle, then hunted_opening_player), and Gaz pulls them up with Price's animation on
//   that origin, as Price does for player 1 (the owner's choice). If Gaz is not there 6 s after Price starts, the player gets
//   up alone. The bodies lie on their backs until they get up. A second G36C lies on the first one at the crash site.
// - Stealth: every "is the player seen?" test looks at both players (the field spotlight, the bridge spotlight, the road
//   guards' sight cone and sprint check, a shot or a grenade during a quiet part, the helicopter that hunts in the field);
//   the no-prone volumes stop each player on their own.
// - Enemies: the ones the game sends after level.player go after the nearest player; the gas station tank aims at the nearest
//   player; the farm's flashbang cap and the dog alarm cover both.
// - Cellar door (hunted 6): the game made the door's clip solid as soon as level.player left the doorway, so player 2 could be
//   shut outside and then shot by the helicopter (the straggler attack after 12 s). Now the clip waits until every player is
//   in the cellar (the basement_building or stair_volume volume) and nobody stands in the doorway; the pusher that clears the
//   doorway works on any player there; the squad waits for every player inside; the straggler attack starts when any player
//   is still outside after 12 s (the helicopter then shoots at whoever is in the open).
// - Walking speed (set_playerspeed: the wounded walk at the start, 130 / 190 at the gas station): every player.
// - AC-130 strike (hunted 8): the zones that kill a player who walks into the gas station before the strike (1200 units) or
//   into the blast during it (1600 units) watch and hurt each player on their own (the game watched and hurt level.player
//   only); the dazed enemies react to the nearest player.
// - Dev start points put the other player beside player 1 (the game moved level.player only).
// Stinger: _coop_stinger.gsc. QA: coop_qa_hunted "probe" logs the flight seats and the wake-up spots (coop_qa_log).


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

coop_list()
{
	if ( isdefined( level.players ) )
		return level.players;
	list = [];
	list[ 0 ] = level.player;
	return list;
}

// ---- flight (hunted 2) ----

// the other player's seat: the offset of their fake tag from the Blackhawk's tag_origin (player 1's: (-10,32,-132), turned
// 140 degrees): 30 units further in, between player 1 and the rider of seat 6, looking at Price in the door (run h1: 40 units
// further out was outside the cabin, 40 forward faced the door frame, 40 back was inside Price); QA: coop_qa_hseat "<x> <y>
// <z>" moves it during the flight
flight_seat()
{
	off = ( -10, 2, -132 );
	if ( getdvar( "coop_qa_hseat" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_hseat" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
	}
	return off;
}

// flight_helicopter, right after the game linked level.player (self: level)
flight_partners( heli )
{
	if ( getdvar( "coop_qa_hunted" ) == "probe" )
		heli thread flight_probe();
	if ( !coop_on() )
		return;
	level.player.coop_scene_hide = true;
	level.player thread flight_seated( heli, 0 );
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] thread flight_ride( heli, i );
	thread maps\_coop_heliseat::qa( heli );
}

flight_ride( heli, index )
{
	self endon( "death" );
	self.coop_scene_hide = true; // (also keeps _coop's unstack_spawn off them)
	// as area_flight_init does for level.player
	self allowcrouch( false );
	self allowprone( false );
	self enableinvulnerability();
	self disableweapons();
	tag = spawn( "script_model", heli.origin );
	tag setmodel( "tag_origin" );
	tag hide();
	tag linkto( heli, "tag_origin", flight_seat(), ( 0, 140, 0 ) );
	self unlink();
	self playerlinktodelta( tag, "tag_origin", 0.5, 80, 80, 30, 20 );
	self setplayerangles( ( 0, 35, 0 ) );
	setdvar( "coop_qa_hflight" + index, "seat" );
	self thread flight_seated( heli, index );
	self thread flight_qa_seat( heli, tag );
	common_scripts\utility::flag_wait( "blackhawk_down" );
	if ( !isdefined( self.coop_wake_rig ) )
		self unlink();
	setdvar( "coop_qa_hflight" + index, "down" );
	tag delete();
}

// the other player sees him on the front bench, beside the rider of seat 6 and in his pose, until the helicopter is down
flight_seated( heli, index )
{
	off = ( 0, 52, 0 );
	if ( index )
		off = ( 0, 22, 0 );
	double = maps\_coop_heliseat::seat( self, index, heli, maps\_vehicle_aianim::anim_pos( heli, 6 ).idle, off, 0 );
	common_scripts\utility::flag_wait( "blackhawk_down" );
	maps\_coop_heliseat::unseat( double );
}

// (QA) a new coop_qa_hseat during the flight moves the seat
flight_qa_seat( heli, tag )
{
	tag endon( "death" );
	last = getdvar( "coop_qa_hseat" );
	for ( ;; )
	{
		wait 0.05;
		v = getdvar( "coop_qa_hseat" );
		if ( v == last )
			continue;
		last = v;
		tag unlink();
		tag linkto( heli, "tag_origin", flight_seat(), ( 0, 140, 0 ) );
	}
}

// flight_crash_rotate's rumble: every player
players_rumble( rumble )
{
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
		list[ i ] playrumbleonentity( rumble );
}

// ---- wake-up (hunted 3) ----

// the other player's anim origin from start_animent (right, forward in its axes): 80 units left, where the ground is as flat as
// player 1's (run h1: 80 right lies in a bush, 27 units up the slope); QA: coop_qa_hwakeoff "<right> <forward>"
wake_offset()
{
	off = ( -80, 0, 0 );
	if ( getdvar( "coop_qa_hwakeoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_hwakeoff" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), 0 );
	}
	return off;
}

// seconds into hunted_opening_player when the body stands up (the view comes up 3 to 4 s in: video review)
wake_rise_time()
{
	if ( getdvar( "coop_qa_hrise" ) != "" )
		return getdvarfloat( "coop_qa_hrise" );
	return 3.5;
}

ground_z( pos )
{
	trace = bullettrace( pos + ( 0, 0, 64 ), pos - ( 0, 0, 160 ), false, undefined );
	return trace[ "position" ][ 2 ];
}

#using_animtree( "player" );
// crash_wakeup, run in its place (@replace; self: level): player 1 as the game does it, the other player beside them
crash_wakeup()
{
	anim_ent = getent( "start_animent", "targetname" );
	ent2 = undefined;
	if ( coop_on() )
	{
		level thread crash_g36c( anim_ent );
		ent2 = wakeup_anim_ent( anim_ent );
		p = level.players[ 1 ];
		p thread wakeup_player( ent2, 1 );
		p thread wake_timeout();
		if ( isdefined( level.mark ) && isalive( level.mark ) )
			level.mark thread gaz_helps( ent2, p );
	}
	if ( getdvar( "coop_qa_hunted" ) == "probe" )
		level thread wakeup_probe( anim_ent, ent2 );
	level.player wakeup_player( anim_ent, 0 );
}

wakeup_anim_ent( anim_ent )
{
	off = wake_offset();
	org = anim_ent.origin + maps\_utility::vector_multiply( anglestoright( anim_ent.angles ), off[ 0 ] ) + maps\_utility::vector_multiply( anglestoforward( anim_ent.angles ), off[ 1 ] );
	start1 = getstartorigin( anim_ent.origin, anim_ent.angles, %hunted_opening_player );
	start2 = start1 + ( org - anim_ent.origin );
	org = ( org[ 0 ], org[ 1 ], org[ 2 ] + ground_z( start2 ) - ground_z( start1 ) );
	ent = spawn( "script_origin", org );
	ent.angles = anim_ent.angles;
	return ent;
}

// the game's crash_wakeup for one player (index 0: level.player, which sets wakeup_done at the end)
wakeup_player( anim_ent, index )
{
	self endon( "death" );
	start_origin = getstartorigin( anim_ent.origin, anim_ent.angles, %hunted_opening_player );
	start_angles = getstartangles( anim_ent.origin, anim_ent.angles, %hunted_opening_player );

	view_ent = spawn( "script_model", start_origin );
	view_ent.angles = start_angles;
	view_ent setmodel( "viewhands_player_sas_woodland" );
	view_ent useanimtree( #animtree );
	view_ent hide();
	self.coop_wake_rig = view_ent;

	if ( index > 0 )
	{
		// as the flight's end, start_crash and crash_player do for level.player
		self disableweapons();
		self enableinvulnerability();
		self allowcrouch( true );
		self allowprone( true );
	}
	self unlink();
	self setorigin( start_origin );
	self setplayerangles( start_angles );
	self playerlinktoabsolute( view_ent, "tag_player" );

	view_ent setflaggedanimrestart( "viewanim", %hunted_opening_player_idle );
	if ( coop_on() )
	{
		self thread body_on_ground( ground_z( start_origin ) );
		// the body on its back for the other PC (_coop coop_scene_down) until it gets up
		self.coop_scene_hide = undefined;
		self.coop_down_from = "prone";
		self.coop_scene_down = true;
		qa_mark( "coop_qa_hwake" + index, "lie" );
	}

	if ( index == 0 )
	{
		level thread maps\hunted::crash_wakeup_overlay();
		common_scripts\utility::flag_wait( "wakeup_start" );
	}
	else if ( !isdefined( self.coop_wake_go ) )
		self waittill( "coop_wake_go" );

	view_ent clearanim( %hunted_opening_player_idle, 0 );
	view_ent setflaggedanimrestart( "viewanim", %hunted_opening_player );
	self thread body_rise();
	if ( coop_on() )
		qa_mark( "coop_qa_hwake" + index, "up" );
	view_ent animscripts\shared::DoNoteTracks( "viewanim" );

	view_ent clearanim( %hunted_opening_player, 0 );

	self unlink();
	view_ent delete();
	self.coop_wake_rig = undefined;
	self.coop_scene_down = undefined;
	self notify( "coop_wake_end" );
	self.coop_body_origin = undefined;
	if ( index == 0 )
	{
		common_scripts\utility::flag_set( "wakeup_done" );
	}
	else
	{
		// as crash_player and area_flight_init do for level.player
		self disableinvulnerability();
		self enableweapons();
	}
	if ( coop_on() )
		qa_mark( "coop_qa_hwake" + index, "done" );
}

// the body on the ground under the linked player (their origin is 37 units under the grass while lying: probe h1), until the
// view rig lets them go
body_on_ground( ground )
{
	self endon( "death" );
	self endon( "coop_wake_end" );
	for ( ;; )
	{
		o = self.origin;
		z = o[ 2 ];
		if ( z < ground )
			z = ground;
		self.coop_body_origin = ( o[ 0 ], o[ 1 ], z );
		wait 0.05;
	}
}

body_rise()
{
	self endon( "death" );
	wait wake_rise_time();
	self.coop_scene_down = undefined;
}

// Gaz did not come (path blocked, busy): 6 s after Price starts, the other player gets up alone
wake_timeout()
{
	self endon( "death" );
	common_scripts\utility::flag_wait( "wakeup_start" );
	wait 6;
	if ( isdefined( self.coop_wake_go ) )
		return;
	self.coop_wake_go = true;
	self notify( "coop_wake_go" );
	qa_mark( "coop_qa_hgaz", "timeout" );
}

// a second G36C on the one at the crash site (the game's only rifle there; the other player had the pistol only)
crash_g36c( anim_ent )
{
	ents = getentarray();
	best = undefined;
	for ( i = 0; i < ents.size; i++ )
	{
		e = ents[ i ];
		if ( !isdefined( e.classname ) || getsubstr( e.classname, 0, 7 ) != "weapon_" )
			continue;
		if ( distance( e.origin, anim_ent.origin ) > 2000 )
			continue;
		if ( getdvar( "coop_qa_hunted" ) == "probe" )
			qa_log( "hunted probe: weapon " + e.classname + " at " + local_pos( anim_ent, e.origin ) );
		if ( issubstr( e.classname, "g36" ) && ( !isdefined( best ) || distance( e.origin, anim_ent.origin ) < distance( best.origin, anim_ent.origin ) ) )
			best = e;
	}
	if ( !isdefined( best ) )
	{
		setdvar( "coop_qa_hg36", "none" );
		return;
	}
	spare = spawn( best.classname, best.origin );
	spare.angles = best.angles;
	setdvar( "coop_qa_hg36", best.classname + " " + int( distance( best.origin, anim_ent.origin ) ) );
}

#using_animtree( "generic_human" );
// Gaz pulls the other player up: Price's crash_price on the second anim origin (Gaz's animname is "mark": the animation without
// Price's lines, which are notetracks of "price")
gaz_helps( ent2, p )
{
	self endon( "death" );
	level.scr_anim[ "mark" ][ "hunted_opening_price" ] = %hunted_opening_price;
	common_scripts\utility::flag_wait( "price_help" );
	self notify( "stop_going_to_node" );
	wait 7.5;
	if ( getdvar( "coop_qa_hgaz" ) == "off" )
		return; // (QA: the timeout path)
	ent2 maps\_anim::anim_reach_solo( self, "hunted_opening_price" );
	if ( isdefined( p.coop_wake_go ) )
	{
		qa_mark( "coop_qa_hgaz", "late" );
		return;
	}
	p.coop_wake_go = true;
	p notify( "coop_wake_go" );
	qa_mark( "coop_qa_hgaz", "lifts" );
	ent2 maps\_anim::anim_single_solo( self, "hunted_opening_price" );
}

// ---- stealth: every player ----

// player_sprint_check (level.player thread; self ignored): "player_sprint" while any player sprints, and each player's own
// coop_sprint for the guards' 900-unit rule
player_sprint_check()
{
	level endon( "player_interruption" );
	list = coop_list();
	old = [];
	count = [];
	for ( i = 0; i < list.size; i++ )
	{
		if ( !isdefined( list[ i ].movespeedscale ) )
			list[ i ].movespeedscale = 1;
		old[ i ] = list[ i ].origin;
		count[ i ] = 0;
	}
	while ( true )
	{
		wait 0.1;
		any = false;
		for ( i = 0; i < list.size; i++ )
		{
			p = list[ i ];
			origin = p.origin;
			min_sprint_speed = int( 25 * p.movespeedscale );
			if ( int( distance2d( old[ i ], origin ) ) > min_sprint_speed )
				count[ i ]++;
			else
				count[ i ] = 0;
			p.coop_sprint = count[ i ] > 5;
			if ( p.coop_sprint )
				any = true;
			old[ i ] = origin;
		}
		if ( any )
			common_scripts\utility::flag_set( "player_sprint" );
		else
			common_scripts\utility::flag_clear( "player_sprint" );
	}
}

// the road guards (road_axis_proximity): the game's test for each player; any player seen or sprinting near a guard sets
// player_interruption
road_axis_proximity()
{
	level endon( "player_interruption" );
	self endon( "death" );

	self.spotter = false;

	wait randomfloat( 1 );

	while ( true )
	{
		wait 0.25;
		list = coop_list();
		for ( i = 0; i < list.size; i++ )
		{
			p = list[ i ];
			fov = cos( 65 );
			dist = distance2d( p.origin, self.origin );

			if ( dist > 1000 )
				continue;

			if ( dist < 400 && p getstance() != "prone" )
				fov = cos( 120 );

			if ( dist < 900 && isdefined( p.coop_sprint ) && p.coop_sprint )
			{
				self.spotter = true;
				qa_seen( "guard " + i );
				common_scripts\utility::flag_set( "player_interruption" );
			}

			if ( !maps\_utility::within_fov( self.origin, self.angles, p.origin, fov ) )
				continue;

			min_visible = dist / 1000;

			if ( min_visible > p sightcone_visible( self geteye(), self ) )
				continue;

			self.spotter = true;
			qa_seen( "guard " + i );
			common_scripts\utility::flag_set( "player_interruption" );
		}
	}
}

// the game's scripted_sightconetrace for this player (it read level.player's eye)
sightcone_visible( start_origin, ignore_entity )
{
	eye = self geteye();
	point[ 0 ] = eye + ( 14, 14, -0 );
	point[ 2 ] = eye + ( -14, 14, -10 );
	point[ 1 ] = eye + ( -14, -14, -20 );
	point[ 3 ] = eye + ( 14, -14, -30 );

	visible = 0;
	for ( i = 0; i < point.size; i++ )
	{
		if ( bullettracepassed( start_origin, point[ i ], false, ignore_entity ) )
			visible += 0.25;
	}
	return visible;
}

// the field helicopter's spotlight: any player within 400 units of the light and not prone
field_helicopter_spot()
{
	level endon( "field_spoted" );
	if ( getdvar( "coop_qa_hspot" ) != "" )
		self thread qa_to_light( int( getdvar( "coop_qa_hspot" ) ) );

	while ( true )
	{
		wait 0.1;
		seen = false;
		list = coop_list();
		for ( i = 0; i < list.size; i++ )
		{
			if ( distance2d( list[ i ].origin, self.dlight.origin ) > 400 )
				continue;
			if ( list[ i ] getstance() != "prone" )
			{
				seen = true;
				qa_seen( "field " + i );
			}
		}
		if ( seen )
			break;
	}
	common_scripts\utility::flag_set( "field_spoted" );
}

// the field helicopter's speed: timed by the player nearest to it (the game: level.player)
field_flyby_speed()
{
	p = nearest_player( self.origin );
	pos1 = p.origin;
	wait 2;
	pos2 = p.origin;
	dist = distance( pos1, pos2 );

	if ( dist < 250 )
		alloted_time = 9;
	else
		alloted_time = 7;

	dist = distance( self.origin, p.origin );
	MPH = dist / alloted_time / 17.6;

	accel = MPH / 2;
	if ( accel < 30 )
		accel = 30;

	self setspeed( MPH, accel );
}

// the bridge spotlight: any player in its radius
spotlight_interruption()
{
	self endon( "death" );
	level endon( "player_interruption" );

	while ( true )
	{
		list = coop_list();
		for ( i = 0; i < list.size; i++ )
		{
			if ( distance( list[ i ].origin, self.dlight.origin ) <= self.dlight.spot_radius )
			{
				qa_seen( "spotlight " + i );
				common_scripts\utility::flag_set( "player_interruption" );
				return;
			}
		}
		wait 0.25;
	}
}

// set_flag_on_player_action: a shot (or a grenade's blast, as the game's arguments say) by any player sets the flag
set_flag_on_player_action( flag_str, flash, grenade )
{
	level notify( "kill_action_flag" );
	level endon( "kill_action_flag" );
	level endon( flag_str );

	if ( common_scripts\utility::flag( flag_str ) )
		return;

	waiter = spawnstruct();
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread action_watch( waiter, flag_str, flash, grenade, i );
	waiter waittill( "action" );

	common_scripts\utility::flag_set( flag_str );
}

action_watch( waiter, flag_str, flash, grenade, index )
{
	level endon( "kill_action_flag" );
	level endon( flag_str );
	self endon( "death" );

	while ( true )
	{
		msg = self common_scripts\utility::waittill_any_return( "weapon_fired", "fraggrenade", "flash_grenade" );
		if ( !isdefined( msg ) )
			break;
		if ( msg == "weapon_fired" )
			break;
		if ( msg == "fraggrenade" && isdefined( grenade ) )
			break;
		if ( msg == "flash_grenade" && isdefined( flash ) )
			break;
	}
	qa_seen( "action " + index + " " + flag_str );
	waiter notify( "action" );
}

// grenade_notifies (level.player thread; self ignored): each player's grenade notifies its thrower when it goes off
grenade_notifies()
{
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread grenade_watch();
}

grenade_watch()
{
	self endon( "death" );
	while ( true )
	{
		self waittill( "grenade_fire", grenade, weapname );
		grenade thread grenade_detonated( self, weapname );
	}
}

grenade_detonated( owner, weapname )
{
	while ( isdefined( self ) )
		wait 0.1;
	if ( isdefined( owner ) )
		owner notify( weapname );
}

// the no-prone volumes (self: one): each player in it cannot go prone (the game: whoever touched it, level.player was held)
noprone()
{
	while ( true )
	{
		self waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || isdefined( who.coop_noprone ) )
			continue;
		who thread noprone_player( self );
	}
}

noprone_player( trigger )
{
	self endon( "death" );
	self.coop_noprone = true;
	self allowprone( false );
	while ( self istouching( trigger ) )
		wait 0.05;
	self allowprone( true );
	self.coop_noprone = undefined;
}

// ---- enemies: the nearest player ----

nearest_player( org )
{
	list = coop_list();
	best = list[ 0 ];
	for ( i = 1; i < list.size; i++ )
	{
		if ( !isalive( list[ i ] ) )
			continue;
		if ( !isalive( best ) || distance( list[ i ].origin, org ) < distance( best.origin, org ) )
			best = list[ i ];
	}
	return best;
}

nearest_player_dist( org )
{
	return distance( nearest_player( org ).origin, org );
}

// delete_on_goal: while the AI (self) sees any player
sees_any_player()
{
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
	{
		if ( self cansee( list[ i ] ) )
			return true;
	}
	return false;
}

// the helicopter gunner's line of sight to any player
heli_guy_sees_any( guy )
{
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
	{
		if ( sighttracepassed( guy geteye(), list[ i ] geteye(), false, guy ) )
			return true;
	}
	return false;
}

point_sees_any( org )
{
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
	{
		if ( sighttracepassed( org, list[ i ] geteye(), false, undefined ) )
			return true;
	}
	return false;
}

in_any( p, v1, v2, v3 )
{
	return p istouching( v1 ) || p istouching( v2 ) || p istouching( v3 );
}

// field_axis: the field's enemies wait while every player is in the cellar area, then go after one who is not
all_players_in( v1, v2, v3 )
{
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
	{
		if ( !in_any( list[ i ], v1, v2, v3 ) )
			return false;
	}
	return true;
}

nearest_player_outside( org, v1, v2, v3 )
{
	list = coop_list();
	best = undefined;
	for ( i = 0; i < list.size; i++ )
	{
		if ( in_any( list[ i ], v1, v2, v3 ) )
			continue;
		if ( !isdefined( best ) || distance( list[ i ].origin, org ) < distance( best.origin, org ) )
			best = list[ i ];
	}
	if ( !isdefined( best ) )
		best = nearest_player( org );
	return best;
}

players_maxflashed( seconds )
{
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
		list[ i ].maxflashedseconds = seconds;
}

// dynamic_dog_threat: the allies shoot the dogs freely while a dog is on any player (a player the dog put down gets neither
// "player_saved_from_dog" nor "death": _coop_dog.gsc says "coop_dog_attack_over", else the bias stayed 0 for good)
dynamic_dog_threat()
{
	while ( true )
	{
		setthreatbias( "dogs", "allies", -4000 );
		p = any_player_waittill( "dog_attacks_player" );
		setthreatbias( "dogs", "allies", 0 );
		p common_scripts\utility::waittill_any( "player_saved_from_dog", "death", "coop_dog_attack_over" );
		setdvar( "coop_qa_dogthreat", getdvarint( "coop_qa_dogthreat" ) + 1 ); // (QA: attacks that ended)
	}
}

any_player_waittill( msg )
{
	waiter = spawnstruct();
	list = coop_list();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread notify_waiter( waiter, msg );
	waiter waittill( "got", p );
	waiter notify( "done" );
	return p;
}

notify_waiter( waiter, msg )
{
	waiter endon( "done" );
	self waittill( msg );
	waiter notify( "got", self );
}

// start_teleport_squad (dev start points): the other players beside player 1
partners_to_start()
{
	if ( !coop_on() )
		return;
	for ( i = 1; i < level.players.size; i++ )
	{
		spot = coopspotnear( level.player.origin, level.player getplayerangles()[ 1 ] );
		if ( !isdefined( spot ) )
			continue;
		level.players[ i ] setorigin( spot );
		level.players[ i ] setplayerangles( level.player getplayerangles() );
		setdvar( "coop_qa_hstart", int( distance( spot, level.player.origin ) ) );
	}
}

// ---- QA ----

// a line in the console log (every set of a dvar is logged there)
qa_log( text )
{
	setdvar( "coop_qa_log", text );
}

// a QA state for the runner's waitdvar (exact value) and its level time in <name>_t
qa_mark( name, value )
{
	setdvar( name + "_t", gettime() );
	setdvar( name, value );
}

// the first player each stealth test caught (coop_qa_hseen)
qa_seen( what )
{
	if ( getdvar( "coop_qa_hseen" ) == "" )
		setdvar( "coop_qa_hseen", what );
}

// (QA) coop_qa_hspot "<n>": player n stands under the field helicopter's spotlight as soon as it is on (self: the helicopter)
qa_to_light( n )
{
	self endon( "death" );
	while ( !isdefined( self.dlight ) )
		wait 0.05;
	if ( n >= level.players.size )
		return;
	pos = self.dlight.origin;
	trace = bullettrace( pos + ( 0, 0, 200 ), pos - ( 0, 0, 2000 ), false, undefined );
	level.players[ n ] setorigin( trace[ "position" ] );
	setdvar( "coop_qa_hspotdist", int( distance2d( level.players[ n ].origin, self.dlight.origin ) ) );
}

// in the frame of ent: forward, right, up
local_pos( ent, pos )
{
	d = pos - ent.origin;
	return ( int( vectordot( d, anglestoforward( ent.angles ) ) ), int( vectordot( d, anglestoright( ent.angles ) ) ), int( vectordot( d, anglestoup( ent.angles ) ) ) );
}

// coop_qa_hunted "probe": the riders' and players' places in the Blackhawk (tag_origin frame) during the flight
flight_probe()
{
	self endon( "death" );
	setdvar( "coop_qa_log", "-" ); // (the first set of a new dvar is not logged)
	wait 0.5;
	frame = spawnstruct();
	frame.origin = self gettagorigin( "tag_origin" );
	frame.angles = self gettagangles( "tag_origin" );
	qa_log( "hunted probe: tag_detach " + local_pos( frame, self gettagorigin( "tag_detach" ) ) + " origin " + local_pos( frame, self.origin ) );
	list = self.riders;
	for ( i = 0; i < list.size; i++ )
	{
		r = list[ i ];
		t = "hunted probe: rider pos " + r.pos + " ai " + isai( r ) + " model " + r.model;
		if ( isdefined( level.price ) && r == level.price )
			t = t + " PRICE";
		if ( isdefined( r.classname ) )
			t = t + " class " + r.classname;
		qa_log( t + " at " + local_pos( frame, r.origin ) );
	}
	for ( k = 0; k < 40; k++ )
	{
		frame.origin = self gettagorigin( "tag_origin" );
		frame.angles = self gettagangles( "tag_origin" );
		t = "hunted probe: t " + k;
		list = coop_list();
		for ( i = 0; i < list.size; i++ )
			t = t + " p" + i + " " + local_pos( frame, list[ i ].origin ) + " eye " + local_pos( frame, list[ i ] geteye() );
		qa_log( t );
		wait 1;
	}
}

// coop_qa_hunted "probe": the wake-up spots, the ground around them and where Gaz and the players are (start_animent frame)
wakeup_probe( anim_ent, ent2 )
{
	setdvar( "coop_qa_log", "-" );
	wait 0.1;
	qa_log( "hunted probe: animent " + anim_ent.origin + " angles " + anim_ent.angles );
	qa_log( "hunted probe: price start " + local_pos( anim_ent, getstartorigin( anim_ent.origin, anim_ent.angles, %hunted_opening_price ) ) );
	offs = [];
	offs[ 0 ] = -120;
	offs[ 1 ] = -80;
	offs[ 2 ] = -48;
	offs[ 3 ] = 48;
	offs[ 4 ] = 80;
	offs[ 5 ] = 120;
	for ( i = 0; i < offs.size; i++ )
	{
		pos = anim_ent.origin + maps\_utility::vector_multiply( anglestoright( anim_ent.angles ), offs[ i ] );
		qa_log( "hunted probe: ground right " + offs[ i ] + " z " + int( ground_z( pos ) - anim_ent.origin[ 2 ] ) );
	}
	if ( isdefined( ent2 ) )
		qa_log( "hunted probe: ent2 " + local_pos( anim_ent, ent2.origin ) );
	for ( k = 0; k < 60; k++ )
	{
		t = "hunted probe: w " + k;
		list = coop_list();
		for ( i = 0; i < list.size; i++ )
			t = t + " p" + i + " " + local_pos( anim_ent, list[ i ].origin ) + " eye " + local_pos( anim_ent, list[ i ] geteye() );
		if ( isdefined( level.coop_bodies ) )
		{
			for ( i = 0; i < level.coop_bodies.size; i++ )
			{
				if ( isdefined( level.coop_bodies[ i ] ) )
					t = t + " b" + i + " " + local_pos( anim_ent, level.coop_bodies[ i ].origin );
			}
		}
		if ( isdefined( level.mark ) && isalive( level.mark ) )
			t = t + " gaz " + local_pos( anim_ent, level.mark.origin );
		if ( isdefined( level.price ) && isalive( level.price ) )
			t = t + " price " + local_pos( anim_ent, level.price.origin );
		qa_log( t );
		wait 0.5;
	}
}

in_cellar( volume, volume2 )
{
	return self istouching( volume ) || self istouching( volume2 );
}

any_player_touching( volume )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] istouching( volume ) )
			return true;
	}
	return false;
}

// field_basement_door: true while the door's clip must stay open
cellar_door_wait( doorway )
{
	if ( any_player_touching( doorway ) )
		return true;
	inside = getent( "basement_building", "targetname" );
	stairs = getent( "stair_volume", "targetname" );
	if ( !isdefined( inside ) || !isdefined( stairs ) )
		return false;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !level.players[ i ] in_cellar( inside, stairs ) )
		{
			if ( getdvar( "coop_qa_cellar" ) != "open" )
				setdvar( "coop_qa_cellar", "open" ); // (QA)
			return true;
		}
	}
	setdvar( "coop_qa_cellar", "closed" );
	return false;
}

// basement_allies: the straggler attack when a player is still outside
any_player_outside( volume, volume2 )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !level.players[ i ] in_cellar( volume, volume2 ) )
			return true;
	}
	return false;
}

nearest_player_dist2d( org )
{
	best = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		d = distance2d( level.players[ i ].origin, org );
		if ( !isdefined( best ) || d < best )
			best = d;
	}
	return best;
}

// set_playerspeed for every player (self = a player)
player_speed( speed, transition )
{
	self notify( "coop_player_speed" );
	self endon( "coop_player_speed" );
	if ( !isdefined( self.MoveSpeedScale ) )
		self.MoveSpeedScale = 1;
	if ( !isdefined( transition ) )
		transition = 0;
	steps = abs( int( transition * 4 ) );
	target = speed / 190;
	difference = self.MoveSpeedScale - target;
	for ( i = 0; i < steps; i++ )
	{
		self.MoveSpeedScale -= difference / steps;
		self setmovespeedscale( self.MoveSpeedScale );
		wait 0.5;
	}
	self.MoveSpeedScale = target;
	self setmovespeedscale( self.MoveSpeedScale );
}

set_players_speed( speed, transition )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread player_speed( speed, transition );
	// the level's own wait (the game's set_playerspeed returned after the transition)
	if ( isdefined( transition ) && transition > 0 )
		wait abs( int( transition * 4 ) ) * 0.5;
}

// ac130_kill_player for every player
ac130_kill_players()
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread ac130_kill_zone();
}

ac130_kill_zone()
{
	self endon( "death" );
	for ( ;; )
	{
		while ( !( self ac130_in_zone() ) )
			wait 0.05;
		setdvar( "coop_qa_ac130zone" + self getentitynumber(), "in" ); // (QA)
		self enablehealthshield( false );
		damage = 25 / getdvarfloat( "player_damagemultiplier" );
		// while he is in it and up (the game's player died here; a downed one revived outside it or put back beside the other was
		// hit on wherever he stood, and went down again a second after he got up)
		while ( !isdefined( self.coop_isdown ) && self ac130_in_zone() )
		{
			self dodamage( damage, ( 6896, 12118, 328 ) );
			wait 0.05;
		}
		self enablehealthshield( true );
		setdvar( "coop_qa_ac130zone" + self getentitynumber(), "off" ); // (QA)
		while ( isdefined( self.coop_isdown ) )
			wait 0.05;
	}
}

// the game's two kill zones: the gas station's until the barrage, the field's until the daze
ac130_in_zone()
{
	if ( !common_scripts\utility::flag( "ac130_barrage" ) )
		return distance2d( ( 6264, 12264, 232 ), self.origin ) < 1200;
	if ( !common_scripts\utility::flag( "go_dazed" ) )
		return distance2d( ( 5928, 12952, 200 ), self.origin ) < 1600;
	return false;
}

// The vision zones (vision_trigger, the game's visionset_trigger): a zone fires every frame a player stands in it. A player in
// each of two zones of different visions switched the picture every frame. A zone takes the picture over only when no other
// player stands in a zone of the vision now in force.
coop_visionset_trigger( struct )
{
	if ( !isdefined( struct.coop_zones ) )
		struct.coop_zones = getentarray( "vision_trigger", "targetname" );
	self.coop_key = self.script_noteworthy;
	while ( true )
	{
		self waittill( "trigger", other );
		if ( maps\_coop_common::zone_state_held( struct.coop_zones, level.lvl_visionset, self.script_noteworthy, other ) )
			continue;
		if ( !isdefined( level.lvl_visionset ) || level.lvl_visionset != self.script_noteworthy )
			maps\_coop_common::zone_switched();
		struct notify( "new_visionset" );
		maps\_utility::set_vision_set( self.script_noteworthy, self.script_delay );
		struct waittill( "new_visionset" );
	}
}
