// Blackout for two players: the rope down the cliff below the power station (plan: stage 1 row 8 "rope: together", stage 2
// "player 2 stranded on top of the cliff").
//
// The game had one rope: whoever pressed Use, level.player went down, and the cliff has no way back up, so a player 2 left on
// top was stranded once the squad moved on. A text patch in player_rappel_think runs rappel_all instead: every player hooks
// up himself with Use at the same trigger; the first takes the level's rope at player_rappel_node, the second a second rope of
// the same kind 56 units along the cliff (a side with a clear line from the node), each on his own player_rig with the level's
// view lerp and animation. The level's steps run at the first use (the damage trigger at the bottom goes, the glowing rope
// goes, player_rappels) and at the first landing (player_finishes_rappel: the squad moves on); a player who has not hooked up
// 30 s after the first landed is hooked up (he would be stranded).
//
// The evac Blackhawk (plan: blackout 7, "vehicle ride: second seat"): the game boarded level.player when he jumped by the door
// (vertical speed over 8 inside the player_near_heli trigger) and took off 10.5 s later, leaving player 2 at the LZ. A text
// patch where the level starts its jump check runs evac instead: each player near the door who presses jump (the key, routed
// per player; player 2's vertical speed was not seen) boards on his own: the first on the level's rig, the second on a rig of his own 36 units to the left of the first (the best
// of four seats in QA frames). The level's steps (player_gets_on_heli, Gaz and the informant 2.5 s later, the take-off after
// 10.5 s) wait until every living player is aboard, at most 30 s after the first (the late one is then seated).
//
// The power station above the rope: Price and Gaz come to Kamarov by color orders, the last of which (p10) sends them through
// the trigger that starts their scene. Each way in has a trigger with the order before it (p7) and one with p10; each p10 takes
// away only its own way's p7, so a second player on the other way sent them back, and a player who was inside before the cliff
// fight was over gave no order at all: Price never came (0.1.0-beta, Blaze's report). Here the first p10 takes both p7 away,
// and whoever has not come 15 s after a player and Kamarov's lines are there is sent to the scene.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

// self = level; the level's trigger, node, rope, glowing rope and rig (player_rappel_think's, in their first frames)
rappel_all( trigger, node, rope, glow, rig )
{
	second = second_anchor( node );
	rope2 = maps\_utility::spawn_anim_model( "player_rope" );
	second thread maps\_anim::anim_first_frame_solo( rope2, "rappel_for_player" );
	rig2 = maps\_utility::spawn_anim_model( "player_rig" );
	rig2 hide();
	second maps\_anim::anim_first_frame_solo( rig2, "rappel" );
	anchors = [];
	anchors[ 0 ] = node;
	anchors[ 1 ] = second;
	ropes = [];
	ropes[ 0 ] = rope;
	ropes[ 1 ] = rope2;
	rigs = [];
	rigs[ 0 ] = rig;
	rigs[ 1 ] = rig2;

	level.coop_rappel_used = 0;
	thread rappel_timeout( anchors, ropes, rigs );
	thread delete_mg_spawners();
	while ( level.coop_rappel_used < level.players.size )
	{
		trigger waittill( "trigger", who );
		if ( !isplayer( who ) || isdefined( who.coop_rappel ) )
			continue;
		first_use( glow );
		k = level.coop_rappel_used;
		who.coop_rappel = true;
		level.coop_rappel_used++;
		who thread rappel_one( anchors[ k ], ropes[ k ], rigs[ k ], k );
	}
	trigger delete();
}

// the level's steps at the first rope use
first_use( glow )
{
	if ( common_scripts\utility::flag( "player_rappels" ) )
		return;
	cliffhanger = getent( "cliffhanger", "targetname" );
	if ( isdefined( cliffhanger ) )
		cliffhanger delete();
	glow hide();
	common_scripts\utility::flag_set( "player_rappels" );
}

