// Heat (village_defend) for two players (plan: stage 3, row 15). The rescue Sea Knight is maps/_coop_board.gsc's (stage 1).
//
// The game asked level.player only in most of its scenes. Text patches in village_defend.gsc and village_defend_code.gsc call
// this module in a session:
// - the church tower's blast and the mortars on the ridgeline (after Price's fall-back order) kill whoever is inside, not
//   player 1 wherever he is; the mortars land away from every player, not only from player 1;
// - the vantage point on the ridgeline, Price's wait there, and the kills that count for the southern hill and the minigun
//   breach (nAttacker == level.player, which the code rule for "attacker" does not catch) count either player;
// - the minigun: whoever sits at it spins it up, heats it and feels its rumble (the game read level.player's buttons: player 2
//   at the gun had it never spin, or spin and heat on player 1's trigger); the heat gauge shows on the gunner's screen only;
//   "the player uses the minigun" is either player; one gunner: a player pressing Use at the gun his partner sits at is told
//   so (the engine refuses him silently), and one who takes it while his partner still stands in the gunner's place is taken
//   off it again; one who gets off where his partner now stands stays where he sat instead of landing inside him;
// - the four detonators in the tavern: whoever takes one holds it, fires it, or drops it by leaving the window or switching
//   weapons; two players can hold two detonators at once (the game's "disarm" was level-wide and would have dropped both);
//   the killzone markers show while any player is at a window;
// - air support (Falcon One): each player has the designator on his action slot 2, one call at a time (the other one who
//   takes it in hand meanwhile is switched back and told his partner is calling it, as in Safehouse), and the calls left are
//   shared: a call empties one from every player's designator; the marker, the trace and the planes' approach follow the caller;
// - enemies that hunt "the player" (the helicopter drops, the tavern's flanks, the spawn volumes that follow him, the smoke
//   cover check, the tanks' main guns on the killzones) go after the nearest player or the one in the zone; the friendlies who
//   track him on the way back go to the nearest one; the enemies' flashbangs are for when any player is indoors.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

any_player_touching( vol )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( vol ) )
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

nearest_player_dist( org )
{
	p = nearest_player( org );
	return distance( p.origin, org );
}

qa_kill_mark( p, what )
{
	setdvar( "coop_qa_heatkill" + p getentitynumber(), what ); // (QA)
}

// ---- the southern hill ----

// intro_church_tower_explode: each of its 20 frames, everyone inside the blast volume dies
players_in_volume_die( vol )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && p istouching( vol ) )
		{
			qa_kill_mark( p, "church" );
			p dodamage( p.health + 10000, p.origin );
		}
	}
}

// intro_ridgeline_check( level.player, ... ): the vantage point is reached by either player
ridgeline_check_players( nodename )
{
	pos = getnode( nodename, "targetname" );
	while ( nearest_player_dist( pos.origin ) > 128 )
		wait 0.1;
	common_scripts\utility::flag_set( "objective_player_at_vantage_point" );
}

// southern_hill_mortars_timing (@replace): the game's mortars on the southern hill, away from every player. A round where every
// hit is near a player waits half a second: the game's loop had no wait then (with two players apart on the ridge it can
// happen: the script stops with an infinite loop)
southern_hill_mortars_timing( mortarMsg, endonMsg, safeDist )
{
	level endon( endonMsg );
	aHits = getentarray( mortarMsg, "targetname" );
	aHits = maps\_utility::array_randomize( aHits );
	while ( !common_scripts\utility::flag( endonMsg ) )
	{
		fired = false;
		for ( i = 0; i < aHits.size; i++ )
		{
			hit = aHits[ i ];
			if ( nearest_player_dist( hit.origin ) > safeDist )
			{
				maps\village_defend::southern_hill_mortar_detonate( hit );
				fired = true;
				wait randomfloatrange( 0.7, 1.4 );
			}
		}
		if ( !fired )
		{
			if ( !isdefined( level.coop_qa_mortar_idle ) )
				level.coop_qa_mortar_idle = 0;
			level.coop_qa_mortar_idle++;
			setdvar( "coop_qa_mortaridle", level.coop_qa_mortar_idle ); // (QA)
			wait 0.5;
		}
		aHits = maps\_utility::array_randomize( aHits );
	}
}

// southern_hill_mortars_killplayer (@replace): the ridgeline under mortar fire kills whoever stays in it 2 s
southern_hill_mortars_killplayer()
{
	dangerZone = getent( "ridgeline_dangerarea", "targetname" );
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread mortar_zone_watch( dangerZone );
}

