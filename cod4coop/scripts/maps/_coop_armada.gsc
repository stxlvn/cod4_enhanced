// Charlie Don't Surf (armada) for two players: the helicopter ride in and the fast-rope (plan stage 3; found by the mission
// survey: player 2 waited at his spawn for the 49 s ride while player 1 flew in and roped down 1686 units from him).
//
// The game puts level.player on the drone in seat 3 of "players_helicopter" (loadplayer: the drone becomes the hidden
// fastrope_arms rig playing the Blackhawk's player idle / player drop, the player linked to its tag_player) and the rope on
// the right is the level's own (player_heli_ropeanimoverride). Seat 6 (right side, third on the right rope) is empty in that
// helicopter (QA probe: seats 2 sniper, 3 player, 4 Vasquez, 5 drone, 7 breacher). A text patch after loadplayer( 3 ) calls
// ride_partners(): the other player rides his own hidden rig with the same player animations on an anchor beside player 1's
// seat and plays the player drop a few seconds after player 1, sliding the same rope; his anchor moves onto player 1's seat
// before the drop reaches for the rope. The helicopter waits for him (his rig is in its unload queue). Each player sees the
// other one's body as a double (_coop_heliseat) who sits on the floor by the door as the sniper beside them does (bh_1_idle /
// bh_1_drop, seat 2's), shown only to the other player; the _coop bodies are hidden until each one has landed.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

// the other player's seat from player 1's, in tag_detach axes: forward, right, up (QA: coop_qa_armseat "<f> <r> <u>" moves it
// during the ride)
seat_offset()
{
	off = ( -30, 0, 0 );
	if ( getdvar( "coop_qa_armseat" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_armseat" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
	}
	return off;
}

// the other player's drop starts this long after player 1's (player 1 follows the sniper down the rope 2.5 s after him)
drop_delay()
{
	return 2.75;
}

// ride_start, right after the game seated level.player (self: the Blackhawk): the other players' rides
ride_partners()
{
	if ( getdvar( "coop_qa_armada" ) == "probe" )
		self thread probe( self );
	if ( !coop_on() )
		return;
	level.player.coop_scene_hide = true;
	level.coop_doubles = [];
	self thread double_of( level.player, 0 );
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] thread partner_ride( self, i );
	self thread qa_unloaded();
	thread maps\_coop_heliseat::qa( self );
}

// (QA) at the level's start, whatever the start point (a text patch after "thread flag_on_flash();")
level_qa()
{
	if ( !coop_on() )
		return;
	// (created here: a dvar's first set is not in the console log, later ones are)
	setdvar( "coop_qa_armunload", "" );
	setdvar( "coop_qa_armunstack", "" );
	setdvar( "coop_qa_armrope", "" );
	setdvar( "coop_qa_armstance", "" );
	setdvar( "coop_qa_armland", "" );
	setdvar( "coop_qa_armsave", "" );
	setdvar( "coop_qa_armkey", "" );
	setdvar( "coop_qa_armtv", "" );
	level thread qa_look();
}

// (QA) coop_qa_armlook "<n>": player n looks at the other player's eye (to see his double on the rope); "kill": both go down
qa_look()
{
	setdvar( "coop_qa_armlook", "" );
	for ( ;; )
	{
		wait 0.05;
		v = getdvar( "coop_qa_armlook" );
		if ( v == "" )
			continue;
		setdvar( "coop_qa_armlook", "" );
		n = int( v );
		if ( n >= level.players.size )
			continue;
		if ( v == "kill" )
		{
			// (QA: both players go down, the mission fails and both PCs load the last checkpoint)
			for ( i = 0; i < level.players.size; i++ )
			{
				level.players[ i ] disableinvulnerability();
				level.players[ i ] dodamage( level.players[ i ].health + 1000, level.players[ i ].origin );
			}
			continue;
		}
		if ( v == "tptv" && level.players.size > 1 )
		{
			// (QA: player 2 on the floor of the first near_tv trigger, facing its centre)
			trigs = getentarray( "near_tv", "targetname" );
			ground = bullettrace( trigs[ 0 ].origin + ( 0, 0, 32 ), trigs[ 0 ].origin - ( 0, 0, 300 ), false, undefined );
			level.players[ 1 ] setorigin( ground[ "position" ] );
			setdvar( "coop_qa_armtv", trigs.size + " " + int( ground[ "position" ][ 0 ] ) + " " + int( ground[ "position" ][ 1 ] ) + " " + int( ground[ "position" ][ 2 ] ) + " p1 " + int( distance( level.player.origin, ground[ "position" ] ) ) );
			continue;
		}
		p = level.players[ n ];
		other = level.players[ 1 - n ];
		p setplayerangles( vectortoangles( other geteye() - p geteye() ) );
	}
}

