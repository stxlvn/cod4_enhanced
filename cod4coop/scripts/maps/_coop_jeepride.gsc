// Game Over (jeepride) for two players: the ride (plan stage 3 "Game Over": the UAZ, a second place; found as a blocker by the
// mission survey: player 2 fell off at the start and stayed there while player 1 rode 15000 units away).
//
// The game links level.player to a hidden seat model of the ride (fake_position 999 sets level.playerlinkmodel; its tag
// polySurface1) and links him again whenever the ride changes (player_link_update / _delta, the swap to a dummy truck). Text
// patches of jeepride.gsc / jeepride_code.gsc call this module in a session: the other player gets a seat of his own beside
// player 1's (a tag_origin model linked to the same seat model, so it follows every swap) and is linked whenever player 1 is,
// with the same view influence; at the bridge (the black fade of bridge_transition) he is carried beside player 1's start spot
// on a mover, as the game carries player 1 (put there at once, he fell through the bridge in QA), with the same shell shock.
// Stage 3 (plan row 20): the slam zoom and the ride's stances for both; a second RPG for the Hind (either player's pickup and
// shot count); the crash's shock and the bridge's fresh kit for both; on the bridge the fall trigger, the layers of death and the
// falling pieces act on the player concerned; the Hind's bombing aims at each player in turn; the tanker's blast protects or
// kills each player by where he stands; the drag: both on player 1's rig (variant A, as MW2's Loose Ends: one camera, both
// bodies hidden, the killer shot kills both), a pistol for each; the rescue: both on the pickup rig.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

others()
{
	out = [];
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != level.player && isalive( level.players[ i ] ) )
			out[ out.size ] = level.players[ i ];
	}
	return out;
}

// the seat's offset from player 1's in his seat's frame (QA: coop_qa_jeepoff "<forward> <right> <up>")
seat_offset()
{
	// The free place of the truck, measured (24 December, "ride:" lines of qa_ride and frames from outside): the right half of the
	// rear bench, on its cushion, so that he looks and shoots over player 1's head, who stands behind that bench between the
	// crate and the right side. (36 to the right, the first choice, was outside the truck: the side is 15 from player 1.)
	off = ( 32, 4, 16 );
	if ( getdvar( "coop_qa_jeepoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_jeepoff" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
	}
	return off;
}

// fake_position 999: player 1's new seat model; the other player's seat beside it
partner_seat( model )
{
	if ( !coop_on() )
		return;
	org = model gettagorigin( "polySurface1" );
	angles = model gettagangles( "polySurface1" );
	off = seat_offset();
	seat = spawn( "script_model", org + anglestoforward( angles ) * off[ 0 ] + anglestoright( angles ) * off[ 1 ] + anglestoup( angles ) * off[ 2 ] );
	seat setmodel( "tag_origin" );
	seat.angles = angles;
	seat linkto( model );
	if ( isdefined( level.coop_jeep_seat ) )
		level.coop_jeep_seat delete();
	level.coop_jeep_seat = seat;
}

// player 1 was (re)linked to his seat: the others to theirs, the same way
partner_link( influence, delta )
{
	if ( !coop_on() || !isdefined( level.coop_jeep_seat ) || isdefined( level.coop_jeep_done ) )
		return;
	// (the bodies are linked to the truck too and stand still, _coop's body loop and body_velocity)
	level.player.coop_ride_seat = level.playerlinkmodel;
	level.player.coop_ride_tag = "polySurface1";
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p.coop_ride_seat = level.coop_jeep_seat;
		p.coop_ride_tag = "tag_origin";
		p unlink();
		if ( delta )
			p playerlinktodelta( level.coop_jeep_seat, "tag_origin", influence );
		else
			p playerlinkto( level.coop_jeep_seat, "tag_origin", influence );
		setdvar( "coop_jeep" + p getentitynumber(), "seat" );
	}
}

