// War Pig (bog_b) for two players. Text patches in bog_b.gsc call this module in a session:
// - "level.player.ignoreme" (the first 6 s, and the dark building from the friendlies' advance until the T-72 blows): every
//   player (maps\_coop_common::players_ignoreme);
// - enemies sent after "the player" (stragglers_chase, chain_and_home): the nearest standing player;
// - the first tank crush starts when any player looks at the truck (the game: player 1's look, else after 10 s);
// - the tank's shots at buildings (getNextExploder): never an exploder whose area a player stands in, and first the one in any
//   player's view (the game protected and asked player 1 only);
// - the dumpster push starts when any player looks at the marine (its other two conditions already answer either player);
// - the T-72's kill zone (t72_kill_player_trigger): its MG kills whichever player walks in, each on his own (the game: player 1
//   only; player 2 walked through it safe);
// - the Sea Knight: the level goes on once every living player is inside; 60 s after the first one, a player still outside is
//   put in the cabin beside a player inside (the game: the first player inside ended the level 5 s later, wherever the other
//   one was);
// - the T-72 scene starts once both players are by the dark building's door, or 45 s after the first one (finale_wait);
// - the developer start points (arch, alley, ch46) put the other players beside player 1.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

// the living player whose view (the game's within_fov from his eye) holds org, in player order; undefined if none
player_seeing( org, cosine )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && maps\_utility::within_fov( p geteye(), p getplayerangles(), org, cosine ) )
			return p;
	}
	return undefined;
}

any_player_fov( org, cosine )
{
	return isdefined( player_seeing( org, cosine ) );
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

// stragglers_chase / chain_and_home: the player an enemy at org goes after, the nearest standing one (as The Bog's
// _coop_bog nearest_standing; not called there: that module calls bog_a's own scripts, which War Pig does not load)
chase_target( org )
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

// chain_and_home's first goal radius: the distance to that player
chase_distance( org )
{
	target = chase_target( org );
	return distance( org, target.origin );
}

// tank_advancement_bog: the first crush waits up to 10 s for a look at the truck; any player's look counts
crush_seen( truck )
{
	p = player_seeing( truck.origin, level.cosine[ "65" ] );
	if ( !isdefined( p ) )
		return false;
	setdvar( "coop_qa_crushseen", p getentitynumber() + " " + gettime() ); // (QA)
	return true;
}

// dumpsterGuy_push_condition1's "guy waittill_player_lookat( level.cosine[ "65" ] )", self = the marine: _utility's
// waittill_player_lookat (no timer: the first look) for any player, with its player_looking_at test (his view within the dot,
// a clear trace from the marine's eye to his)
waittill_any_player_lookat( dot )
{
	self endon( "death" );
	level.coop_bogb_dumpster_guy = self; // (QA)
	setdvar( "coop_qa_dguy", 1 ); // (QA)
	for ( ;; )
	{
		org = self geteye();
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && looking_at( p, org, dot ) )
			{
				setdvar( "coop_qa_dumpsterlook", i + " " + gettime() ); // (QA)
				return true;
			}
		}
		wait 0.1;
	}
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

// bog_b.gsc t72_kill_player_trigger (@replace): the game's T-72 MG kill zone (health / 3 every 0.1 s while he lives, until the
// T-72 blows) on whichever player walks in, each on his own thread. With the last stand he goes down there and bleeds out as
// in the game he died; the death quote is the game's.
t72_kill_player_trigger()
{
	level endon( "t72_exploded" );
	trigger = getent( "t72_kill_player_trigger", "targetname" );
	for ( ;; )
	{
		trigger waittill( "trigger", ent );
		if ( !isplayer( ent ) || isdefined( ent.coop_t72_kill ) )
			continue;
		ent.coop_t72_kill = true;
		ent thread t72_kill_player();
	}
}

