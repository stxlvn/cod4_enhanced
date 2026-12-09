// Ultimatum (icbm) for two players (plan: stage 3, row 17). Done elsewhere: the slam zoom (stage 1, _coop_intro), stealth
// (_coop_stealth), dogs (_coop_dog), the C4 detonator for the last planter (_c4.gsc patch), Griggs' fail on damage by either
// player (CoopScripts.cpp attacker rule), the kit carried into All In (_coop_loadout), night vision / C4 / claymore slots for
// every player (_nightvision, _loadout patches).
// Text patches in icbm.gsc, icbm_code.gsc, icbm_dialog.gsc and _c4.gsc call this module in a session:
// - the developer start points put the other players beside player 1;
// - house 1's upstairs doors slam open only once no living player is within 160 units (the game: player 1 only);
// - the power tower: each player plants his own leg (the first planter may plant the second one 20 s after his first plant,
//   or at once when his partner is down or dead; meanwhile he is told the other leg is his partner's); the detonator (the
//   last planter's) does nothing while another living player is within 520 units of the tower; Price's "do it" waits for
//   every player out of that radius (the game: player 1 out of 460);
// - the missile launch at the tree line waits for every living player (the game started it on the first one: the other was
//   carried into All In from wherever he stood); 30 s after lift_off the others are put beside the first;
// - lines the level plays on level.player (Price's "go go go", HQ, the second squad's trucks warning, the launch) are heard
//   by every player (_coop_common radio_line).

coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

main()
{
	level thread qa_icbm();
}

// ---- developer start points ----

// "level.player setPlayerAngles( <start>.angles );" in the nine start functions (@find all)
start_angles( angles )
{
	level.player setplayerangles( angles );
	if ( level.start_point != "default" )
		maps\_coop_common::partners_beside_player1();
}

// ---- house 1's upstairs doors (icbm_code open_door) ----

any_player_within( org, dist )
{
	if ( !isdefined( level.players ) )
		return distance( level.player.origin, org ) < dist;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && distance( p.origin, org ) < dist )
			return true;
	}
	return false;
}

// ---- the power tower ----

tower_safe_radius()
{
	return 520; // a charge sits 263 units from the tower's origin and hurts 256 around it; the tower's own blast is 384
}

// self = the tower, right after its two c4_location calls (icbm.gsc flyover_to_tower_handler)
tower_setup( c4_a, c4_b )
{
	level.coop_tower_c4 = [];
	level.coop_tower_c4[ 0 ] = c4_a; // ent1, +x leg
	level.coop_tower_c4[ 1 ] = c4_b; // ent2, -x leg
	if ( !coop_on() )
		return;
	self.coop_safe_radius = tower_safe_radius(); // _coop_common::c4_wait_detonate
	self.coop_plant_ok = ::tower_plant_ok;       // _c4.gsc patch handle_use
}

// _c4 handle_use (self = the tower): may player p plant the charge he just used?
tower_plant_ok( p )
{
	if ( !isdefined( self.coop_first_planter ) )
	{
		self.coop_first_planter = p;
		self.coop_first_plant_time = gettime();
		setdvar( "coop_qa_icbm_plant", "first" + p getentitynumber() ); // (QA)
		return true;
	}
	if ( p != self.coop_first_planter )
	{
		setdvar( "coop_qa_icbm_plant", "second" + p getentitynumber() ); // (QA)
		return true;
	}
	if ( gettime() - self.coop_first_plant_time >= 20000 )
	{
		setdvar( "coop_qa_icbm_plant", "late" + p getentitynumber() ); // (QA)
		return true;
	}
	for ( i = 0; i < level.players.size; i++ )
	{
		o = level.players[ i ];
		if ( o != p && isalive( o ) && !isdefined( o.coop_isdown ) )
		{
			setdvar( "coop_qa_icbm_plant", "refused" + p getentitynumber() ); // (QA)
			p thread maps\_coop_common::hint_for( &"COOP_HINT_C4_OTHER_LEG", 3 );
			return false;
		}
	}
	setdvar( "coop_qa_icbm_plant", "alone" + p getentitynumber() ); // (QA)
	return true;
}

// icbm_dialog dialog_jackson_do_it (@replace): "do it" once every living ally is 460 units from the tower (the game) and every
// living player is out of the detonator's safe radius (the game: level.player at 460)
dialog_jackson_do_it()
{
	level endon( "tower_destroyed" );
	tower = getent( "tower", "targetname" );
	allies = getaiarray( "allies" );
	for ( i = 0; i < allies.size; i++ )
	{
		while ( isalive( allies[ i ] ) && distance( allies[ i ].origin, tower.origin ) < 460 )
			wait .5;
	}
	radius = 460;
	if ( coop_on() )
		radius = tower_safe_radius();
	while ( any_player_within( tower.origin, radius ) )
		wait .5;
	setdvar( "coop_qa_icbm_doit", "1" ); // (QA)
	level.price maps\_anim::anim_single_queue( level.price, "doit" );
	level thread maps\icbm_dialog::tower_nag();
}

// ---- the tree line (icbm meet_second_squad_handler, after flag_wait( "lift_off" )) ----

flag_triggers( flag )
{
	list = [];
	kinds = [];
	kinds[ 0 ] = "flag_set";
	kinds[ 1 ] = "flag_set_player";
	kinds[ 2 ] = "flag_set_touching";
	for ( k = 0; k < kinds.size; k++ )
	{
		ents = getentarray( kinds[ k ], "targetname" );
		for ( i = 0; i < ents.size; i++ )
		{
			f = ents[ i ].script_flag;
			if ( !isdefined( f ) )
				f = ents[ i ].script_noteworthy;
			if ( isdefined( f ) && f == flag )
				list[ list.size ] = ents[ i ];
		}
	}
	return list;
}