// bridge_transition, under the black fade: the others beside player 1's start spot on the bridge (on ground, bridge_spot)
partner_to_bridge( spot )
{
	if ( !coop_on() )
		return;
	level.coop_jeep_done = true;
	level.player.coop_ride_seat = undefined;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p.coop_ride_seat = undefined;
		p unlink();
		p thread fudge_move( bridge_spot( spot, i + 1, p ), 280 );
		p setplayerangles( spot.angles );
		p shellshock( "jeepride_bridgebang", 15 );
		p bridge_kit();
		setdvar( "coop_jeep" + p getentitynumber(), "bridge" );
	}
}

// the black on the bridge: player 1 got the level's fresh kit (give_loadout): the same for this player, with all stances
bridge_kit()
{
	self takeallweapons();
	list = level.player getweaponslist();
	for ( k = 0; k < list.size; k++ )
		self giveweapon( list[ k ] );
	for ( k = 0; k < list.size; k++ )
	{
		self setweaponammoclip( list[ k ], level.player getweaponammoclip( list[ k ] ) );
		self setweaponammostock( list[ k ], level.player getweaponammostock( list[ k ] ) );
	}
	if ( self hasweapon( "M4_grunt" ) )
		self switchtoweapon( "M4_grunt" );
	self setviewmodel( "viewhands_sas_woodland" );
	self allowstand( true );
	self allowprone( true );
	self allowsprint( true );
	self allowcrouch( true );
	setdvar( "coop_qa_jeepkit" + self getentitynumber(), list.size ); // (QA)
}

// a spot beside player 1's on the bridge with ground under it near his height (QA: 48 units to the right was over the void and
// player 2 fell under the bridge): right, left, behind, ahead at 48 * k units; else player 1's spot itself
bridge_spot( spot, k, p )
{
	right = anglestoright( spot.angles );
	forward = anglestoforward( spot.angles );
	dirs = [];
	dirs[ 0 ] = right;
	dirs[ 1 ] = right * -1;
	dirs[ 2 ] = forward * -1;
	dirs[ 3 ] = forward;
	for ( i = 0; i < dirs.size; i++ )
	{
		place = spot.origin + dirs[ i ] * ( 48 * k );
		trace = bullettrace( place + ( 0, 0, 48 ), place - ( 0, 0, 96 ), false, p );
		if ( trace[ "fraction" ] < 1 && abs( trace[ "position" ][ 2 ] - spot.origin[ 2 ] ) < 64 )
		{
			setdvar( "coop_qa_jeepbridge", "dir" + i ); // (QA)
			return trace[ "position" ];
		}
	}
	setdvar( "coop_qa_jeepbridge", "spot" ); // (QA)
	return spot.origin;
}

// _utility's player_fudge_moveto for this player (what bridge_transition does to player 1): carried to the spot on a mover and
// let go there (put there at once, player 2 fell through the bridge: QA n14 / n15)
fudge_move( dest, rate )
{
	org = spawn( "script_origin", self.origin );
	self linkto( org );
	movetime = distance( self.origin, dest ) / rate;
	if ( movetime < 0.1 )
		movetime = 0.1;
	org moveto( dest, movetime, 0.05, 0.05 );
	wait movetime;
	self unlink();
	org delete();
}

kill_player( p )
{
	p enableHealthShield( false );
	radiusDamage( p.origin, 8, p.health + 5, p.health + 5 );
	p enableHealthShield( true );
}

// ---- the ride ----

// the ride's stances (no prone, no sprint) for the others
partners_ride_stances()
{
	level thread ride_stances_later();
	level thread qa_jeep();
}

ride_stances_later()
{
	for ( t = 0; t < 100 && !coop_on(); t++ )
		wait 0.05;
	if ( !coop_on() || isdefined( level.coop_jeep_done ) )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		list[ i ] allowprone( false );
		list[ i ] allowsprint( false );
	}
	setdvar( "coop_qa_jeepstances", list.size ); // (QA)
}

