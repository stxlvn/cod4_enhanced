// Game Over (jeepride) for two players: the ride (plan stage 3 "Game Over": the UAZ, a second place; found as a blocker by the
// mission survey: player 2 fell off at the start and stayed there while player 1 rode 15000 units away).
//
// The game links level.player to a hidden seat model of the ride (fake_position 999 sets level.playerlinkmodel; its tag
// polySurface1) and links him again whenever the ride changes (player_link_update / _delta, the swap to a dummy truck). Text
// patches of jeepride.gsc / jeepride_code.gsc call this module in a session: the other player gets a seat of his own beside
// player 1's (a tag_origin model linked to the same seat model, so it follows every swap) and is linked whenever player 1 is,
// with the same view influence; at the bridge (the black fade of bridge_transition) he is carried beside player 1's start spot
// on a mover, as the game carries player 1 (put there at once, he fell through the bridge in QA), with the same shell shock.

#include common_scripts\utility;
#include maps\_utility;

coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

others()
{
	out = [];
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != level.player && isalive( level.players[ i ] ) )
			out[ out.size ] = level.players[ i ];
	}
	return out;
}

// the seat's offset from player 1's in his seat's frame (QA: coop_qa_jeepoff "<forward> <right> <up>")
seat_offset()
{
	// QA frames of three seats: 36 to the right is in the back of the truck with the squad (36 to the left hung outside the
	// side, 40 back sat on the tailgate)
	off = ( 0, 36, 0 );
	if ( getdvar( "coop_qa_jeepoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_jeepoff" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
	}
	return off;
}

// fake_position 999: player 1's new seat model; the other player's seat beside it
partner_seat( model )
{
	if ( !coop_on() )
		return;
	org = model gettagorigin( "polySurface1" );
	angles = model gettagangles( "polySurface1" );
	off = seat_offset();
	seat = spawn( "script_model", org + anglestoforward( angles ) * off[ 0 ] + anglestoright( angles ) * off[ 1 ] + ( 0, 0, off[ 2 ] ) );
	seat setmodel( "tag_origin" );
	seat.angles = angles;
	seat linkto( model );
	if ( isdefined( level.coop_jeep_seat ) )
		level.coop_jeep_seat delete();
	level.coop_jeep_seat = seat;
}

// player 1 was (re)linked to his seat: the others to theirs, the same way
partner_link( influence, delta )
{
	if ( !coop_on() || !isdefined( level.coop_jeep_seat ) || isdefined( level.coop_jeep_done ) )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p unlink();
		if ( delta )
			p playerlinktodelta( level.coop_jeep_seat, "tag_origin", influence );
		else
			p playerlinkto( level.coop_jeep_seat, "tag_origin", influence );
		setdvar( "coop_jeep" + p getentitynumber(), "seat" );
	}
}

// bridge_transition, under the black fade: the others beside player 1's start spot on the bridge (on ground, bridge_spot)
partner_to_bridge( spot )
{
	if ( !coop_on() )
		return;
	level.coop_jeep_done = true;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p unlink();
		p thread fudge_move( bridge_spot( spot, i + 1, p ), 280 );
		p setplayerangles( spot.angles );
		p shellshock( "jeepride_bridgebang", 15 );
		setdvar( "coop_jeep" + p getentitynumber(), "bridge" );
	}
}

// a spot beside player 1's on the bridge with ground under it near his height (QA: 48 units to the right was over the void and
// player 2 fell under the bridge): right, left, behind, ahead at 48 * k units; else player 1's spot itself
bridge_spot( spot, k, p )
{
	right = anglestoright( spot.angles );
	forward = anglestoforward( spot.angles );
	dirs = [];
	dirs[ 0 ] = right;
	dirs[ 1 ] = right * -1;
	dirs[ 2 ] = forward * -1;
	dirs[ 3 ] = forward;
	for ( i = 0; i < dirs.size; i++ )
	{
		place = spot.origin + dirs[ i ] * ( 48 * k );
		trace = bullettrace( place + ( 0, 0, 48 ), place - ( 0, 0, 96 ), false, p );
		if ( trace[ "fraction" ] < 1 && abs( trace[ "position" ][ 2 ] - spot.origin[ 2 ] ) < 64 )
		{
			setdvar( "coop_qa_jeepbridge", "dir" + i ); // (QA)
			return trace[ "position" ];
		}
	}
	setdvar( "coop_qa_jeepbridge", "spot" ); // (QA)
	return spot.origin;
}

// _utility's player_fudge_moveto for this player (what bridge_transition does to player 1): carried to the spot on a mover and
// let go there (put there at once, player 2 fell through the bridge: QA n14 / n15)
fudge_move( dest, rate )
{
	org = spawn( "script_origin", self.origin );
	self linkto( org );
	movetime = distance( self.origin, dest ) / rate;
	if ( movetime < 0.1 )
		movetime = 0.1;
	org moveto( dest, movetime, 0.05, 0.05 );
	wait movetime;
	self unlink();
	org delete();
}