t72_kill_player()
{
	level endon( "t72_exploded" );
	setdvar( "coop_qa_t72kill" + self getentitynumber(), gettime() ); // (QA)
	dmgAmount = ( self.health / 3 );
	while ( isalive( self ) )
	{
		wait 0.1;
		// down (the last stand): the MG lets go of him; up again, the trigger takes him again only inside it (before, it hit him
		// every 0.1 s wherever a revive or "back in action" put him, until the T-72 blew)
		if ( isdefined( self.coop_isdown ) )
		{
			setdvar( "coop_qa_t72kill" + self getentitynumber(), "off" ); // (QA)
			self waittill( "coop_revived" );
			self.coop_t72_kill = undefined;
			return;
		}
		if ( isdefined( level.t72 ) )
		{
			level.t72 thread maps\_utility::play_sound_on_entity( "t72_fire" );
			self dodamage( dmgAmount, level.t72.origin );
		}
		else
		{
			thread maps\_utility::play_sound_in_space( "t72_fire", ( 6105, -3475, -60 ) );
			self dodamage( dmgAmount, self.origin );
		}
	}
	level notify( "new_quote_string" );
	setdvar( "ui_deadquote", "@BOG_B_T72_MG_DEATH" );
}

// bog_b.gsc seaknight, in place of 'getent( "player_in_seaknight", "targetname" ) waittill( "trigger" )': the first player inside
// starts the wait (the game ended the level 5 s later); it goes on once every living player is inside, or 60 s after the first
// one, when a player still outside is put in the cabin beside a player inside (cabin_spot)
seaknight_board( trigger )
{
	setdvar( "coop_qa_seaknight", "landed" ); // (QA)
	for ( ;; )
	{
		trigger waittill( "trigger", first );
		if ( isplayer( first ) )
			break;
	}
	setdvar( "coop_qa_seaknight", "first" + first getentitynumber() ); // (QA)
	if ( !coop_on() )
		return;
	start = gettime();
	while ( !all_inside( trigger ) && gettime() - start < 60000 )
		wait 0.1;
	if ( !all_inside( trigger ) )
		bring_inside( trigger, player_inside( trigger, first ) );
	setdvar( "coop_qa_seaknight", "all" ); // (QA)
	inside = "";
	for ( i = 0; i < level.players.size; i++ )
		inside = inside + "p" + i + " " + level.players[ i ] istouching( trigger ) + " ";
	setdvar( "coop_qa_seaknightin", inside ); // (QA)
}

// the T-72's end is watched from the dark building, whose door the first player's entry makes a marine block: the scene starts
// when every living player is as near to the marine's place (spot) as the trigger that sent him there, or 45 s after the first
// one. coop_qa_bogbfinale: "wait <that distance> <each player's>", "all" or "late".
finale_wait( spot )
{
	if ( !coop_on() )
		return;
	dist = distance( getent( "door_block_trigger", "targetname" ).origin, spot ) + 300;
	start = gettime();
	while ( !all_near( spot, dist ) )
	{
		setdvar( "coop_qa_bogbfinale", "wait " + int( dist ) + " " + int( distance( level.players[ 0 ].origin, spot ) ) + " " +
			int( distance( level.players[ 1 ].origin, spot ) ) ); // (QA)
		if ( gettime() - start > 45000 )
		{
			setdvar( "coop_qa_bogbfinale", "late" );
			return;
		}
		wait 0.1;
	}
	setdvar( "coop_qa_bogbfinale", "all" );
}

all_near( spot, dist )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && distancesquared( level.players[ i ].origin, spot ) > dist * dist )
			return false;
	}
	return true;
}

all_inside( trigger )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && !( level.players[ i ] istouching( trigger ) ) )
			return false;
	}
	return true;
}

// every living player outside: on a spot in the cabin near anchor, facing anchor's way
bring_inside( trigger, anchor )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || p istouching( trigger ) )
			continue;
		spot = cabin_spot( anchor );
		if ( !isdefined( spot ) )
			spot = coopspotnear( anchor.origin, anchor.angles[ 1 ] );
		if ( !isdefined( spot ) )
			continue;
		p setorigin( spot );
		p setplayerangles( anchor getplayerangles() );
		setdvar( "coop_qa_heliseat" + i, int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) ); // (QA)
	}
}

