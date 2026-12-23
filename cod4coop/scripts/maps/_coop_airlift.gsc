// Shock and Awe (airlift) for two players: the Sea Knight rides (plan: stage 2 "airlift", stage 3 Shock and Awe, MW2 row
// "vehicle ride: second seat").
//
// The game puts level.player on the Mark 19 at the side door for every ride; player 2 stayed where he spawned, in the desert,
// while the helicopter flew off across the city (QA airlift_look: 26000 units apart after 45 s). Text patches of airlift.gsc
// call this module in a session:
// - every time the gunner mounts the gun (the start, the Smoketown LZ), the other player rides in the cabin behind him on a spot
//   of his own (linked to the helicopter near tag_turret_exit, standing behind the pilots, free to look around): carried in with a
//   view lerp when he is near, put there when he is not (the first ride starts with him at his spawn);
// - the gunner is the player who uses the gun (player 1 at the level's start); a cabin rider takes the gun by holding Use for
//   1 s (see "the Mark 19" below);
// - when the gunner dismounts (Smoketown, Cobra streets) the other player stands on the cabin floor and walks out himself;
// - the helicopter leaves only when every living player is out: each one is aboard after a dismount until he touches the rear
//   door trigger or walks 400 units from the gun (the game left when level.playerInSeaknight went false, which that trigger set
//   for whoever touched it first);
// - the gun at the Smoketown LZ waits until both players are at the helicopter, at most 30 s;
// - the last take-off after the wounded pilot is put down waits for the other player in the cabin, at most 30 s, then he rides
//   along anyway (seated).


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

others()
{
	out = [];
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != gunner() && isalive( level.players[ i ] ) )
			out[ out.size ] = level.players[ i ];
	}
	return out;
}

// the cabin spot: behind the gunner's exit spot, in the helicopter's frame (QA: coop_qa_cabinoff "<forward> <right> <up>")
cabin_offset()
{
	// tag_turret_exit faces the tail; the gunner stands 36 units in front of it and 26 to the helicopter's right (QA g2: both
	// players' positions). This spot is further in and toward the pilots, so that he sees the battle through the door past the
	// gunner's body (straight behind him, -36 15 0, the body filled the door). Spots 45..55 to the right are outside the hull;
	// -90 -30 0 is behind the pilots
	off = ( -62, 15, 0 );
	if ( getdvar( "coop_qa_cabinoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_cabinoff" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
	}
	return off;
}

// the cabin rider's facing from the helicopter's front: -90 is straight out of the gunner's door (QA: coop_qa_cabinyaw)
cabin_yaw()
{
	if ( getdvar( "coop_qa_cabinyaw" ) != "" )
		return getdvarint( "coop_qa_cabinyaw" );
	return -120;
}

// seaknight_player_mount_gun: the gunner is on the gun, the others ride in the cabin
ride_start()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread cabin_ride();
}

cabin_ride()
{
	if ( isdefined( self.coop_cabin ) )
		return;
	heli = level.seaknight;
	angles = heli gettagangles( "tag_turret_exit" );
	off = cabin_offset();
	spot = heli gettagorigin( "tag_turret_exit" ) + anglestoforward( angles ) * off[ 0 ] + anglestoright( angles ) * off[ 1 ] + ( 0, 0, off[ 2 ] );
	anchor = spawn( "script_model", spot );
	anchor setmodel( "tag_origin" );
	// facing the gunner's door (the tag faces the tail: after the lerp his view went into the dark cabin, QA n10)
	anchor.angles = heli.angles + ( 0, cabin_yaw(), 0 );
	anchor linkto( heli, "tag_turret_exit" );
	self.coop_cabin = anchor;
	if ( distance( self.origin, spot ) < 600 )
		anchor maps\_coop_common::lerp_view_to_tag( self, "tag_origin", 1, 1, 60, 60, 30, 30 );
	else
		self setorigin( spot - ( 0, 0, 60 ) );
	self playerlinktodelta( anchor, "tag_origin", 1, 60, 60, 30, 30 );
	self setplayerangles( anchor gettagangles( "tag_origin" ) ); // (out of the door, wherever he looked before)
	setdvar( "coop_air" + self getentitynumber(), "cabin" );
	setdvar( "coop_qa_airtag", "tag " + angles + " heli " + heli.angles + " off " + off ); // (QA)
}

// seaknight_player_dismount_gun: the others stand on the cabin floor; everybody is aboard until he leaves by the rear door
ride_end()
{
	if ( !coop_on() )
		return;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread watch_out();
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isdefined( p.coop_cabin ) )
			continue;
		anchor = p.coop_cabin;
		p.coop_cabin = undefined;
		p unlink();
		ground = bullettrace( anchor.origin, anchor.origin - ( 0, 0, 120 ), false, p );
		p setorigin( ground[ "position" ] );
		anchor delete();
		setdvar( "coop_air" + p getentitynumber(), "floor" );
	}
}

