// Aftermath for two players (plan: stage 3, row 11).
//
// The level is one player's walk after the Sea Knight's crash: he wakes up prone, can crawl, then limps; his view tilts with
// every step (a ground reference entity), he stumbles, falls when he jumps or walks into a force_fall trigger, his speed
// drops over time, then the radiation kills him and the level ends. The game ran all of it on level.player: player 2 stood
// up at his spawn and walked normally. Text patches in aftermath.gsc call this module in a session:
// - both wake up 48-64 units apart (player 1 where the game puts him), prone, frozen, shell-shocked, at the same moments;
// - each player has his own ground reference entity: his own limp and stumbles (from his own speed), falls (his jump, his
//   force_fall trigger: each player falls in each one once), recoveries, slow-view shell shock, random blur (his PC only) and
//   fall vision (his PC only); the heartbeat and breathing play on each one's PC;
// - shared: the movement speed over time, the countdown, the building collapse (when any player looks at it; it tilts both
//   views), the radiation death (both at the same moment: the death_point trigger or the countdown) and the end;
// - no last stand on this map (Coop.cpp NoDownsLevel);
// - the players see each other: their bodies take the look of the level's dead marines (there is no living ally to copy).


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

// main, in place of the game's one ground reference entity on level.player: one for each player (level.ground_ref_ent stays
// player 1's)
setup_players()
{
	// the players' bodies: Aftermath has no living ally to copy the look from (_coop body_follow), so a marine of the level's dead
	level.coop_body_character = level.scr_deadbody[ 1 ];
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p.coop_ground = spawn( "script_model", ( 0, 0, 0 ) );
		p playerSetGroundReferenceEnt( p.coop_ground );
		p.coop_falling = false;
		p.coop_qa_stumbles = 0;
		p.coop_qa_falls = 0;
		p allowsprint( false );
	}
	level.ground_ref_ent = level.player.coop_ground;
	setdvar( "coop_qa_stumble0", 0 );
	setdvar( "coop_qa_stumble1", 0 );
	setdvar( "coop_qa_fall0", 0 );
	setdvar( "coop_qa_fall1", 0 );
	setdvar( "coop_qa_wake", "" );
	setdvar( "coop_qa_rdeath", "" );
	setdvar( "coop_qa_rstance", "" );
	setdvar( "coop_qa_collapse", "" );
	level thread qa_aftermath();
}

// QA: coop_qa_after "stand <n>" puts player n on his feet (the bot cannot press its way up from prone reliably);
// "face <n> <x> <y>" turns him toward that point; "faceplayer <n> <m>" toward player m; "tpopen <n> <x> <y> <z>" puts him
// on a free spot near that point; "bodykey <n>" his body's pose key and his stance -> coop_qa_bodykey
qa_aftermath()
{
	setdvar( "coop_qa_after", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_after" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_after", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "stand" )
			p setstance( "stand" );
		else if ( w[ 0 ] == "faceplayer" && w.size >= 3 && int( w[ 2 ] ) < level.players.size )
		{
			other = level.players[ int( w[ 2 ] ) ];
			to = vectortoangles( other.origin - p geteye() );
			p setplayerangles( to );
		}
		else if ( w[ 0 ] == "tpopen" && w.size >= 5 )
		{
			spot = coopspotnear( ( int( w[ 2 ] ), int( w[ 3 ] ), int( w[ 4 ] ) ), 0 );
			if ( isdefined( spot ) )
				p setorigin( spot );
		}
		else if ( w[ 0 ] == "bodykey" && isdefined( level.coop_bodies ) && isdefined( level.coop_bodies[ int( w[ 1 ] ) ] ) )
			setdvar( "coop_qa_bodykey", level.coop_bodies[ int( w[ 1 ] ) ].coop_key + " " + p getstance() );
		else if ( w[ 0 ] == "face" && w.size >= 4 )
		{
			to = vectortoangles( ( int( w[ 2 ] ), int( w[ 3 ] ), 0 ) - ( p.origin[ 0 ], p.origin[ 1 ], 0 ) );
			p setplayerangles( ( 0, to[ 1 ], 0 ) );
		}
	}
}

