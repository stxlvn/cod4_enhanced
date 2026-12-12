// No Fighting in the War Room (launchfacility_b) for two players.
//
// The blast door (in_volume) and the elevator (in_the_elevator) closed once Price and Griggs were inside: a partner still on
// the way was shut out and died in the launch tubes, or stayed below. Patches add _coop_common::players_in_or_brought to both
// checks (every living player inside; after 30 s at the door / 60 s at the elevator a late one is brought beside Price).
// kill_player_in_tubes killed only level.player: tubes_kill takes every player still in the tubes.
// Stage 3 (plan row 19): the abort codes are uploaded by whoever holds Use at the keyboard (the bar on his screen only, the
// other covers); Price's and Griggs' teleports (the tubes scene, the start points) fall back to a link-move when the engine
// refuses one because a player sees the actor; a late player the gates bring in is checked to be inside the door / lift; the
// lift does not wait forever for an AI a player stood in the way of; the loudspeaker lines play nearest each player; the
// launch rumble reaches both; player 2 starts looking at the vent; the C4 wall's detonator waits while the partner is close.

coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

tubes_kill( volume )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] istouching( volume ) )
			level.players[ i ] thread tube_death();
	}
}

tube_death()
{
	self playsound( "scn_launchb_missile_launch" );
	self enableHealthShield( false );
	playfx( level._effect[ "player_death_explosion" ], self.origin );
	earthquake( 1, 1, self.origin, 100 );
	wait 1;
	self doDamage( self.health + 1000, self.origin );
	// a player whose partner is up goes down instead: revived, he gets his health shield back
	wait 0.1;
	while ( isalive( self ) && isdefined( self.coop_isdown ) )
		wait 0.25;
	if ( isalive( self ) )
		self enableHealthShield( true );
}

// ---- the abort codes ----

// upload_codes (@replace): whoever holds Use at the keyboard uploads (the game froze and polled level.player: player 2's Use
// froze player 1 and failed at once); the trigger is off while one uploads, so the other covers; the bar on his screen only.
// Progress adds up over tries, as in the game.
upload_codes()
{
	trigger = getent( "keyboard_use_trigger", "targetname" );
	trigger common_scripts\utility::trigger_off();

	maps\_utility::waittill_aigroupcleared( "control_room" );

	interval = 0.05;
	timesofar = 0;
	planttime = 3;

	trigger common_scripts\utility::trigger_on();
	trigger sethintstring( &"LAUNCHFACILITY_B_HINT_UPLOAD_CODES" );
	trigger usetriggerrequirelookat();

	keyboard_to_use = spawn( "script_model", level.keyboard.origin );
	keyboard_to_use.angles = ( 0, 315, 0 );
	keyboard_to_use setmodel( "com_computer_keyboard_obj" );

	who = level.player;
	while ( true )
	{
		trigger waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || !isalive( who ) || isdefined( who.coop_isdown ) )
		{
			who = level.player;
			continue;
		}
		who disableweapons();
		who freezecontrols( true );
		who playsound( "scn_enter_code_typing" );
		trigger common_scripts\utility::trigger_off();
		bar = who upload_bar();
		setdvar( "coop_qa_uploading", who getentitynumber() ); // (QA)
		success = false;
		while ( true )
		{
			if ( !isalive( who ) || isdefined( who.coop_isdown ) || !( who usebuttonpressed() ) )
				break;
			timesofar += interval;
			upload_bar_set( bar, timesofar / planttime );
			if ( timesofar >= planttime )
			{
				success = true;
				break;
			}
			wait interval;
		}
		upload_bar_destroy( bar );
		if ( success )
			break;
		who stopsounds( "scn_enter_code_typing" );
		trigger common_scripts\utility::trigger_on();
		who freezecontrols( false );
		if ( !isdefined( who.coop_isdown ) )
			who enableweapons();
	}

	who enableweapons();
	who freezecontrols( false );
	who stopsounds( "scn_enter_code_typing" );
	setdvar( "coop_qa_upload", who getentitynumber() ); // (QA)

	trigger delete();
	keyboard_to_use delete();

	keyboard_switched = spawn( "script_model", level.keyboard.origin );
	keyboard_switched.angles = ( 0, 315, 0 );
	keyboard_switched setmodel( "com_computer_keyboard" );

	common_scripts\utility::flag_set( "codes_uploaded" );
	common_scripts\utility::flag_clear( "aa_countdown_started" );
	common_scripts\utility::flag_clear( "aa_upload_them_codes" );
	maps\_utility::autosave_by_name( "Codes have been uploaded" );
	maps\_utility::arcademode_checkpoint( 4, "e" );
}

