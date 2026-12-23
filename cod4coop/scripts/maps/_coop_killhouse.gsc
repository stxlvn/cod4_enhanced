// CoD4 co-op: the training level (killhouse, "F.N.G.") for two players.
// - Gaz's range (rifle: aim, hip fire, penetration, timed targets; then the sidearm): both at once, each at their own station with
//   their own targets. Player 1 keeps station one and its targets (lane 1); station two is a copy of station one for player 2 (its
//   targets, plywood and concrete target bases, station_two_copy).
// - The watermelon: one each, knifed at the same time (player 2's is a copy of the map's next to it).
// - Captain Price's ship: one player after the other; a coin toss picks who goes first.
// Started from text patches of maps/killhouse.gsc and maps/killhouse_code.gsc (CoopScripts.cpp); the rest of the level is the game's.
// All of it is simulation (both PCs run it alike): no per-PC input decides anything.

// ---- shared helpers ----

coop_ads( player )
{
	if ( getdvar( "coop_qa_ads" ) == "1" )
		return true; // QA: one-process tests cannot aim down the sights of player 1
	return player playerads() > 0.5;
}

coop_any_ads()
{
	return coop_ads( level.players[ 0 ] ) || coop_ads( level.players[ 1 ] );
}

coop_both_ads()
{
	return coop_ads( level.players[ 0 ] ) && coop_ads( level.players[ 1 ] );
}

coop_announce( text )
{
	iprintlnbold( text );
}

coop_name( player )
{
	if ( player == level.players[ 0 ] )
		return "Player 1";
	return "Player 2";
}

// ---- hints (maps/_coop_hints.gsc) ----

// killhouse_code keyHint for this player only: Gaz's correction to the one who got it wrong. donefunc: gone once it is true for him
own_hint( action, timeout, double, donefunc )
{
	if ( isdefined( self.coop_key_hint ) && self.coop_key_hint.action == action )
		return; // (still up)
	text = maps\killhouse_code::getActionBind( action ).hint;
	self maps\_coop_hints::key_hint_for( action, text, timeout, double, "killhouse", donefunc );
}

// to every player who has not done it yet, until he has
hint_until( action, donefunc, timeout, double )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !( p [[ donefunc ]]() ) )
			p thread own_hint( action, timeout, double, donefunc );
	}
}

aims()
{
	return coop_ads( self );
}

aims_not()
{
	return !coop_ads( self );
}

loaded()
{
	return !coop_needs_reload( self );
}

rifle_up()
{
	return self getcurrentweapon() == level.gunPrimary;
}

sidearm_up()
{
	return self getcurrentweapon() == level.gunSidearm;
}

// the coin toss: the shared random seed gives both PCs the same result
coop_lot( course )
{
	order = [];
	first = randomint( 2 );
	order[ 0 ] = level.players[ first ];
	order[ 1 ] = level.players[ 1 - first ];
	if ( first == 0 )
		coop_announce( &"COOP_HINT_KH_TOSS_1" );
	else
		coop_announce( &"COOP_HINT_KH_TOSS_2" );
	setdvar( "coop_kh_lot_" + course, first + 1 ); // QA trace
	return order;
}

// ---- Gaz's table: a weapon each ----

// The map has one rifle and one sidearm on Gaz's table (killhouse_code ammoRespawnThink lays them down: the rifle from the
// level's start, the sidearm from spawn_sidearms). Player 2's lies next to the level's one from the moment that one is on
// the table, so two lie side by side (cod4_enhanced: a copy that appeared where the taken one lay looked like the same weapon
// spawning again). A player who has the weapon only takes ammo from the other one when he touches it (Touch_Item: it goes
// only when emptied, and set_ammo gives it 999 / 999); ammoRespawnThink gives only level.player a new one. So while a player
// has none and no weapon of the kind lies at either place, another one appears at player 2's place. Started at the level's
// start (station_two_copy).
coop_table_pairs()
{
	while ( !isdefined( level.players ) || level.players.size < 2 )
		wait 0.05;
	thread coop_table_pair( "pickup_rifle", "g36c" ); // (level.gunPrimary: set later in killhouse main)
	thread coop_table_pair( "pickup_sidearm", "usp" );
}

coop_all_have( weapon )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !level.players[ i ] hasweapon( weapon ) )
			return false;
	}
	return true;
}

coop_table_pair( targetname, weapon )
{
	item = undefined;
	while ( true )
	{
		items = getentarray( targetname, "targetname" );
		if ( items.size && items[ 0 ].origin[ 2 ] > -5000 )
		{
			// (ammoRespawnThink leaves it at its place for 0.2 s from the level's start, then puts one that waits for a flag,
			// the sidearm, 10000 down until that flag)
			wait 0.25;
			if ( isdefined( items[ 0 ] ) && items[ 0 ].origin[ 2 ] > -5000 )
			{
				item = items[ 0 ];
				break;
			}
		}
		if ( coop_all_have( weapon ) )
			return;
		wait 0.05;
	}
	org = item.origin;
	ang = item.angles;
	cls = item.classname;
	spot = coop_table_spot( item, weapon == "usp" );
	if ( !isdefined( level.coop_table ) )
		level.coop_table = [];
	level.coop_table[ weapon ] = [];
	level.coop_table[ weapon ][ 0 ] = org;
	level.coop_table[ weapon ][ 1 ] = spot;
	setdvar( "coop_kh_pair_" + weapon, int( spot[ 0 ] - org[ 0 ] ) + " " + int( spot[ 1 ] - org[ 1 ] ) + " " + int( spot[ 2 ] - org[ 2 ] ) ); // QA trace: from the level's one
	copy = coop_table_drop( cls, spot, ang );
	while ( !coop_all_have( weapon ) )
	{
		wait 0.5;
		coop_table_trace( weapon );
		if ( isdefined( copy ) || coop_item_near( cls, org ) || coop_item_near( cls, spot ) || coop_all_have( weapon ) )
			continue;
		copy = coop_table_drop( cls, spot, ang );
	}
	coop_table_trace( weapon );
}

// QA trace: how many players have it (set when it changes)
coop_table_trace( weapon )
{
	have = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] hasweapon( weapon ) )
			have++;
	}
	if ( getdvar( "coop_kh_have_" + weapon ) != "" + have )
		setdvar( "coop_kh_have_" + weapon, have );
}

coop_item_near( cls, pos )
{
	items = getentarray( cls, "classname" );
	for ( i = 0; i < items.size; i++ )
	{
		if ( distancesquared( items[ i ].origin, pos ) < 24 * 24 )
			return true;
	}
	return false;
}

// (ammoRespawnThink: 8 up and the suspended flag, so it does not start inside the table, then down to the place)
coop_table_drop( cls, spot, ang )
{
	item = spawn( cls, spot + ( 0, 0, 8 ), 1 );
	item.angles = ang;
	item maps\killhouse_code::set_ammo();
	wait 0.2;
	if ( isdefined( item ) )
		item.origin = spot;
	return item;
}