// the helicopter's waits for "the player out" (Smoketown, Cobra streets): true while a living player is still aboard
anyone_in_seaknight()
{
	if ( !coop_on() )
		return level.playerInSeaknight;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && in_seaknight( p ) )
			return true;
	}
	return false;
}

in_seaknight( p )
{
	if ( isdefined( p.coop_cabin ) )
		return true;
	return isdefined( p.coop_air_aboard ) && p.coop_air_aboard;
}

// after a dismount a player is aboard until he touches the rear door trigger (the game's own "player out": trigger_seaknight,
// moved to tag_door_rear) or is 400 units from the gun's exit spot (the QA's teleports, a jump out of the side door)
watch_out()
{
	self notify( "coop_air_watch" );
	self endon( "coop_air_watch" );
	self endon( "death" );
	self.coop_air_aboard = true;
	door = getent( "trigger_seaknight", "targetname" );
	for ( ;; )
	{
		wait 0.05;
		if ( isdefined( door ) && self istouching( door ) )
		{
			why = "door";
			break;
		}
		d = distance( self.origin, level.seaknight gettagorigin( "tag_turret_exit" ) );
		if ( d > 400 )
		{
			why = "far " + int( d );
			break;
		}
	}
	setdvar( "coop_qa_airwhy" + self getentitynumber(), why + " at " + self.origin ); // (QA)
	self.coop_air_aboard = false;
	setdvar( "coop_air" + self getentitynumber(), "out" );
}

// before the gun at the Smoketown LZ can be used: both players at the helicopter, at most <seconds>
wait_all_near( dist, seconds )
{
	if ( !coop_on() )
		return;
	for ( t = 0; t < seconds; t += 0.25 )
	{
		far = false;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && distance2d( p.origin, level.seaknight gettagorigin( "tag_turret_exit" ) ) > dist )
				far = true;
		}
		if ( !far )
			return;
		wait 0.25;
	}
	setdvar( "coop_air_waitnear", "timeout" );
}

// after the wounded pilot is put down: the others at the helicopter (at most 30 s), then they sit on the bench across the cabin
final_boarding()
{
	if ( !coop_on() )
		return;
	for ( t = 0; t < 30; t += 0.25 )
	{
		out = false;
		list = escorts();
		for ( i = 0; i < list.size; i++ )
		{
			if ( distance( list[ i ].origin, level.seaknight gettagorigin( "tag_turret_exit" ) ) > 300 )
				out = true;
		}
		if ( !out )
			break;
		wait 0.25;
	}
	list = escorts();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread bench_ride( i );
}

// ---- the wounded pilot (stage 3): whoever takes him carries him ----
// The game ran the pull-out, the carry and the put-down on level.player: player 2's use of the pilot pulled player 1 into the
// pull-out wherever he stood, and the first player into trig_pilot_putdown moved player 1 into the put-down. Now the player who
// uses the pilot is the carrier (level.coop_carrier) for the pull-out, the carry, the put-down and his seat by the pilot; the
// first-person hands rig is drawn on his PC only. The other player (the escort) keeps his weapons and his speed, and after the
// put-down sits on the bench across the cabin (bench_ride). In the nuke both are relinked with the game's arcs and frozen.

// the player carrying (or about to put down) the pilot: the one who took him, else player 1 (the start point "nuke")
carrier()
{
	if ( isdefined( level.coop_carrier ) && isalive( level.coop_carrier ) )
		return level.coop_carrier;
	return level.player;
}

// the crew chief's waits (cover fire, waving in) on the carrier's distance
carrier_far_from( ent )
{
	c = carrier();
	return distancesquared( c.origin, ent.origin ) > level.crewchiefRangeSquared;
}

// every living player but the carrier
escorts()
{
	out = [];
	c = carrier();
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != c && isalive( level.players[ i ] ) )
			out[ out.size ] = level.players[ i ];
	}
	return out;
}

// AI_player_seek: the nearest standing player
nearest_standing( org )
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

seek_distance( org )
{
	target = nearest_standing( org );
	return distance( org, target.origin );
}