// the level's createSecondaryProgressBarText / createSecondaryProgressBar on this player's screen only (_hud_util createBar
// makes two elements and coophudnext covers the next one: built here with createBar's fields)
upload_bar()
{
	bar = spawnstruct();
	self coophudnext();
	bar.text = maps\_hud_util::createFontString( "default", level.secondaryProgressBarFontSize );
	bar.text maps\_hud_util::setPoint( "CENTER", undefined, 0, level.secondaryProgressBarTextY );
	bar.text settext( &"LAUNCHFACILITY_B_UPLOADING_CODES" );
	w = level.secondaryProgressBarWidth;
	h = level.secondaryProgressBarHeight;
	self coophudnext();
	fill = newHudElem();
	fill.x = 2;
	fill.y = 2;
	fill.frac = 0.25;
	fill.shader = "white";
	fill.sort = -1;
	fill setShader( "white", w - 2, h - 2 );
	self coophudnext();
	bg = newHudElem();
	bg.elemType = "bar";
	bg.x = 0;
	bg.y = 0;
	bg.width = w;
	bg.height = h;
	bg.xOffset = 0;
	bg.yOffset = 0;
	bg.bar = fill;
	bg.children = [];
	bg.padding = 2;
	bg.sort = -2;
	bg.alpha = 0.5;
	bg maps\_hud_util::setParent( level.uiParent );
	bg setShader( "black", w, h );
	bg maps\_hud_util::setPoint( "CENTER", undefined, 0, level.secondaryProgressBarY );
	bar.bg = bg;
	return bar;
}

upload_bar_set( bar, frac )
{
	if ( frac > 1 )
		frac = 1;
	bar.bg maps\_hud_util::updateBar( frac );
}

upload_bar_destroy( bar )
{
	bar.text maps\_hud_util::destroyElem();
	bar.bg maps\_hud_util::destroyElem();
}

// ---- Price's and Griggs' teleports ----

// "level.price / level.grigsby teleport(" (the tubes scene and the start points): the engine refuses an actor's teleport while
// a player can see him ("Teleport failed because player could see actor", run rework1/warroom_elev: Griggs stayed in the start
// shaft for good); in co-op the partner is often looking. Then the game's jumptoActor way (cargoship_code): linked to a
// script_origin that moves there.
ai_teleport( ai, org, angles )
{
	ai teleport( org, angles );
	if ( !coop_on() || distancesquared( ai.origin, org ) < 16 * 16 )
		return;
	setdvar( "coop_qa_aitp", ai.animname ); // (QA: the fallback ran)
	ai notify( "overtakenow" );
	ai unlink();
	ai stopanimscripted();
	link = spawn( "script_origin", ai.origin );
	link.angles = ai.angles;
	ai linkto( link );
	link moveto( org, 0.2 );
	if ( isdefined( angles ) )
		link rotateto( angles, 0.2 );
	wait 0.25;
	ai unlink();
	link delete();
}

// ---- the gates (blast door, lift) ----

// players_in_or_brought, then a player still outside (brought to a spot beside Price on the tubes side of the blast door, or
// outside the lift) is put on a spot inside: beside a player who is in, beside the trigger's middle; else on safe_name's
// entity (the door: the vaultdoors start point past it), else on the insider's own spot
gate( trigger, near_ent, wait_s, safe_name )
{
	if ( !maps\_coop_common::players_in_or_brought( trigger, near_ent, wait_s ) )
		return false;
	if ( !coop_on() )
		return true;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !( p istouching( trigger ) ) )
			p gate_fix( trigger, safe_name );
	}
	return true;
}

gate_fix( trigger, safe_name )
{
	centers = [];
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != self && level.players[ i ] istouching( trigger ) )
			centers[ centers.size ] = level.players[ i ].origin;
	}
	centers[ centers.size ] = trigger.origin;
	for ( k = 0; k < centers.size; k++ )
	{
		spot = coopspotnear( centers[ k ], 0, 1 );
		if ( !isdefined( spot ) )
			continue;
		self setorigin( spot );
		if ( self istouching( trigger ) )
		{
			setdvar( "coop_qa_gatefix", k + " " + int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) ); // (QA)
			return;
		}
	}
	safe = undefined;
	if ( isdefined( safe_name ) )
		safe = getent( safe_name, "targetname" );
	if ( isdefined( safe ) )
		self setorigin( safe.origin );
	else if ( centers.size > 1 )
		self setorigin( centers[ 0 ] );
	setdvar( "coop_qa_gatefix", "fallback" ); // (QA)
}