// a free spot along the Sea Knight's cabin axis from anchor (the cabin is narrow: the common side-by-side search put the late
// player outside, beside the hull): 56 to 136 units ahead or behind him, nearest to the helicopter's middle first, in his
// sight (no hull or wall between), not on another player
cabin_spot( anchor )
{
	heli = level.seaknight;
	if ( !isdefined( heli ) )
		return undefined;
	fwd = anglestoforward( ( 0, heli.angles[ 1 ], 0 ) );
	dists = [];
	dists[ 0 ] = 56;
	dists[ 1 ] = 96;
	dists[ 2 ] = 136;
	eye = anchor geteye();
	for ( k = 0; k < dists.size; k++ )
	{
		a = anchor.origin + maps\_utility::vector_multiply( fwd, dists[ k ] );
		b = anchor.origin - maps\_utility::vector_multiply( fwd, dists[ k ] );
		pair = [];
		pair[ 0 ] = a;
		pair[ 1 ] = b;
		if ( distancesquared( b, heli.origin ) < distancesquared( a, heli.origin ) )
		{
			pair[ 0 ] = b;
			pair[ 1 ] = a;
		}
		for ( j = 0; j < 2; j++ )
		{
			spot = pair[ j ];
			if ( !bullettracepassed( eye, spot + ( 0, 0, 40 ), false, undefined ) )
				continue;
			if ( !bullettracepassed( spot + ( 0, 0, 40 ), spot + ( 0, 0, 72 ), false, undefined ) )
				continue;
			if ( player_near( spot, 40 ) )
				continue;
			ground = bullettrace( spot + ( 0, 0, 24 ), spot + ( 0, 0, -48 ), false, undefined );
			return ground[ "position" ] + ( 0, 0, 1 );
		}
	}
	return undefined;
}

player_near( spot, dist )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( distance( level.players[ i ].origin, spot ) < dist )
			return true;
	}
	return false;
}

// a living player inside the trigger (the first one if he still is), else the first one
player_inside( trigger, first )
{
	if ( isalive( first ) && first istouching( trigger ) )
		return first;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( trigger ) )
			return level.players[ i ];
	}
	return first;
}

// ---- QA ----

// coop_qa_bogb "<command> <player> [args]" (coopqaset: both PCs at one tick):
//   "look <n> crush|dumpster"  player n looks at the first crush's truck / the dumpster marine's eye
//   "away <n> crush|dumpster"  player n looks the other way
//   "tpguy <n>"                player n on a free spot beside the dumpster marine (line of sight from him)
//   "tptrig <n> <name>"        player n on the ground in that trigger (targetname, else script_noteworthy)
//   "friendlies <n> <spawner>" bog_b spawn_starting_friendlies( spawner targetname ): the squad, level.price included
//   "exprobe <n>"              getNextExploder with player n standing in each exploder's area, then looking at one
//   "ignorewho <n>"            every player's ignoreme -> coop_qa_ignorewho
qa_bogb()
{
	// (created here: a dvar's first set is not in the console log, later ones are)
	setdvar( "coop_qa_bogb", "" );
	setdvar( "coop_qa_crushseen", "" );
	setdvar( "coop_qa_dguy", "" );
	setdvar( "coop_qa_dumpsterlook", "" );
	setdvar( "coop_qa_t72kill0", "" );
	setdvar( "coop_qa_t72kill1", "" );
	setdvar( "coop_qa_seaknight", "" );
	setdvar( "coop_qa_bogbfinale", "" );
	setdvar( "coop_qa_seaknightin", "" );
	setdvar( "coop_qa_heliseat1", "" );
	setdvar( "coop_qa_ignoreme", "" );
	setdvar( "coop_qa_ignorewho", "" );
	setdvar( "coop_qa_exprobe", "" );
	setdvar( "coop_qa_bogbtp", "" );
	setdvar( "coop_qa_start", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_bogb" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_bogb", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( ( w[ 0 ] == "look" || w[ 0 ] == "away" ) && w.size >= 3 )
		{
			target = qa_target( w[ 2 ] );
			if ( !isdefined( target ) )
				continue;
			angles = vectortoangles( target - p geteye() );
			if ( w[ 0 ] == "away" )
				angles = ( 0, angles[ 1 ] + 180, 0 );
			p setplayerangles( angles );
		}
		else if ( w[ 0 ] == "tpguy" )
		{
			guy = level.coop_bogb_dumpster_guy;
			if ( !isdefined( guy ) )
				continue;
			spot = coopspotnear( guy.origin, guy.angles[ 1 ] );
			if ( isdefined( spot ) )
			{
				p setorigin( spot );
				setdvar( "coop_qa_bogbtp", "guy " + int( distance( spot, guy.origin ) ) );
			}
			else
				setdvar( "coop_qa_bogbtp", "guy none" );
		}
		else if ( w[ 0 ] == "tptrig" && w.size >= 3 )
		{
			trig = getent( w[ 2 ], "targetname" );
			if ( !isdefined( trig ) )
				trig = getent( w[ 2 ], "script_noteworthy" );
			if ( !isdefined( trig ) )
			{
				setdvar( "coop_qa_bogbtp", w[ 2 ] + " none" );
				continue;
			}
			ground = bullettrace( trig.origin + ( 0, 0, 32 ), trig.origin + ( 0, 0, -200 ), false, undefined );
			p setorigin( ground[ "position" ] );
			wait 0.05;
			setdvar( "coop_qa_bogbtp", w[ 2 ] + " " + p istouching( trig ) );
		}
		else if ( w[ 0 ] == "friendlies" && w.size >= 3 )
		{
			// a start point without the squad (ch46: Vasquez's lines at the Sea Knight need level.price)
			maps\bog_b::spawn_starting_friendlies( w[ 2 ] );
			setdvar( "coop_qa_bogbtp", "friendlies " + getaiarray( "allies" ).size );
		}
		else if ( w[ 0 ] == "finale" )
			level thread finale_wait( getnode( "door_blocker_node", "targetname" ).origin );
		else if ( w[ 0 ] == "exprobe" )
			qa_exploder_probe( p );
		else if ( w[ 0 ] == "ignorewho" )
		{
			s = "";
			for ( i = 0; i < level.players.size; i++ )
				s = s + "p" + i + " " + level.players[ i ].ignoreme + " ";
			setdvar( "coop_qa_ignorewho", s );
		}
	}
}

