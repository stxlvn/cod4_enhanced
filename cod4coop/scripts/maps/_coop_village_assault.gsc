// Safehouse (village_assault) for two players (plan: stage 3, row 12). The slam zoom and the radio were done in stage 1.
//
// The game's Al-Asad capture asked level.player only: his presence in the barn's / house's area (player 2 alone there sent
// the squad to the door and back again), his look at Price, his kit strip, his freeze, weapons and teleport under the 18 s of
// black, his place for the interrogation. Text patches in village_assault_code.gsc call this module in a session:
// - the squad goes to the door while any player is in the area, and leaves it only when no player is;
// - Price starts once every living player looks at him (the game's player_looking_at: 60 degrees and a clear trace), or, 8 s
//   after he is ready, once any player does;
// - every player loses his grenades, flashes, smoke and C4, his night vision, his weapons, and is frozen and moved under the
//   black screen: player 1 to the game's spot, the other right behind him facing the chair (Gaz walks in on the right, Price
//   ends on the left), unfrozen with the fade from black, frozen again for the end;
// - enemies sent after the player go after the nearest standing one; the enemies' colour-hint trigger counts any player;
// - a BMP's final explosion hurts every player within 256 units;
// - the developer start points put the other players beside player 1.
// Air support stays player 1's (an open question to the owner).

#include common_scripts\utility;
#include maps\_utility;

coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

any_player_touching( trigger )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( trigger ) )
			return true;
	}
	return false;
}

nearest_player( org )
{
	best = level.player;
	bestDist = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || isdefined( p.coop_isdown ) )
			continue;
		d = distancesquared( p.origin, org );
		if ( !isdefined( bestDist ) || d < bestDist )
		{
			best = p;
			bestDist = d;
		}
	}
	return best;
}

any_player_fov( org, cosine )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && within_fov( p.origin, p getplayerangles(), org, cosine ) )
			return true;
	}
	return false;
}

// village_assault_code.gsc alasad_sequence_wait (@replace): the game's loop with "any player in the area"
alasad_sequence_wait( struct )
{
	level endon( "alasad_sequence_started" );
	struct.alasad_area = getent( struct.setupAreaTriggerTargetname, "targetname" );
	assert( isdefined( struct.alasad_area ) );
	struct.color_trigger = getent( struct.friendlyColorTriggerTargetname1, "targetname" );
	assert( isdefined( struct.color_trigger ) );
	for ( ;; )
	{
		if ( any_player_touching( struct.alasad_area ) )
		{
			// make all friendlies orange color group and send them to the door
			array_thread( getAIArray( "allies" ), ::set_force_color, "o" );
			struct.color_trigger notify( "trigger" );
			setdvar( "coop_qa_alasadarea", "in " + gettime() ); // (QA)
			thread maps\village_assault_code::alasad_sequence_ready( struct );
			while ( any_player_touching( struct.alasad_area ) )
				wait 0.05;
		}
		else
		{
			level notify( "alasad_sequence_canceled" );
			// make all friendlies red color group again because no player is in the area
			array_thread( getAIArray( "allies" ), ::set_force_color, "r" );
			while ( !any_player_touching( struct.alasad_area ) )
				wait 0.05;
		}
	}
}

// alasad_sequence_start's "level.price waittill_player_lookat( level.cosine[ "60" ] )", self = Price: every living player's
// look, or any player's 8 s after the wait began
wait_price_seen()
{
	self endon( "death" );
	setdvar( "coop_qa_priceseen", "wait" ); // (QA)
	start = gettime();
	seen = 0;
	alive = 0;
	for ( ;; )
	{
		seen = 0;
		alive = 0;
		org = self geteye();
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isalive( p ) )
				continue;
			alive++;
			if ( looking_at( p, org, level.cosine[ "60" ] ) )
				seen++;
		}
		if ( seen > 0 && ( seen == alive || gettime() - start >= 8000 ) )
			break;
		wait 0.1;
	}
	setdvar( "coop_qa_priceseen", seen + "/" + alive + " " + ( gettime() - start ) ); // (QA)
}

// _utility player_looking_at for this player
looking_at( player, start, dot )
{
	end = player geteye();
	forward = anglestoforward( vectortoangles( start - end ) );
	player_forward = anglestoforward( player getplayerangles() );
	if ( vectordot( forward, player_forward ) < dot )
		return false;
	trace = bullettrace( start, end, false, undefined );
	return trace[ "fraction" ] == 1;
}

// village_assault_code.gsc removeWeaponFromPlayer (@replace): from every player
removeWeaponFromPlayer( weaponName )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] HasWeapon( weaponName ) )
			level.players[ i ] takeWeapon( weaponName );
	}
}