// player 2's place: beside the level's one, on the same table top. Traces down at the place's middle and both ends (along
// the weapon's yaw) must hit the table at the height it has under the level's one; the first of a few offsets across and
// along the weapon that passes. The level's place if none does.
coop_table_spot( item, small )
{
	org = item.origin;
	top = coop_table_top( org, item );
	if ( !isdefined( top ) )
		return org;
	fwd = anglestoforward( ( 0, item.angles[ 1 ], 0 ) );
	right = anglestoright( ( 0, item.angles[ 1 ], 0 ) );
	half = 16;
	if ( small )
		half = 6;
	offs = [];
	offs[ offs.size ] = maps\_utility::vector_multiply( right, 18 );
	offs[ offs.size ] = maps\_utility::vector_multiply( right, -18 );
	offs[ offs.size ] = maps\_utility::vector_multiply( right, 26 );
	offs[ offs.size ] = maps\_utility::vector_multiply( right, -26 );
	offs[ offs.size ] = maps\_utility::vector_multiply( fwd, half * 2 + 10 );
	offs[ offs.size ] = maps\_utility::vector_multiply( fwd, -2 * half - 10 );
	for ( i = 0; i < offs.size; i++ )
	{
		spot = org + offs[ i ];
		ok = true;
		for ( e = -1; e <= 1 && ok; e++ )
		{
			z = coop_table_top( spot + maps\_utility::vector_multiply( fwd, e * half ), item );
			if ( !isdefined( z ) || abs( z - top ) >= 2 )
				ok = false;
		}
		if ( ok )
			return spot;
	}
	return org;
}

coop_table_top( pos, ignore )
{
	tr = bullettrace( pos + ( 0, 0, 12 ), pos + ( 0, 0, -24 ), false, ignore );
	if ( tr[ "fraction" ] >= 1 )
		return undefined;
	return tr[ "position" ][ 2 ];
}

// ---- lane 2: player 2's targets ----

// Station two is a copy of station one (cod4_enhanced issue 1, the owner: everything as player 1's): the level's own targets,
// plywood and target bases. A text patch runs this in killhouse's main
// right before the level lays its plywood down, while station one's targets still stand as the map has them; the level's
// own start then moves station one's, and this moves station two's copies the same way at the same moment:
// - the plywood sheet (script_brushmodel *105): a copy with the same script_noteworthy "plywood" (coopclonebrushmodel), so the
//   level's own silently_lowerPlywoodWalls / raisePlywoodWalls / lowerPlywoodWalls move both;
// - the three rifle dummies (rifle_target_dummy, lane1): copies of the brushes on the bases the map has in lane two (static
//   models with no targets on them: 3670 -92, 3734 -308, 3758 214), each linked to its own pivot (a copy of the
//   dummy's orgEnt); laid down as killhouse_code targetDummyThink lays station one's (the pivot's pitch -90 in 0.25 s), raised
//   and lowered as moveTargetDummy does (lane2_raise / lane2_lower); no script_noteworthy, so the level's code that counts
//   player 1's hits leaves them alone (the lamp over station one's targets is a light of the map: station two has none).
//   0.1.2-beta put them one station over (+104 in x): from station two the far target of station one (3585 220) then stood
//   half behind player 2's near one (3622 -84), so his shots went through his own target into player 1's, or he took player
//   1's for his own (11 December, the owner's friend at 3661 -826). Now his nearest one is 3 degrees clear of station one's;
// - the plywood sheet and its legs: in front of those targets (+140 in x);
// - the aim-down and aim-up targets (aim_down_target, aim_up_target): copies turned as new_look_training_setup turns the
//   originals, one station over (+104 in x);
// - the concrete bases of the aim-down target and of the plywood's legs: script models (not solid: a script model collides as
//   an unrotated box) at the map's static bc_target_dummy_base models of station one, moved as the copies are.
// The deck mock-up's targets that player 2 shot before stay in the deck course.
station_two_copy()
{
	if ( isdefined( level.coop_lane2 ) )
		return;
	thread coop_table_pairs();
	off = ( 104, 0, 0 );
	sheetoff = ( 140, 0, 0 );
	sheets = getentarray( "plywood", "script_noteworthy" );
	if ( sheets.size == 1 )
	{
		copy = sheets[ 0 ] coopclonebrushmodel( sheets[ 0 ].origin + sheetoff, sheets[ 0 ].angles, true );
		if ( isdefined( copy ) )
		{
			setdvar( "coop_qa_plywood2", copy getentitynumber() ); // (QA)
			level.coop_sheets = []; // each player's own (coop_pen_lane)
			level.coop_sheets[ 0 ] = sheets[ 0 ];
			level.coop_sheets[ 1 ] = copy;
		}
	}
	level.coop_lane2 = [];
	dummies = getentarray( "rifle_target_dummy", "script_noteworthy" );
	for ( i = 0; i < dummies.size; i++ )
	{
		d = dummies[ i ];
		org = getent( d.target, "targetname" );
		// onto the map's base in lane two at the same distance (station one's dummies: 3518 -84, 3552 -302, 3585 220)
		doff = ( 152, 0, 0 );
		if ( d.origin[ 1 ] < -200 )
			doff = ( 182, 0, 0 );
		else if ( d.origin[ 1 ] > 100 )
			doff = ( 174, 0, 0 );
		pivot = spawn( "script_origin", org.origin + doff );
		pivot.angles = org.angles;
		t = d coopclonebrushmodel( d.origin + doff, d.angles );
		if ( !isdefined( t ) )
			continue;
		t linkto( pivot );
		t.coop_pivot = pivot;
		t.coop_raised = false;
		t.coop_moving = false;
		t setcandamage( false );
		level.coop_lane2[ level.coop_lane2.size ] = t;
		pivot rotatepitch( -90, 0.25 ); // (targetDummyThink)
	}
	down = getent( "aim_down_target", "targetname" );
	up = getent( "aim_up_target", "targetname" );
	down2 = down coopclonebrushmodel( down.origin + off, down.angles );
	up2 = up coopclonebrushmodel( up.origin + off, up.angles );
	if ( isdefined( down2 ) && isdefined( up2 ) )
	{
		// (new_look_training_setup)
		down2 rotateto( down2.angles + ( 0, 0, -90 ), 0.25, 0, 0 );
		up2 rotateto( down2.angles + ( 0, 0, 90 ), 0.25, 0, 0 );
		down2.coop_raised = false;
		up2.coop_raised = false;
		level.coop_lane2[ 3 ] = down2;
		level.coop_lane2[ 4 ] = up2;
	}
	// the concrete bases (bc_target_dummy_base, yaw -90: the map's static models at station one): the aim-down target's, the
	// plywood's legs
	bases = [];
	bases[ 0 ] = ( 3553, -507, 4 ) + off;
	bases[ 1 ] = ( 3528, -440, 4 ) + sheetoff;
	bases[ 2 ] = ( 3576, -440, 4 ) + sheetoff;
	for ( i = 0; i < bases.size; i++ )
	{
		b = spawn( "script_model", bases[ i ] );
		b.angles = ( 0, -90, 0 );
		b setmodel( "bc_target_dummy_base" );
		b notsolid();
	}
	level.coop_lane2_hits = 0;
	setdvar( "coop_kh_lane2", level.coop_lane2.size ); // QA trace
}

lane2_init()
{
	level.coop_lane2_hits = 0;
}

// a dummy of station two up / down as killhouse_code moveTargetDummy moves station one's
lane2_raise( t )
{
	while ( t.coop_moving )
		wait 0.05;
	if ( t.coop_raised )
		return;
	t.coop_raised = true;
	t playsound( "killhouse_target_up_metal" );
	t.coop_pivot rotatepitch( 90, 0.25, 0.1, 0.1 );
	wait 0.25;
	t.health = 100000;
	t setcandamage( true );
	setdvar( "coop_kh_lane2up", "1" ); // (QA: a dummy of station two is up)
}