// (QA) coop_qa_armtrack 1: where the sniper, the players and their doubles are during the drop (the rope's timing)
qa_track()
{
	if ( getdvar( "coop_qa_armtrack" ) == "" )
		return;
	guy = undefined;
	for ( i = 0; i < self.riders.size; i++ )
	{
		if ( self.riders[ i ].pos == 2 )
			guy = self.riders[ i ];
	}
	start = gettime();
	while ( gettime() - start < 14000 )
	{
		t = "drop " + ( gettime() - start );
		if ( isdefined( guy ) )
			t = t + " sniper " + maps\_coop_heliseat::local( self, guy gettagorigin( "j_mainroot" ) );
		for ( i = 0; i < level.players.size; i++ )
		{
			t = t + " p" + i + " " + maps\_coop_heliseat::local( self, level.players[ i ].origin );
			if ( isdefined( level.coop_doubles[ i ] ) )
				t = t + " d " + maps\_coop_heliseat::local( self, level.coop_doubles[ i ] gettagorigin( "j_mainroot" ) );
		}
		setdvar( "coop_qa_log", t );
		wait 0.25;
	}
}

qa_unloaded()
{
	self waittill( "unload" );
	start = gettime();
	thread qa_track();
	self waittill( "unloaded" );
	setdvar( "coop_qa_armunload", gettime() - start ); // (QA: ms from the unload until the Blackhawk let its last rider go)
}

partner_ride( heli, index )
{
	self endon( "death" );
	heli endon( "death" );
	self.coop_scene_hide = true; // (also keeps _coop's unstack_spawn off him)
	animpos = maps\_vehicle_aianim::anim_pos( heli, 3 );

	// his seat: an anchor on tag_detach at the offset, the hidden player rig on it
	anchor = spawn( "script_model", heli gettagorigin( "tag_detach" ) );
	anchor setmodel( "tag_origin" );
	anchor.angles = heli gettagangles( "tag_detach" );
	anchor linkto( heli, "tag_detach", seat_offset(), ( 0, 0, 0 ) );
	rig = spawn( "script_model", anchor.origin );
	rig setmodel( "fastrope_arms" );
	rig useanimtree( animpos.player_animtree );
	rig linkto( anchor, "tag_origin", ( 0, 0, 0 ), ( 0, 0, 0 ) );
	rig hide();
	rig thread loop_on( anchor, animpos.player_idle );
	self unlink();
	self playerlinktodelta( rig, "tag_player", 1.0, 60, 28, 30, 30, true );
	rope_state( index, "seat" );
	heli thread double_of( self, index );
	self thread intro_unarmed();

	// as player_control_during_ride does for level.player
	self allowsprint( false );
	self allowprone( false );
	self allowstand( false );
	self enableinvulnerability();
	self.ignoreme = true;
	wait 0.05;
	self setplayerangles( ( 0, 35, 0 ) );
	self thread qa_seat( anchor, heli );

	heli waittill( "unload" );
	self notify( "coop_armada_unload" );
	heli thread maps\_vehicle_aianim::guy_unload_que( rig ); // the Blackhawk resumes its path once he has jumped out too
	wait drop_delay();
	self disableweapons();
	rig notify( "coop_armada_drop" );
	rig thread drop_on( anchor, animpos.player_getout );
	rope_state( index, "drop" );
	anchor thread move_seat( heli, seat_offset(), 2.25, 2.25 );
	self thread rope_sounds();
	self thread stance_bounce();
	self thread landing_clear( anchor, heli );
	wait getanimlength( animpos.getout ); // (loadplayer waits the length of the seat's AI drop too)
	self unlink();
	self enableweapons();
	rig notify( "jumpedout" );
	rope_state( index, "ground" );
	wait 0.05;
	rig delete();
	anchor thread delete_later( 1 ); // (after his double, which plays on it)

	// (the bounce out of the ride's crouch ran on the rope, stance_bounce: run after landing it left him crouched in QA; setstance
	// only in case he is still not standing)
	before = self getstance();
	if ( before != "stand" )
		self setstance( "stand" );
	wait 0.5;
	setdvar( "coop_qa_armstance", before + "_" + self getstance() );
	self disableinvulnerability();
	self.ignoreme = false;
	self allowsprint( true );
	// (the drop's last motion carries a player on a little after he is let go: beside the other one if it ended in him; landing_clear
	// already steered him off a player standing at the rope's foot)
	wait 2.5;
	self unstack_landing();
}