// _utility / aftermath adjust_angles_to_player for this player
adjust_angles( stumble_angles )
{
	pa = stumble_angles[ 0 ];
	ra = stumble_angles[ 2 ];
	rv = anglestoright( self.angles );
	fv = anglestoforward( self.angles );
	rva = ( rv[ 0 ], 0, rv[ 1 ] * -1 );
	fva = ( fv[ 0 ], 0, fv[ 1 ] * -1 );
	angles = maps\_utility::vector_multiply( rva, pa );
	angles = angles + maps\_utility::vector_multiply( fva, ra );
	return angles + ( 0, stumble_angles[ 1 ], 0 );
}

// aftermath.gsc player_speed_over_time (@replace): the same speed for every player
player_speed_over_time()
{
	while ( true )
	{
		list = players();
		for ( i = 0; i < list.size; i++ )
			list[ i ] setMoveSpeedScale( level.player_speed / 190 );
		wait 10;
		level.player_speed--;
		if ( level.player_speed < 30 )
			return;
	}
}

// aftermath.gsc player_heartbeat (@replace): each player's heartbeat on his own PC, his own rumble
player_heartbeat()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread heartbeat();
}

heartbeat()
{
	level endon( "stop_heart" );
	self endon( "death" );
	wait 3;
	while ( true )
	{
		if ( !self.coop_falling )
		{
			self playlocalsound( "breathing_heartbeat" );
			wait 0.05;
			self PlayRumbleOnEntity( "damage_light" );
			wait .8;
		}
		wait( 0 + randomfloat( 0.1 ) );
		if ( randomint( 50 ) > level.player_speed )
			wait randomfloat( 1 );
	}
}

// aftermath.gsc slowview (@replace): each player's slow-view shell shock (renewed every 10 s; a fall delays it)
slowview()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread player_slowview();
}

player_slowview()
{
	self endon( "death" );
	while ( true )
	{
		self waittill( "coop_slowview", wait_time );
		if ( isdefined( wait_time ) )
			wait wait_time;
		self thread restart_player_slowview();
		self shellshock( "slowview", 15 );
	}
}

restart_player_slowview()
{
	self endon( "coop_slowview" );
	wait 10;
	self notify( "coop_slowview" );
}

// aftermath.gsc player_wakeup (@replace): the game's steps on every player at the same moments; player 1 where the game puts
// him, the others on a free spot 48-64 units from him; the breathing on each one's PC (player 1's as in the game)
player_wakeup()
{
	maps\_utility::set_vision_set( "aftermath_glow", 0 );
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p setstance( "prone" );
		p shellshock( "aftermath", 18 );
		p notify( "coop_slowview" );
		p disableweapons();
		p freezeControls( true );
		p allowstand( false );
		p allowcrouch( false );
	}

	player_origin = ( -989, 8433, 666 );
	player_angles = ( -18, 25, 0 );
	level.player setorigin( player_origin );
	level.player setplayerangles( player_angles );
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( p == level.player )
			continue;
		spot = wake_spot( player_origin, i );
		if ( !isdefined( spot ) )
			continue;
		p setorigin( spot );
		p setplayerangles( player_angles );
		setdvar( "coop_qa_wake", int( distance( spot, player_origin ) ) + " " + level.coop_qa_wakehow ); // (QA)
	}

	black_overlay = maps\aftermath::create_overlay_element( "overlay_hunted_black", 1 );
	wait 5;
	wait .5;
	black_overlay fadeOverTime( 12 );
	black_overlay.alpha = 0;
	wait 1;
	for ( i = 0; i < list.size; i++ )
		list[ i ] freezeControls( false );
	wait 7;

	partners_local_sound( "sprint_gasp" );
	level.player maps\_utility::play_sound_on_entity( "sprint_gasp" );
	wait .5;
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread recover_player();
	partners_local_sound( "breathing_hurt_start" );
	level.player maps\_utility::play_sound_on_entity( "breathing_hurt_start" );
	partners_local_sound( "breathing_better" );
	level.player thread maps\_utility::play_sound_on_entity( "breathing_better" );

	setsaveddvar( "cg_footsteps", 0 );
	for ( i = 0; i < list.size; i++ )
		list[ i ] setstance( "prone" );
	wait 2;
	for ( i = 0; i < list.size; i++ )
		list[ i ] allowcrouch( true );

	common_scripts\utility::flag_set( "awake" );
	maps\_utility::set_vision_set( "aftermath", 10 );
	wait 10;
	for ( i = 0; i < list.size; i++ )
		list[ i ] allowstand( true );
	black_overlay destroy();
}