lane2_lower( t )
{
	if ( !t.coop_raised || t.coop_moving )
		return;
	t setcandamage( false );
	t.coop_raised = false;
	t.coop_moving = true;
	t.coop_pivot rotatepitch( -90, 0.75, 0.25, 0.25 );
	wait 0.75;
	t.coop_moving = false;
	t playsound( "killhouse_target_up" );
}

// hit: down at once, as killhouse_code target_down drops station one's. Start it as a thread: the timed round's next target
// comes up 0.1 s after a hit (0.1.2-beta waited the slow 0.75 s above after each of player 2's hits: 7 in 10 s could not be done)
lane2_hit_down()
{
	self.coop_moving = true;
	self setcandamage( false );
	self playsound( "killhouse_target_up" );
	self.coop_pivot rotatepitch( -90, 0.25 );
	wait 0.5;
	self.coop_raised = false;
	self.coop_moving = false;
}

lane2_lower_all()
{
	for ( i = 0; i < 3; i++ )
		level.coop_lane2[ i ] thread lane2_lower_self();
}

lane2_lower_self()
{
	lane2_lower( self );
}

// one target up until player 2 hits it; mode "ads" / "hip" / "any" as station one's rules
lane2_wait_hit( t, mode )
{
	p = level.players[ 1 ];
	lane2_raise( t );
	while ( true )
	{
		t waittill( "damage", amount, attacker );
		t.health = 100000;
		if ( !isdefined( attacker ) || attacker != p )
			continue;
		if ( mode == "ads" && !coop_ads( p ) )
		{
			p thread own_hint( "ads", undefined, undefined, ::aims );
			continue;
		}
		if ( mode == "hip" && coop_ads( p ) )
		{
			// down, Gaz's line, up again (targetDummyThink)
			p thread own_hint( "stop_ads", 2, true, ::aims_not );
			t thread lane2_hit_down();
			thread lane2_stop_aiming();
			wait 0.5;
			lane2_raise( t );
			continue;
		}
		break;
	}
	t notify( "hit" );
	level.coop_lane2_hits++;
	t playsound( "killhouse_buzzer" );
	t thread lane2_hit_down();
}

// Gaz to a player who aims down the sights in the hip fire step (targetDummyThink)
lane2_stop_aiming()
{
	if ( !isdefined( level.waters_speaking ) || level.waters_speaking )
		return;
	level.waters_speaking = true;
	if ( level.waters_last_line == 0 )
	{
		level.waters maps\killhouse_code::execDialog( "stopaiming" );
		level.waters_last_line = 1;
	}
	else
	{
		level.waters maps\killhouse_code::execDialog( "seeyoufire" );
		level.waters_last_line = 0;
	}
	level.waters_speaking = false;
}

lane2_dummies( mode, flagname )
{
	level.coop_lane2_hits = 0;
	for ( i = 0; i < 3; i++ )
		level.coop_lane2[ i ] thread lane2_dummy_thread( mode );
	while ( level.coop_lane2_hits < 3 )
		wait 0.05;
	common_scripts\utility::flag_set( flagname );
}

lane2_dummy_thread( mode )
{
	lane2_wait_hit( self, mode );
}

// any of the three hit (the penetration step; station two's targets behind its own plywood sheet, station_two_copy); each that
// is hit goes down, as station one's
lane2_any_dummy( flagname )
{
	level.coop_lane2_hits = 0;
	for ( i = 0; i < 3; i++ )
		lane2_raise( level.coop_lane2[ i ] );
	for ( i = 0; i < 3; i++ )
		level.coop_lane2[ i ] thread lane2_count_any();
	while ( level.coop_lane2_hits == 0 )
		wait 0.05;
	common_scripts\utility::flag_set( flagname );
}

lane2_count_any()
{
	level endon( "coop_lane2_down" );
	p = level.players[ 1 ];
	while ( true )
	{
		self waittill( "damage", amount, attacker );
		self.health = 100000;
		if ( isdefined( attacker ) && attacker == p )
			break;
	}
	level.coop_lane2_hits++;
	setdvar( "coop_qa_lane2hit", gettime() ); // (QA)
	self playsound( "killhouse_buzzer" );
	self thread lane2_hit_down();
}

// the timed round (killhouse timedTargets for lane 2): one random target at a time, count the hits until "times_up"
lane2_timed()
{
	level endon( "times_up" );
	last = -1;
	while ( true )
	{
		pick = randomint( 3 );
		if ( pick == last )
			continue;
		last = pick;
		lane2_wait_hit( level.coop_lane2[ pick ], "any" );
		level.coop_num_hit2++;
		wait 0.1;
	}
}

// ---- lane 1: station one's own targets for player 1 only ----

// killhouse_code new_look_wait_for_target, with only player 1's hits counted
lane1_wait_look( player, up, down )
{
	self setcandamage( true );
	self rotateto( self.angles + ( 0, 0, up ), 0.25, 0, 0 );
	self playsound( "killhouse_target_up" );
	while ( true )
	{
		self waittill( "damage", amount, attacker );
		self.health = 100000;
		if ( !isdefined( attacker ) || attacker != player )
			continue;
		if ( coop_ads( player ) )
			break;
		player thread own_hint( "ads", undefined, undefined, ::aims );
	}
	self playsound( "killhouse_buzzer" );
	self playsound( "killhouse_target_up" );
	self rotateto( self.angles + ( 0, 0, down ), 0.25, 0, 0 );
}

coop_at_station( n )
{
	p = level.players[ n ];
	if ( n == 0 )
		return p istouching( getent( "rifleTraining_stall", "targetname" ) );
	// station two: station one's trigger (3552 -850) one station over
	o = p.origin;
	return abs( o[ 0 ] - 3656 ) < 50 && o[ 1 ] > -905 && o[ 1 ] < -795;
}

// ---- Gaz's range for two (killhouse rifleTraining .. sideArm_Training) ----

rifle_training()
{
	level.player = level.players[ 0 ]; // station one's code (targetDummyThink, isADS) is player 1's
	p0 = level.players[ 0 ];
	p1 = level.players[ 1 ];
	lane2_init();
	thread coop_kh_qa();
	maps\_utility::flag_trigger_init( "player_at_rifle_stall", getEnt( "rifleTraining_stall", "targetname" ), true );
	common_scripts\utility::flag_wait( "inside_firing_range" );
	thread maps\killhouse_code::delay_objective_after_intro();
	thread maps\killhouse_code::move_gaz_once_player_past();

	// a rifle each from the table (coop_table_pairs)
	while ( !( p0 getweaponammostock( level.gunPrimary ) ) || !( p1 getweaponammostock( level.gunPrimary ) ) )
		wait 0.05;
	setdvar( "coop_kh_step", "rifles" );

	maps\killhouse::close_firing_range_door();
	maps\_utility::autosave_by_name( "rifle_training" );
	maps\killhouse_code::setObjectiveString( "obj_rifle", &"KILLHOUSE_ENTER_STATION_NUMBER" );
	maps\killhouse_code::setObjectiveLocation( "obj_rifle", getEnt( "obj_rifle_stall", "targetname" ) );
	thread maps\killhouse_code::gaz_animation( "killhouse_gaz_idleA", 1.5 );
	level.waters maps\killhouse_code::execDialog( "youknowdrill" );
	coop_announce( &"COOP_HINT_KH_STATIONS" );

	while ( !coop_at_station( 0 ) || !coop_at_station( 1 ) )
		wait 0.05;
	setdvar( "coop_kh_step", "stations" );
	if ( !coop_both_ads() )
	{
		hint_until( "ads", ::aims );
		thread maps\killhouse_code::gaz_animation( "killhouse_gaz_idleA" );
		level.waters maps\killhouse_code::execDialog( "rifledownrange" );
	}
	while ( !coop_both_ads() )
		wait 0.05;
	thread coop_look_training();
}