mortar_zone_watch( dangerZone )
{
	level endon( "arm_delaying_action" );
	self endon( "death" );
	for ( ;; )
	{
		if ( self istouching( dangerZone ) )
		{
			wait 2;
			if ( self istouching( dangerZone ) )
			{
				qa_kill_mark( self, "ridgeline" );
				thread maps\village_defend::southern_hill_mortar_detonate( self );
				self dodamage( self.health + 10000, self.origin );
			}
		}
		wait 0.5;
	}
}

// ---- the minigun ----

minigun_user( turret )
{
	u = turret getturretowner();
	if ( isdefined( u ) && isplayer( u ) )
	{
		if ( !isdefined( level.coop_mg_last ) || level.coop_mg_last != u )
		{
			level.coop_mg_last = u;
			level thread minigun_seat_check( u, turret );
		}
		return u;
	}
	level.coop_mg_last = undefined;
	return level.player;
}

// one gunner, and nobody else in his place: a player who takes the gun while his partner still stands where the gunner goes
// (he got off it a moment ago: the engine puts him back where he pressed Use, often that very spot) is taken off it at once
// (the turret's useby by its own user: the engine's dismount puts him back where he pressed Use) and told why; the partner is
// not moved. QA d5 heat_mg: both in one place, the gunner's view went through his partner's body and SAW, which looked like a
// second gun in the crashed helicopter. With both walking in (QA w4: crouched under the cabin's beam; the engine lets a player
// take the gun within 72 units of his eye) the one who got off stands right by the gun, where a gunner goes with the gun
// turned out of the door. The engine moves a gunner behind the gun along his aim on its turret's think (turret.cpp
// clamp_playerbehindgun; a gun taken turns to its gunner's view), so the check looks for 0.3 s after he took it.
minigun_seat_check( u, turret )
{
	for ( t = 0; t < 6; t++ )
	{
		wait( 0.05 );
		if ( !isdefined( u ) || !isalive( u ) )
			return;
		o = turret getturretowner();
		if ( !isdefined( o ) || o != u )
			return;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( p == u || !isalive( p ) )
				continue;
			d = ( p.origin[ 0 ] - u.origin[ 0 ], p.origin[ 1 ] - u.origin[ 1 ], 0 );
			dz = p.origin[ 2 ] - u.origin[ 2 ];
			if ( length( d ) >= 32 || dz > 48 || dz < -48 )
				continue;
			turret useby( u );
			u thread maps\_coop_common::hint_for( &"COOP_HINT_MG_TAKEN", 3 );
			n = u getentitynumber();
			setdvar( "coop_qa_mgrefused" + n, getdvarint( "coop_qa_mgrefused" + n ) + 1 ); // (QA)
			return;
		}
	}
}

// (level thread, all session) one gunner: a player who presses Use at the minigun while his partner sits at it is told so. The
// engine already refuses him (a turret in use is not usable: KisakCOD turret.cpp G_IsTurretUsable, no use hint either), which
// showed nothing. "At the gun": within 96 units of it, behind its front, where a gunner's partner stands in the cabin.
// It also follows the gunner's place and the players' last places by the gun for minigun_off_place.
minigun_busy_watch()
{
	mg = getent( "minigun", "targetname" );
	if ( !isdefined( mg ) )
		return;
	gunner = undefined;
	seat = undefined;
	for ( ;; )
	{
		wait( 0.05 );
		if ( !isdefined( level.players ) )
			continue;
		u = mg getturretowner();
		if ( isdefined( gunner ) && ( !isdefined( u ) || u != gunner ) )
		{
			minigun_off_place( gunner, seat, mg );
			gunner = undefined;
		}
		if ( isdefined( u ) && isplayer( u ) )
		{
			gunner = u;
			seat = u.origin;
		}
		fwd = anglestoforward( ( 0, mg.angles[ 1 ], 0 ) );
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && ( !isdefined( u ) || u != p ) )
				minigun_trail( p, mg );
			pressed = p usebuttonpressed();
			was = isdefined( p.coop_mg_usedown ) && p.coop_mg_usedown;
			p.coop_mg_usedown = pressed;
			if ( !pressed || was || !isdefined( u ) || !isplayer( u ) || u == p || !isalive( p ) )
				continue;
			d = mg.origin - p.origin;
			if ( d[ 0 ] * d[ 0 ] + d[ 1 ] * d[ 1 ] > 96 * 96 || abs( d[ 2 ] ) > 64 || d[ 0 ] * fwd[ 0 ] + d[ 1 ] * fwd[ 1 ] < 0 )
				continue;
			p thread maps\_coop_common::hint_for( &"COOP_HINT_MG_TAKEN", 2 );
			n = p getentitynumber();
			setdvar( "coop_qa_mgbusy" + n, getdvarint( "coop_qa_mgbusy" + n ) + 1 ); // (QA)
		}
	}
}