// the rope's foot is where player 1 landed: if a player still stands there when this one is about 200 units up, his anchor
// carries him onto a free spot beside that player over the last part of the slide (QA: he landed on player 1's head, the host's
// view inside his body)
landing_clear( anchor, heli )
{
	self endon( "death" );
	anchor endon( "death" );
	wait 7.5; // (the player drop is about 200 units above the ground 7.5 s in: QA probe)
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p == self || !isalive( p ) || distance2d( p.origin, self.origin ) > 48 )
			continue;
		spot = coopspotnear( p.origin, p getplayerangles()[ 1 ] );
		if ( !isdefined( spot ) )
			return;
		move = spot - self.origin;
		ang = heli gettagangles( "tag_detach" );
		off = ( vectordot( move, anglestoforward( ang ) ), 0 - vectordot( move, anglestoright( ang ) ), 0 ); // (linkto's second is left)
		setdvar( "coop_qa_armland", "aside " + int( length( off ) ) );
		steps = 15;
		for ( k = 1; k <= steps; k++ )
		{
			anchor unlink();
			anchor linkto( heli, "tag_detach", maps\_utility::vector_multiply( off, k / steps ), ( 0, 0, 0 ) );
			wait 0.05;
		}
		return;
	}
}

// player_control_during_ride's bounce out of the ride's crouch, 6 s into the drop (on the rope), as it does for player 1
stance_bounce()
{
	self endon( "death" );
	wait 6;
	self allowprone( false );
	self allowstand( true );
	self allowcrouch( false );
	wait 0.05;
	self allowprone( true );
	self allowcrouch( true );
}

delete_later( time )
{
	wait time;
	self delete();
}

// player_control_during_ride saves "on_the_ground" 6 s after the unload, while the other player is still in the helicopter: a
// death in the first fight would load him back onto the rope (and the DLL's show-only-to list is not in the save). A text patch
// threads this in its place: the same checkpoint once nobody is on the rope any more (at most 20 s later).
autosave_on_ground()
{
	for ( t = 0; t < 200 && coop_on() && partner_on_rope(); t++ )
		wait 0.1;
	setdvar( "coop_qa_armsave", gettime() ); // (QA)
	maps\_utility::autosave_by_name( "on_the_ground" );
}