coop_look_training()
{
	setdvar( "coop_kh_step", "look" );
	if ( level.Xenon )
		thread maps\killhouse_code::keyHint( "attack" );
	else
		thread maps\killhouse_code::keyHint( "pc_attack" );
	//Now. Shoot - each - target, while aiming down the sights.
	level.waters thread maps\killhouse_code::execDialog( "shooteachtarget" );
	common_scripts\utility::flag_init( "coop_look1" );
	common_scripts\utility::flag_init( "coop_look2" );
	thread coop_look_lane1();
	thread coop_look_lane2();
	common_scripts\utility::flag_wait( "coop_look1" );
	common_scripts\utility::flag_wait( "coop_look2" );

	// the invert-pitch question for each player, on his own PC (openMenu reaches only its player's PC: CoopNet
	// TARGETED_SENDERS popupopen); the menu's buttons set the pitch on that PC, its response comes back through the frames.
	// ui_start_inverted (the menu's preselection) is each PC's own ui_mousepitch: a UI dvar the simulation does not read.
	setDvar( "ui_start_inverted", 0 );
	if ( isdefined( getdvar( "ui_mousepitch" ) ) && getdvar( "ui_mousepitch" ) == "1" )
		setDvar( "ui_start_inverted", 1 );
	wait 0.1;
	// Split screen: no question (0.1.0-beta: player 2's menu never opened, nobody could answer it and he stood still for good).
	// Player 2's pad has its own setting for it in the split screen lobby, player 1's is in the game's options.
	if ( getdvar( "coop_qa_skipmenu" ) != "1" && getdvar( "coop_split" ) != "1" && getdvar( "coop_qa_split" ) != "1" )
	{
		setDvar( "ui_invert_string", "@KILLHOUSE_AXIS_OPTION_MENU1_ALL" );
		level.coop_invert_left = level.players.size;
		for ( i = 0; i < level.players.size; i++ )
			level.players[ i ] thread coop_invert_menu();
		while ( level.coop_invert_left > 0 )
			wait 0.05;
	}
	//Lovely
	level.waters maps\killhouse_code::execDialog( "lovely" );
	thread coop_hip_shooting();
}

// one player's invert-pitch menu: he stands still with a blurred screen until he answers (killhouse rifleTraining)
coop_invert_menu()
{
	self openMenu( "invert_axis_pc" );
	self freezecontrols( true );
	self coopsetblur( 2, 0.1 );
	setdvar( "coop_kh_invert" + self getentitynumber(), "open" ); // QA trace
	self waittill( "menuresponse", menu, response );
	self coopsetblur( 0, 0.2 );
	self freezecontrols( false );
	setdvar( "coop_kh_invert" + self getentitynumber(), response );
	level.coop_invert_left--;
}

coop_look_lane1()
{
	p0 = level.players[ 0 ];
	aim_down_target = getEnt( "aim_down_target", "targetname" );
	aim_up_target = getEnt( "aim_up_target", "targetname" );
	aim_up_target lane1_wait_look( p0, -90, 90 );
	aim_down_target lane1_wait_look( p0, 90, -90 );
	common_scripts\utility::flag_set( "coop_look1" );
}

coop_look_lane2()
{
	p1 = level.players[ 1 ];
	lane2_wait_look( level.coop_lane2[ 4 ], p1, -90, 90 );
	lane2_wait_look( level.coop_lane2[ 3 ], p1, 90, -90 );
	common_scripts\utility::flag_set( "coop_look2" );
}

// station two's aim-up / aim-down copy for player 2 as lane1_wait_look (coop_raised while it waits: QA autohit)
lane2_wait_look( t, player, up, down )
{
	t.coop_raised = true;
	t lane1_wait_look( player, up, down );
	t.coop_raised = false;
	level.coop_lane2_hits++;
}

coop_hip_shooting()
{
	setdvar( "coop_kh_step", "hip" );
	wait 0.5;
	thread maps\killhouse_code::hint( &"KILLHOUSE_HINT_ADS_ACCURACY", 10, true );
	//Now, shoot at the targets while firing from the hip.
	level.waters maps\killhouse_code::execDialog( "firingfromhip" );
	maps\killhouse_code::setObjectiveString( "obj_rifle", &"KILLHOUSE_SHOOT_EACH_TARGET_WHILE1" );
	wait 1;
	hint_until( "stop_ads", ::aims_not, undefined, true );
	while ( coop_any_ads() && getdvar( "coop_qa_ads" ) != "1" )
		wait 0.05;
	level.hip_fire_required = true;
	maps\killhouse_code::raiseTargetDummies( "rifle", undefined, undefined ); // station one (killhouse_code targetDummyThink: player 1's hits only)
	thread maps\killhouse_code::flag_when_lowered( "hip_targets_shot" );
	common_scripts\utility::flag_init( "coop_hip2" );
	thread lane2_dummies( "hip", "coop_hip2" );
	// hints run as threads: a blocking keyHint waits for player 1's key (notifyOnCommand), which must not hold the flow
	if ( level.xenon )
		thread maps\killhouse_code::keyHint( "hip_attack", 8 );
	else
		thread maps\killhouse_code::keyHint( "pc_hip_attack", 8 );
	while ( level.targets_hit == 0 && level.coop_lane2_hits == 0 )
		wait 0.1;
	thread maps\killhouse_code::hint( &"KILLHOUSE_HINT_CROSSHAIR_CHANGES", 6, true );
	common_scripts\utility::flag_wait( "hip_targets_shot" );
	common_scripts\utility::flag_wait( "coop_hip2" );
	level.hip_fire_required = false;
	thread coop_penetration_shooting();
}