// a gunner who gets off is put back by the engine where he pressed Use (turret.cpp G_ClientStopUsingTurret: the turret's
// userOrigin), even if his partner stands there now: with the gun turned to the side the partner can crouch in to that spot
// beside the gun, and the one getting off landed inside him, each looking out of the other's body (QA w1/w2; walking back
// out of it worked, forward not). Then he is put where he sat at the gun if a standing player fits there, else a step back
// the way he came to the gun (his own last places before he took it, newest first, in the stance he had there: the cabin
// is crouch-only under its beam); nobody in it, behind the gun, in sight of the engine's spot. Else the engine's spot. Only
// the one getting off is moved. Around the gun a standing player fits only on the partner's side (QA o3: the seat itself
// and the gunner's other places round the gun are in the helicopter's wall: the engine puts a gunner there unchecked).
minigun_off_place( u, seat, mg )
{
	if ( !isdefined( u ) || !isalive( u ) || !minigun_overlaps( u.origin, u ) )
		return;
	back = u.origin;
	fwd = anglestoforward( ( 0, mg.angles[ 1 ], 0 ) );
	cands = [];
	stances = [];
	f = minigun_floor( seat, back[ 2 ] );
	if ( isdefined( f ) )
	{
		cands[ 0 ] = f;
		stances[ 0 ] = "stand";
	}
	if ( isdefined( u.coop_mg_trail ) )
	{
		for ( k = u.coop_mg_trailn - 1; k >= 0 && k >= u.coop_mg_trailn - u.coop_mg_trail.size; k-- )
		{
			cands[ cands.size ] = u.coop_mg_trail[ k % u.coop_mg_trail.size ];
			stances[ stances.size ] = u.coop_mg_trailst[ k % u.coop_mg_trail.size ];
		}
	}
	n = u getentitynumber();
	why = ""; // (QA) per candidate: d too far, a before the gun, o a player there, w a wall between
	for ( i = 0; i < cands.size; i++ )
	{
		c = cands[ i ];
		if ( distancesquared( c, back ) > 160 * 160 )
		{
			why = why + "d";
			continue;
		}
		if ( ( c[ 0 ] - mg.origin[ 0 ] ) * fwd[ 0 ] + ( c[ 1 ] - mg.origin[ 1 ] ) * fwd[ 1 ] > -8 )
		{
			why = why + "a";
			continue;
		}
		if ( minigun_overlaps( c, u ) )
		{
			why = why + "o";
			continue;
		}
		if ( !bullettracepassed( back + ( 0, 0, 30 ), c + ( 0, 0, 30 ), false, mg ) )
		{
			why = why + "w";
			continue;
		}
		if ( stances[ i ] != "stand" )
			u setstance( stances[ i ] );
		u setorigin( c );
		setdvar( "coop_qa_mgoff" + n, i + " " + why + " " + int( back[ 0 ] ) + " " + int( back[ 1 ] ) + " " + int( back[ 2 ] ) + " to " + int( c[ 0 ] ) + " " + int( c[ 1 ] ) + " " + int( c[ 2 ] ) + " " + stances[ i ] ); // (QA)
		return;
	}
	setdvar( "coop_qa_mgoff" + n, "none " + why ); // (QA)
}

// a player's last places near the minigun while not at it (every 8 units moved, the last 32, with his stance): where a player
// fits, for minigun_off_place
minigun_trail( p, mg )
{
	if ( distancesquared( ( p.origin[ 0 ], p.origin[ 1 ], 0 ), ( mg.origin[ 0 ], mg.origin[ 1 ], 0 ) ) > 256 * 256 )
		return;
	if ( !isdefined( p.coop_mg_trail ) )
	{
		p.coop_mg_trail = [];
		p.coop_mg_trailst = [];
		p.coop_mg_trailn = 0;
	}
	k = p.coop_mg_trailn;
	if ( k > 0 && distancesquared( p.coop_mg_trail[ ( k - 1 ) % 32 ], p.origin ) < 8 * 8 )
		return;
	p.coop_mg_trail[ k % 32 ] = p.origin;
	p.coop_mg_trailst[ k % 32 ] = p getstance();
	p.coop_mg_trailn = k + 1;
}