// player 2's place in the wreck's cabin, 48-64 units from player 1: along the crashed Sea Knight's long axis (the wreck is map
// geometry; its static parts vehicle_ch46e_damaged_front_piece (-1106 8509) and _rear_piece (-943 8423) give the axis, yaw ~150
// to the nose), with nothing between him and player 1 at 12 and 30 units up (the wreck is map geometry: traces stop at its
// hull; the common side-by-side search put him outside, under the wreck: run aft1). Else the common search.
wake_spot( origin, index )
{
	yaws = [];
	yaws[ 0 ] = 150;
	yaws[ 1 ] = -30;
	dists = [];
	dists[ 0 ] = 56;
	dists[ 1 ] = 64;
	dists[ 2 ] = 48;
	for ( k = 0; k < dists.size; k++ )
	{
		for ( j = 0; j < yaws.size; j++ )
		{
			d = dists[ k ] + ( index - 1 ) * 40;
			c = origin + ( cos( yaws[ j ] ) * d, sin( yaws[ j ] ) * d, 0 );
			if ( !bullettracepassed( origin + ( 0, 0, 12 ), c + ( 0, 0, 12 ), false, undefined ) )
				continue;
			if ( !bullettracepassed( origin + ( 0, 0, 30 ), c + ( 0, 0, 30 ), false, undefined ) )
				continue;
			// the floor under a player's hull, from player 1's height (a bullet trace went through the cabin floor and put him
			// 16 units under it, stuck: run aft4); a hull that starts in a solid does not move
			drop = playerphysicstrace( c + ( 0, 0, 16 ), c - ( 0, 0, 40 ) );
			if ( drop[ 2 ] > c[ 2 ] + 12 || drop[ 2 ] < c[ 2 ] - 36 )
				continue;
			level.coop_qa_wakehow = "axis " + yaws[ j ] + " z " + int( drop[ 2 ] );
			return drop;
		}
	}
	level.coop_qa_wakehow = "near";
	return coopspotnear( origin, 25 );
}

partners_local_sound( alias )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( list[ i ] != level.player )
			list[ i ] playlocalsound( alias );
	}
}

// aftermath.gsc recover on this player's ground reference entity
recover_player()
{
	ent = self.coop_ground;
	angles = self adjust_angles( ( -5, -5, 0 ) );
	ent rotateto( angles, .6, 0.6, 0 );
	ent waittill( "rotatedone" );
	angles = self adjust_angles( ( -15, -20, 0 ) );
	ent rotateto( angles, 2.5, 0, 2.5 );
	ent waittill( "rotatedone" );
	angles = self adjust_angles( ( 5, 5, 0 ) );
	ent rotateto( angles, 2.5, 2, 0.5 );
	ent waittill( "rotatedone" );
	ent rotateto( ( 0, 0, 0 ), 1, 0.2, 0.8 );
}

// aftermath.gsc stumble on this player's ground reference entity; "coop_recovered" on him
player_stumble( stumble_angles, stumble_time, recover_time, no_notify )
{
	self endon( "coop_stop_stumble" );
	if ( common_scripts\utility::flag( "collapse" ) )
		return;
	ent = self.coop_ground;
	stumble_angles = self adjust_angles( stumble_angles );
	ent rotateto( stumble_angles, stumble_time, ( stumble_time / 4 * 3 ), ( stumble_time / 4 ) );
	ent waittill( "rotatedone" );
	base_angles = ( randomfloat( 4 ) - 4, randomfloat( 5 ), 0 );
	base_angles = self adjust_angles( base_angles );
	ent rotateto( base_angles, recover_time, 0, recover_time / 2 );
	ent waittill( "rotatedone" );
	if ( !isdefined( no_notify ) )
		self notify( "coop_recovered" );
}

// aftermath.gsc limp (@replace): each player limps by his own speed
limp()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread player_limp();
}