// slam_zoom_intro: player 1 flies on a tag_origin model from slam_zoom_start; the others on their own beside it (40 units to
// the side), frozen, no weapons, hidden, until slam_zoom_done (partner_link puts them on their seats then)
partner_slam_zoom( ent )
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		rig = spawn( "script_model", ent.origin + anglestoright( ent.angles ) * ( 40 * ( i + 1 ) ) );
		rig setmodel( "tag_origin" );
		rig.angles = ent.angles;
		rig linkto( ent );
		p freezecontrols( true );
		p disableweapons();
		p allowcrouch( false );
		p.coop_scene_hide = true;
		p unlink();
		p setorigin( rig.origin );
		p setplayerangles( ent.angles );
		p playerlinktodelta( rig, "tag_origin", 1, 0, 0, 0, 0 );
		p thread slam_zoom_end( rig );
	}
}

slam_zoom_end( rig )
{
	common_scripts\utility::flag_wait( "slam_zoom_done" );
	wait 0.2;
	self freezecontrols( false );
	self enableweapons();
	self allowcrouch( true );
	self allowprone( false );
	self allowsprint( false );
	self.coop_scene_hide = undefined;
	rig delete();
	setdvar( "coop_qa_jeepslam" + self getentitynumber(), "1" ); // (QA)
}

// rpg_spot (@replace): the RPG for the Hind on the ride, a second one beside it for player 2; the first RPG pickup by any player
// (max ammo) sets rpg_taken, the first RPG shot by any player sets rpg_shot (the game: level.player's only: player 2's shot
// left the Hind locked on the truck)
rpg_spot( vehicle )
{
	self hide();
	level waittill( "newrpg" );
	weapon = spawn( "weapon_rpg", self.origin, 1 ); // 1 = suspended
	weapon.angles = self.angles;
	weapon linkto( self );
	self.jeepride_linked_weapon = self;
	setdvar( "coop_qa_jeeprpg_spawned", "1" ); // (QA)
	if ( coop_on() )
	{
		off = rpg2_offset();
		w2 = spawn( "weapon_rpg", self.origin + anglestoforward( self.angles ) * off[ 0 ] + anglestoright( self.angles ) * off[ 1 ] + ( 0, 0, off[ 2 ] ), 1 );
		w2.angles = self.angles;
		w2 linkto( self );
	}
	owner = undefined;
	while ( !isdefined( owner ) )
	{
		owner = rpg_holder();
		wait 0.05;
	}
	owner givemaxammo( "rpg" );
	common_scripts\utility::flag_set( "rpg_taken" );
	setdvar( "coop_qa_jeeprpg_taken", owner getentitynumber() ); // (QA)
	if ( getdvar( "player_sustainAmmo" ) == "0" )
		shooter = rpg_wait_any_shot();
	else
		shooter = owner;
	common_scripts\utility::flag_set( "rpg_shot" );
	setdvar( "coop_qa_jeeprpg_shot", shooter getentitynumber() ); // (QA)
}

// the second RPG's offset from the first in the RPG spot's frame (QA: coop_qa_jeeprpg "<forward> <right> <up>")
rpg2_offset()
{
	off = ( 0, 24, 0 );
	if ( getdvar( "coop_qa_jeeprpg" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_jeeprpg" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
	}
	return off;
}

rpg_holder()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && p hasweapon( "rpg" ) )
			return p;
	}
	return undefined;
}

// every holder's RPG stock each frame (a later pickup gets max ammo too); the player whose stock drops first
rpg_wait_any_shot()
{
	stock = [];
	for ( ;; )
	{
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isalive( p ) || !p hasweapon( "rpg" ) )
				continue;
			n = p getweaponammostock( "rpg" );
			if ( !isdefined( stock[ i ] ) )
			{
				p givemaxammo( "rpg" );
				stock[ i ] = p getweaponammostock( "rpg" );
				continue;
			}
			if ( n < stock[ i ] )
				return p;
		}
		wait 0.05;
	}
}

// ride_smoker: the crash's shell shock and rumble for the others
partners_crash_shock()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] shellshock( "jeepride_bridgebang", 15 );
	for ( k = 0; k < 5; k++ )
	{
		for ( i = 0; i < list.size; i++ )
		{
			if ( isalive( list[ i ] ) )
				list[ i ] playrumbleonentity( "tank_rumble" );
		}
		wait 0.45;
	}
}