// another living player stands inside a player at o: centres under 30 units apart (a player's hull is 30 wide; boxes that
// overlap by a unit or two at the corners do not count: QA o2, the seat 29 / 23 units off the partner) and under 70 high
minigun_overlaps( o, u )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p == u || !isalive( p ) )
			continue;
		dx = p.origin[ 0 ] - o[ 0 ];
		dy = p.origin[ 1 ] - o[ 1 ];
		if ( dx * dx + dy * dy < 30 * 30 && abs( p.origin[ 2 ] - o[ 2 ] ) < 70 )
			return true;
	}
	return false;
}

// the floor a standing player's hull (playerphysicstrace: world and clips, not players) drops onto at c, from a few heights
// above z down to 30 below it, or undefined (in a wall or the gun, or no floor near the cabin's)
minigun_floor( c, z )
{
	h = [];
	h[ 0 ] = 4;
	h[ 1 ] = 20;
	h[ 2 ] = 36;
	for ( i = 0; i < h.size; i++ )
	{
		s = ( c[ 0 ], c[ 1 ], z + h[ i ] );
		t = playerphysicstrace( s, ( c[ 0 ], c[ 1 ], z - 40 ) );
		if ( t[ 2 ] > s[ 2 ] - 0.5 )
			continue;
		if ( t[ 2 ] < z - 30 )
			return undefined;
		return t;
	}
	return undefined;
}

minigun_eye( turret )
{
	u = minigun_user( turret );
	return u geteye();
}

// overheat_hud's elements: on the gunner's screen only
minigun_hud_elem()
{
	turret = getent( "minigun", "targetname" );
	if ( isdefined( turret ) )
	{
		u = turret getturretowner();
		if ( isdefined( u ) && isplayer( u ) )
			u coophudnext();
	}
	return newhudelem();
}

// ---- the detonators (clackers) in the tavern ----
// The game's clacker_* functions with the player who took this detonator (self.coop_clacker_user) for level.player, and a
// disarm per detonator.

clacker_user()
{
	if ( isdefined( self.coop_clacker_user ) && isalive( self.coop_clacker_user ) )
		return self.coop_clacker_user;
	return level.player;
}

// clacker_standby (@replace)
clacker_standby( markers )
{
	trig = getent( self.targetname, "target" );
	useVolume = getent( self.script_noteworthy, "targetname" );

	common_scripts\utility::flag_wait( "detonators_activate" );

	self show();

	trigFlag = trig.script_flag_true;
	common_scripts\utility::flag_set( trigFlag );

	for ( ;; )
	{
		self thread clacker_markers( useVolume, markers );

		trig sethintstring( &"SCRIPT_PLATFORM_HINT_GET_DETONATOR" );
		trig waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) )
			who = level.player;
		self.coop_clacker_user = who;

		self thread clacker_enable( trig, useVolume, markers );
		self thread clacker_notouch( trig, useVolume );
	}
}

// clacker_markers (@replace): the killzone markers while any player is at this window
clacker_markers( useVolume, detMarkers )
{
	objGroup = undefined;

	while ( isdefined( useVolume ) )
	{
		if ( any_player_touching( useVolume ) )
		{
			setthreatbias( "player", "axis", 50 );	//don't shoot player as much when at detonator window
			objGroup = [];
			for ( i = 0; i < detMarkers.size; i++ )
			{
				obj = spawn( "script_model", ( 0, 0, 0 ) );
				obj setModel( "tag_origin" );
				obj.angles = ( -90, 0, 0 );
				obj.origin = detMarkers[ i ].origin;
				objGroup[ objGroup.size ] = obj;
				playfxontag( maps\_utility::getfx( "killzone_marker" ), obj, "tag_origin" );
			}
		}

		while ( isdefined( useVolume ) && any_player_touching( useVolume ) )
			wait 0.1;

		if ( isdefined( objGroup ) )
		{
			count = objGroup.size;
			for ( i = 0; i < count; i++ )
				objGroup[ i ] delete();
			objGroup = undefined;
			setthreatbias( "player", "axis", 1000 );	//resume normal aggression when player is not near a detonator window
		}

		wait 0.1;
	}
}

// clacker_enable (@replace)
clacker_enable( trig, useVolume, markers )
{
	p = self clacker_user();
	if ( p istouching( useVolume ) )
	{
		self hide();	//hide the prop clacker

		common_scripts\utility::flag_set( "got_the_clacker" );
		setdvar( "coop_qa_clacker" + p getentitynumber(), "took" ); // (QA)

		p maps\_c4::switch_to_detonator();

		self thread clacker_drop( trig, useVolume );

		trigFlag = trig.script_flag_true;
		common_scripts\utility::flag_clear( trigFlag );

		self thread clacker_fire( trig, useVolume, markers );

		while ( p getcurrentweapon() != "c4" )
			wait 0.05;

		common_scripts\utility::flag_clear( "got_the_clacker" );
	}
}

