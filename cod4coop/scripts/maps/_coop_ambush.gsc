// The Sins of the Father (ambush) for two players (plan: stage 3, row 16).
// Text patches in ambush.gsc call this module in a session:
// - any player's shot or grenade counts as "the player acted" (the checkpoint takeover, the convoy's early fail and early
//   start, the iron fence fight); each player's grenades notify their own thrower;
// - the intro and the "Two hours later" fade freeze both; the ambush setup puts player 2 out of sight with player 1 and then
//   on the guard tower floor beside him, with the same Remington -> RPD swap and weapons off / on;
// - both invulnerable while the tower falls; the blackout and wake-up for both (player 2 prone beside player 1, same angles,
//   one shared view sway, frozen 21 s, so the son's escape crosses both views);
// - the son's roof jump waits for every player at the roof trigger (at most 15 s); the forced path lowers both weapons;
// - walk speed, the apartment MG kill zones (the player who walks in is the one the MG kills), MG targets, the son's shield
//   and proximity, the village BMP turret: per player / any player;
// - developer start points put player 2 beside player 1.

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

up( p )
{
	return isalive( p ) && !isdefined( p.coop_isdown );
}

nearest_player( org )
{
	best = level.player;
	bestd = undefined;
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( !up( list[ i ] ) )
			continue;
		d = distancesquared( list[ i ].origin, org );
		if ( !isdefined( bestd ) || d < bestd )
		{
			best = list[ i ];
			bestd = d;
		}
	}
	return best;
}

nearest_player_dist2d( org )
{
	return distance2d( nearest_player( org ).origin, org );
}

any_player_in_sight( from, ignore )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( isalive( list[ i ] ) && bullettracepassed( from, list[ i ] geteye(), false, ignore ) )
			return true;
	}
	return false;
}

// ---- actions (the game's set_flag_on_player_action / grenade_notifies on level.player) ----

set_flag_on_player_action( flag_str, flash, grenade )
{
	level notify( "kill_action_flag" );
	level endon( "kill_action_flag" );
	level endon( flag_str );

	if ( common_scripts\utility::flag( flag_str ) )
		return;

	waiter = spawnstruct();
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread action_watch( waiter, flag_str, flash, grenade, i );
	waiter waittill( "action", who );
	setdvar( "coop_qa_amb_" + flag_str, who ); // (QA: who acted)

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
	waiter notify( "action", index );
}

// (level.player thread at level start, after _load: every player)
grenade_notifies()
{
	list = players();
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

// ---- walk speed (the game's set_playerspeed, every player; the caller still waits for the transition) ----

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
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread player_speed( speed, transition );
	if ( isdefined( transition ) && transition > 0 )
		wait abs( int( transition * 4 ) ) * 0.5;
}

// ---- freezes ----

// the intro (_introscreen ambush_intro freezes level.player until introscreen_complete)
intro_partners_frozen()
{
	if ( !coop_on() )
		return;
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] freezecontrols( true );
	org = level.players[ 1 ].origin;
	level maps\_utility::waittill_notify_or_timeout( "introscreen_complete", 40 );
	setdvar( "coop_qa_amb_intromove", int( distance( org, level.players[ 1 ].origin ) ) ); // (QA: 0 = held still)
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] freezecontrols( false );
}

players_freeze( frozen )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] freezecontrols( frozen );
}

// ---- the checkpoint's tower guards: one per player ----

// self = a checkpoint guard, after flag_wait( "takeover_force" ): the tower guards turn hostile 1.5 s after the first shot in a
// session (the game: 0.5), time for the second sniper's shot
checkpoint_guy_wait()
{
	if ( coop_on() && isdefined( self.script_aigroup ) && self.script_aigroup == "tower_guy" )
		wait 1.5;
	else
		wait 0.5;
}

// ---- the ambush setup ----

partners_out_of_sight( ent )
{
	if ( !coop_on() )
		return;
	for ( i = 1; i < level.players.size; i++ )
	{
		spot = coopspotnear( ent.origin, ent.angles[ 1 ] );
		if ( isdefined( spot ) )
			level.players[ i ] setorigin( spot );
		level.players[ i ] setplayerangles( ent.angles );
	}
}

partners_to_tower( node )
{
	if ( !coop_on() )
		return;
	angles = node.angles + ( 13, 0, 0 );
	for ( i = 1; i < level.players.size; i++ )
	{
		spot = tower_spot( node.origin, node.angles[ 1 ] );
		if ( isdefined( spot ) )
		{
			level.players[ i ] setorigin( spot );
			setdvar( "coop_qa_amb_tower" + i, int( distance( spot, node.origin ) ) + " " + int( spot[ 2 ] - node.origin[ 2 ] ) + " " + level.coop_qa_towerhow ); // (QA)
		}
		level.players[ i ] setplayerangles( angles );
	}
}