player_limp()
{
	self endon( "death" );
	self thread player_random_blur();
	while ( true )
	{
		velocity = self getvelocity();
		player_speed = abs( velocity[ 0 ] ) + abs( velocity[ 1 ] );
		if ( player_speed < 10 )
		{
			wait 0.05;
			continue;
		}
		speed_multiplier = player_speed / level.player_speed;
		p = randomfloatrange( 3, 5 );
		if ( randomint( 100 ) < 20 )
			p *= 3;
		r = randomfloatrange( 3, 7 );
		y = randomfloatrange( -8, -2 );
		stumble_angles = ( p, y, r );
		stumble_angles = maps\_utility::vector_multiply( stumble_angles, speed_multiplier );
		stumble_time = randomfloatrange( .35, .45 );
		recover_time = randomfloatrange( .65, .8 );
		self.coop_qa_stumbles++;
		setdvar( "coop_qa_stumble" + self getentitynumber(), self.coop_qa_stumbles ); // (QA)
		self thread player_stumble( stumble_angles, stumble_time, recover_time );
		self waittill( "coop_recovered" );
	}
}

// aftermath.gsc player_random_blur for this player: the blur on his PC only (coopsetblur)
player_random_blur()
{
	level endon( "dying" );
	self endon( "death" );
	while ( true )
	{
		wait 0.05;
		if ( randomint( 100 ) > 10 )
			continue;
		blur = randomint( 3 ) + 2;
		blur_time = randomfloatrange( 0.3, 0.7 );
		recovery_time = randomfloatrange( 0.3, 1 );
		self coopsetblur( blur * 1.2, blur_time );
		wait blur_time;
		self coopsetblur( 0, recovery_time );
		wait 5;
	}
}

// aftermath.gsc player_jump_punishment (@replace): a player who leaves the ground for 0.2 s falls (cooponground: the
// engine's ground entity for any player)
player_jump_punishment()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread jump_punishment();
}

jump_punishment()
{
	self endon( "death" );
	wait 1;
	while ( true )
	{
		wait 0.05;
		if ( self cooponground() )
			continue;
		wait 0.2;
		if ( self cooponground() )
			continue;
		self notify( "coop_stop_stumble" );
		wait 0.2;
		self player_fall();
	}
}

// aftermath.gsc force_fall (@replace), self = a force_fall trigger: each player falls there once
force_fall()
{
	fallen = [];
	count = 0;
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) )
			continue;
		n = who getentitynumber();
		if ( isdefined( fallen[ n ] ) )
			continue;
		fallen[ n ] = true;
		count++;
		who thread player_fall();
		if ( count >= players().size )
			return;
	}
}

// aftermath.gsc fall (@replace): the falling player falls
fall()
{
	self player_fall();
}

// aftermath.gsc fall on this player: his stance, his ground entity, his shell shock and rumble, the pain vision on his PC
player_fall()
{
	if ( !level.allow_fall || self.coop_falling )
		return;
	self.coop_falling = true;
	fall_flag();
	self.coop_qa_falls++;
	setdvar( "coop_qa_fall" + self getentitynumber(), self.coop_qa_falls ); // (QA)

	self setstance( "prone" );
	self thread maps\_utility::play_sound_on_entity( "bodyfall_gravel_large" );
	self thread player_stumble( ( 20, 10, 30 ), .2, 1.5, true );
	wait .2;
	self coopvisionlocal( "aftermath_pain", 0 );
	self PlayRumbleOnEntity( "grenade_rumble" );
	self allowstand( false );
	self allowcrouch( false );
	self viewkick( 127, self.origin );
	self shellshock( "aftermath_fall", 3 );
	self notify( "coop_slowview", 3.5 );
	wait 1.5;
	self thread recover_player();
	self maps\_utility::play_sound_in_space( "sprint_gasp" );
	self maps\_utility::play_sound_in_space( "breathing_hurt_start" );
	self maps\_utility::play_sound_in_space( "breathing_better" );
	self coopvisionlocal( "aftermath", 5 );
	self maps\_utility::play_sound_on_entity( "breathing_better" );

	self.coop_falling = false;
	fall_flag();
	self allowstand( true );
	self allowcrouch( true );
	self notify( "coop_recovered" );
}