// clacker_drop (@replace)
clacker_drop( trig, useVolume )
{
	p = self clacker_user();
	while ( isdefined( useVolume ) && p istouching( useVolume ) && !common_scripts\utility::flag( "got_the_clacker" ) )
	{
		weapon = p getcurrentweapon();
		if ( weapon != "c4" )
			self thread clacker_disable( trig, useVolume );
		wait 0.05;
	}
}

// clacker_notouch (@replace)
clacker_notouch( trig, useVolume )
{
	p = self clacker_user();
	while ( isdefined( useVolume ) && p istouching( useVolume ) )
		wait 0.1;

	self thread clacker_disable( trig, useVolume );
}

// clacker_disable (@replace): this detonator back on its table, its holder back to his weapon
clacker_disable( trig, useVolume )
{
	if ( isdefined( trig ) )
	{
		p = self clacker_user();
		self notify( "coop_clacker_disarm" );
		common_scripts\utility::flag_clear( "got_the_clacker" );
		setdvar( "coop_qa_clacker" + p getentitynumber(), "dropped" ); // (QA)

		p takeweapon( "c4" );
		self show();

		trigFlag = trig.script_flag_true;
		common_scripts\utility::flag_set( trigFlag );

		p switchtoweapon( p GetWeaponsListPrimaries()[ 0 ] );
	}
}

// clacker_fire (@replace)
clacker_fire( trig, useVolume, markers )
{
	self endon( "coop_clacker_disarm" );

	p = self clacker_user();
	p waittill( "detonate" );

	common_scripts\utility::flag_set( "clacker_has_been_exercised" );

	if ( !isdefined( trig ) )
		return;

	if ( self.script_noteworthy == "detonator_nearslope" )
		common_scripts\utility::flag_set( "nearslope_exploded" );
	if ( self.script_noteworthy == "detonator_farslope" )
		common_scripts\utility::flag_set( "farslope_exploded" );
	if ( self.script_noteworthy == "detonator_crashsite" )
		common_scripts\utility::flag_set( "crashsite_exploded" );
	if ( self.script_noteworthy == "detonator_cliffside" )
		common_scripts\utility::flag_set( "cliffside_exploded" );

	setdvar( "coop_qa_clacker" + p getentitynumber(), "fired" ); // (QA)
	thread maps\village_defend::killzone_detonation( markers, p );

	earthquake( 0.5, 2, p.origin, 1650 );

	p takeweapon( "c4" );
	p switchtoweapon( p GetWeaponsListPrimaries()[ 0 ] );

	//Objective position updating for clackers: the used one out
	usedClackerObjectiveMarker = undefined;
	trigTargets = getentarray( trig.target, "targetname" );
	for ( i = 0; i < trigTargets.size; i++ )
	{
		targ = trigTargets[ i ];
		if ( !isdefined( targ.script_noteworthy ) )
			continue;
		if ( !( targ.script_noteworthy == "clacker_objective_marker" ) )
			continue;
		usedClackerObjectiveMarker = targ;
	}

	aManualDets = getentarray( "clacker_objective_marker", "script_noteworthy" );
	for ( i = 0; i < aManualDets.size; i++ )
	{
		det = aManualDets[ i ];
		if ( det == usedClackerObjectiveMarker )
			aManualDets = maps\_utility::array_remove( aManualDets, det );
	}

	useVolume delete();

	objective_delete( 5 );
	objective_add( 5, "active", &"VILLAGE_DEFEND_USE_THE_DETONATORS_IN1" );
	objective_current( 5 );
	for ( i = 0; i < aManualDets.size; i++ )
	{
		det = aManualDets[ i ];
		if ( isdefined( det ) )
			objective_additionalposition( 5, i, det.origin );
	}

	trig delete();
	usedClackerObjectiveMarker delete();

	level.objectiveClackers--;
	setdvar( "coop_qa_clackers", level.objectiveClackers ); // (QA)

	if ( !level.objectiveClackers )
	{
		common_scripts\utility::flag_set( "fall_back_to_barn" );
		common_scripts\utility::flag_set( "barn_assault_begins" );

		maps\_utility::autosave_by_name( "clackers_all_used_up" );

		thread maps\village_defend::tavern_storming_delay();
	}
}