// in_the_elevator's check: Price and Griggs in the lift (or both in their lift idle for 15 s: a player in the way of a run-in
// leaves one just outside, linked to the lift's anim_ent, and he rides up with it), and every player in or brought (60 s)
elevator_ready( trigger )
{
	ai_in = level.price istouching( trigger ) && level.grigsby istouching( trigger );
	if ( !ai_in && coop_on() )
		ai_in = lift_ai_late();
	if ( !ai_in )
		return false;
	return gate( trigger, level.price, 60, undefined );
}

lift_ai_late()
{
	if ( !isdefined( level.price.coop_lift_idle ) || !isdefined( level.grigsby.coop_lift_idle ) )
		return false;
	t = level.price.coop_lift_idle;
	if ( level.grigsby.coop_lift_idle > t )
		t = level.grigsby.coop_lift_idle;
	if ( gettime() - t < 15000 )
		return false;
	setdvar( "coop_qa_lift_ai", "late" ); // (QA)
	return true;
}

// ---- sound, rumble, the start ----

// play_sound_on_speaker: the two speakers nearest player 1 (the game), the second one the nearest to player 2 when different
speakers_for_players( speakers )
{
	near1 = maps\_utility::get_array_of_closest( level.player.origin, speakers, undefined, 2 );
	if ( !coop_on() || near1.size < 2 )
		return near1;
	near2 = maps\_utility::get_array_of_closest( level.players[ 1 ].origin, speakers, undefined, 1 );
	if ( near2[ 0 ] != near1[ 0 ] )
		near1[ 1 ] = near2[ 0 ];
	return near1;
}

quake_players( scale, duration, radius )
{
	earthquake( scale, duration, level.player.origin, radius );
	if ( !coop_on() )
		return;
	for ( i = 1; i < level.players.size; i++ )
	{
		if ( distance( level.players[ i ].origin, level.player.origin ) > radius * 0.5 )
			earthquake( scale, duration, level.players[ i ].origin, radius );
	}
}

// the start in the vent shaft: player 2 (put beside player 1 at 3 s, _coop unstack_spawn) turned toward the vent opening
vent_start()
{
	if ( !coop_on() || level.start_point != "default" )
		return;
	wait 3.1;
	look = level.player.origin + maps\_utility::vector_multiply( anglestoforward( level.player getplayerangles() ), 160 );
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] setplayerangles( vectortoangles( look - level.players[ i ].origin ) );
}

// ---- QA (idle unless a test sets coop_qa_warroom) ----
//   "clearcontrol"   the control room's guards out of the way (their spawners count as cleared, the living ones die): the
//                    keyboard turns on without the wall fight
qa_warroom()
{
	setdvar( "coop_qa_warroom", "" );
	setdvar( "coop_qa_upload", "" );
	setdvar( "coop_qa_uploading", "" );
	setdvar( "coop_qa_aitp", "" );
	setdvar( "coop_qa_gatefix", "" );
	setdvar( "coop_qa_lift_ai", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_warroom" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_warroom", "" );
		if ( cmd == "clearcontrol" && isdefined( level._ai_group[ "control_room" ] ) )
		{
			level._ai_group[ "control_room" ].spawnercount = 0;
			ai = getaiarray( "axis" );
			for ( i = 0; i < ai.size; i++ )
			{
				if ( isalive( ai[ i ] ) && isdefined( ai[ i ].script_aigroup ) && ai[ i ].script_aigroup == "control_room" )
					ai[ i ] dodamage( ai[ i ].health + 1000, ai[ i ].origin );
			}
		}
	}
}

// The minimap zones of the upper and lower floors (the game's map_change): a player on each floor switched the minimap every
// frame. A zone switches it only when no other player stands in the zone of the minimap now shown.
coop_map_change( compass_map_name )
{
	self.coop_key = compass_map_name;
	if ( !isdefined( level.coop_minimap_zones ) )
		level.coop_minimap_zones = [];
	level.coop_minimap_zones[ level.coop_minimap_zones.size ] = self;
	for ( ;; )
	{
		self waittill( "trigger", other );
		if ( maps\_coop_common::zone_state_held( level.coop_minimap_zones, level.coop_minimap_now, compass_map_name, other ) )
			continue;
		if ( !isdefined( level.coop_minimap_now ) || level.coop_minimap_now != compass_map_name )
			maps\_coop_common::zone_switched();
		level.coop_minimap_now = compass_map_name;
		maps\_compass::setupMiniMap( compass_map_name );
	}
}