// airlift.gsc cobrapilot_think (@replace): the game's steps on the player who used the pilot
cobrapilot_think()
{
	self.useable = true;
	self thread maps\airlift::cobrapilot_shoots_enemies();
	level.crashnode thread maps\_anim::anim_loop_solo( self, "wounded_cockpit_shoot", undefined, "stop_idle_pilot" );

	// pilot stops shooting and waves as a player approaches
	common_scripts\utility::flag_wait( "player_near_crash_site" );
	self.ignoreme = true;
	self.grenadeawareness = 0;
	self setthreatbiasgroup( "oblivious" );
	self thread maps\airlift::cobrapilot_wave();

	// a player activates the cockpit (a downed player cannot)
	self SetCursorHint( "HINT_NOICON" );
	self sethintstring( &"SCRIPT_PLATFORM_AIRLIFT_HINT_PICKUP_PILOT" );
	p = undefined;
	for ( ;; )
	{
		self waittill( "trigger", user );
		if ( !isdefined( user ) )
		{
			p = level.player;
			break;
		}
		if ( isplayer( user ) && isalive( user ) && !isdefined( user.coop_isdown ) )
		{
			p = user;
			break;
		}
	}
	level.coop_carrier = p;
	setdvar( "coop_qa_carrier", p getentitynumber() ); // (QA)
	p EnableInvulnerability();
	common_scripts\utility::flag_set( "pilot_taken_from_cockpit" );
	p allowprone( false );
	p allowcrouch( false );
	level.cobrapilot.useable = false;

	// the carrier plays the pull-out with the pilot
	p disableweapons();
	p SetMoveSpeedScale( 0.85 );
	p allowCrouch( false );
	p allowProne( false );
	p allowsprint( false );
	p allowjump( false );
	level.ePlayerview = maps\_utility::spawn_anim_model( "player_carry" );
	level.ePlayerview hide();
	level.ePlayerview coopshowonlyto( p getentitynumber() );
	level.crashnode maps\_anim::anim_first_frame_solo( level.ePlayerview, "wounded_pullout" );
	level.ePlayerview maps\_coop_common::lerp_view_to_tag( p, "tag_player", 0.5, 1, 35, 35, 45, 0 );
	level.ePlayerview show();
	level.crashnode thread maps\_anim::anim_single_solo( level.ePlayerview, "wounded_pullout" );
	level.crashnode maps\_anim::anim_single_solo( self, "wounded_pullout" );
	level.ePlayerview delete();
	p unlink();
	self hide();
	self setcontents( 0 );
	p DisableInvulnerability();
	setdvar( "coop_qa_carry", "carrying " + p getentitynumber() ); // (QA)
	level thread maps\airlift::AA_nuke_init();
}