coop_penetration_shooting()
{
	setdvar( "coop_kh_step", "penetration" );
	wait 0.5;
	//Now I'm going to block the targets with a sheet of plywood.
	level.waters maps\killhouse_code::execDialog( "blocktargets" );
	maps\killhouse_code::raiseTargetDummies( "rifle", undefined, undefined );
	maps\killhouse_code::raisePlywoodWalls(); // (both sheets: station_two_copy)
	setdvar( "coop_kh_plywood", "up" ); // (QA)
	common_scripts\utility::flag_init( "coop_pen2" );
	thread lane2_any_dummy( "coop_pen2" );
	maps\killhouse_code::setObjectiveString( "obj_rifle", &"KILLHOUSE_SHOOT_A_TARGET_THROUGH" );
	level.targets_hit = 0;
	common_scripts\utility::flag_init( "coop_pen_lane0" );
	common_scripts\utility::flag_init( "coop_pen_lane1" );
	thread coop_pen_lane( 0 );
	thread coop_pen_lane( 1 );
	wait 0.5;
	//I want you to shoot the targets through the wood.
	level.waters maps\killhouse_code::execDialog( "shoottargets" );
	wait 0.2;
	level.waters thread maps\killhouse_code::execDialog( "bulletspenetrate" );
	while ( level.targets_hit == 0 || !common_scripts\utility::flag( "coop_pen2" ) )
		wait 0.1;
	//Good.
	level.waters maps\killhouse_code::execDialog( "good" );
	maps\killhouse_code::setObjectiveState( "obj_rifle", "done" );
	common_scripts\utility::flag_wait( "coop_pen_lane0" );
	common_scripts\utility::flag_wait( "coop_pen_lane1" );
	setdvar( "coop_kh_plywood", "down" ); // (QA)
	wait 0.5;
	common_scripts\utility::flag_clear( "aa_rifle_training" );
	thread coop_timed_shooting();
}

// the penetration step at station n + 1: its own sheet and targets go down once its own player has shot a target through it (the
// level lowers them after Gaz's "Good."); the other player's stay up
coop_pen_lane( n )
{
	if ( n == 0 )
	{
		while ( level.targets_hit == 0 )
			wait 0.05;
	}
	else
		common_scripts\utility::flag_wait( "coop_pen2" );
	wait 0.8;
	if ( isdefined( level.coop_sheets ) )
	{
		// (killhouse_code lowerPlywoodWalls)
		level.coop_sheets[ n ] rotateroll( -90, 0.25, 0.1, 0.1 );
		level.coop_sheets[ n ] playsound( "killhouse_target_up_wood" );
	}
	else if ( n == 0 )
		maps\killhouse_code::lowerPlywoodWalls();
	if ( n == 0 )
		maps\killhouse_code::lowerTargetDummies( "rifle", undefined, undefined );
	else
	{
		level notify( "coop_lane2_down" );
		lane2_lower_all();
	}
	setdvar( "coop_kh_pen_lane" + n, gettime() ); // (QA)
	wait 0.75;
	common_scripts\utility::flag_set( "coop_pen_lane" + n );
}

coop_timed_shooting()
{
	setdvar( "coop_kh_step", "timed" );
	common_scripts\utility::flag_set( "aa_timed_shooting_training" );
	//Now I'm going make the targets pop up one at a time.
	level.waters maps\killhouse_code::execDialog( "targetspop" );
	//Hit all of them as fast as you can.
	level.waters maps\killhouse_code::execDialog( "hitall" );
	maps\killhouse_code::registerObjective( "obj_timed_rifle", &"KILLHOUSE_SHOOT_EACH_TARGET_AS", getEnt( "obj_rifle_stall", "targetname" ) );
	maps\killhouse_code::setObjectiveState( "obj_timed_rifle", "current" );
	if ( coop_needs_reload( level.players[ 0 ] ) || coop_needs_reload( level.players[ 1 ] ) )
	{
		hint_until( "reload", ::loaded );
		while ( coop_needs_reload( level.players[ 0 ] ) || coop_needs_reload( level.players[ 1 ] ) )
			wait 0.1;
		wait 1.0;
	}

	tooslow_dialog = [];
	tooslow_dialog[ 0 ] = "stilltooslow";
	tooslow_dialog[ 1 ] = "again";
	tooslow_dialog[ 2 ] = "again2";
	tooslow_dialog[ 3 ] = "walkinpark";
	passed = [];
	passed[ 0 ] = false;
	passed[ 1 ] = false;
	// Player 2 over a network sees a target come up, and his shot reaches it, the round trip later: every round he does not make
	// asks one hit less of him, at least 4 (the level: 7 in 10 s)
	need2 = 7;
	numRepeats = 0;
	while ( true )
	{
		maps\killhouse_code::lowerTargetDummies( "rifle" );
		lane2_lower_all();
		level.num_hit = 0;
		level.coop_num_hit2 = 0;
		setdvar( "coop_kh_round", numRepeats + 1 ); // (QA)
		if ( !passed[ 0 ] )
			thread maps\killhouse::timedTargets();
		if ( !passed[ 1 ] )
			thread lane2_timed();
		wait 10;
		level notify( "times_up" );
		setdvar( "coop_kh_timed", level.num_hit + " " + level.coop_num_hit2 ); // QA trace
		if ( level.num_hit > 6 )
			passed[ 0 ] = true;
		if ( level.coop_num_hit2 >= need2 )
			passed[ 1 ] = true;
		else if ( need2 > 4 && getdvar( "coop_split" ) != "1" )
			need2--;
		if ( passed[ 0 ] && passed[ 1 ] )
			break;
		wait 1;
		numRepeats++;
		maps\killhouse_code::lowerTargetDummies( "rifle" );
		lane2_lower_all();
		if ( !passed[ 0 ] && !passed[ 1 ] )
			coop_announce( &"COOP_HINT_KH_AGAIN_BOTH" );
		else if ( !passed[ 0 ] )
			coop_announce( &"COOP_HINT_KH_AGAIN_1" );
		else
			coop_announce( &"COOP_HINT_KH_AGAIN_2" );
		if ( numRepeats == 1 )
			level.waters maps\killhouse_code::execDialog( "tryagain" );
		else
			level.waters maps\killhouse_code::execDialog( tooslow_dialog[ randomint( tooslow_dialog.size ) ] );
		wait 2;
		for ( i = 0; i < 2; i++ )
		{
			if ( !passed[ i ] && coop_needs_reload( level.players[ i ] ) )
				level.players[ i ] thread own_hint( "reload", undefined, undefined, ::loaded );
		}
		while ( ( !passed[ 0 ] && coop_needs_reload( level.players[ 0 ] ) ) || ( !passed[ 1 ] && coop_needs_reload( level.players[ 1 ] ) ) )
			wait 0.1;
		maps\killhouse_code::clear_hints();
	}
	common_scripts\utility::flag_set( "spawn_sidearms" );
	wait 1;
	// the last round's targets still up go down, as after every other round (12 December, two PCs: "player 2's last target did
	// not fall"). The level leaves station one's up, and its targetDummyThink still drops it at a hit; station two's, up when the
	// time ran out, had nothing waiting for hits any more (lane2_timed ends at "times_up"), and one raised right then could not
	// even take damage (lane2_raise cut off before its setcandamage)
	maps\killhouse_code::lowerTargetDummies( "rifle" );
	lane2_lower_all();
	maps\killhouse_code::setObjectiveState( "obj_timed_rifle", "done" );
	//Proper good job mate!
	level.waters maps\killhouse_code::execDialog( "propergood" );
	level notify( "rifleTraining_end" );
	wait 0.5;
	common_scripts\utility::flag_clear( "aa_timed_shooting_training" );
	thread coop_sidearm_training();
}

// (QA) the range's targets still up 2 s into the sidearm step -> coop_kh_upleft "<station one> <station two>"
coop_kh_upleft()
{
	wait 2;
	n1 = 0;
	dummies = maps\killhouse_code::getTargetDummies( "rifle" );
	for ( i = 0; i < dummies.size; i++ )
	{
		if ( dummies[ i ].raised )
			n1++;
	}
	n2 = 0;
	for ( i = 0; i < 3; i++ )
	{
		if ( level.coop_lane2[ i ].coop_raised )
			n2++;
	}
	setdvar( "coop_kh_upleft", n1 + " " + n2 );
}