second_anchor( node )
{
	right = anglestoright( node.angles );
	sides = [];
	sides[ 0 ] = right * 56;
	sides[ 1 ] = right * -56;
	spot = node.origin;
	for ( i = 0; i < sides.size; i++ )
	{
		from = node.origin + ( 0, 0, 32 );
		if ( bullettracepassed( from, from + sides[ i ], false, undefined ) )
		{
			spot = node.origin + sides[ i ];
			break;
		}
	}
	anchor = spawn( "script_origin", spot );
	anchor.angles = node.angles;
	setdvar( "coop_qa_rope2", int( spot[ 0 ] - node.origin[ 0 ] ) + " " + int( spot[ 1 ] - node.origin[ 1 ] ) + " " + int( spot[ 2 ] - node.origin[ 2 ] ) );
	return anchor;
}

// a player's rope (the level's player_rappel_think steps with this player; the caller counted him)
rappel_one( anchor, rope, rig, index )
{
	setdvar( "coop_rappel" + self getentitynumber(), "rope" + index );
	self allowprone( false );
	self allowcrouch( false );
	self disableweapons();
	rig maps\_coop_common::lerp_view_to_tag( self, "tag_player", 0.5, 0.9, 35, 35, 45, 0 );
	anchor thread maps\_anim::anim_single_solo( rig, "rappel" );
	anchor thread maps\_anim::anim_single_solo( rope, "rappel_for_player" );
	anchor waittill( "rappel" );
	self unlink();
	rig delete();
	self enableweapons();
	self allowprone( true );
	self allowcrouch( true );
	self.ignoreme = false;
	setdvar( "coop_rappel" + self getentitynumber(), "down" );
	if ( !common_scripts\utility::flag( "player_finishes_rappel" ) )
		common_scripts\utility::flag_set( "player_finishes_rappel" );
}

// a living player who has not hooked up 30 s after the first landed is hooked up on the free rope
rappel_timeout( anchors, ropes, rigs )
{
	common_scripts\utility::flag_wait( "player_finishes_rappel" );
	for ( t = 0; t < 30; t += 0.25 )
	{
		if ( level.coop_rappel_used >= living_players() )
			return;
		wait 0.25;
	}
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !isdefined( p.coop_rappel ) && level.coop_rappel_used < anchors.size )
		{
			k = level.coop_rappel_used;
			p.coop_rappel = true;
			level.coop_rappel_used++;
			setdvar( "coop_rappel_timeout", p getentitynumber() );
			p thread rappel_one( anchors[ k ], ropes[ k ], rigs[ k ], k );
		}
	}
}

living_players()
{
	n = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) )
			n++;
	}
	return n;
}

// the end of player_rappel_think: 15 s after the landing the unused machine gunner spawners go
delete_mg_spawners()
{
	common_scripts\utility::flag_wait( "player_finishes_rappel" );
	wait 15;
	spawners = getentarray( "mg_gunner", "script_noteworthy" );
	for ( i = 0; i < spawners.size; i++ )
	{
		if ( isalive( spawners[ i ] ) )
			continue;
		spawners[ i ] delete();
	}
}

// ---- the power station ----

// self = the trigger of the scene (prep_for_rappel), fight = the game's gaz_and_kamarov_fight (what that trigger starts for
// the soldier who touches it)
power_station( fight )
{
	common_scripts\utility::flag_wait( "cliff_complete" );
	if ( !coop_on() )
		return;
	thread one_way_in();
	common_scripts\utility::flag_wait( "kam_starts_talking" );
	wait 15;
	guys = [];
	guys[ guys.size ] = level.kamarov;
	guys[ guys.size ] = level.gaz;
	guys[ guys.size ] = level.price;
	for ( i = 0; i < guys.size; i++ )
	{
		if ( !isalive( guys[ i ] ) || isdefined( guys[ i ].kam_gaz_fight ) )
			continue;
		setdvar( "coop_bko_fetched", guys[ i ].animname ); // (QA)
		guys[ i ] thread [[ fight ]]();
	}
}

one_way_in()
{
	before = [];
	triggers = getentarray( "trigger_multiple", "classname" );
	for ( i = 0; i < triggers.size; i++ )
	{
		if ( !isdefined( triggers[ i ].script_color_allies ) )
			continue;
		if ( triggers[ i ].script_color_allies == "p7" )
			before[ before.size ] = triggers[ i ];
		else if ( triggers[ i ].script_color_allies == "p10" )
			triggers[ i ] thread last_order();
	}
	level waittill( "coop_bko_in" );
	setdvar( "coop_bko_in", before.size ); // (QA)
	for ( i = 0; i < before.size; i++ )
	{
		if ( isdefined( before[ i ] ) )
			before[ i ] delete();
	}
}