// a spot on the guard tower floor beside player 1's start node: 40, 48, then 34 units behind / beside / diagonal from his
// facing, that a player hull can move to from his spot (the tower's walls stop it), the floor under it within 12 units of his
// height, not on Griggs. Else the common search.
tower_spot( origin, yaw )
{
	offs = [];
	offs[ 0 ] = 180;
	offs[ 1 ] = 90;
	offs[ 2 ] = -90;
	offs[ 3 ] = 135;
	offs[ 4 ] = -135;
	offs[ 5 ] = 45;
	offs[ 6 ] = -45;
	dists = [];
	dists[ 0 ] = 40;
	dists[ 1 ] = 48;
	dists[ 2 ] = 34;
	for ( k = 0; k < dists.size; k++ )
	{
		for ( j = 0; j < offs.size; j++ )
		{
			a = yaw + offs[ j ];
			c = origin + ( cos( a ) * dists[ k ], sin( a ) * dists[ k ], 0 );
			reach = playerphysicstrace( origin + ( 0, 0, 16 ), c + ( 0, 0, 16 ) );
			if ( distance( reach, c + ( 0, 0, 16 ) ) > 1 )
				continue;
			drop = playerphysicstrace( c + ( 0, 0, 16 ), c - ( 0, 0, 40 ) );
			if ( drop[ 2 ] > origin[ 2 ] + 12 || drop[ 2 ] < origin[ 2 ] - 12 )
				continue;
			if ( isdefined( level.mark ) && distance2d( drop, level.mark.origin ) < 32 )
				continue;
			level.coop_qa_towerhow = "tower " + offs[ j ] + " " + dists[ k ];
			return drop;
		}
	}
	level.coop_qa_towerhow = "near";
	return coopspotnear( origin, yaw );
}

// after player 1's kit swap (the game then disables player 1's weapons)
partners_ambush_kit()
{
	if ( !coop_on() )
		return;
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p hasweapon( "remington700" ) )
		{
			p takeweapon( "remington700" );
			p giveweapon( "rpd" );
			p switchtoweapon( "rpd" );
		}
		p disableweapons();
		setdvar( "coop_qa_amb_kit" + i, p hasweapon( "rpd" ) + " " + p hasweapon( "remington700" ) ); // (QA: rpd, remington)
	}
}

players_enableweapons()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( !isdefined( list[ i ].coop_isdown ) )
			list[ i ] enableweapons();
	}
}

players_disableweapons()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( !isdefined( list[ i ].coop_isdown ) )
			list[ i ] disableweapons();
	}
}

// ---- the tower fall ----

tower_fall_players()
{
	if ( !coop_on() )
		return;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( up( level.players[ i ] ) )
			level.players[ i ] enableinvulnerability();
	}
	setdvar( "coop_qa_amb_fall", int( distance( level.players[ 1 ].origin, level.player.origin ) ) ); // (QA)
}

players_earthquake( scale, duration, radius )
{
	earthquake( scale, duration, level.player.origin, radius );
	list = players();
	for ( i = 1; i < list.size; i++ )
	{
		if ( distance( list[ i ].origin, level.player.origin ) > radius )
			earthquake( scale, duration, list[ i ].origin, radius );
	}
}

// ---- the blackout and the wake-up (@replace ambush_tower_blackout: the game's steps at the game's times, on every player) ----