// airlift.gsc nuke_flight (@replace): the game's steps with the carrier in level.player's place (only he puts the pilot down);
// every player is invulnerable from the put-down on (the nuke ends the level); the escorts' bench (final_boarding) before the
// take-off
nuke_flight()
{
	level.ePlayerview = maps\_utility::spawn_anim_model( "player_carry" );
	level.ePlayerview hide();

	// put the level.ePlayerview in the first frame so the tags are in the right place
	arrayTemp = [];
	arrayTemp[ 0 ] = level.ePlayerview;
	maps\_anim::anim_teleport( arrayTemp, "wounded_putdown", "tag_detach", undefined, level.seaknight );
	level.seaknight maps\_anim::anim_first_frame_solo( level.ePlayerview, "wounded_putdown", "tag_detach" );

	if ( isdefined( level.cobrapilot ) )
	{
		if ( isdefined( level.cobrapilot.magic_bullet_shield ) )
			level.cobrapilot maps\_utility::stop_magic_bullet_shield();
		level.cobrapilot delete();
	}
	spawner = getent( "friendly_cobrapilot_2", "script_noteworthy" );
	spawner.animname = "frnd";
	arrayTemp = [];
	arrayTemp[ 0 ] = spawner;
	maps\_anim::anim_spawner_teleport( arrayTemp, "wounded_putdown", "tag_detach", undefined, level.seaknight );
	level.cobrapilot = maps\jake_tools::spawnDude( spawner, "stalingrad" );
	level.cobrapilot setcontents( 0 );
	level.cobrapilot.ignoreme = true;
	level.cobrapilot.grenadeawareness = 0;
	level.cobrapilot setthreatbiasgroup( "oblivious" );
	level.cobrapilot hide();
	level.seaknight maps\_anim::anim_first_frame_solo( level.cobrapilot, "wounded_putdown", "tag_detach" );

	// wait for the carrier to re-enter the Sea Knight
	trig_pilot_putdown = getent( "trig_pilot_putdown", "targetname" );
	p = carrier();
	for ( ;; )
	{
		trig_pilot_putdown waittill( "trigger", who );
		p = carrier();
		if ( !isdefined( who ) || who == p )
			break;
	}
	setdvar( "coop_qa_carry", "putdown " + p getentitynumber() ); // (QA)

	common_scripts\utility::flag_set( "nuke_section_start" );
	thread maps\airlift::hud_hide( true );
	thread maps\_utility::set_ambient( "amb_int_helicopter_intensity5" );

	// place pilot and carrier
	common_scripts\utility::flag_set( "player_putting_down_pilot" );
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] EnableInvulnerability();
	level notify( "delete_pilots" );

	wait 0.05;
	level.ePlayerview coopshowonlyto( p getentitynumber() );
	level.ePlayerview maps\_coop_common::lerp_view_to_tag( p, "tag_player", 0.5, 1, 35, 35, 45, 0 );
	level.cobrapilot show();
	level.ePlayerview show();
	p thread pilot_grunt();
	level.seaknight thread maps\_anim::anim_single_solo( level.ePlayerview, "wounded_putdown", "tag_detach", level.seaknight );
	level.seaknight maps\_anim::anim_single_solo( level.cobrapilot, "wounded_putdown", "tag_detach", level.seaknight );
	level.ePlayerview hide();

	// link the carrier to his place to see the nuke
	p enableweapons();
	level.ePlayerview linkto( level.seaknight );
	p playerlinktodelta( level.ePlayerview, "tag_player", 1, 20, 45, 5, 25 );
	level.coop_pilot_spot = level.cobrapilot.origin;

	wait 1;
	if ( isdefined( level.cobrapilot.magic_bullet_shield ) )
		level.cobrapilot maps\_utility::stop_magic_bullet_shield();
	level.cobrapilot delete();

	common_scripts\utility::flag_set( "pilot_put_down_in_seaknight" );
	final_boarding();

	// nuke choppers
	maps\_utility::delaythread( 14, maps\_vehicle::create_vehicle_from_spawngroup_and_gopath, 36 );
	wait 8;
	level.seaknight setSpeed( 60 );
	level.seaknight cleargoalyaw();
	level.seaknight maps\_utility::vehicle_liftoff();
	level.seaknight maps\_utility::vehicle_resumepath();
	level.seaknight setmaxpitchroll( 25, 50 );
	level.seaknight setAirResistance( 1 );
	level.seaknight SetAcceleration( 5 );
	level.seaknight SetJitterParams( ( 0, 0, 20 ), 0.5, 1.5 );
	common_scripts\utility::flag_set( "seaknight_leaving_cobrastreets" );

	maps\_utility::delaythread( 1.5, maps\airlift::rpg_fake, "rpg_source_cobra_end" );
	common_scripts\utility::array_thread( level.fxCobrastreets, maps\_utility::pauseEffect );
	common_scripts\utility::array_thread( level.fxSmoketown, maps\_utility::pauseEffect );
	common_scripts\utility::array_thread( level.fxIntro, maps\_utility::pauseEffect );

	// kill off remaining AI
	maps\jake_tools::triggerActivate( "killspawner_cobra_end" );
	thread maps\_utility::autosave_by_name( "cobra_leave" );
	aAI_to_delete = getaiarray( "axis" );
	thread maps\jake_tools::AI_delete_when_out_of_sight( aAI_to_delete, 2048 );
}

// cobrapilot_grunt on the carrier
pilot_grunt()
{
	wait 1.5;
	self thread maps\_utility::play_sound_on_entity( level.scr_sound[ "airlift_fhp_pains" ] );
}

// an escort's seat for the last flight: across the cabin from the carrier (his rig's tag mirrored over the cabin's middle line,
// at the same height: linked the same way, the same eye height) and 56 units deeper (the crew chief stands at the mirrored
// spot itself: run airp4 looked into his back), facing where the carrier faces (the ramp), with the carrier's
// arcs. (A trace cannot tell inside from outside here: the Sea Knight's hull does not stop traces, and the first version
// sat the escort outside, beside the hull: run airp3.) QA: coop_qa_benchoff "<forward> <right> <up>" from the carrier's tag.
bench_ride( index )
{
	if ( isdefined( self.coop_cabin ) )
		return;
	heli = level.seaknight;
	base = level.ePlayerview gettagorigin( "tag_player" );
	baseAngles = level.ePlayerview gettagangles( "tag_player" );
	fwd = anglestoforward( ( 0, heli.angles[ 1 ], 0 ) );
	right = anglestoright( ( 0, heli.angles[ 1 ], 0 ) );
	spot = undefined;
	if ( getdvar( "coop_qa_benchoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_benchoff" ), " " );
		spot = base + maps\_utility::vector_multiply( fwd, int( w[ 0 ] ) ) + maps\_utility::vector_multiply( right, int( w[ 1 ] ) ) + ( 0, 0, int( w[ 2 ] ) );
	}
	else
		spot = bench_spot( base, right, index ) + maps\_utility::vector_multiply( fwd, 56 );
	anchor = spawn( "script_model", spot );
	anchor setmodel( "tag_origin" );
	anchor.angles = ( 0, baseAngles[ 1 ], 0 );
	anchor linkto( heli );
	self.coop_cabin = anchor;
	if ( distance( self.origin, spot ) < 600 )
		anchor maps\_coop_common::lerp_view_to_tag( self, "tag_origin", 1, 1, 20, 45, 5, 25 );
	else
		self setorigin( spot );
	self playerlinktodelta( anchor, "tag_origin", 1, 20, 45, 5, 25 );
	setdvar( "coop_air" + self getentitynumber(), "bench" );
	setdvar( "coop_qa_bench" + self getentitynumber(), int( vectordot( spot - heli.origin, fwd ) ) + " " + int( vectordot( spot - heli.origin, right ) ) + " carrier " + int( vectordot( base - heli.origin, fwd ) ) + " " + int( vectordot( base - heli.origin, right ) ) ); // (QA: heli frame)
}

