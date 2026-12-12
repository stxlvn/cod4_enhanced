// Boarding the rescue helicopter at a level's end, for two players. MW2 rows "vehicle ride: second seat" and "waits for both
// with a timeout".
//
// Heat (village_defend): rescue_chopper waited for level.player at the Sea Knight's ramp, played his boarding (rescue_ride)
// and the level flew off with whoever was aboard: a partner left on the ground stayed there when the level ended. A patch in
// rescue_chopper runs heat_rescue instead: each player boards on his own when he reaches the ramp (player 1 with the level's
// rescue_ride, player 2 with the same rig animation on an anchor beside player 1's seat); the first one aboard sets
// player_made_it as the level does (friendlies board, the countdown stops); a patch in seaknight_departure_sequence holds the
// take-off until every living player is aboard, at most 30 s after the friendlies, then seats the late one.


heat_rescue( trigger )
{
	if ( !isdefined( level.coop_board_side ) )
		level.coop_board_side = 40;
	if ( getdvar( "coop_qa_boardside" ) != "" )
		level.coop_board_side = getdvarint( "coop_qa_boardside" );
	level.coop_boarded = [];
	level.coop_board_trigger = trigger;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread heat_board_watch( trigger, i );

	common_scripts\utility::flag_wait( "player_made_it" );
	thread heat_seat_downed_watch();
	thread maps\village_defend::rescue_teleport_friendlies();
	thread heat_failsafe();
	if ( isdefined( level.hudelem ) )
		level.hudelem destroy();

	common_scripts\utility::flag_wait( "outtahere" );
	wait 2;
	//"Baseplate this is Gryphon Two-Seven. We got 'em and we're comin' home. Out."
	maps\_utility::radio_dialogue_queue( "cominhome" );
	wait 1;
	maps\_utility::nextmission();
}

// the level's rescue_failsafe (the level ends 45 s after player_made_it whatever happens: friendlies that never board) with
// room for the take-off's wait for a late player (30 s after the friendlies, then 10 s to seat him): 90 s with two players
// (QA g3: the 45 s cut the wait short and the level ended with player 2 on the ground)
heat_failsafe()
{
	if ( isdefined( level.players ) && level.players.size > 1 )
		wait 90;
	else
		wait 45;
	maps\_utility::nextmission();
}

heat_board_watch( trigger, index )
{
	self endon( "death" );
	level endon( "coop_board_seated" );
	while ( distance( self.origin, trigger.origin ) >= trigger.radius )
		wait 0.05;
	if ( common_scripts\utility::flag( "seaknight_unboardable" ) )
	{
		// too late, as in the game: the sniper
		sniperSoundSource = getent( "intro_tank_tower_target", "targetname" );
		sniperSoundSource playsound( level.sniperfx );
		wait 0.1;
		self doDamage( self.health + 10000, self.origin );
		return;
	}
	// (on its own thread: the timeout's coop_board_seated ended this one, and a boarding begun in its last 0.25 s stopped half
	// way, the player linked to a rig with no weapons)
	self thread heat_board( index );
}

// a downed player is seated (and stands up) as soon as the other is aboard: the one aboard stays linked and cannot revive him
// (before, he bled out on the ground, or aboard after the 30 s wait, and the mission failed at the take-off)
heat_seat_downed_watch()
{
	while ( !heat_all_aboard() )
	{
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && isdefined( p.coop_isdown ) && !isdefined( level.coop_boarded[ i ] ) )
			{
				setdvar( "coop_boardlate" + i, "down" ); // (QA)
				p thread heat_board( i );
			}
		}
		wait 0.25;
	}
}

heat_board( index )
{
	if ( isdefined( level.coop_boarded[ index ] ) )
		return;
	level.coop_boarded[ index ] = true;
	board_state( index, "boarding" );
	if ( isdefined( self.coop_isdown ) )
		self thread board_get_up();
	if ( !common_scripts\utility::flag( "player_made_it" ) )
		common_scripts\utility::flag_set( "player_made_it" );
	// what the level does for level.player at player_made_it (village_defend_code seaknight)
	self enableinvulnerability();
	self.attackeraccuracy = 0;
	if ( self == level.player )
		maps\village_defend::rescue_ride();
	else
		self board_seaknight( level.seaknight1, "player_carry", "village_player_getin", level.coop_board_side );
	board_state( index, "aboard" );
}

// a player's boarding state in the level (a checkpoint holds it; a dvar did not: after a reload, or on a PC that started the
// level fresh, it was another), and in a dvar for QA
board_state( index, state )
{
	if ( !isdefined( level.coop_board_state ) )
		level.coop_board_state = [];
	level.coop_board_state[ index ] = state;
	setdvar( "coop_board" + index, state ); // (QA)
}

// a player's boarding on his own anchor beside tag_detach: the level's rescue_ride steps (rig in its first frame, view lerp
// to tag_player, the boarding animation, then a delta link to look around)
board_seaknight( heli, rigname, anime, side )
{
	self disableweapons();
	tagangles = heli gettagangles( "tag_detach" );
	anchor = spawn( "script_model", heli gettagorigin( "tag_detach" ) + maps\_utility::vector_multiply( anglestoright( tagangles ), side ) );
	anchor setmodel( "tag_origin" );
	anchor.angles = tagangles;
	anchor linkto( heli, "tag_detach" );
	rig = maps\_utility::spawn_anim_model( rigname );
	rig hide();
	anchor maps\_anim::anim_first_frame_solo( rig, anime, "tag_origin" );
	rig linkto( anchor, "tag_origin" );
	rig maps\_coop_common::lerp_view_to_tag( self, "tag_player", 0.5, 0.9, 35, 35, 45, 0 );
	anchor maps\_anim::anim_single_solo( rig, anime, "tag_origin" );
	self enableweapons();
	self playerlinktodelta( rig, "tag_player", 1, 20, 45, 5, 25 );
}

// seaknight_departure_sequence, after the friendlies are aboard: the take-off waits for every living player, at most 30 s;
// a player still outside then is seated (QA and stragglers; the level's own cut-off already passed)
heat_wait_all_boarded()
{
	for ( t = 0; t < 30; t += 0.25 )
	{
		if ( heat_all_aboard() )
			return;
		wait 0.25;
	}
	level notify( "coop_board_seated" );
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !isdefined( level.coop_boarded[ i ] ) )
		{
			setdvar( "coop_boardlate" + i, "1" ); // QA trace: seated after the timeout
			p thread heat_board( i );
		}
	}
	for ( t = 0; t < 10 && !heat_all_aboard_linked(); t += 0.25 )
		wait 0.25;
}

heat_all_aboard()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && !isdefined( level.coop_boarded[ i ] ) )
			return false;
	}
	return true;
}

heat_all_aboard_linked()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !isalive( level.players[ i ] ) )
			continue;
		if ( !isdefined( level.coop_board_state ) || !isdefined( level.coop_board_state[ i ] ) || level.coop_board_state[ i ] != "aboard" )
			return false;
	}
	return true;
}

// a downed player who is seated stands up first (his bleed-out ends: maps\_coop downed), invulnerable as the others aboard
board_get_up()
{
	self maps\_coop::get_up(); // (ends with wait 1 and disableinvulnerability)
	self enableinvulnerability();
}