partners_takeallweapons()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] takeallweapons();
}

// ---- the bridge fight ----

// bridge_fall (@replace): the player who fell through gets the pitch-down view and dies; the trigger stays armed for the other
bridge_fall()
{
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || isdefined( who.coop_falling ) )
			continue;
		who thread fall_kill();
		if ( !coop_on() )
			return;
	}
}

fall_kill()
{
	self endon( "death" );
	self.coop_falling = true;
	setdvar( "coop_qa_jeepfall" + self getentitynumber(), "1" ); // (QA)
	a = self getplayerangles();
	self thread fudge_rotate( ( 70, a[ 1 ], a[ 2 ] ), 0.6 );
	wait 1.5;
	if ( isalive( self ) )
		kill_player( self );
}

// jeepride_code player_fudge_rotateto for this player
fudge_rotate( dest_angle, waittime )
{
	org = spawn( "script_origin", self geteye() );
	org.angles = self getplayerangles();
	org rotateto( dest_angle, waittime, .2, .2 );
	incs = int( waittime / .05 );
	for ( i = 0; i < incs; i++ )
	{
		self setplayerangles( org.angles );
		wait .05;
	}
	org delete();
}

// layer_of_death (@replace): the player who entered the layer is in it (the game: level.player, whoever entered; two players in
// two layers made the level's notify flip the layer every frame)
layer_of_death( index )
{
	level endon( "murdering_player" );
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || level.ai_in_boundry || ( isdefined( who.coop_layer ) && who.coop_layer == index ) )
		{
			wait 0.05;
			continue;
		}
		player_layer( who, index );
	}
}

// set_layer_of_death (@replace; bridge_defence_bounds: enemies overran the defence area, and the restore after it): every player
set_layer_of_death( index )
{
	if ( level.ai_in_boundry )
		return;
	level.last_layer_of_death = index;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) )
			player_layer( level.players[ i ], index );
	}
	level waittill( "layer_of_death" ); // the game blocked its caller until the next layer change
}

player_layer( p, index )
{
	p.coop_layer = index;
	p notify( "coop_layer" );
	layer = maps\jeepride_code::layer_of_death_getlayer( index );
	p.threatbias = layer[ "threatbias" ];
	// the enemies are shared: the highest layer of any living player sets their accuracy and favourite enemy
	top = index;
	fav = p;
	for ( i = 0; i < level.players.size; i++ )
	{
		q = level.players[ i ];
		if ( isalive( q ) && isdefined( q.coop_layer ) && q.coop_layer > top )
		{
			top = q.coop_layer;
			fav = q;
		}
	}
	t = maps\jeepride_code::layer_of_death_getlayer( top );
	ai = getaiarray( "axis" );
	for ( i = 0; i < ai.size; i++ )
	{
		ai[ i ].baseaccuracy = t[ "baseaccuracy" ];
		if ( t[ "playerisfavoriteenemy" ] )
			ai[ i ].favoriteenemy = fav;
		else
			ai[ i ].favoriteenemy = undefined;
	}
	level notify( "layer_of_death" );
	if ( index == 4 )
		p thread layer_kill( 4 );
	setdvar( "coop_qa_jeeplayer" + p getentitynumber(), index ); // (QA)
}

layer_kill( timer )
{
	self endon( "coop_layer" );
	self endon( "death" );
	wait timer;
	setdvar( "coop_qa_jeeplayerkill" + self getentitynumber(), "1" ); // (QA)
	kill_player( self );
}

// enable_move_killer (@replace): a falling piece of the bridge kills every player it touches (the game: level.player only)
enable_move_killer()
{
	self endon( "stop_move_killer" );
	for ( ;; )
	{
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && p istouching( self ) )
				kill_player( p );
		}
		wait .05;
	}
}