bench_spot( base, right, index )
{
	r = vectordot( base - level.seaknight.origin, right );
	if ( r >= 16 || r <= -16 )
		return base - maps\_utility::vector_multiply( right, 2 * r + index * 8 );
	side = 1;
	if ( isdefined( level.coop_pilot_spot ) && vectordot( level.coop_pilot_spot - base, right ) > 0 )
		side = -1;
	return base + maps\_utility::vector_multiply( right, side * ( 48 + index * 8 ) );
}

// nuke: from the blast on no player fires (the game: level.player only)
nuke_disable_weapons()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		level.players[ i ] disableweapons();
		level.players[ i ] EnableInvulnerability();
	}
}

// nuke: when the shockwave hits, the carrier is relinked on his rig and every escort on his bench with the game's arcs
nuke_relink()
{
	c = carrier();
	c playerlinktodelta( level.ePlayerview, "tag_player", 1, 0, 55, 5, 25 );
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p != c && isdefined( p.coop_cabin ) )
			p playerlinktodelta( p.coop_cabin, "tag_origin", 1, 0, 55, 5, 25 );
	}
	setdvar( "coop_qa_nukelink", c getentitynumber() + " " + gettime() ); // (QA)
}

players_freeze()
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] freezeControls( true );
}

// ---- Cobra streets' kill zones, for whichever player is inside ----

// airlift.gsc cobrastreets_kill (@replace): the street the game keeps the player out of (view kick and 50 damage every
// 0.5-1.7 s while inside) for each player in it
cobrastreets_kill()
{
	level endon( "obj_rescue_pilot_complete" );
	trig_cobrastreets_kill = getent( "trig_cobrastreets_kill", "targetname" );
	trig_cobrastreets_kill thread cobrastreets_instakill();
	killVolume = getent( "cobrastreets_kill", "targetname" );
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread kill_volume_player( killVolume );
}

kill_volume_player( killVolume )
{
	level endon( "obj_rescue_pilot_complete" );
	self endon( "death" );
	for ( ;; )
	{
		wait 0.05;
		if ( self istouching( killVolume ) )
		{
			fViewKick = randomintrange( 90, 127 );
			self viewkick( fViewKick, self.origin );
			self dodamage( 50, self.origin );
			setdvar( "coop_qa_killvol" + self getentitynumber(), gettime() ); // (QA)
			wait randomfloatrange( .5, 1.7 );
		}
	}
}

// airlift.gsc cobrastreets_instakill (@replace), self = its trigger: kills whoever walks in
cobrastreets_instakill()
{
	level endon( "obj_rescue_pilot_complete" );
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( isplayer( who ) && isalive( who ) && !isdefined( who.coop_instakilled ) )
		{
			who.coop_instakilled = true;
			who dodamage( who.health + 1000, who.origin );
		}
	}
}

// ---- QA ----