// the level flag "fall" (the collapse waits until it is clear): set while any player is falling
fall_flag()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( list[ i ].coop_falling )
		{
			common_scripts\utility::flag_set( "fall" );
			return;
		}
	}
	common_scripts\utility::flag_clear( "fall" );
}

// aftermath.gsc building_collapse (@replace): when any player looks at the building and nobody is falling; both views tilt
building_collapse()
{
	getent( "raze", "targetname" ) waittill( "trigger" );
	center_ent = getent( "building_collapse", "targetname" );
	fov = cos( 45 );
	while ( !any_player_fov( center_ent.origin + ( 0, 0, -1000 ), fov ) )
		wait 0.05;
	common_scripts\utility::flag_waitopen( "fall" );

	common_scripts\utility::flag_set( "collapse" );
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] notify( "coop_stop_stumble" );
	thread maps\_utility::play_sound_in_space( "exp_building_collapse_dist", level.player.origin );

	building = getentarray( center_ent.target, "targetname" );
	common_scripts\utility::array_thread( building, maps\aftermath::collapse, center_ent );
	center_ent moveto( center_ent.origin + ( 0, 0, -3000 ), 7, 4, 0 );
	wait 0.5;
	maps\_utility::exploder( 1 );
	setdvar( "coop_qa_collapse", gettime() ); // (QA)

	for ( i = 0; i < list.size; i++ )
	{
		angles = list[ i ] adjust_angles( ( 0, 0, -20 ) );
		list[ i ].coop_ground rotateto( angles, 2, 1, 1 );
	}
	wait 2;
	wait 1;
	for ( i = 0; i < list.size; i++ )
		list[ i ].coop_ground rotateto( ( 0, 0, 0 ), 3, 1.5, 1.5 );
	wait 2;

	common_scripts\utility::flag_clear( "collapse" );
	common_scripts\utility::flag_set( "collapse_done" );
	for ( i = 0; i < list.size; i++ )
		list[ i ] notify( "coop_recovered" );
	level notify( "recovered" );
}

any_player_fov( org, fov )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( isalive( p ) && maps\_utility::within_fov( p.origin, p getplayerangles(), org, fov ) )
			return true;
	}
	return false;
}

// aftermath.gsc radiation_death (@replace): the game's death on every player at the same moment, then the end
radiation_death()
{
	common_scripts\utility::flag_wait( "radiation_death" );
	level notify( "dying" );
	setdvar( "coop_qa_rdeath", gettime() ); // (QA)
	thread maps\aftermath::hud_hide();
	setblur( 0, .5 );
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p setstance( "prone" );
		p freezeControls( true );
		p thread maps\_utility::play_sound_on_entity( "bodyfall_gravel_large" );
		p thread player_stumble( ( 20, 10, 30 ), .2, 1.5 );
	}
	wait .2;
	maps\_utility::set_vision_set( "aftermath_pain", 0 );
	level.player maps\_utility::waittill_notify_or_timeout( "coop_recovered", 4 );
	stances = "";
	for ( i = 0; i < list.size; i++ )
		stances = stances + "p" + i + " " + list[ i ] getstance() + " ";
	setdvar( "coop_qa_rstance", stances ); // (QA)

	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p PlayRumbleOnEntity( "grenade_rumble" );
		p allowstand( false );
		p allowcrouch( false );
		angles = p adjust_angles( ( 0, 0, -20 ) );
		p.coop_ground rotateto( angles, 6, 3, 1 );
	}
	wait 3;
	maps\_utility::set_vision_set( "aftermath_glow", 6 );
	wait 3;
	level notify( "stop_heart" );
	wait 2;

	white_overlay = maps\aftermath::create_overlay_element( "overlay_hunted_white", 0 );
	white_overlay fadeOverTime( 3 );
	white_overlay.alpha = 1;
	wait 5;
	black_overlay = maps\aftermath::create_overlay_element( "black", 0 );
	black_overlay fadeOverTime( .1 );
	black_overlay.alpha = 1;
	wait 2;
	SetSavedDvar( "hud_showStance", 0 );
	maps\_utility::nextmission();
}