// hind_bombplayer (@replace): the game's bursts, each one aimed around one living player in turn (the game: level.player only)
hind_bombplayer()
{
	self waittill( "trigger", other );
	other endon( "stop_killing_theplayer" );
	wait 2;
	k = 0;
	while ( 1 )
	{
		bursts = randomint( 4 );
		for ( i = 0; i < bursts; i++ )
		{
			p = bomb_target( k );
			k++;
			vehicle = maps\jeepride_code::nearby_destry_at_end_vehicle();
			innerbox = 200;
			outerbox = 300;
			if ( p.health != p.maxhealth )
			{
				innerbox = 400;
				outerbox = 600;
			}
			ai = undefined;
			if ( p.health == p.maxhealth )
				ai = maps\jeepride_code::nearby_non_hero();
			if ( isdefined( vehicle ) )
				spot = vehicle.origin + ( 0, 0, 16 );
			else if ( isdefined( ai ) )
				spot = ai[ i ].origin;
			else
				spot = maps\jeepride_code::random_outer_box( p.origin, innerbox, outerbox );
			if ( in_blast( p ) )
				spot = p geteye();
			other maps\jeepride_code::shootspotoncewithmissile( spot );
		}
		wait randomfloatrange( .5, 1 );
	}
}

bomb_target( k )
{
	list = [];
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) )
			list[ list.size ] = level.players[ i ];
	}
	if ( !list.size )
		return level.player;
	return list[ k % list.size ];
}

// ---- the tanker, the drag, the pistol, the rescue ----

in_blast( p )
{
	if ( getdvar( "coop_qa_jeepblast" ) == "1" ) // (QA, set on both PCs: every player is in the blast)
		return true;
	return distance( ( -36286.3, -17573.5, 0 ), maps\_utility::flat_origin( p.origin ) ) < 962.438110;
}

// hind_shoots_the_tanker: the others outside the blast invulnerable (the game: level.player)
tanker_protect_partners()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		if ( !in_blast( list[ i ] ) )
			list[ i ] enableinvulnerability();
	}
}

// the blast: the others inside it die (a downed player is stood up for the drag: drag_start)
tanker_kill_partners()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		if ( in_blast( list[ i ] ) )
			kill_player( list[ i ] );
	}
}

partners_shellshock( name, time )
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] shellshock( name, time );
}

partners_disableweapons()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] disableweapons();
}

partners_dof( a, b, c, d, e, f )
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] setdepthoffield( a, b, c, d, e, f );
}

// escape_shellshock_thing, under the tanker's black (variant A of the drag: both on player 1's rig): every downed player stands
// up first; the others frozen, no weapons, invulnerable, ignored, no crouch / prone / jump (the link: partners_share, at player
// 1's link 1 s later); both bodies hidden (one camera)
drag_start( playerview )
{
	if ( !coop_on() )
		return;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && isdefined( level.players[ i ].coop_isdown ) )
			level.players[ i ] thread get_up_invulnerable();
	}
	level.player.coop_scene_hide = true;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p.coop_scene_hide = true;
		p freezecontrols( true );
		p disableweapons();
		p enableinvulnerability();
		p.ignoreme = true;
		p allowcrouch( false );
		p allowprone( false );
		p allowjump( false );
	}
	setdvar( "coop_qa_jeepdrag", "start" ); // (QA)
}

get_up_invulnerable()
{
	setdvar( "coop_qa_jeepgetup" + self getentitynumber(), "1" ); // (QA)
	self maps\_coop::get_up(); // (ends with wait 1 and disableinvulnerability)
	self enableinvulnerability();
}

// player 1 was linked to a scene rig's tag_player with playerlinktodelta (the drag, the rescue): the others to the same tag
partners_share( rig, arc )
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p unlink();
		p setorigin( rig gettagorigin( "tag_player" ) );
		p setplayerangles( level.player getplayerangles() );
		p playerlinktodelta( rig, "tag_player", 1, arc, arc, arc, arc );
		p freezecontrols( false );
		p.coop_scene_hide = true;
		setdvar( "coop_jeep" + p getentitynumber(), "rig" + arc ); // (QA)
	}
}

// the tanker's black ends: the others' weapons go with player 1's
partners_dragged_unarmed()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] takeallweapons();
}