// coop_qa_air "<command> <player>" (coopqaset: both PCs at one tick):
//   "tppilot <n> [d]" player n on a free spot by the wounded pilot (d units from him), looking at him
//   "killtimer <n>" the 90 s rescue timer off (airlift kill_timer)
//   "countfires <n>" count the Mark 19's shots from now (coop_qa_gunfires)
qa_airlift()
{
	setdvar( "coop_qa_air", "" );
	setdvar( "coop_qa_carrier", "" );
	setdvar( "coop_qa_carry", "" );
	setdvar( "coop_qa_bench0", "" );
	setdvar( "coop_qa_bench1", "" );
	setdvar( "coop_qa_nukelink", "" );
	setdvar( "coop_qa_airpilot", "" );
	setdvar( "coop_qa_gunner", "" );
	setdvar( "coop_qa_gunswaps", "" );
	setdvar( "coop_qa_gunfires", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_air" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_air", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "cabinoff" && w.size >= 5 && isdefined( p.coop_cabin ) )
		{
			// "cabinoff <n> <forward> <right> <up> [yaw]": the cabin rider's spot moved now (frames of several spots in one ride),
			// facing the helicopter's front turned by yaw
			heli = level.seaknight;
			angles = heli gettagangles( "tag_turret_exit" );
			spot = heli gettagorigin( "tag_turret_exit" ) + anglestoforward( angles ) * int( w[ 2 ] ) + anglestoright( angles ) * int( w[ 3 ] ) + ( 0, 0, int( w[ 4 ] ) );
			p unlink();
			p.coop_cabin unlink();
			p.coop_cabin.origin = spot;
			yaw = 0;
			if ( w.size >= 6 )
				yaw = int( w[ 5 ] );
			p.coop_cabin.angles = heli.angles + ( 0, yaw, 0 );
			p.coop_cabin linkto( heli, "tag_turret_exit" );
			p setorigin( spot );
			p setplayerangles( p.coop_cabin.angles );
			p playerlinktodelta( p.coop_cabin, "tag_origin", 1, 60, 60, 30, 30 );
			setdvar( "coop_qa_cabin", w[ 2 ] + " " + w[ 3 ] + " " + w[ 4 ] + " at " + spot );
			continue;
		}
		if ( w[ 0 ] == "tppilot" )
		{
			if ( !isdefined( level.cobrapilot ) )
			{
				setdvar( "coop_qa_airpilot", "none" );
				continue;
			}
			spot = coopspotnear( level.cobrapilot.origin, level.cobrapilot.angles[ 1 ] + 180 );
			if ( !isdefined( spot ) )
			{
				setdvar( "coop_qa_airpilot", "nospot" );
				continue;
			}
			if ( w.size >= 3 )
			{
				// closer along the line to him (an AI is usable within 72 units of the eye, KisakCOD player_use.cpp)
				flat = ( spot[ 0 ] - level.cobrapilot.origin[ 0 ], spot[ 1 ] - level.cobrapilot.origin[ 1 ], 0 );
				spot = level.cobrapilot.origin + maps\_utility::vector_multiply( vectornormalize( flat ), int( w[ 2 ] ) );
				spot = ( spot[ 0 ], spot[ 1 ], level.cobrapilot.origin[ 2 ] );
			}
			p setorigin( spot );
			wait 0.05;
			p setplayerangles( vectortoangles( level.cobrapilot geteye() - p geteye() ) );
			setdvar( "coop_qa_airpilot", int( distance( spot, level.cobrapilot.origin ) ) );
		}
		else if ( w[ 0 ] == "killtimer" )
			maps\airlift::kill_timer();
		else if ( w[ 0 ] == "countfires" )
		{
			level.coop_qa_gunfires = 0;
			level.seaknight notify( "coop_qa_gunprobe_end" );
			level.seaknight thread qa_count_fires();
		}
	}
}

// QA countfires: the Mark 19's shots (its "turret_fire") -> coop_qa_gunfires
qa_count_fires()
{
	self endon( "coop_qa_gunprobe_end" );
	for ( ;; )
	{
		self waittill( "turret_fire" );
		level.coop_qa_gunfires++;
		setdvar( "coop_qa_gunfires", level.coop_qa_gunfires );
	}
}

// ---- the Mark 19 (stage 3): the first player at the gun is the gunner; the cabin rider takes it by holding Use ----
// The game mounted and dismounted level.player on every ride, whoever pressed Use on the gun. Now the player who uses the gun
// trigger is the gunner (level.coop_gunner; player 1 at the level's start), the others ride in the cabin, and a cabin rider who
// holds Use for 1 s takes the gun while the gunner goes to the rider's cabin spot (MW2's Team Player swap). The game's gun code
// runs on the gunner: mount, dismount, the per-shot shake, the view held on the gun when he dies on it.

gunner()
{
	if ( isdefined( level.coop_gunner ) && isalive( level.coop_gunner ) )
		return level.coop_gunner;
	return level.player;
}

gunner_origin()
{
	g = gunner();
	return g.origin;
}

