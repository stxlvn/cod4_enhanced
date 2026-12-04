// All In (launchfacility_a): the rope down the vent at the level's end, for two players (plan: stage 1 row 8, "rope: together").
//
// The game had one rope use: whoever pressed it, level.player went down on the level's rope and the level faded 5.2 s later,
// so player 2 stayed on the concrete. A text patch in player_rappel runs rappel_all instead: every player hooks up himself
// with Use at the same trigger; the first takes the level's rope (player_rappel_node), the second a second rope of the same
// kind beside it (36 units to a free side, shown with its idle loop from the moment the rope objective is given), each on his
// own rig with the level's view lerp and animation. The squad follows the first as in the game; the fade waits until every
// living player has been on his rope for the game's 5.2 s; a player who has not hooked up 20 s after the first is hooked up.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

// self = level; trig = trig_rappel, objModel = the glowing rope coil, node = player_rappel_node, rope = the level's rope
rappel_all( trig, objModel, node, rope )
{
	second = second_anchor( node );
	rope2 = maps\_utility::spawn_anim_model( "player_rope" );
	second thread maps\_anim::anim_loop_solo( rope2, "rappel_idle_for_player", undefined, "stop_idle" );
	anchors = [];
	anchors[ 0 ] = node;
	anchors[ 1 ] = second;
	ropes = [];
	ropes[ 0 ] = rope;
	ropes[ 1 ] = rope2;

	level.coop_rappel_used = 0;
	level.coop_rappel_done = 0;
	thread rappel_timeout( anchors, ropes );
	while ( level.coop_rappel_used < level.players.size )
	{
		trig waittill( "trigger", who );
		if ( !isplayer( who ) || isdefined( who.coop_rappel ) )
			continue;
		if ( !level.coop_rappel_used )
		{
			// the level's steps at the first rope use
			objModel setmodel( "rope_coil" );
			common_scripts\utility::flag_set( "obj_rappel_complete" );
			thread squad_rappel();
		}
		k = level.coop_rappel_used;
		who.coop_rappel = true;
		level.coop_rappel_used++;
		who thread rappel_one( anchors[ k ], ropes[ k ], k );
		if ( level.coop_rappel_used >= level.players.size )
			trig common_scripts\utility::trigger_off();
	}
}

// the second rope's anchor: beside the node on a side with a clear line from it (right, left, behind), else the node itself
second_anchor( node )
{
	right = anglestoright( node.angles );
	forward = anglestoforward( node.angles );
	sides = [];
	sides[ 0 ] = right * 36;
	sides[ 1 ] = right * -36;
	sides[ 2 ] = forward * -36;
	spot = node.origin;
	for ( i = 0; i < sides.size; i++ )
	{
		from = node.origin + ( 0, 0, 32 );
		if ( bullettracepassed( from, from + sides[ i ], false, undefined ) )
		{
			spot = node.origin + sides[ i ];
			break;
		}
	}
	anchor = spawn( "script_origin", spot );
	anchor.angles = node.angles;
	setdvar( "coop_qa_rope2", int( spot[ 0 ] - node.origin[ 0 ] ) + " " + int( spot[ 1 ] - node.origin[ 1 ] ) + " " + int( spot[ 2 ] - node.origin[ 2 ] ) );
	return anchor;
}

// a player hooks up on his rope (the level's player_rappel steps with this player; the caller counted him)
rappel_one( anchor, rope, index )
{
	setdvar( "coop_rappel" + self getentitynumber(), "rope" + index );
	self enableinvulnerability();
	self disableweapons();
	model = maps\_utility::spawn_anim_model( "player_rappel" );
	model hide();
	anchor maps\_anim::anim_first_frame_solo( model, "rappel" );
	model maps\_coop_common::lerp_view_to_tag( self, "tag_player", 0.5, 0.9, 35, 35, 45, 0 );
	anchor thread maps\_anim::anim_single_solo( model, "rappel" );
	rope notify( "stop_idle" );
	anchor notify( "stop_idle" );
	anchor thread maps\_anim::anim_single_solo( rope, "rappel_for_player" );
	self thread rappel_down();
}

// the game's 5.2 s from the rope use to the fade, per player: weapons back at 4.95 s
rappel_down()
{
	wait 4.95;
	self enableweapons();
	wait 0.25;
	level.coop_rappel_done++;
	setdvar( "coop_rappel" + self getentitynumber(), "down" );
}

// a player who has not hooked up 20 s after the first is hooked up on the free rope
rappel_timeout( anchors, ropes )
{
	while ( !level.coop_rappel_used )
		wait 0.05;
	for ( t = 0; t < 20 && level.coop_rappel_used < living_players(); t += 0.25 )
		wait 0.25;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !isdefined( p.coop_rappel ) && level.coop_rappel_used < anchors.size )
		{
			k = level.coop_rappel_used;
			p.coop_rappel = true;
			level.coop_rappel_used++;
			setdvar( "coop_rappel_timeout", p getentitynumber() );
			p thread rappel_one( anchors[ k ], ropes[ k ], k );
		}
	}
}

living_players()
{
	n = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) )
			n++;
	}
	return n;
}

// player_squad_rappel: the squad's part as in the game (timed from the first rope use); the fade waits for every player's
squad_rappel()
{
	wait 1.2;
	level.price notify( "rappel_down_vent" );
	wait 1;
	level.grigsby notify( "rappel_down_vent" );
	maps\_utility::set_vision_set( "launchfacility_a_rappel", 4 );
	wait 2;
	level thread maps\_utility::radio_dialogue( "launchfacility_a_price_inside_facility" );
	wait 1;
	while ( level.coop_rappel_done < living_players() )
		wait 0.05;
	common_scripts\utility::flag_set( "level_fade_out" );
}