// start_end: a pistol for each, the link arcs widened, no longer ignored or invulnerable
pistol_partners( playerview )
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		p unlink();
		p playerlinktodelta( playerview, "tag_player", 1, 45, 45, 45, 45 );
		p disableinvulnerability();
		p.ignoreme = false;
		p shellshock( "jeepride_zak_killing", 60 );
		p giveweapon( "colt45_zak_killer" );
		p givemaxammo( "colt45_zak_killer" );
		p switchtoweapon( "colt45_zak_killer" );
		p enableweapons();
		p setviewmodel( "viewhands_sas_woodland" );
		setdvar( "coop_qa_jeeppistol" + p getentitynumber(), "1" ); // (QA)
	}
}

// shot_counter (@replace; Zakhaev's men's scripted shots): at the first living player in the muzzle's 10-degree cone (player 1
// first); the shared count of hits; the killer shot (both on one rig) kills every player
shot_counter()
{
	target = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || isdefined( p.coop_isdown ) )
			continue;
		if ( maps\_utility::within_fov( self gettagorigin( "tag_flash" ), self gettagangles( "tag_flash" ), p geteye(), cos( 10 ) ) )
		{
			target = p;
			break;
		}
	}
	if ( !isdefined( target ) )
	{
		self ShootBlank();
		return;
	}
	level.player_takes_shots++;
	setdvar( "coop_qa_jeepshot", level.player_takes_shots + " " + target getentitynumber() ); // (QA: the replace reached the pointer)

	killer = false;
	if ( level.gameskill == 0 )
	{
		if ( level.player_takes_shots > 4 )
			killer = true;
	}
	else if ( level.gameskill == 1 )
	{
		if ( level.player_takes_shots > 3 )
			killer = true;
	}
	else
	{
		if ( level.player_takes_shots > 2 )
			killer = true;
	}

	if ( killer )
		target enableHealthShield( false );
	self Shoot( 1, target geteye() );
	if ( killer && coop_on() )
	{
		for ( i = 0; i < level.players.size; i++ )
		{
			if ( isalive( level.players[ i ] ) && level.players[ i ] != target )
				kill_player( level.players[ i ] );
		}
	}
}

// bridge_zakhaev: player 1 cannot crouch, go prone or jump while dragged: the others neither
partners_dragged_stances()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
	{
		list[ i ] allowcrouch( false );
		list[ i ] allowprone( false );
		list[ i ] allowjump( false );
	}
}

// ---- QA (idle unless a test sets coop_qa_jeep) ----
//   "layer <n> <i>"   player n into layer of death i (as if he entered its trigger)
//   "fall <n>"        player n through the fall trigger
//   "tptrig <n> <targetname>"   player n at the first entity with that targetname (a trigger's centre: inside it)
qa_jeep()
{
	setdvar( "coop_qa_jeep", "" );
	setdvar( "coop_qa_jeeprpg_spawned", "" );
	setdvar( "coop_qa_jeeprpg_taken", "" );
	setdvar( "coop_qa_jeeprpg_shot", "" );
	setdvar( "coop_qa_jeepdrag", "" );
	setdvar( "coop_qa_jeepshot", "" );
	for ( i = 0; i < 4; i++ )
	{
		setdvar( "coop_qa_jeeplayer" + i, "" );
		setdvar( "coop_qa_jeeplayerkill" + i, "" );
		setdvar( "coop_qa_jeepfall" + i, "" );
		setdvar( "coop_qa_jeeppistol" + i, "" );
		setdvar( "coop_qa_jeepgetup" + i, "" );
	}
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_jeep" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_jeep", "" );
		w = strtok( cmd, " " );
		if ( w[ 0 ] == "where" || w[ 0 ] == "cam" || w[ 0 ] == "place" || w[ 0 ] == "back" || w[ 0 ] == "face" )
		{
			qa_ride( w );
			continue;
		}
		n = int( w[ 1 ] );
		if ( n >= level.players.size )
			continue;
		p = level.players[ n ];
		if ( w[ 0 ] == "layer" )
			player_layer( p, int( w[ 2 ] ) );
		else if ( w[ 0 ] == "fall" )
			p thread fall_kill();
		else if ( w[ 0 ] == "tptrig" && w.size >= 3 )
		{
			e = getentarray( w[ 2 ], "targetname" );
			if ( e.size )
				p setorigin( e[ 0 ].origin );
			setdvar( "coop_qa_jeeptp", w[ 2 ] + " " + e.size );
		}
	}
}