// airlift.gsc waittill_trigger_seaknight_gun (@replace): the player who uses the gun becomes the gunner
waittill_trigger_seaknight_gun()
{
	trig = getent( "trigger_seaknight_gun", "targetname" );
	for ( ;; )
	{
		trig waittill( "trigger", who );
		if ( !isdefined( who ) )
		{
			level.coop_gunner = undefined;
			return;
		}
		if ( isplayer( who ) && isalive( who ) && !isdefined( who.coop_isdown ) )
		{
			level.coop_gunner = who;
			return;
		}
	}
}

// the gunner's body (what the rider sees): an AI's stance at a mounted gun, hands on its grips
#using_animtree( "generic_human" );
gunner_pose( p )
{
	p.coop_scene_anim = %saw_gunner_aim_level_center;
	p.coop_scene_nogun = true;
}

gunner_pose_end( p )
{
	p.coop_scene_anim = undefined;
	p.coop_scene_nogun = undefined;
}

// airlift.gsc seaknight_player_mount_gun (@replace): the game's steps on the gunner, then the others ride in the cabin
seaknight_player_mount_gun( lerp )
{
	common_scripts\utility::flag_wait( "difficulty_initialized" );
	g = gunner();
	thread maps\airlift::player_invulnerable_time_tweak();
	level.mortarMaxInterval = 1;
	level.mortar_max_dist = 4000;
	level.mortarWithinFOV = level.cosine[ "35" ];
	level thread maps\airlift::overheat_enable();
	level.onMark19 = true;
	thread maps\airlift::hud_hide( true );
	g allowprone( false );
	g allowcrouch( false );
	thread maps\airlift::shotFired();
	thread maps\airlift::view_kick_change();
	if ( isdefined( lerp ) )
	{
		g disableWeapons();
		level.seaknight maps\_coop_common::lerp_view_to_tag( g, "tag_player", 1, 1, 0, 0, 0, 0 );
	}
	level.seaknight useby( g );
	gunner_pose( g );
	level.seaknight thread maps\airlift::seaknight_fire_turret();
	ride_start();
	tagAngles = level.seaknight gettagangles( "tag_player" );
	g setplayerangles( tagAngles );
	setdvar( "coop_qa_gunner", g getentitynumber() ); // (QA)
	if ( coop_on() )
		level thread gun_swap_watch();
}

// airlift.gsc seaknight_player_dismount_gun (@replace): the game's steps on the gunner; the cabin riders stand on the floor
seaknight_player_dismount_gun()
{
	level notify( "coop_gun_swap_watch" );
	// (a ride shorter than the riders' hint: the loop that takes it away has just ended, and it stayed on the screen for good,
	// seen at the pilot's helicopter 62 m from the gun)
	for ( i = 0; i < level.players.size; i++ )
		gun_hint_off( level.players[ i ] );
	while ( isdefined( level.coop_gun_swapping ) )
		wait 0.05;
	g = gunner();
	level.mortarMaxInterval = undefined;
	level.mortar_max_dist = undefined;
	level.mortarWithinFOV = undefined;
	thread maps\airlift::seaknight_player_monitor();
	level.seaknight thread maps\_vehicle::lights_on( "interior" );
	level.onMark19 = false;
	maps\_utility::set_vision_set( "airlift_streets", 3 );
	thread maps\airlift::hud_hide( false );
	level notify( "player_off_turret" );
	level thread maps\airlift::overheat_disable();

	level.seaknight useby( g );
	gunner_pose_end( g );
	g unlink();
	g playerlinktodelta( level.seaknight, "tag_player", 1, 50, 50, 30, 45 );
	wait 0.05;
	level.seaknight maps\airlift::turret_reset();
	level.seaknight maps\_coop_common::lerp_view_to_tag( g, "tag_turret_exit", 1, 0.9, 25, 25, 45, 0 );
	g unlink();
	g enableWeapons();
	g allowprone( true );
	g allowcrouch( true );
	thread maps\airlift::seaknight_player_triggers();
	ride_end();
	level notify( "player_dismounted_from_gun" );
}

// airlift.gsc player_death (@replace): the gunner who dies on the gun keeps his view on it (the game: level.player)
player_death()
{
	// (called at the level's start) the first rides have no living ally to take the players' bodies' look from (_coop body_follow):
	// the two did not see each other until Smoketown
	level.coop_body_character = character\character_sp_usmc_zach::main;
	while ( !isdefined( level.players ) )
		wait 0.05;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread gunner_death();
}

gunner_death()
{
	self waittill( "death" );
	if ( !isdefined( level.onMark19 ) || !level.onMark19 || self != gunner() )
		return;
	level.seaknight maps\_coop_common::lerp_view_to_tag_oldstyle( self, "tag_player", 0.05, 0.5, 90, 90, 90, 90 );
}