// ---- air support (Falcon One) for either player, one call at a time, the calls left shared ----

air_caller()
{
	if ( isdefined( level.coop_air_caller ) && isalive( level.coop_air_caller ) )
		return level.coop_air_caller;
	if ( isdefined( level.coop_air_last_caller ) && isalive( level.coop_air_last_caller ) )
		return level.coop_air_last_caller;
	return level.player;
}

air_caller_origin()
{
	p = air_caller();
	return p.origin;
}

air_caller_angles()
{
	p = air_caller();
	return p getplayerangles();
}

air_caller_eye()
{
	p = air_caller();
	return p geteye();
}

// airstrike_command: the designator for every player, on his action slot 2
air_give_all()
{
	setdvar( "coop_qa_airgive", "start " + level.players.size ); // (QA)
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		p giveWeapon( "airstrike_support" );
		p SetActionSlot( 2, "weapon", "airstrike_support" );
		setdvar( "coop_qa_airgive", "gave " + i ); // (QA)
	}
	t = "";
	for ( i = 0; i < level.players.size; i++ )
		t = t + level.players[ i ] hasweapon( "airstrike_support" ) + " " + level.players[ i ] getweaponslist().size + " ";
	setdvar( "coop_qa_airgive", t ); // (QA: who holds the designator, and how many weapons)
}

// airstrike_support (@replace): the game's loop for every player
airstrike_support()
{
	level.playerPreviousWeapon = undefined;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread air_watch();
}

air_watch()
{
	self endon( "death" );
	for ( ;; )
	{
		while ( self getcurrentweapon() != "airstrike_support" )
		{
			cur = self getcurrentweapon();
			if ( cur != "none" )
				self.coop_prev_weapon = cur;
			wait 0.05;
		}

		// the other player is designating: back to his weapon, and why
		if ( isdefined( level.coop_air_caller ) && level.coop_air_caller != self )
		{
			self air_give_back();
			self thread air_busy_hint();
			if ( !isdefined( self.coop_qa_airbusy ) )
				self.coop_qa_airbusy = 0;
			self.coop_qa_airbusy++;
			setdvar( "coop_qa_airbusy" + self getentitynumber(), self.coop_qa_airbusy ); // (QA)
			while ( self getcurrentweapon() == "airstrike_support" )
				wait 0.05;
			continue;
		}

		airstrike_ammo = self getWeaponAmmoStock( "airstrike_support" );
		if ( !isdefined( airstrike_ammo ) || airstrike_ammo == 0 )
			break;

		level.coop_air_caller = self;
		level.coop_air_last_caller = self;
		level.playerPreviousWeapon = self.coop_prev_weapon;
		setdvar( "coop_qa_aircaller", self getentitynumber() ); // (QA)
		thread maps\village_defend::airstrike_support_activate();

		while ( self getcurrentweapon() == "airstrike_support" )
			wait 0.05;

		level notify( "air_support_canceled" );
		thread air_deactivate();
		if ( isdefined( level.coop_air_caller ) && level.coop_air_caller == self )
			level.coop_air_caller = undefined;
	}
}

// airstrike_support_deactive for the arrow there is now: the game's deletes whatever arrow there is 50 ms later, and in that
// time the other player could take the designator and make his own (the next frame of its loop: a script error on a removed
// entity, and no arrow for him)
air_deactivate()
{
	arrow = level.airstrikeAttackArrow;
	wait 0.05;
	if ( !isdefined( arrow ) )
		return;
	if ( isdefined( level.airstrikeAttackArrow ) && level.airstrikeAttackArrow == arrow )
		level.airstrikeAttackArrow = undefined;
	arrow delete();
}

// the game's give-back after a call, for this player
air_give_back()
{
	weaponList = self GetWeaponsListPrimaries();
	prev = self.coop_prev_weapon;
	if ( isdefined( weaponList[ 0 ] ) && isdefined( prev ) && weaponList[ 0 ] == prev )
		self switchToWeapon( weaponList[ 0 ] );
	else if ( isdefined( weaponList[ 1 ] ) && isdefined( prev ) && weaponList[ 1 ] == prev )
		self switchToWeapon( weaponList[ 1 ] );
	else if ( isdefined( weaponList[ 0 ] ) )
		self switchToWeapon( weaponList[ 0 ] );
}