touching_any( p, trigs )
{
	for ( i = 0; i < trigs.size; i++ )
	{
		if ( p istouching( trigs[ i ] ) )
			return true;
	}
	return false;
}

treeline_wait_all()
{
	if ( !coop_on() )
		return;
	// (QA: the launch start drops both players from the sky for its first 4 s, where a player cannot be put elsewhere; the test
	// holds the wait until it has put player 2 away on the ground)
	while ( getdvar( "coop_qa_icbm_hold" ) == "1" )
		wait 0.05;
	trigs = flag_triggers( "lift_off" );
	node = getnode( "end_scene_node", "targetname" );
	// the first: touching lift_off's trigger, else the living player nearest the end scene
	first = undefined;
	best = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) )
			continue;
		d = distance( p.origin, node.origin );
		if ( touching_any( p, trigs ) )
			d = 0;
		if ( !isdefined( best ) || d < best )
		{
			best = d;
			first = p;
		}
	}
	if ( !isdefined( first ) )
		return;
	anchor = first.origin;
	start = gettime();
	far = [];
	for ( ;; )
	{
		far = [];
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isalive( p ) || p == first || touching_any( p, trigs ) || distance( p.origin, anchor ) <= 512 )
				continue;
			far[ far.size ] = p;
		}
		if ( !far.size || gettime() - start >= 30000 )
			break;
		wait 0.25;
	}
	d0 = "";
	for ( i = 0; i < level.players.size; i++ )
		d0 = d0 + " " + int( distance( level.players[ i ].origin, node.origin ) );
	if ( !far.size )
	{
		setdvar( "coop_qa_icbm_treeline", "all" ); // (QA)
		setdvar( "coop_qa_icbm_treelined", d0 + " triggers " + trigs.size ); // (QA: each player's distance to end_scene_node)
		return;
	}
	for ( i = 0; i < far.size; i++ )
	{
		spot = coopspotnear( first.origin, first getplayerangles()[ 1 ] );
		if ( !isdefined( spot ) )
			spot = first.origin;
		far[ i ] unlink();
		far[ i ] setorigin( spot );
		far[ i ] setplayerangles( ( 0, vectortoangles( node.origin - spot )[ 1 ], 0 ) );
	}
	setdvar( "coop_qa_icbm_treeline", "late" ); // (QA)
	setdvar( "coop_qa_icbm_treelined", d0 + " triggers " + trigs.size ); // (QA)
}

// ---- QA steps (idle unless a test sets coop_qa_icbm) ----
//   "tpleg <n> <k>"         player n 48 units outside tower charge k (0: +x leg, 1: -x leg), on the ground, looking at it
//   "away <n> <m> <dist>"   player n put dist units from player m (straight back from where m looks), on the ground
//   "kitwatch <n>"          player n's night vision (coop_qa_nv<entnum> on / off) and weapon in hand (coop_qa_weapon<entnum>)
qa_icbm()
{
	setdvar( "coop_qa_icbm", "" );
	setdvar( "coop_qa_icbm_plant", "" );
	setdvar( "coop_qa_icbm_doit", "" );
	setdvar( "coop_qa_icbm_treeline", "" );
	setdvar( "coop_qa_icbm_treelined", "" );
	setdvar( "coop_qa_icbm_away", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_icbm" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_icbm", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "tpleg" && w.size >= 3 && isdefined( level.coop_tower_c4 ) )
		{
			c4 = level.coop_tower_c4[ int( w[ 2 ] ) ];
			tower = getent( "tower", "targetname" );
			out = vectornormalize( ( c4.origin[ 0 ] - tower.origin[ 0 ], c4.origin[ 1 ] - tower.origin[ 1 ], 0 ) );
			spot = c4.origin + ( out[ 0 ] * 48, out[ 1 ] * 48, 0 );
			ground = bullettrace( spot + ( 0, 0, 40 ), spot + ( 0, 0, -400 ), false, undefined );
			p setorigin( ground[ "position" ] );
			p setplayerangles( vectortoangles( c4.origin - ( ground[ "position" ] + ( 0, 0, 60 ) ) ) );
			continue;
		}
		if ( w[ 0 ] == "kitwatch" )
		{
			p thread qa_kit_watch();
			continue;
		}
		if ( w[ 0 ] == "away" && w.size >= 4 && int( w[ 2 ] ) < level.players.size )
		{
			m = level.players[ int( w[ 2 ] ) ];
			back = anglestoforward( ( 0, m getplayerangles()[ 1 ] + 180, 0 ) );
			d = int( w[ 3 ] );
			spot = m.origin + ( back[ 0 ] * d, back[ 1 ] * d, 0 );
			ground = bullettrace( spot + ( 0, 0, 200 ), spot + ( 0, 0, -400 ), false, undefined );
			p unlink();
			p setorigin( ground[ "position" ] );
			setdvar( "coop_qa_icbm_away", int( distance( p.origin, m.origin ) ) ); // (QA)
			continue;
		}
	}
}

qa_kit_watch()
{
	self thread qa_nv_watch();
	n = self getentitynumber();
	for ( ;; )
	{
		setdvar( "coop_qa_weapon" + n, self getcurrentweapon() );
		wait 0.1;
	}
}

qa_nv_watch()
{
	n = self getentitynumber();
	setdvar( "coop_qa_nv" + n, "off" );
	for ( ;; )
	{
		self waittill( "night_vision_on" );
		setdvar( "coop_qa_nv" + n, "on" );
		self waittill( "night_vision_off" );
		setdvar( "coop_qa_nv" + n, "off" );
	}
}
