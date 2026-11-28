// Hunted for two players: the cellar door, the walking speed and the AC-130 strike at the gas station.
//
// Text patches of hunted.gsc call this in a session:
// - Cellar door (hunted 6): the game made the door's clip solid as soon as level.player left the doorway, so player 2 could be
//   shut outside and then shot by the helicopter (the straggler attack after 12 s). Now the clip waits until every player is
//   in the cellar (the basement_building or stair_volume volume) and nobody stands in the doorway; the pusher that clears the
//   doorway works on any player there; the squad waits for every player inside; the straggler attack starts when any player
//   is still outside after 12 s (the helicopter then shoots at whoever is in the open).
// - Walking speed (set_playerspeed: the wounded walk at the start, 130 / 190 at the gas station): every player.
// - AC-130 strike (hunted 8): the zones that kill a player who walks into the gas station before the strike (1200 units) or
//   into the blast during it (1600 units) watch and hurt each player on his own (the game watched and hurt level.player only);
//   the dazed enemies react to the nearest player.
// Stinger: _coop_stinger.gsc.

#include common_scripts\utility;
#include maps\_utility;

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
		if ( !flag( "ac130_barrage" ) )
		{
			if ( distance2d( ( 6264, 12264, 232 ), self.origin ) < 1200 )
				break;
		}
		else if ( !flag( "go_dazed" ) )
		{
			if ( distance2d( ( 5928, 12952, 200 ), self.origin ) < 1600 )
				break;
		}
		wait 0.05;
	}
	setdvar( "coop_qa_ac130zone" + self getentitynumber(), "in" ); // (QA)
	self enablehealthshield( false );
	damage = 25 / getdvarfloat( "player_damagemultiplier" );
	for ( ;; )
	{
		self dodamage( damage, ( 6896, 12118, 328 ) );
		wait 0.05;
	}
}