ambush_tower_blackout()
{
	maps\_coop_common::players_setthreatbiasgroup( "oblivious" );

	black = maps\ambush::create_overlay_element( "black", 1 );

	list = players();
	ent = getent( "player_outofsight", "targetname" );
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p shellshock( "default", 20 );
		spot = ent.origin;
		if ( i > 0 )
			spot = coopspotnear( ent.origin, ent.angles[ 1 ] );
		if ( isdefined( spot ) )
			p setorigin( spot );
		p setplayerangles( ent.angles );
		p enableinvulnerability();
	}

	wait 1;

	node = getnode( "startnodemark_village", "targetname" );
	level.mark notify( "killanimscript" );
	level.mark teleport( node.origin, node.angles );

	player_origin = ( -439, -197, 9 );
	player_angles = ( -25, 40, 0 );

	level.player setorigin( player_origin );
	level.player setplayerangles( player_angles );
	for ( i = 1; i < list.size; i++ )
	{
		spot = wake_spot( player_origin, player_angles[ 1 ], i, node.origin );
		if ( isdefined( spot ) )
		{
			list[ i ] setorigin( spot );
			setdvar( "coop_qa_amb_wake" + i, int( distance( spot, player_origin ) ) + " " + level.coop_qa_wakehow ); // (QA)
		}
		list[ i ] setplayerangles( player_angles );
	}
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p setstance( "prone" );
		p disableweapons();
		p allowstand( false );
		p allowcrouch( false );
		p freezecontrols( true );
	}

	wait 1;

	setsaveddvar( "sm_sunsamplesizenear", level.sm_sunsamplesizenear );

	black fadeovertime( 3 );
	black.alpha = 0;

	thread ambush_recover();
	wait 2;
	level.badguy_jeep notify( "unload", "all" );
	maps\_utility::exploder( 1 );
	wait 7;

	level.badguy_jeep maps\ambush::uaz_vehicle_anims_clear();
	level.badguy_jeep notify( "death" );

	common_scripts\utility::flag_set( "son_of_zakhaev_money_shot" );

	wait 10;

	black destroy();

	for ( i = 0; i < list.size; i++ )
	{
		list[ i ] freezecontrols( false );
		list[ i ] allowstand( true );
		list[ i ] allowcrouch( true );
	}

	common_scripts\utility::flag_set( "ambush_recovered" );

	wait 2;
	for ( i = 0; i < list.size; i++ )
	{
		if ( isdefined( list[ i ].coop_isdown ) )
			continue;
		list[ i ] enableweapons();
		list[ i ] disableinvulnerability();
	}

	maps\_coop_common::players_setthreatbiasgroup( "player" );
}

// player 2's wake spot: 56, 64, then 48 units to the left (yaw + 90) or right (yaw - 90) of player 1's view, nothing between
// them at 12 and 30 units up, the floor within reach, not on Griggs's node. Else the common search.
wake_spot( origin, yaw, index, avoid )
{
	sides = [];
	sides[ 0 ] = yaw + 90;
	sides[ 1 ] = yaw - 90;
	dists = [];
	dists[ 0 ] = 56;
	dists[ 1 ] = 64;
	dists[ 2 ] = 48;
	for ( k = 0; k < dists.size; k++ )
	{
		for ( j = 0; j < sides.size; j++ )
		{
			d = dists[ k ] + ( index - 1 ) * 40;
			c = origin + ( cos( sides[ j ] ) * d, sin( sides[ j ] ) * d, 0 );
			if ( !bullettracepassed( origin + ( 0, 0, 12 ), c + ( 0, 0, 12 ), false, undefined ) )
				continue;
			if ( !bullettracepassed( origin + ( 0, 0, 30 ), c + ( 0, 0, 30 ), false, undefined ) )
				continue;
			drop = playerphysicstrace( c + ( 0, 0, 16 ), c - ( 0, 0, 40 ) );
			if ( drop[ 2 ] > c[ 2 ] + 12 || drop[ 2 ] < c[ 2 ] - 36 )
				continue;
			if ( distance2d( drop, avoid ) < 40 )
				continue;
			level.coop_qa_wakehow = "side " + j + " " + d;
			return drop;
		}
	}
	level.coop_qa_wakehow = "near";
	return coopspotnear( origin, yaw );
}

// @replace ambush_recover: the game's view sway on one ground reference entity for every player (both have the same angles)
ambush_recover()
{
	ground_ref_ent = spawn( "script_model", ( 0, 0, 0 ) );
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] playerSetGroundReferenceEnt( ground_ref_ent );

	motion = [];
	motion[ 0 ][ "angles" ] = ( 10, -40, -10 );
	motion[ 0 ][ "time" ] = ( 0, 0, 0 );

	motion[ 1 ][ "angles" ] = ( 0, 25, 0 );
	motion[ 1 ][ "time" ] = ( 3.3, 3.3, 0 );

	motion[ 2 ][ "angles" ] = ( -5, 30, 3 );
	motion[ 2 ][ "time" ] = ( 1, 0, 1 );

	motion[ 3 ][ "angles" ] = ( -1, 30, -3 );
	motion[ 3 ][ "time" ] = ( 3, 3, 0 );

	motion[ 4 ][ "angles" ] = ( 0, 30, -4 );
	motion[ 4 ][ "time" ] = ( 1, 0, 1 );

	motion[ 5 ][ "angles" ] = ( -3, 28, -2 );
	motion[ 5 ][ "time" ] = ( 0.65, 0.65, 0 );

	// explosion
	motion[ 6 ][ "angles" ] = ( 20, -10, 15 );
	motion[ 6 ][ "time" ] = ( 0.7, 0, .4 );

	motion[ 7 ][ "angles" ] = ( 0, -16, 0 );
	motion[ 7 ][ "time" ] = ( 4, 2, 2 );

	// running
	motion[ 8 ][ "angles" ] = ( 10, -70, 0 );
	motion[ 8 ][ "time" ] = ( 3.5, 2, 1.5 );

	motion[ 9 ][ "angles" ] = ( 0, -20, 0 );
	motion[ 9 ][ "time" ] = ( 2, 1, 0 );

	for ( i = 0; i < motion.size; i++ )
	{
		angles = maps\ambush::adjust_angles_to_player( motion[ i ][ "angles" ] );
		time = motion[ i ][ "time" ][ 0 ];
		acc = motion[ i ][ "time" ][ 1 ];
		dec = motion[ i ][ "time" ][ 2 ];

		if ( time == 0 )
			ground_ref_ent.angles = angles;
		else
		{
			ground_ref_ent rotateto( angles, time, acc, dec );
			ground_ref_ent waittill( "rotatedone" );
		}
	}

	ground_ref_ent rotateto( ( 0, 0, 0 ), 1, 0.5, 0.5 );
	ground_ref_ent waittill( "rotatedone" );

	for ( i = 0; i < list.size; i++ )
		list[ i ] playerSetGroundReferenceEnt( undefined );
}