last_order()
{
	self endon( "death" );
	self waittill( "trigger" );
	level notify( "coop_bko_in" );
}

// ---- the evac Blackhawk ----

flag_trigger( name )
{
	triggers = getentarray( "trigger_multiple", "classname" );
	for ( i = 0; i < triggers.size; i++ )
	{
		if ( isdefined( triggers[ i ].script_flag ) && triggers[ i ].script_flag == name )
			return triggers[ i ];
	}
	return undefined;
}

// blackout.gsc's evac after the landing, from its jump check on (self = level)
evac( blackhawk, model, trigger, node )
{
	level.coop_evac = 0;
	setdvar( "coop_qa_evacready", 1 ); // (QA)
	thread qa_evac( model, blackhawk );
	thread maps\_coop_heliseat::qa( blackhawk );
	near = flag_trigger( "player_near_heli" );
	// the jump key notifies the player who pressed it (one entry in the command table; CoopNet routes it per player):
	// player 2's vertical speed was not seen by the game's check (QA n4)
	level.players[ 0 ] notifyoncommand( "coop_evac_jump", "+gostand" );
	level.players[ 0 ] notifyoncommand( "coop_evac_jump", "+moveup" );
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread evac_watch( blackhawk, model, near );
	thread evac_hint( near );

	while ( !level.coop_evac )
		wait 0.05;
	trigger delete();
	first = gettime();

	// The take-off waits for every living player aboard, at most 30 s after the first boarding; then the late one is seated.
	// Gaz and Nikolai climb in only then (and the outro's music, player_gets_on_heli): Nikolai's lines are in their boarding
	// animation and Price's answer is in his take-off animation, 8 s later. (0.1.0-beta: Nikolai said it all after the first
	// player's boarding, and Price answered nobody when the second one was in: Blaze's report.)
	while ( level.coop_evac < living_players() && gettime() - first < 30000 )
		wait 0.25;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !isdefined( p.coop_evac ) )
		{
			setdvar( "coop_evac_timeout", p getentitynumber() );
			p evac_board( blackhawk, model );
		}
	}
	common_scripts\utility::flag_set( "player_gets_on_heli" );
	guys = [];
	guys[ guys.size ] = level.gaz;
	guys[ guys.size ] = level.vip;
	wait 2.5;
	common_scripts\utility::array_thread( guys, maps\_utility::_linkto, blackhawk, "tag_detach" );
	blackhawk thread maps\_anim::anim_single( guys, "evac", "tag_detach" );
	wait 8;
	common_scripts\utility::flag_clear( "blackhawk_lands" );
	blackhawk notify( "stop_loop" ); // stop Price's loop
	blackhawk thread maps\_anim::anim_single_solo( level.price, "evac_flyaway", "tag_detach" );
	node notify( "stop_loop" ); // stop the Blackhawk's idle
	node thread maps\_anim::anim_single_solo( blackhawk, "take_off" );
	maps\_utility::Objective_Complete( 8 );
}

// the game's detect_player_mantle for this player: the jump key inside the trigger by the door
evac_watch( heli, rig1, near )
{
	self endon( "death" );
	while ( !isdefined( self.coop_evac ) )
	{
		self waittill( "coop_evac_jump" );
		if ( isdefined( self.coop_evac ) )
			return;
		if ( isdefined( near ) && self istouching( near ) )
		{
			self evac_board( heli, rig1 );
			return;
		}
	}
}

// the jump hint while a player who is not aboard stands by the door (the game's mantle hint; the HUD is shared)
evac_hint( near )
{
	for ( ;; )
	{
		show = 0;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isdefined( p.coop_evac ) && isdefined( near ) && p istouching( near ) )
				show = 1;
		}
		level.hud_mantle[ "text" ].alpha = show;
		level.hud_mantle[ "icon" ].alpha = show;
		if ( level.coop_evac >= living_players() )
			break;
		wait 0.05;
	}
	level.hud_mantle[ "text" ].alpha = 0;
	level.hud_mantle[ "icon" ].alpha = 0;
}