// while the gun is manned: a cabin rider holding Use for 1 s swaps places with the gunner; the hint shows for the first 8 s of
// each ride on the riders' screens
gun_swap_watch()
{
	level notify( "coop_gun_swap_watch" );
	level endon( "coop_gun_swap_watch" );
	level endon( "player_off_turret" );
	wait 1.5; // (the riders' lerp into the cabin)
	start = gettime();
	for ( ;; )
	{
		wait 0.05;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			rider = p != gunner() && isdefined( p.coop_cabin ) && isalive( p ) && !isdefined( p.coop_isdown );
			if ( rider && gettime() - start < 8000 )
				gun_hint_on( p );
			else
				gun_hint_off( p );
			if ( !rider || isdefined( level.coop_gun_swapping ) || !( p usebuttonpressed() ) )
			{
				p.coop_usehold = 0;
				continue;
			}
			if ( !isdefined( p.coop_usehold ) )
				p.coop_usehold = 0;
			p.coop_usehold += 0.05;
			if ( p.coop_usehold >= 1 )
			{
				p.coop_usehold = 0;
				gun_hint_off( p );
				level thread gun_swap( p );
			}
		}
	}
}

gun_hint_on( p )
{
	if ( isdefined( p.coop_gunhint ) )
		return;
	p coophudnext();
	h = newHudElem();
	h.x = 0;
	h.y = 90;
	h.alignX = "center";
	h.alignY = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.fontScale = 1.4;
	h settext( &"COOP_HINT_TAKE_MARK19" );
	h.alpha = 0.85;
	p.coop_gunhint = h;
}

gun_hint_off( p )
{
	if ( !isdefined( p.coop_gunhint ) )
		return;
	p.coop_gunhint destroy();
	p.coop_gunhint = undefined;
}

// the swap: the gunner off the gun and into the rider's cabin spot, the rider onto the gun (both lerped over 1 s)
gun_swap( newg )
{
	level.coop_gun_swapping = true;
	oldg = gunner();
	heli = level.seaknight;
	anchor = newg.coop_cabin;
	newg.coop_cabin = undefined;
	newg unlink();
	if ( isdefined( anchor ) )
		anchor delete();

	heli useby( oldg );
	gunner_pose_end( oldg );
	oldg unlink();
	oldg enableWeapons();
	oldg allowprone( true );
	oldg allowcrouch( true );
	oldg thread cabin_ride();

	newg disableWeapons();
	newg allowprone( false );
	newg allowcrouch( false );
	heli maps\_coop_common::lerp_view_to_tag( newg, "tag_player", 1, 1, 0, 0, 0, 0 );
	heli useby( newg );
	gunner_pose( newg );
	newg setplayerangles( heli gettagangles( "tag_player" ) );
	level.coop_gunner = newg;
	if ( !isdefined( level.coop_gun_swaps ) )
		level.coop_gun_swaps = 0;
	level.coop_gun_swaps++;
	setdvar( "coop_qa_gunner", newg getentitynumber() ); // (QA)
	setdvar( "coop_qa_gunswaps", level.coop_gun_swaps ); // (QA)
	// the heat gauge moves to the new gunner's screen, at the heat it had
	heat = level.turret_heat_status;
	maps\airlift::overheat_disable();
	level thread maps\airlift::overheat_enable();
	level.turret_heat_status = heat;
	waittillframeend; // (overheat_hud made the new gunner's elements)
	if ( heat > 1 )
		level thread maps\airlift::overheat_hud_update(); // (and the cooling down goes on)
	level.coop_gun_swapping = undefined;
}

// airlift.gsc overheat_hud's elements (the Mark 19's heat gauge): on the gunner's screen only
gunner_hud_elem()
{
	g = gunner();
	g coophudnext();
	return newhudelem();
}

// carrying_hint (@replace) with player_mashing_buttons and carrying_hint_cleanup: the carrier's own fire and Use, the line on his
// screen (3 s, again 5 s after it came up at the earliest)
carrying_hint()
{
	common_scripts\utility::flag_wait( "pilot_taken_from_cockpit" );
	wait 3;
	while ( !common_scripts\utility::flag( "obj_return_pilot_complete" ) )
	{
		p = carrier();
		if ( p attackbuttonpressed() || p usebuttonpressed() )
		{
			p thread maps\_coop_hints::top_hint( &"AIRLIFT_HINT_CARRYING_PILOT", 3 );
			maps\_utility::flag_wait_or_timeout( "obj_return_pilot_complete", 5 );
			if ( common_scripts\utility::flag( "obj_return_pilot_complete" ) )
				p maps\_coop_hints::top_hint_off();
		}
		wait 0.05;
	}
}