coop_needs_reload( player )
{
	if ( getdvar( "coop_qa_skipreload" ) == "1" )
		return false;
	return player getweaponammoclip( level.gunPrimary ) < level.gunPrimaryClipAmmo;
}

coop_sidearm_training()
{
	setdvar( "coop_kh_step", "sidearm" );
	thread coop_kh_upleft(); // (QA)
	p0 = level.players[ 0 ];
	p1 = level.players[ 1 ];
	common_scripts\utility::flag_set( "aa_sidearm_melee" );
	level notify( "sideArmTraining_begin" );
	maps\_utility::autosave_by_name( "sidearm_training" );
	common_scripts\utility::flag_set( "spawn_sidearms" );
	thread maps\killhouse_code::gaz_animation( "killhouse_gaz_point_side" );
	level.waters maps\killhouse_code::execDialog( "getasidearm" );
	maps\killhouse_code::registerObjective( "obj_sidearm", &"KILLHOUSE_GET_A_PISTOL_FROM_THE", getEnt( "obj_rifle_ammo", "targetname" ) );
	maps\killhouse_code::setObjectiveState( "obj_sidearm", "current" );
	while ( !p0 hasweapon( "usp" ) || !p1 hasweapon( "usp" ) )
		wait 0.05;
	maps\killhouse_code::setObjectiveString( "obj_sidearm", &"KILLHOUSE_SWITCH_TO_YOUR_RIFLE" );
	level.waters maps\killhouse_code::execDialog( "switchtorifle" );
	hint_until( "primary", ::rifle_up );
	while ( p0 getcurrentweapon() != level.gunPrimary || p1 getcurrentweapon() != level.gunPrimary )
		wait 0.05;
	maps\killhouse_code::clear_hints();
	thread maps\killhouse_code::gaz_animation( "killhouse_gaz_point_side" );
	level.waters maps\killhouse_code::execDialog( "pulloutsidearm" );
	hint_until( "sidearm", ::sidearm_up );
	while ( p0 getcurrentweapon() != level.gunSidearm || p1 getcurrentweapon() != level.gunSidearm )
		wait 0.05;
	maps\killhouse_code::clear_hints();
	level.waters maps\killhouse_code::execDialog( "switchingfaster" );
	maps\killhouse_code::setObjectiveState( "obj_sidearm", "done" );
	common_scripts\utility::flag_set( "sidearm_complete" );
	level notify( "sideArmTraining_end" );
	wait 0.5;
	thread coop_melee_training();
}

// ---- the watermelon, one after the other ----

coop_melee_training()
{
	setdvar( "coop_kh_step", "melee" );
	level notify( "melee_training" );
	maps\killhouse_code::registerObjective( "obj_melee", &"KILLHOUSE_MELEE_THE_WATERMELON", getEnt( "scr_watermelon", "targetname" ) );
	maps\killhouse_code::setObjectiveState( "obj_melee", "current" );
	// one watermelon each, knifed at the same time: player 1 the map's (trigger_damage scr_watermelon, melee only: spawnflags 31),
	// player 2 a copy of its model 40 units along the same table (to -x: the free end), damageable, his knife only
	melon = getEnt( "scr_watermelon", "targetname" );
	melon_model = getEnt( melon.target, "targetname" );
	melon2 = spawn( "script_model", melon_model.origin + ( -40, 0, 0 ) );
	melon2.angles = melon_model.angles;
	melon2 setmodel( melon_model.model );
	level.coop_melon2 = melon2;
	//All right Soap, come this way.
	level.waters maps\killhouse_code::execDialog( "comethisway" );
	thread maps\killhouse::melee_run_dialog();
	melon_model show();
	melon_model solid();
	melon2 show();
	melon2 solid();
	melon2 setcandamage( true );
	coop_announce( &"COOP_HINT_KH_MELONS" );
	thread maps\killhouse_code::keyHint( "melee", 8 );
	level.coop_melons_left = 2;
	thread coop_melon_map( melon, melon_model, level.players[ 0 ] );
	thread coop_melon_copy( melon2, level.players[ 1 ] );
	while ( level.coop_melons_left > 0 )
		wait 0.05;
	wait 1;
	melon2 delete();
	common_scripts\utility::flag_set( "melee_complete" );
	maps\killhouse_code::clear_hints();
	thread maps\killhouse::open_firing_range_door();
	common_scripts\utility::flag_wait( "melee_run_dialog" );
	wait 0.5;
	//Lovely. Your fruit killing skills are remarkable.
	thread maps\killhouse_code::gaz_animation( "killhouse_gaz_talk_side" );
	level.waters maps\killhouse_code::execDialog( "fruitkilling" );
	maps\killhouse_code::setObjectiveState( "obj_melee", "done" );
	level notify( "meleeTraining_end" );
	common_scripts\utility::flag_clear( "aa_sidearm_melee" );
	maps\_utility::autosave_by_name( "melee_complete" );
	level.waters maps\killhouse_code::execDialog( "wantstosee" );
	setdvar( "coop_kh_step", "price" );
	thread maps\killhouse::report_to_price();
}

// player 1's watermelon: the map's damage trigger (melee only); a knife of player 2 on it does not count
coop_melon_map( melon, model, p )
{
	while ( true )
	{
		melon waittill( "trigger", who );
		if ( isdefined( who ) && who == p )
			break;
	}
	setdvar( "coop_kh_melon1", 1 ); // QA trace
	coop_melon_burst( melon, model );
}

// player 2's watermelon: the copy of the model has no collision (the map's melon is hit through its damage brush, which cannot be
// spawned), so his knife counts from the simulation: a melee swing starts (ps weaponstate 12-14, native coopweaponstate) with the
// melon within knife reach of his eye and in front of his view. QA "melon 1" sends the same "damage" a hit would.
coop_melon_copy( model, p )
{
	thread coop_melon_copy_swing( model, p );
	thread coop_melon_copy_damage( model, p );
	model waittill( "coop_melon_hit" );
	setdvar( "coop_kh_melon2", 1 ); // QA trace
	coop_melon_burst( model, model );
}

coop_melon_copy_swing( model, p )
{
	model endon( "coop_melon_hit" );
	was = false;
	while ( true )
	{
		wait 0.05;
		ws = p coopweaponstate();
		swing = ws >= 12 && ws <= 14;
		if ( swing && !was && coop_knife_reaches( p, model.origin + ( 0, 0, 4 ) ) )
			break;
		was = swing;
	}
	model notify( "coop_melon_hit" );
}

coop_melon_copy_damage( model, p )
{
	model endon( "coop_melon_hit" );
	while ( true )
	{
		model waittill( "damage", amount, attacker, direction_vec, point, type );
		if ( isdefined( attacker ) && attacker == p && isdefined( type ) && type == "MOD_MELEE" )
			break;
	}
	model notify( "coop_melon_hit" );
}

// the knife reaches a point: within 80 units of the eye and inside a ~35 degree cone of the view
coop_knife_reaches( p, org )
{
	eye = p geteye();
	if ( distance( eye, org ) > 80 )
		return false;
	return vectordot( vectornormalize( org - eye ), anglestoforward( p getplayerangles() ) ) > 0.82;
}