// player_heli_ropeanimoverride lets the rope go when the rope's drop animation ends, as player 1 lands (it is timed for him as
// the last man on that rope; a text patch threads this in place of its "rope unlink();"): while another player is still on it,
// the rope stays on the Blackhawk, hanging in its idle loop, and goes when he has landed (self: the Blackhawk)
rope_release( rope, tag, idleanim )
{
	rope endon( "death" );
	if ( coop_on() && partner_on_rope() )
	{
		self thread rope_idle( rope, tag, idleanim );
		setdvar( "coop_qa_armrope", "held" );
		for ( t = 0; t < 200 && partner_on_rope(); t++ )
			wait 0.1;
		rope notify( "coop_rope_go" );
		setdvar( "coop_qa_armrope", "released" );
	}
	rope unlink();
}

// a player's place on the way down in the level (a checkpoint holds it; a dvar did not), and in a dvar for QA
rope_state( index, state )
{
	if ( !isdefined( level.coop_armada_state ) )
		level.coop_armada_state = [];
	level.coop_armada_state[ index ] = state;
	setdvar( "coop_armada" + index, state ); // (QA)
}

partner_on_rope()
{
	for ( i = 1; i < level.players.size; i++ )
	{
		if ( !isalive( level.players[ i ] ) || !isdefined( level.coop_armada_state ) || !isdefined( level.coop_armada_state[ i ] ) )
			continue;
		state = level.coop_armada_state[ i ];
		if ( state == "seat" || state == "drop" )
			return true;
	}
	return false;
}

rope_idle( rope, tag, idleanim )
{
	rope endon( "death" );
	rope endon( "coop_rope_go" );
	for ( ;; )
		maps\_vehicle_aianim::animontag( rope, tag, idleanim );
}

// (QA) a new coop_qa_armseat during the ride moves his seat
qa_seat( anchor, heli )
{
	self endon( "coop_armada_unload" );
	anchor endon( "death" );
	last = getdvar( "coop_qa_armseat" );
	for ( ;; )
	{
		wait 0.05;
		v = getdvar( "coop_qa_armseat" );
		if ( v == last )
			continue;
		last = v;
		anchor unlink();
		anchor linkto( heli, "tag_detach", seat_offset(), ( 0, 0, 0 ) );
	}
}

// the anchor from its offset onto player 1's seat (offset 0) over <time> seconds after <delay> (the player drop leaves the seat
// for the rope 4.75 s in; player 1 has left it by then)
move_seat( heli, off, delay, time )
{
	self endon( "death" );
	wait delay;
	steps = int( time * 20 );
	for ( k = 1; k <= steps; k++ )
	{
		f = 1 - k / steps;
		self unlink();
		self linkto( heli, "tag_detach", maps\_utility::vector_multiply( off, f ), ( 0, 0, 0 ) );
		wait 0.05;
	}
}

loop_on( anchor, animation )
{
	self endon( "death" );
	self endon( "coop_armada_drop" );
	for ( ;; )
		anchor maps\_vehicle_aianim::animontag( self, "tag_origin", animation );
}

drop_on( anchor, animation )
{
	self endon( "death" );
	anchor maps\_vehicle_aianim::animontag( self, "tag_origin", animation );
}

// the slide's sounds on him (player_heli_ropeanimoverride plays them on level.player)
rope_sounds()
{
	self endon( "death" );
	wait 5.25; // (the player drop takes the rope 5.25 s in and lands 3.5 s later: QA probe)
	self thread maps\_utility::play_loop_sound_on_entity( "fastrope_loop_plr" );
	wait 3.5;
	self maps\_utility::stop_loop_sound_on_entity( "fastrope_loop_plr" );
	self thread maps\_utility::play_sound_on_entity( "fastrope_end_plr" );
}

// landed where player 1 may still stand (the same rope): beside him
unstack_landing()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p == self || distance2d( p.origin, self.origin ) > 30 )
			continue;
		spot = coopspotnear( p.origin, self getplayerangles()[ 1 ] );
		if ( isdefined( spot ) )
			self setorigin( spot );
		setdvar( "coop_qa_armunstack", "moved" );
		return;
	}
}

