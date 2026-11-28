// Level intros for two players.
//
// _introscreen::flying_intro (the slam zoom of killhouse, blackout, bog_a, bog_b, village_assault, icbm, launchfacility_a)
// lifts level.player 16000 units, links him to a tag_origin pitched down 89 degrees, drops it onto his spot in 2 s and turns
// it level. A text patch at its "level.player linkto( ent );" calls flying_partners(): every other player rides his own
// tag_origin down the same way at the same time, onto a free spot beside player 1's landing (coopspotnear: line of sight,
// floor, room for a standing player), facing the same way. MW2 row "second rig beside".

#include common_scripts\utility;
#include maps\_utility;

flying_partners( origin, height, delay, angles )
{
	if ( !isdefined( level.players ) || level.players.size < 2 )
		return;
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] thread flying_partner( origin, height, delay, angles, i );
}

flying_partner( origin, height, delay, angles, index )
{
	self endon( "death" );
	spot = coopspotnear( origin, angles[ 1 ] );
	if ( !isdefined( spot ) )
	{
		// no free floor beside player 1: land where the partner already stands (his spawn is near player 1's)
		spot = self.origin;
	}
	setdvar( "coop_intro_spot" + index, int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) );

	self freezecontrols( true );
	self disableweapons();
	self setorigin( spot + ( 0, 0, height ) );
	self setplayerangles( angles );
	ent = spawn( "script_model", spot + ( 0, 0, height ) );
	ent setmodel( "tag_origin" );
	ent.angles = angles;
	self linkto( ent );
	ent.angles = ( ent.angles[ 0 ] + 89, ent.angles[ 1 ], 0 );

	// the same timeline as flying_intro: delay, 2 s drop, turn level at 1.5 s, unlink 0.7 s later
	wait( delay );
	ent moveto( spot, 2, 0, 2 );
	wait( 1.5 );
	ent rotateto( ( ent.angles[ 0 ] - 89, ent.angles[ 1 ], 0 ), 0.5, 0.3, 0.2 );
	wait( 0.5 );
	flag_wait( "pullup_weapon" );
	self enableweapons();
	wait( 0.2 );
	self unlink();
	self freezecontrols( false );

	// a level that moves player 1 after his drop (a start point warp while he is linked) would leave the partner behind
	wait( 0.5 );
	if ( distance( self.origin, level.player.origin ) > 400 )
	{
		near = coopspotnear( level.player.origin, level.player.angles[ 1 ] );
		if ( isdefined( near ) )
		{
			self setorigin( near );
			self setplayerangles( level.player.angles );
			setdvar( "coop_intro_spot" + index, int( near[ 0 ] ) + " " + int( near[ 1 ] ) + " " + int( near[ 2 ] ) + " (moved to player 1)" );
		}
	}
	wait( 1.9 );
	ent delete();
}
