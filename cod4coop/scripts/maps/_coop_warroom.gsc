// No Fighting in the War Room (launchfacility_b) for two players.
//
// The blast door (in_volume) and the elevator (in_the_elevator) closed once Price and Griggs were inside: a partner still on
// the way was shut out and died in the launch tubes, or stayed below. Patches add _coop_common::players_in_or_brought to both
// checks (every living player inside; after 30 s at the door / 60 s at the elevator a late one is brought beside Price).
// kill_player_in_tubes killed only level.player: tubes_kill takes every player still in the tubes.

#include common_scripts\utility;
#include maps\_utility;

tubes_kill( volume )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] istouching( volume ) )
			level.players[ i ] thread tube_death();
	}
}

tube_death()
{
	self playsound( "scn_launchb_missile_launch" );
	self enableHealthShield( false );
	playfx( level._effect[ "player_death_explosion" ], self.origin );
	earthquake( 1, 1, self.origin, 100 );
	wait 1;
	self doDamage( self.health + 1000, self.origin );
}