// player <index>'s body for the other player while he rides and ropes down (self: the Blackhawk)
double_of( p, index )
{
	p endon( "death" );
	// the seat: the floor by the door in the pose of the sniper beside them (seat 2), his head where the player's eye is (seat
	// 3's own pose is on the bench, its head 19 units above the player's eye: each one had the other's chest in his face)
	seat = maps\_vehicle_aianim::anim_pos( self, 2 );
	off = ( -24, 4, 0 );
	if ( index > 0 )
		off = off + seat_offset();
	double = maps\_coop_heliseat::seat( p, index, self, seat.idle, off, 0 );
	place = double.coop_place;
	level.coop_doubles[ index ] = double;
	if ( getdvar( "coop_qa_armada" ) == "probe" )
		double thread qa_double( p, index, self );
	self waittill( "unload" );
	if ( index > 0 )
		wait drop_delay();
	// the sniper's drop takes the rope 2.75 s in, the player drop 4.75 s in, and both slide about as fast (QA track: 2 s apart all
	// the way down); his place moves to the rope with him (the other player's anchor already moves in move_seat)
	wait double_shift();
	double notify( "coop_seat_end" );
	if ( index > 0 )
		place thread move_seat( self, off, 0.25, 3 );
	else
		place thread move_seat( self, off, 2.25, 1 );
	double thread drop_on( place, seat.getout );
	wait 8.5 - double_shift(); // (the player drop is on the ground 8.5 s in: the _coop body, which walks with his moves, takes over)
	maps\_coop_heliseat::unseat( double );
	p.coop_scene_hide = undefined;
}

double_shift()
{
	return 2.0;
}

// ---- the rest of the level ----

// near_tv keeps Al-Asad's broadcast on the TV while level.player touches the trigger: while any player does (the one who walked
// up to it may be player 2)
any_touching( volume )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( volume ) )
			return true;
	}
	return false;
}

// flag_on_flash registers a key on level.player and waits for it there: the key of any player (his PC's key notify on him) is
// passed on to level.player, so a flashbang thrown by player 2 counts too
players_notifyoncommand( name, command )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		p notifyoncommand( name, command );
		if ( p != level.player )
			p thread pass_key( name );
	}
}

pass_key( name )
{
	self endon( "death" );
	level.player endon( name );
	self waittill( name );
	setdvar( "coop_qa_armkey", name + " " + self getentitynumber() ); // (QA)
	level.player notify( name );
}

// armada_code slam_zoom_intro puts player 1's weapon away while the picture is black: the partner's comes up with it (at the
// latest when he stands on the street)
intro_unarmed()
{
	self endon( "death" );
	self endon( "coop_armada_unload" );
	self disableweapons();
	setdvar( "coop_qa_armgun", "away" );
	level waittill( "introscreen_complete" );
	self enableweapons();
	setdvar( "coop_qa_armgun", "out " + gettime() );
}

// flashbang_hint: to each player who has not thrown one yet, until his own key (the game: none at all once player 1 had)
flash_watch()
{
	level.players[ 0 ] notifyoncommand( "coop_flashed", "-smoke" );
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread flashed();
}

flashed()
{
	self endon( "death" );
	self waittill( "coop_flashed" );
	self.coop_flashed = true;
}

flash_hints()
{
	if ( !coop_on() )
		return false;
	level.players[ 0 ] notifyoncommand( "did_action_flash", "+smoke" );
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !isdefined( level.players[ i ].coop_flashed ) )
			level.players[ i ] thread maps\_coop_hints::key_hint_for( "flash", &"ARMADA_HINT_FLASH", 10, undefined, "armada" );
	}
	return true;
}

// ---- QA ----

// (probe) where player <index>'s double is, from his eye and in the heli's frame, every half second
qa_double( p, index, heli )
{
	self endon( "death" );
	qa_log( "armada double " + index + " model " + self.model + " ent " + self getentitynumber() );
	for ( ;; )
	{
		qa_log( "armada double " + index + " at " + local( heli, self.origin ) + " player " + local( heli, p.origin ) + " dist " + int( distance( self.origin, p.origin ) ) );
		wait 0.5;
	}
}