coop_melon_burst( snd, model )
{
	snd playsound( "melee_knife_hit_watermelon" );
	playfx( level._effect[ "watermelon" ], model.origin );
	model hide();
	model notsolid();
	level.coop_melons_left--;
}

// ---- Captain Price's ship, one after the other ----

// started with killhouse cargoship_training (its loop runs each run for level.player)
cargoship_turns()
{
	setdvar( "coop_kh_turns", "start" ); // QA trace
	if ( isdefined( level.coop_ship_turns ) )
		return;
	level.coop_ship_turns = true;
	thread coop_kh_qa();
	common_scripts\utility::flag_init( "coop_ship_done" );
	// the fields the level's own loops read from level.player every frame, for whoever runs (_friendlyfire: participation)
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !isdefined( level.players[ i ].participation ) )
			level.players[ i ].participation = 0;
	}
	order = coop_lot( "ship" );
	first = order[ 0 ];
	second = order[ 1 ];
	level.player = first;
	coop_spectator( second, true );
	setdvar( "coop_kh_step", "ship1" );
	level waittill( "test_cleared" );
	wait 8; // Price's verdict
	coop_spectator( first, true );
	coop_spectator( second, false );
	level.player = second;
	// his MP5 and four flash bangs (the first run took the ones on the table)
	second giveweapon( "mp5" );
	second switchtoweapon( "mp5" );
	second giveweapon( "flash_grenade" );
	second setweaponammostock( "flash_grenade", 4 );
	top = getent( "start_pre_rope", "targetname" );
	second setorigin( top.origin );
	if ( second == level.players[ 0 ] )
		coop_announce( &"COOP_HINT_KH_TURN_1" );
	else
		coop_announce( &"COOP_HINT_KH_TURN_2" );
	setdvar( "coop_kh_step", "ship2" );
	level waittill( "test_cleared" );
	wait 8;
	level.player = level.players[ 0 ];
	coop_spectator( first, false );
	setdvar( "coop_kh_step", "debrief" );
	common_scripts\utility::flag_set( "coop_ship_done" );
}

// the player waiting for his turn watches from the gallery, frozen, out of the course's triggers
coop_spectator( player, on )
{
	if ( on )
	{
		spot = coop_spectator_spot( player );
		player setorigin( spot[ "origin" ] );
		player setplayerangles( spot[ "angles" ] );
		player freezecontrols( true );
		player enableinvulnerability();
		player.coop_spectating = true; // (no hints of the runner's)
	}
	else
	{
		player freezecontrols( false );
		player disableinvulnerability();
		player.coop_spectating = undefined;
	}
}

coop_spectator_spot( player )
{
	spot = [];
	// on the upper platform's east corner, looking down over the whole mock-up (the runner's way from the ladder to the table
	// and the rope passes 60 units south and west of it; the floor there is at 485, kp1 floorprobe); before: next to the
	// debrief monitors on the ground, which saw the hull, not the runner
	spot[ "origin" ] = ( 305, -900, 486 );
	spot[ "angles" ] = ( 30, 95, 0 );
	if ( getdvar( "coop_qa_specspot" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_specspot" ), " " );
		spot[ "origin" ] = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
		spot[ "angles" ] = ( 0, int( w[ 3 ] ), 0 );
	}
	return spot;
}

// killhouse cargoship_training's debrief after the first run: in co-op after both runs
debrief_gate()
{
	if ( isdefined( level.players ) && level.players.size > 1 )
		common_scripts\utility::flag_wait( "coop_ship_done" );
	thread maps\killhouse::debrief();
}

// ---- QA (coop_qa_kh): "autohit 1" = every 0.3 s a hit on each raised target of both stations by its own player (the flow
// without aiming bots), "autohit 0" stops; "melon <n>" = player n's knife on his own watermelon ----
coop_kh_qa()
{
	if ( isdefined( level.coop_kh_qa_started ) )
		return;
	level.coop_kh_qa_started = true;
	setdvar( "coop_qa_kh", "" );
	level.coop_qa_autohit = false;
	level.coop_qa_autohit1 = false;
	thread coop_kh_autohit();
	thread coop_kh_qa_flags();
	while ( true )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_kh" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_kh", "" );
		w = strtok( cmd, " " );
		if ( w[ 0 ] == "autohit" && w.size > 1 )
			level.coop_qa_autohit = w[ 1 ] == "1";
		// "autohit1 1" = the same on station one only
		else if ( w[ 0 ] == "autohit1" && w.size > 1 )
			level.coop_qa_autohit1 = w[ 1 ] == "1";
		// "trace": each hit on the rifle targets of both stations, in dvar coop_kh_hit: station, target, player (0 none), time
		else if ( w[ 0 ] == "trace" && isdefined( level.coop_lane2 ) )
		{
			dummies = maps\killhouse_code::getTargetDummies( "rifle" );
			for ( i = 0; i < dummies.size; i++ )
			{
				dummies[ i ] thread coop_kh_trace( 1, i );
				if ( w.size > 1 ) // "trace up": station one's all stand up
					dummies[ i ] thread coop_kh_keep_up();
			}
			for ( i = 0; i < 3; i++ )
				level.coop_lane2[ i ] thread coop_kh_trace( 2, i );
		}
		// "autoaim2 1": player 2 looks at each target of station two 0.7 s after it came up (his shots are his own)
		else if ( w[ 0 ] == "autoaim2" && w.size > 1 )
		{
			level notify( "coop_qa_autoaim2" );
			if ( w[ 1 ] == "1" )
				thread coop_kh_autoaim2();
		}
		else if ( w[ 0 ] == "melon" && w.size > 1 && int( w[ 1 ] ) == 0 )
			getEnt( "scr_watermelon", "targetname" ) notify( "trigger", level.players[ 0 ] );
		else if ( w[ 0 ] == "melon" && w.size > 1 && isdefined( level.coop_melon2 ) )
			level.coop_melon2 notify( "damage", 50, level.players[ 1 ], ( 0, 0, 1 ), level.coop_melon2.origin, "MOD_MELEE" );
		// Price's ship, for the player whose run it is (level.player)
		else if ( w[ 0 ] == "tpactive" && w.size >= 5 )
		{
			level.player setorigin( ( int( w[ 1 ] ), int( w[ 2 ] ), int( w[ 3 ] ) ) );
			level.player setplayerangles( ( 0, int( w[ 4 ] ), 0 ) );
		}
		else if ( w[ 0 ] == "kitactive" )
		{
			level.player giveweapon( "mp5" );
			level.player switchtoweapon( "mp5" );
			level.player giveweapon( "flash_grenade" );
			level.player setweaponammostock( "flash_grenade", 4 );
		}
		else if ( w[ 0 ] == "rope" )
			getent( "top_of_rope_trigger", "targetname" ) notify( "trigger", level.player );
		else if ( w[ 0 ] == "flash" && w.size > 1 )
		{
			vol = getent( w[ 1 ], "targetname" ); // position_three_vol / position_6_vol
			vol notify( "flashed" );
			level.volumes_flashed++;
		}
		// "tablelook <n> <weapon> <0 the level's one / 1 player 2's>": player n on the floor in front of that place on Gaz's table
		// (towards the range's entrance, -y), looking at it (coop_table_pair)
		else if ( w[ 0 ] == "tablelook" && w.size >= 4 && isdefined( level.coop_table ) && isdefined( level.coop_table[ w[ 2 ] ] ) )
		{
			p = level.players[ int( w[ 1 ] ) ];
			at = level.coop_table[ w[ 2 ] ][ int( w[ 3 ] ) ];
			ground = bullettrace( at + ( 0, -100, 20 ), at + ( 0, -100, -200 ), false, undefined );
			for ( d = 40; d <= 100; d += 15 )
			{
				ground = bullettrace( at + ( 0, 0 - d, 20 ), at + ( 0, 0 - d, -200 ), false, undefined );
				if ( ground[ "position" ][ 2 ] < at[ 2 ] - 24 )
					break;
			}
			p setorigin( ground[ "position" ] );
			p setplayerangles( vectortoangles( at - ( ground[ "position" ] + ( 0, 0, 60 ) ) ) );
			setdvar( "coop_qa_tablelook", w[ 2 ] + " " + w[ 3 ] + " from " + int( ground[ "position" ][ 0 ] ) + " " + int( ground[ "position" ][ 1 ] ) + " " + int( ground[ "position" ][ 2 ] ) );
		}
		else if ( w[ 0 ] == "sprinted" )
			level.player notify( "sprinted" );
		else if ( w[ 0 ] == "autohitship" && w.size > 1 )
			level.coop_qa_autohitship = w[ 1 ] == "1";
		// "aimlane2 <i>": player 2 looks at station two's target i (getorigin: a brush model's middle)
		else if ( w[ 0 ] == "aimlane2" && w.size > 1 && isdefined( level.coop_lane2 ) && int( w[ 1 ] ) < level.coop_lane2.size )
		{
			p = level.players[ 1 ];
			t = level.coop_lane2[ int( w[ 1 ] ) ];
			p setplayerangles( vectortoangles( t getorigin() - p geteye() ) );
		}
	}
}