players_night_vision_off()
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] NightVisionForceOff();
}

players_freeze( on )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] freezeControls( on );
}

// under the black screen: every player frozen and stripped; player 1 to the game's spot, the others right behind him
scene_b_players( sTargetname )
{
	players_freeze( true );
	maps\village_assault_code::delete_dropped_weapons();
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] takeAllWeapons();
	maps\village_assault_code::movePlayerToLocation( sTargetname );
	start = getent( sTargetname, "targetname" );
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		spot = scene_b_spot( start, i );
		p setorigin( spot );
		p setplayerangles( ( 0, start.angles[ 1 ], 0 ) );
		setdvar( "coop_qa_sceneb", int( distance( spot, start.origin ) ) + " " + level.coop_qa_scenebhow ); // (QA)
	}
}

// a place for the other player in scene B: behind player 1 (Gaz walks in on player 1's right, Price ends on his left), 48 to 64
// units, else a little to the side, with no wall between them and room for a standing player
scene_b_spot( start, index )
{
	fwd = anglestoforward( ( 0, start.angles[ 1 ], 0 ) );
	right = anglestoright( ( 0, start.angles[ 1 ], 0 ) );
	offsets = [];
	offsets[ offsets.size ] = ( -56, 0, 0 );
	offsets[ offsets.size ] = ( -48, 0, 0 );
	offsets[ offsets.size ] = ( -40, 24, 0 );
	offsets[ offsets.size ] = ( -40, -24, 0 );
	offsets[ offsets.size ] = ( -32, 40, 0 );
	offsets[ offsets.size ] = ( -32, -40, 0 );
	offsets[ offsets.size ] = ( -64, 0, 0 );
	for ( k = 0; k < offsets.size; k++ )
	{
		o = offsets[ k ];
		c = start.origin + vector_multiply( fwd, o[ 0 ] - ( index - 1 ) * 40 ) + vector_multiply( right, o[ 1 ] );
		// no wall between (bullet traces: a player hull from player 1's spot starts inside player 1, run va3)
		if ( !bullettracepassed( start.origin + ( 0, 0, 12 ), c + ( 0, 0, 12 ), false, undefined ) )
			continue;
		if ( !bullettracepassed( start.origin + ( 0, 0, 48 ), c + ( 0, 0, 48 ), false, undefined ) )
			continue;
		// room for a standing player there: a hull moved down onto the floor from 24 up must move
		drop = playerphysicstrace( c + ( 0, 0, 24 ), c - ( 0, 0, 40 ) );
		if ( drop[ 2 ] > c[ 2 ] + 20 )
			continue;
		level.coop_qa_scenebhow = "behind " + o[ 0 ] + " " + o[ 1 ];
		return drop;
	}
	level.coop_qa_scenebhow = "near";
	spot = coopspotnear( start.origin, start.angles[ 1 ] );
	if ( isdefined( spot ) )
		return spot;
	return start.origin;
}

// a BMP's final explosion (vehicle death): a third of his health from every player within 256 units (the game: player 1)
bmp_blast_players( org )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && distancesquared( org, p.origin ) <= ( 256 * 256 ) )
			p dodamage( p.health / 3, ( 0, 0, 0 ) );
	}
}

// ---- QA ----

// coop_qa_va "<command> <player>": "lookprice <n>" player n looks at Price's eye; "away <n>" turns him away from Price;
// "firetrig <n> <targetname>" that trigger fires with player n as its activator; "nearprice <n>" on a free spot by Price,
// looking at him
qa_va()
{
	setdvar( "coop_qa_va", "" );
	setdvar( "coop_qa_alasadarea", "" );
	setdvar( "coop_qa_priceseen", "" );
	setdvar( "coop_qa_sceneb", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_va" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_va", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "firetrig" && w.size >= 3 )
		{
			trig = getent( w[ 2 ], "targetname" );
			if ( isdefined( trig ) )
				trig notify( "trigger", p );
			continue;
		}
		if ( !isdefined( level.price ) )
			continue;
		if ( w[ 0 ] == "nearprice" )
		{
			spot = coopspotnear( level.price.origin, level.price.angles[ 1 ] );
			if ( isdefined( spot ) )
				p setorigin( spot );
			wait 0.05;
		}
		to = vectortoangles( level.price geteye() - p geteye() );
		if ( w[ 0 ] == "lookprice" || w[ 0 ] == "nearprice" )
			p setplayerangles( to );
		else if ( w[ 0 ] == "away" )
			p setplayerangles( ( 0, to[ 1 ] + 180, 0 ) );
	}
}