// airstrike_support_paint_target (@replace): the caller's shot calls it; every other designator loses the same call
airstrike_support_paint_target()
{
	level endon( "air_support_canceled" );
	p = air_caller();
	p waittill( "weapon_fired" );

	common_scripts\utility::flag_set( "airstrike_in_progress" );

	maps\_friendlyfire::TurnOff();

	level.activeAirstrikes++;
	level.airStriker = p;	// (the bombs' radiusDamage attacker: the caller's kills)

	airstrike_ammo = p getWeaponAmmoStock( "airstrike_support" );
	if ( !isdefined( airstrike_ammo ) || airstrike_ammo == 0 )
		level notify( "no_airstrike_ammo" );

	for ( i = 0; i < level.players.size; i++ )
	{
		q = level.players[ i ];
		if ( q != p && q hasweapon( "airstrike_support" ) )
		{
			q setweaponammoclip( "airstrike_support", p getweaponammoclip( "airstrike_support" ) );
			q setweaponammostock( "airstrike_support", p getweaponammostock( "airstrike_support" ) );
		}
	}
	setdvar( "coop_qa_aircalledby", p getentitynumber() ); // (QA)

	thread maps\village_defend::airstrike_support_mark();

	p air_give_back();

	coord = level.airstrikeAttackArrow.origin;
	thread maps\village_defend::airstrike_support_launch( coord );

	level notify( "air_support_called" );
	air_deactivate();

	level.airstrikeSupportCallsRemaining--;

	// (the game picks one of three branches that all say this)
	maps\_utility::radio_dialogue_queue( "airstrikewarning" );
}

// the partner is designating: 2.5 s on this player's screen
air_busy_hint()
{
	self notify( "coop_airbusy" );
	self endon( "coop_airbusy" );
	if ( isdefined( self.coop_airbusyhint ) )
		self.coop_airbusyhint destroy();
	self coophudnext();
	h = maps\_hud_util::createFontString( "objective", 2 );
	h.x = 0;
	h.y = -68;
	h.alignx = "center";
	h.aligny = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.foreground = false;
	h.hidewhendead = true;
	h setText( &"COOP_HINT_AIR_SUPPORT_BUSY" );
	h.alpha = 0.95;
	self.coop_airbusyhint = h;
	wait 2;
	h fadeOverTime( 0.5 );
	h.alpha = 0;
	wait 0.5;
	h destroy();
	self.coop_airbusyhint = undefined;
}

// ---- enemies and friendlies that follow "the player" ----

// hunt_player / friendly_player_tracking_nav: to the nearest player, or to the crash site's node if he is in the Blackhawk
hunt_goal( playerHeliDetector, heliDefaultNode )
{
	p = nearest_player( self.origin );
	if ( p istouching( playerHeliDetector ) )
		self setgoalnode( heliDefaultNode );
	else
		self setgoalpos( p.origin );
}

// tanks_engage: the main gun on the player who walked into the killzone
tank_target_origin( who )
{
	if ( isdefined( who ) && isplayer( who ) )
		return who.origin;
	return level.player.origin;
}