// a point in the truck's axes (tag_body: forward, left, up), as the level's loose things on it are placed (_vehicle apply_truckjunk)
ride_local( point )
{
	ang = level.playersride gettagangles( "tag_body" );
	d = point - level.playersride gettagorigin( "tag_body" );
	return ( vectordot( d, anglestoforward( ang ) ), 0 - vectordot( d, anglestoright( ang ) ), vectordot( d, anglestoup( ang ) ) );
}

ride_world( off )
{
	ang = level.playersride gettagangles( "tag_body" );
	return level.playersride gettagorigin( "tag_body" ) + anglestoforward( ang ) * off[ 0 ] - anglestoright( ang ) * off[ 1 ] + anglestoup( ang ) * off[ 2 ];
}

// QA, all in the truck's axes: "where": the things on it, its riders and the players; "cam <n> <forward> <left> <up> <pitch> <yaw>":
// player n's eye there; "back": both on their seats again; "face": they look at each other; "place <forward> <left> <up>":
// player 2's seat there
qa_ride( w )
{
	truck = level.playersride;
	if ( w[ 0 ] == "where" )
	{
		cooplog( "ride: " + truck.model );
		for ( i = 0; i < truck.truckjunk.size; i++ )
		{
			j = truck.truckjunk[ i ];
			cooplog( "ride: thing " + i + " " + j.model + " at " + ride_local( j.origin ) );
		}
		for ( i = 0; i < truck.riders.size; i++ )
			cooplog( "ride: rider " + truck.riders[ i ].pos + " head " + ride_local( truck.riders[ i ] gettagorigin( "j_head" ) ) + " hips " + ride_local( truck.riders[ i ] gettagorigin( "j_mainroot" ) ) );
		for ( i = 0; i < level.players.size; i++ )
			cooplog( "ride: player " + ( i + 1 ) + " at " + ride_local( level.players[ i ].origin ) + " eye " + ride_local( level.players[ i ] geteye() ) );
	}
	else if ( w[ 0 ] == "cam" && w.size >= 7 )
	{
		p = level.players[ int( w[ 1 ] ) ];
		if ( isdefined( level.coop_qa_cam ) )
			level.coop_qa_cam delete();
		cam = spawn( "script_model", ride_world( ( int( w[ 2 ] ), int( w[ 3 ] ), int( w[ 4 ] ) - 60 ) ) );
		cam setmodel( "tag_origin" );
		cam linkto( truck, "tag_body", ( int( w[ 2 ] ), int( w[ 3 ] ), int( w[ 4 ] ) - 60 ), ( int( w[ 5 ] ), int( w[ 6 ] ), 0 ) );
		level.coop_qa_cam = cam;
		p unlink();
		p disableweapons();
		p playerlinktoabsolute( cam, "tag_origin" );
	}
	else if ( w[ 0 ] == "back" )
	{
		for ( i = 0; i < level.players.size; i++ )
		{
			level.players[ i ] unlink();
			level.players[ i ] enableweapons();
		}
		maps\jeepride_code::player_link_update();
	}
	else if ( w[ 0 ] == "face" )
	{
		for ( i = 0; i < 2; i++ )
			level.players[ i ] setplayerangles( vectortoangles( level.players[ 1 - i ] geteye() - level.players[ i ] geteye() ) );
	}
	else if ( w[ 0 ] == "place" && w.size >= 4 && isdefined( level.coop_jeep_seat ) )
	{
		level.coop_jeep_seat unlink();
		level.coop_jeep_seat.origin = ride_world( ( int( w[ 1 ] ), int( w[ 2 ] ), int( w[ 3 ] ) ) );
		level.coop_jeep_seat linkto( level.playerlinkmodel );
		partner_link( level.playerlinkinfluence, false );
	}
}