// a player boards: the first on the level's rig (linked to tag_detach), the next on his own rig beside it
evac_board( heli, rig1 )
{
	if ( isdefined( self.coop_evac ) )
		return;
	self.coop_evac = true;
	index = level.coop_evac;
	level.coop_evac++;
	self allowcrouch( false );
	self disableweapons();
	rig = rig1;
	if ( !index )
	{
		rig1 maps\_coop_common::lerp_view_to_tag_oldstyle( self, "tag_player", 0.5, 0.9, 90, 90, 90, 90 );
		heli thread maps\_anim::anim_single_solo( rig1, "player_evac", "tag_detach" );
	}
	else
	{
		angles = heli gettagangles( "tag_detach" );
		// on the bench between the first player and Gaz (right 36 is Gaz, left 22 is the edge of the left door)
		offset = anglestoright( angles ) * evac_seat();
		if ( getdvar( "coop_qa_evacoff" ) != "" )
		{
			// QA: "<forward> <right>" units from tag_detach, to try seats
			w = strtok( getdvar( "coop_qa_evacoff" ), " " );
			offset = anglestoforward( angles ) * int( w[ 0 ] ) + anglestoright( angles ) * int( w[ 1 ] );
		}
		anchor = spawn( "script_model", heli gettagorigin( "tag_detach" ) + offset );
		anchor setmodel( "tag_origin" );
		anchor.angles = angles;
		anchor linkto( heli, "tag_detach" );
		rig = maps\_utility::spawn_anim_model( "player_rig" );
		rig hide();
		anchor maps\_anim::anim_first_frame_solo( rig, "player_evac", "tag_origin" );
		rig linkto( anchor, "tag_origin" );
		rig maps\_coop_common::lerp_view_to_tag_oldstyle( self, "tag_player", 0.5, 0.9, 90, 90, 90, 90 );
		anchor thread maps\_anim::anim_single_solo( rig, "player_evac", "tag_origin" );
	}
	self thread evac_double( heli, rig, index );
	setdvar( "coop_evac" + self getentitynumber(), "aboard" + index );
}

// QA (coop_qa_bko, set on both PCs with coopqaset): "tpdoor <n>" puts player n where the level's boarding animation starts (its
// rig's tag_player in the first frame: outside the door), player 2 a little to the side, facing the cabin
qa_evac( rig, heli )
{
	setdvar( "coop_qa_bko", "" );
	while ( level.coop_evac < level.players.size )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_bko" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_bko", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || w[ 0 ] != "tpdoor" || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		spot = rig gettagorigin( "tag_player" ) + anglestoright( heli gettagangles( "tag_detach" ) ) * ( 40 * int( w[ 1 ] ) );
		ground = bullettrace( spot + ( 0, 0, 16 ), spot + ( 0, 0, -120 ), false, undefined );
		p setorigin( ground[ "position" ] );
		p setplayerangles( ( 0, vectortoangles( heli gettagorigin( "tag_detach" ) - spot )[ 1 ], 0 ) );
		setdvar( "coop_qa_bkostep", "door" + w[ 1 ] );
	}
}

// ---- the farmhouse and the overlook (plan stage 3 row 4) ----

// the lights go out when a player reaches the house's door (the trigger flag player_at_blackout_door, which either player sets):
// a text patch after that flag_wait waits until every living player is at the door (within 300 units of Price's door spot) so
// both see the house go dark and go in together, at most 60 s (the late one then finds the house dark)
door_wait()
{
	if ( !coop_on() )
		return;
	door = getent( "blackout_door", "targetname" );
	start = gettime();
	for ( t = 0; t < 600; t++ )
	{
		all = true;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && distance( p.origin, door.origin ) > 300 )
				all = false;
		}
		if ( all )
		{
			setdvar( "coop_qa_bkodoor", "both " + ( gettime() - start ) + door_dists( door ) );
			return;
		}
		wait 0.1;
	}
	setdvar( "coop_qa_bkodoor", "timeout" + door_dists( door ) );
}

door_dists( door )
{
	t = " door " + int( door.origin[ 0 ] ) + " " + int( door.origin[ 1 ] ) + " " + int( door.origin[ 2 ] );
	for ( i = 0; i < level.players.size; i++ )
		t = t + " p" + i + " " + int( distance( level.players[ i ].origin, door.origin ) );
	return t;
}