// in the heli's frame from tag_detach: forward, right, up
local( heli, pos )
{
	org = heli gettagorigin( "tag_detach" );
	ang = heli gettagangles( "tag_detach" );
	d = pos - org;
	return ( int( vectordot( d, anglestoforward( ang ) ) ), int( vectordot( d, anglestoright( ang ) ) ), int( vectordot( d, anglestoup( ang ) ) ) );
}

// a line in the console log: every set of a dvar is logged there ("dvar set coop_qa_log ..."; println needs developer_script,
// which also turns asserts on)
qa_log( text )
{
	setdvar( "coop_qa_log", text );
}

// coop_qa_armada "probe": the riders' seats, the rope tags and the drop paths in the heli's frame, to the console
probe( heli )
{
	setdvar( "coop_qa_log", "-" ); // (the first set of a new dvar is not logged)
	wait 0.5;
	list = heli.riders; // (a copy: riders leave heli.riders as they unload)
	qa_log( "armada probe: tag_detach " + local( heli, heli gettagorigin( "tag_detach" ) ) + " heli origin " + local( heli, heli.origin ) );
	tags = [];
	tags[ 0 ] = "TAG_FastRope_RI";
	tags[ 1 ] = "TAG_FastRope_LE";
	tags[ 2 ] = "tag_playerride";
	for ( i = 0; i < tags.size; i++ )
		qa_log( "armada probe: tag " + tags[ i ] + " " + local( heli, heli gettagorigin( tags[ i ] ) ) );
	for ( i = 0; i < list.size; i++ )
	{
		r = list[ i ];
		t = "armada probe: rider pos " + r.pos + " ai " + isai( r ) + " model " + r.model;
		if ( isdefined( r.targetname ) )
			t = t + " tn " + r.targetname;
		if ( isdefined( r.script_noteworthy ) )
			t = t + " sn " + r.script_noteworthy;
		if ( isdefined( level.price ) && r == level.price )
			t = t + " PRICE";
		if ( isdefined( level.breacher ) && r == level.breacher )
			t = t + " BREACHER";
		qa_log( t + " at " + local( heli, r.origin ) );
	}
	qa_log( "armada probe: player eye " + local( heli, level.player geteye() ) + " angles " + level.player getplayerangles() );
	heli waittill( "unload" );
	start = gettime();
	qa_log( "armada probe: unload at " + start );
	for ( k = 0; k < 60; k++ )
	{
		t = "armada probe: t " + ( gettime() - start ) + " p1 " + local( heli, level.player.origin );
		if ( level.players.size > 1 )
			t = t + " p2 " + local( heli, level.players[ 1 ].origin );
		for ( i = 0; i < list.size; i++ )
		{
			if ( isdefined( list[ i ] ) )
				t = t + " r" + list[ i ].pos + " " + local( heli, list[ i ].origin );
		}
		qa_log( t );
		wait 0.25;
	}
}

// The TVs (near_tv zones, the game's near_tv): the film runs while a player is near one. The game asked whether level.player
// stood in the zone: player 2 near a TV alone started the film and stopped it again every frame, and player 2 leaving a TV
// stopped it for player 1 at another. Now it stops once nobody is near any TV.
coop_near_tv()
{
	level endon( "tvstation_entered" );
	zones = getentarray( "near_tv", "targetname" );
	while ( 1 )
	{
		self waittill( "trigger" );
		common_scripts\utility::flag_set( "near_tv" );
		while ( maps\_coop_common::any_touching_any( zones ) )
			wait 1;
		if ( !common_scripts\utility::flag( "near_tv" ) || maps\_coop_common::any_touching_any( zones ) )
			continue;	// another TV's zone stopped it, or someone came back
		StopCinematicInGame();
		level notify( "away_from_tv" );
		common_scripts\utility::flag_clear( "near_tv" );
	}
}