// QA: the ship course's flags in dvars coop_khf_<flag> (0 / 1) for the test runner
coop_kh_qa_flags()
{
	names = [];
	names[ 0 ] = "open_ship_hanger";
	names[ 1 ] = "on_ladder";
	names[ 2 ] = "at_top_of_ladder";
	names[ 3 ] = "reveal_dialog_done";
	names[ 4 ] = "activate_rope";
	names[ 5 ] = "sprint";
	names[ 6 ] = "at_finish";
	names[ 7 ] = "sprinted";
	names[ 8 ] = "ready_to_finish";
	was = [];
	hits = -1;
	kit = "";
	while ( true )
	{
		wait 0.05;
		for ( i = 0; i < names.size; i++ )
		{
			v = 0;
			if ( isdefined( level.flag[ names[ i ] ] ) && level.flag[ names[ i ] ] )
				v = 1;
			if ( !isdefined( was[ i ] ) || was[ i ] != v )
			{
				was[ i ] = v;
				setdvar( "coop_khf_" + names[ i ], v );
			}
		}
		k = coop_name( level.player ) + " " + level.player getcurrentweapon() + " " + level.player getweaponammostock( "flash_grenade" );
		if ( k != kit )
		{
			kit = k;
			setdvar( "coop_kh_kit", k );
		}
		if ( isdefined( level.targets_hit ) && level.targets_hit != hits )
		{
			hits = level.targets_hit;
			setdvar( "coop_kh_hits", hits );
		}
		// the enemy targets only: a hit on a "friendly" one fails the mission (killhouse_code fail_if_damage_waiter)
		if ( isdefined( level.coop_qa_autohitship ) && level.coop_qa_autohitship )
		{
			targets = getentarray( "cargoship_target", "script_noteworthy" );
			for ( i = 0; i < targets.size; i++ )
			{
				if ( isdefined( targets[ i ].targetname ) && targets[ i ].targetname == "friendly" )
					continue;
				targets[ i ] notify( "damage", 50, level.player, ( 0, 0, 1 ), targets[ i ].origin, "MOD_RIFLE_BULLET" );
			}
		}
	}
}

coop_kh_autohit()
{
	while ( true )
	{
		wait 0.3;
		if ( !level.coop_qa_autohit && !level.coop_qa_autohit1 )
			continue;
		p0 = level.players[ 0 ];
		p1 = level.players[ 1 ];
		dummies = maps\killhouse_code::getTargetDummies( "rifle" );
		for ( i = 0; i < dummies.size; i++ )
		{
			if ( dummies[ i ].raised && !dummies[ i ].moving )
				dummies[ i ] notify( "damage", 50, p0 );
		}
		look = [];
		look[ 0 ] = getEnt( "aim_up_target", "targetname" );
		look[ 1 ] = getEnt( "aim_down_target", "targetname" );
		for ( i = 0; i < look.size; i++ )
			look[ i ] notify( "damage", 50, p0 );
		if ( !level.coop_qa_autohit )
			continue;
		for ( i = 0; isdefined( level.coop_lane2 ) && i < level.coop_lane2.size; i++ )
		{
			if ( level.coop_lane2[ i ].coop_raised && !( isdefined( level.coop_lane2[ i ].coop_moving ) && level.coop_lane2[ i ].coop_moving ) )
				level.coop_lane2[ i ] notify( "damage", 50, p1 );
		}
	}
}

coop_kh_trace( station, target )
{
	while ( true )
	{
		self waittill( "damage", amount, attacker, dir, point );
		n = 0;
		for ( i = 0; i < level.players.size; i++ )
		{
			if ( isdefined( attacker ) && attacker == level.players[ i ] )
				n = i + 1;
		}
		setdvar( "coop_kh_hit", "station " + station + " target " + target + " by player " + n + " at " + gettime() );
		if ( isdefined( attacker ) && isdefined( point ) && n > 0 )
			setdvar( "coop_kh_hitat", "point " + int( point[ 0 ] ) + " " + int( point[ 1 ] ) + " " + int( point[ 2 ] ) + " target " + int( self.origin[ 0 ] ) + " " + int( self.origin[ 1 ] ) + " " + int( self.origin[ 2 ] ) + " eye " + attacker geteye() + " angles " + attacker getplayerangles() + " ads " + attacker playerads() );
	}
}

coop_kh_keep_up()
{
	while ( true )
	{
		wait 1;
		if ( !self.raised && !self.moving )
			self thread maps\killhouse_code::moveTargetDummy( "raise" );
	}
}

coop_kh_autoaim2()
{
	level endon( "coop_qa_autoaim2" );
	p = level.players[ 1 ];
	while ( true )
	{
		wait 0.05;
		for ( i = 0; i < 3; i++ )
		{
			t = level.coop_lane2[ i ];
			if ( !t.coop_raised || t.coop_moving )
				continue;
			wait 0.7;
			p setplayerangles( vectortoangles( t getorigin() + ( getdvarfloat( "coop_qa_khaim" ), 0, 0 ) - p geteye() ) );
			while ( t.coop_raised && !t.coop_moving )
				wait 0.05;
		}
	}
}

// self = a target of station one on Gaz's range: only player 1's hits count there (player 2 has station two); any other
// damage leaves the target up. true = the hit does not count.
not_station_one_hit( attacker )
{
	if ( !isdefined( level.players ) || level.players.size < 2 || ( isdefined( attacker ) && attacker == level.player ) )
		return false;
	self.health = 1000;
	return true;
}