// the flashlight guy in the dark house fires at level.player's eye whenever a trace from his gun reaches it: at the nearest
// player whose eye it reaches (undefined: nobody in his line of fire)
flashlight_target( guy )
{
	from = guy gettagorigin( "tag_flash" );
	best = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || !bullettracepassed( from, p geteye(), false, undefined ) )
			continue;
		if ( !isdefined( best ) || distance( from, p geteye() ) < distance( from, best geteye() ) )
			best = p;
	}
	if ( isdefined( best ) && ( !isdefined( level.coop_qa_flashtarget ) || level.coop_qa_flashtarget != best ) )
	{
		level.coop_qa_flashtarget = best;
		setdvar( "coop_qa_bkoflash", best getentitynumber() ); // (QA: who he fires at)
	}
	return best;
}

// the overlook's mortars (overlook_player_mortarvision) land near the enemies level.player looks at through his scope: any
// player's scope; the one aiming (ads_viewer) is the one whose view picks the spot
any_player_ads()
{
	if ( isdefined( level.coop_ads_viewer ) && isalive( level.coop_ads_viewer ) && level.coop_ads_viewer playerads() > 0.5 )
		return true;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && p playerads() > 0.5 )
		{
			level.coop_ads_viewer = p;
			setdvar( "coop_qa_bkoads", p getentitynumber() ); // (QA)
			return true;
		}
	}
	return false;
}

ads_viewer()
{
	if ( isdefined( level.coop_ads_viewer ) && isalive( level.coop_ads_viewer ) )
		return level.coop_ads_viewer;
	return level.player;
}

any_touching( volume )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( volume ) )
			return true;
	}
	return false;
}

nearest_player_dist( org )
{
	return distance( nearest_player_origin( org ), org );
}

// the origin of the living player nearest to org (the enemies sent at "the player" go for the nearer one)
nearest_player_origin( org )
{
	best = level.player;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && ( !isalive( best ) || distance( p.origin, org ) < distance( best.origin, org ) ) )
			best = p;
	}
	return best.origin;
}

// the overlook lowers level.player's threat bias (-350) while the squad attacks and resets it at the breach, then gives him the
// open-field visible distance: every player
players_threatbias( v )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ].threatbias = v;
}

players_maxvisibledist( v )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ].maxvisibledist = v;
}

// Aboard the evac Blackhawk each player is a first-person rig: his _coop body stood upright at his origin, through the cabin
// floor, and fell behind the helicopter as it flew. Once he has climbed in the other player sees a double instead that sits
// where he sits: on the front bench facing the tail, in the pose Price waits in on the other bench (turned round), his
// rifle on his knees. Player 2 sits between player 1 and Gaz (QA: 36 units to the left of player 1 was outside the left door).
evac_double( heli, rig, index )
{
	self endon( "death" );
	heli endon( "death" );
	who = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] == self )
			who = i;
	}
	if ( getdvar( "coop_qa_evactrack" ) != "" )
		self thread qa_evac_track( heli, rig, index );
	wait evac_climb(); // (the boarding animation itself goes on through the flight)
	self.coop_scene_hide = true;
	// (Price's hips in that pose are 40 behind and 86 left of tag_detach: turned round, put at the player's place)
	off = ( -31, 171, 0 );
	if ( index )
		off = off - ( 0, evac_seat(), 0 );
	self thread maps\_coop_heliseat::seat_while_hidden( who, heli, level.scr_anim[ "price" ][ "evac_idle" ][ 0 ], off, 180 );
}

// seconds from the boarding animation's start until the player sits
evac_climb()
{
	return 3;
}

// (QA) coop_qa_evactrack 1: where the player is as he climbs in
qa_evac_track( heli, rig, index )
{
	start = gettime();
	while ( gettime() - start < 8000 )
	{
		setdvar( "coop_qa_log", "climb " + index + " " + ( gettime() - start ) + " player " + maps\_coop_heliseat::local( heli, self.origin ) + " yaw " + maps\_coop_heliseat::yaw_in( heli, rig gettagangles( "tag_player" )[ 1 ] ) );
		wait 0.25;
	}
}

// the second player's place on the bench: this many units to the right of the first one's
evac_seat()
{
	return 19;
}
