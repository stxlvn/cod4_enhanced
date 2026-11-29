// Game Over (jeepride) for two players: the ride (plan stage 3 "Game Over": the UAZ, a second place; found as a blocker by the
// mission survey: player 2 fell off at the start and stayed there while player 1 rode 15000 units away).
//
// The game links level.player to a hidden seat model of the ride (fake_position 999 sets level.playerlinkmodel; its tag
// polySurface1) and links him again whenever the ride changes (player_link_update / _delta, the swap to a dummy truck). Text
// patches of jeepride.gsc / jeepride_code.gsc call this module in a session: the other player gets a seat of his own beside
// player 1's (a tag_origin model linked to the same seat model, so it follows every swap) and is linked whenever player 1 is,
// with the same view influence; at the bridge (the black fade of bridge_transition) he is put beside player 1's start spot with
// the same shell shock.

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

// bridge_transition, under the black fade: the others beside player 1's start spot on the bridge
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
		place = spot.origin + anglestoright( spot.angles ) * ( 48 * ( i + 1 ) );
		ground = bullettrace( place + ( 0, 0, 48 ), place - ( 0, 0, 200 ), false, p );
		p setorigin( ground[ "position" ] );
		p setplayerangles( spot.angles );
		p shellshock( "jeepride_bridgebang", 15 );
		setdvar( "coop_jeep" + p getentitynumber(), "bridge" );
	}
}