qa_target( name )
{
	if ( name == "crush" )
	{
		truck = getent( "crunch_truck_1", "targetname" );
		if ( isdefined( truck ) )
			return truck.origin;
	}
	else if ( name == "dumpster" && isdefined( level.coop_bogb_dumpster_guy ) )
		return level.coop_bogb_dumpster_guy geteye();
	return undefined;
}

// getNextExploder with player p (not player 1) in each exploder's area: that exploder must not come back; then p looks at an
// exploder that is not the group's first valid one while player 1 looks away from it: the pick must lie in p's view
qa_exploder_probe( p )
{
	home = p.origin;
	homeAngles = p getplayerangles();
	touchOk = 0;
	touchBad = 0;
	viewOk = 0;
	viewBad = 0;
	for ( g = 0; g < level.exploderArray.size; g++ )
	{
		group = level.exploderArray[ g ];
		for ( i = 0; i < group.size; i++ )
		{
			if ( !isdefined( group[ i ].areaTrig ) )
				continue;
			trig = group[ i ].areaTrig;
			ground = bullettrace( trig.origin + ( 0, 0, 32 ), trig.origin + ( 0, 0, -200 ), false, undefined );
			p setorigin( ground[ "position" ] );
			wait 0.05;
			if ( !( p istouching( trig ) ) )
				continue;
			pick = maps\bog_b::getNextExploder( g );
			if ( isdefined( pick ) && pick == i )
				touchBad++;
			else
				touchOk++;
		}
		p setorigin( home );
		wait 0.05;
		if ( group.size < 2 )
			continue;
		target = group[ group.size - 1 ];
		p setplayerangles( vectortoangles( target.origin - p geteye() ) );
		away = vectortoangles( target.origin - level.player geteye() );
		level.player setplayerangles( ( 0, away[ 1 ] + 180, 0 ) );
		wait 0.05;
		pick = maps\bog_b::getNextExploder( g );
		if ( isdefined( pick ) && maps\_utility::within_fov( p geteye(), p getplayerangles(), group[ pick ].origin, level.cosine[ "35" ] ) )
			viewOk++;
		else
			viewBad++;
	}
	p setorigin( home );
	p setplayerangles( homeAngles );
	setdvar( "coop_qa_exprobe", "touch ok " + touchOk + " bad " + touchBad + " view ok " + viewOk + " bad " + viewBad );
}