// ---- QA (idle unless a test sets coop_qa_heat) ----
//   "mg <n>"          player n behind the minigun, on it (the turret's useby; Use again leaves it)
//   "clacker <n> <i>" player n takes the i-th detonator of the tavern (as its use trigger would), standing in its window
//   "mgwatch <n>"     coop_qa_mg "<gunner entnum or -1> <momentum %> <heat %> <spinning 0|1> attack <gunner's attack button
//                     0|1> user <level.coop_mg_user entnum>" every 0.25 s (and the gunner
//                     alone in coop_qa_mggunner, spinning in coop_qa_mgspin); coop_qa_heatkill<entnum>: what killed that player
//   "airammo <n>"     coop_qa_airammo: every player's designator clip / stock and weapon in hand
qa_heat()
{
	setdvar( "coop_qa_heat", "" );
	setdvar( "coop_qa_heatkill0", "" );
	setdvar( "coop_qa_heatkill1", "" );
	setdvar( "coop_qa_mggunner", "" );
	setdvar( "coop_qa_mgspin", "" );
	setdvar( "coop_qa_mgrefused0", "0" );
	setdvar( "coop_qa_mgrefused1", "0" );
	setdvar( "coop_qa_mgpos", "" );
	setdvar( "coop_qa_mgbusy0", "0" );
	setdvar( "coop_qa_mgbusy1", "0" );
	setdvar( "coop_qa_mgoff0", "" );
	setdvar( "coop_qa_mgoff1", "" );
	setdvar( "coop_qa_clacker0", "" );
	setdvar( "coop_qa_clacker1", "" );
	setdvar( "coop_qa_clackers", "" );
	setdvar( "coop_qa_mg", "" );
	setdvar( "coop_qa_aircaller", "" );
	setdvar( "coop_qa_aircalledby", "" );
	setdvar( "coop_qa_airbusy0", "" );
	setdvar( "coop_qa_airbusy1", "" );
	setdvar( "coop_qa_airammo", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_heat" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_heat", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "mgpos" )
		{
			// (QA) where a player stands by the gun: coop_qa_mgpos "<x y z> <stance> eyeaim <eye to the gun's tag_aim> clear <line
			// clear> off <degrees off the gun's front> gun <x y z> yaw <gun yaw> aim <tag_aim>"; the engine lets a player take the
			// gun within 72 units of his eye (Player_GetUseList, ET_MG42) and with a clear line to tag_aim
			mg = getent( "minigun", "targetname" );
			eye = p geteye();
			aim = mg gettagorigin( "tag_aim" );
			ok = bullettracepassed( eye, aim, false, p );
			dir = vectornormalize( ( mg.origin[ 0 ] - p.origin[ 0 ], mg.origin[ 1 ] - p.origin[ 1 ], 0 ) );
			fwd = anglestoforward( ( 0, mg.angles[ 1 ], 0 ) );
			setdvar( "coop_qa_mgpos", int( p.origin[ 0 ] ) + " " + int( p.origin[ 1 ] ) + " " + int( p.origin[ 2 ] ) + " " + p getstance() + " eyeaim " + int( distance( eye, aim ) ) + " clear " + ok + " off " + int( acos( vectordot( dir, fwd ) ) ) + " gun " + int( mg.origin[ 0 ] ) + " " + int( mg.origin[ 1 ] ) + " " + int( mg.origin[ 2 ] ) + " yaw " + int( mg.angles[ 1 ] ) + " aim " + int( aim[ 0 ] ) + " " + int( aim[ 1 ] ) + " " + int( aim[ 2 ] ) );
			continue;
		}
		if ( w[ 0 ] == "mgwatch" )
		{
			level thread qa_mg_watch();
			continue;
		}
		if ( w[ 0 ] == "clacker" && w.size >= 3 )
		{
			trigs = getentarray( "detonator_usetrig", "targetname" );
			k = int( w[ 2 ] );
			if ( k >= trigs.size )
				continue;
			trig = trigs[ k ];
			dets = getentarray( trig.target, "targetname" );
			for ( i = 0; i < dets.size; i++ )
			{
				if ( isdefined( dets[ i ].script_noteworthy ) && isdefined( dets[ i ].script_namenumber ) && dets[ i ].script_namenumber == "objective_clacker" )
				{
					vol = getent( dets[ i ].script_noteworthy, "targetname" );
					if ( isdefined( vol ) )
					{
						tr = bullettrace( vol.origin + ( 0, 0, 40 ), vol.origin + ( 0, 0, -200 ), false, undefined );
						p setorigin( tr[ "position" ] );
					}
				}
			}
			wait 0.2;
			trig notify( "trigger", p );
			continue;
		}
		if ( w[ 0 ] == "airammo" )
		{
			t = "";
			for ( i = 0; i < level.players.size; i++ )
			{
				q = level.players[ i ];
				t = t + "p" + i + " " + q getweaponammoclip( "airstrike_support" ) + "/" + q getweaponammostock( "airstrike_support" ) + " " + q getcurrentweapon() + " ";
			}
			setdvar( "coop_qa_airammo", t );
			continue;
		}
	}
}

qa_mg_watch()
{
	level notify( "coop_qa_mg_watch" );
	level endon( "coop_qa_mg_watch" );
	mg = getent( "minigun", "targetname" );
	for ( ;; )
	{
		u = mg getturretowner();
		n = -1;
		if ( isdefined( u ) && isplayer( u ) )
			n = u getentitynumber();
		m = 0;
		if ( isdefined( mg.momentum ) )
			m = int( mg.momentum * 100 );
		h = 0;
		if ( isdefined( level.heat ) )
			h = int( level.heat * 100 );
		f = 0;
		if ( isdefined( level.inuse ) && level.inuse )
			f = 1;
		a = 0;
		if ( n >= 0 && u attackbuttonpressed() )
			a = 1;
		cu = -1;
		if ( isdefined( level.coop_mg_user ) )
			cu = level.coop_mg_user getentitynumber();
		setdvar( "coop_qa_mg", n + " " + m + " " + h + " " + f + " attack " + a + " user " + cu );
		setdvar( "coop_qa_mggunner", n );
		setdvar( "coop_qa_mgspin", f );
		wait 0.25;
	}
}