// ---- the roof: the son's jump waits for every player (at most 15 s) ----

wait_both_on_roof()
{
	if ( !coop_on() )
		return;
	trigger = getent( "apartment_suicide", "targetname" );
	if ( !isdefined( trigger ) )
		return;
	trigger thread roof_watch();
	start = gettime();
	while ( gettime() - start < 15000 && !all_on_roof( trigger ) )
		wait 0.05;
	trigger notify( "coop_roof_done" );
	setdvar( "coop_qa_amb_roofwait", int( ( gettime() - start ) / 1000 ) + " " + all_on_roof( trigger ) ); // (QA)
}

roof_watch()
{
	self endon( "coop_roof_done" );
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( isdefined( who ) && isplayer( who ) )
			who.coop_on_roof = true;
	}
}

all_on_roof( trigger )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !up( p ) )
			continue;
		if ( p istouching( trigger ) )
			p.coop_on_roof = true;
		if ( !isdefined( p.coop_on_roof ) )
			return false;
	}
	return true;
}

// ---- the apartment MG nests ----

// @replace apartment_mg_killzone: aim at the player who walked into the zone, while he stays in it. (The game's nests stopped on
// "mg_player_kill", the end of the mission in single player; in co-op a victim goes down, and both nests stood still for the
// rest of the level for the other player)
apartment_mg_killzone( kill_trigger, zone_trigger, ender )
{
	level endon( ender );

	kill_trigger thread apartment_mg_kill( self, ender );

	while ( true )
	{
		self maps\ambush::shoot_mg_targets();
		zone_trigger waittill( "trigger", who );

		self notify( "stop_targeting" );
		if ( !isdefined( who ) || !isplayer( who ) )
			who = level.player;
		self settargetentity( who );
		while ( isdefined( who ) && who istouching( zone_trigger ) )
			wait 0.5;
	}
}

// @replace apartment_mg_kill (self = the kill trigger): the player who walked in is the one the MG kills (the game: level.player
// whoever walked in); stops on him when he is down and gives him his health shield back. Then it waits for the next one who
// is up inside (the other player, or the same one revived there): the game's "mg_player_kill" for the whole level is not sent
apartment_mg_kill( mg, ender )
{
	level endon( ender );

	for ( ;; )
	{
		who = undefined;
		for ( ;; )
		{
			self waittill( "trigger", who );
			if ( isdefined( who ) && isplayer( who ) && up( who ) )
				break;
		}

		setdvar( "coop_qa_amb_mgkill", who getentitynumber() ); // (QA)
		if ( !isdefined( level.coop_qa_amb_mgkills ) )
			level.coop_qa_amb_mgkills = 0;
		level.coop_qa_amb_mgkills++;
		setdvar( "coop_qa_amb_mgkills", level.coop_qa_amb_mgkills ); // (QA: victims so far)

		who mg_kill_one( mg );
	}
}

// (self = the victim) the MG's fire until he is down; his health shield back then
mg_kill_one( mg )
{
	self endon( "death" );
	self enablehealthshield( false );

	damage = 25 / getdvarfloat( "player_damagemultiplier" );

	while ( up( self ) )
	{
		self dodamage( damage, mg.origin );
		wait 0.05;
	}
	self enablehealthshield( true );
}

// shoot_mg_targets: the targets nearest the player nearest this MG
nearest_player_origin( org )
{
	return nearest_player( org ).origin;
}
