// One Shot, One Kill for two (sniperescape), stage 3 (patches: maps/sniperescape*.gsc.patch).
//
// No #include (each costs the level's compile one script variable per function of the included file; sniperescape is the
// level nearest the VM's limit): calls into the game's scripts are written in full.
//
// The Barrett (owner, 2026-12-05: "надо сделать возможность выбора, кто будет за снайперкой, перед началом уровня"): one
// Barrett, one shooter. At the level start both screens ask who takes it; the first answer counts (Use: me, melee: my
// partner), the host after 15 s. The shooter plays the game's scene (the lying view, the glide, the turret, the scope HUD,
// the shots); the trigger takes only his Use. The other player lies at the next window bay with his own rifle and may
// watch through his scope; the scope HUD, blur, shellshock and the turret's view dvars stay off his PC.

coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

// the Barrett's shooter (chosen at the level start), else player 1
shooter()
{
	if ( isdefined( level.coop_shooter ) && isalive( level.coop_shooter ) )
		return level.coop_shooter;
	return level.player;
}

// the other player of a pair
partner_of( p )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != p )
			return level.players[ i ];
	}
	return p;
}

// ---- who takes the Barrett ----

// one line of the question, on every screen
choose_line( text, y, scale )
{
	h = newHudElem();
	h.x = 0;
	h.y = y;
	h.alignX = "center";
	h.alignY = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.fontScale = scale;
	h.sort = 10;
	h.foreground = true;
	h.hidewheninmenu = true;
	h settext( text );
	h.alpha = 1;
	return h;
}

any_button_held()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] usebuttonpressed() || level.players[ i ] meleebuttonpressed() )
			return true;
	}
	return false;
}

// level.coop_shooter: the first answer (Use: "me", melee: "my partner"), the host after 15 s. QA: coop_qa_se "pick <n>".
choose_shooter()
{
	level.coop_shooter = level.player;
	setdvar( "coop_qa_shooter", "" );
	if ( !coop_on() )
		return;
	start = gettime();
	lines = [];
	lines[ 0 ] = choose_line( &"COOP_HINT_BARRETT_CHOOSE", -50, 1.8 );
	lines[ 1 ] = choose_line( &"COOP_HINT_BARRETT_ME", -16, 1.4 );
	lines[ 2 ] = choose_line( &"COOP_HINT_BARRETT_PARTNER", 8, 1.4 );
	lines[ 3 ] = choose_line( &"COOP_HINT_BARRETT_DEFAULT", 40, 1.1 );
	lines[ 3 ].alpha = 0.7;
	// a button already held (from the loading screen) is not an answer
	while ( any_button_held() && gettime() - start < 3000 )
		wait 0.05;
	chosen = undefined;
	while ( !isdefined( chosen ) && gettime() - start < 15000 )
	{
		wait 0.05;
		pick = getdvar( "coop_qa_se_pick" );
		if ( pick != "" && int( pick ) < level.players.size )
		{
			chosen = level.players[ int( pick ) ];
			break;
		}
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( p usebuttonpressed() )
			{
				chosen = p;
				break;
			}
			if ( p meleebuttonpressed() )
			{
				chosen = partner_of( p );
				break;
			}
		}
	}
	if ( !isdefined( chosen ) )
		chosen = level.player;
	level.coop_shooter = chosen;
	setdvar( "coop_qa_se_pick", "" );
	setdvar( "coop_qa_shooter", chosen getentitynumber() );
	for ( i = 0; i < lines.size; i++ )
		lines[ i ] destroy();
	// the answer, on each screen in its own words
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p == chosen )
			p thread hint_for( &"COOP_HINT_BARRETT_YOU", 4 );
		else
			p thread hint_for( &"COOP_HINT_BARRETT_WATCH", 6 );
	}
	// the Use that chose is not the Barrett's Use; and player 2 is unstacked 3 s in (_coop unstack_spawn): place after it
	while ( any_button_held() )
		wait 0.05;
	while ( gettime() - start < 3200 )
		wait 0.05;
}

// a line of text on this player's screen for a while
hint_for( text, seconds )
{
	self coophudnext();
	h = newHudElem();
	h.x = 0;
	h.y = 70;
	h.alignX = "center";
	h.alignY = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.fontScale = 1.4;
	h.sort = 10;
	h.foreground = true;
	h.hidewheninmenu = true;
	h settext( text );
	h.alpha = 1;
	wait( seconds );
	h fadeovertime( 0.5 );
	h.alpha = 0;
	wait 0.5;
	h destroy();
}

// ---- the shooter's scene ----

// the game's HUD hiding of whitescreen, on the shooter's PC
hud_hide_for( s )
{
	s coopsetsaveddvar( "ui_hideMap", "1" );
	s coopsetsaveddvar( "compass", 0 );
	s coopsetsaveddvar( "ammoCounterHide", "1" );
	s coopsetsaveddvar( "hud_showStance", 0 );
}

// the level start's white fade, on every screen (whitescreen without its HUD dvars)
white_fade()
{
	overlay = newHudElem();
	overlay.x = 0;
	overlay.y = 0;
	overlay setshader( "white", 640, 480 );
	overlay.alignX = "left";
	overlay.alignY = "top";
	overlay.horzAlign = "fullscreen";
	overlay.vertAlign = "fullscreen";
	overlay.alpha = 1;
	wait( 0.05 );
	overlay fadeOverTime( 1 );
	overlay.alpha = 0;
	wait( 1 );
	overlay destroy();
}

// sniperescape_exchange blackscreen, on the shooter's screen
black_glide( s, timer )
{
	s coophudnext();
	overlay = newHudElem();
	overlay.x = 0;
	overlay.y = 0;
	overlay setshader( "black", 640, 480 );
	overlay.alignX = "left";
	overlay.alignY = "top";
	overlay.horzAlign = "fullscreen";
	overlay.vertAlign = "fullscreen";
	overlay.alpha = 0;
	wait( timer - 1 );
	overlay fadeOverTime( 1 );
	overlay.alpha = 1;
	wait( 1.2 );
	overlay fadeOverTime( 1 );
	overlay.alpha = 0;
	wait( 1 );
	overlay destroy();
}

// sniperescape_exchange sniper_text, on the shooter's screen
sniper_line( s, msg, x, offset )
{
	s coophudnext();
	hudelem = newHudElem();
	hudelem.x = x + 10;
	hudelem.y = 20 * offset;
	hudelem.alignX = "left";
	hudelem.alignY = "top";
	hudelem.horzAlign = "left";
	hudelem.vertAlign = "top";
	hudelem.sort = 1;
	hudelem.foreground = true;
	hudelem.alpha = 0;
	hudelem fadeOverTime( 0.2 );
	hudelem.alpha = 1;
	hudelem.hidewheninmenu = true;
	hudelem.fontScale = 1.2;
	hudelem.color = ( 0.8, 1.0, 0.8 );
	hudelem.font = "objective";
	hudelem.glowColor = ( 0.3, 0.6, 0.3 );
	hudelem.glowAlpha = 1;
	hudelem SetPulseFX( 30, 10000, 700 );
	hudelem setText( msg );
	wait( 10 );
	hudelem destroy();
}

// sniperescape_exchange barrett_intro (@replace): the question first; then the game's intro on the shooter, and the other
// player at the next window bay
barrett_intro()
{
	thread white_fade();
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] disableweapons();
	choose_shooter();
	s = shooter();
	s DisableTurretDismount();
	s allowCrouch( false );
	s allowStand( true );
	hud_hide_for( s );
	s setplayerangles( ( 9.8, -104, 0 ) );

	org = spawn( "script_model", ( 0, 0, 0 ) );
	org.origin = ( 791.70, -11707.8, 977.11 - 20 );
	org.angles = ( 17.38, -104.33, 0 );
	org setmodel( "tag_origin" );
	level.view_org = org;
	org maps\_coop_common::lerp_view_to_tag( s, "tag_origin", 0.1, 1, 5, 15, 10, 10 );

	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != s )
			level.players[ i ] thread at_the_bay( org );
	}
	wait( 2 );
	setsaveddvar( "phys_bulletspinscale", "0.01" );
	common_scripts\utility::flag_set( "can_use_turret" );
}

// the other player: crouched right behind MacMillan, 95 units back from the window (the owner: "рядом с МакМилланом"; the
// next window bay, where he used to lie, was on its edge and a player fell out of it in run sef5), looking out of the
// shooter's window over the shooter (the line straight to the target is behind the pillar from there), with his own weapons.
// coop_qa_sebay: "<x y z> price <x y z>"
at_the_bay( view )
{
	fwd = anglestoforward( ( 0, view.angles[ 1 ], 0 ) );
	side = anglestoright( ( 0, view.angles[ 1 ], 0 ) ) * -1;
	base = ( view.origin[ 0 ], view.origin[ 1 ], 998 );
	if ( isalive( level.price ) )
	{
		base = level.price.origin;
		d = level.price.origin - view.origin;
		d = ( d[ 0 ], d[ 1 ], 0 );
		if ( length( d ) > 8 )
			side = vectornormalize( d );
	}
	want = base + side * qa_bay_dist( 0, 0 ) - fwd * qa_bay_dist( 1, 95 );
	spot = coopspotnear( want, view.angles[ 1 ] );
	if ( !isdefined( spot ) )
		spot = want;
	self setorigin( spot );
	stance = "crouch";
	if ( getdvar( "coop_qa_sebayoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_sebayoff" ), " " );
		if ( w.size > 2 )
			stance = w[ 2 ];
	}
	self setstance( stance );
	// he looks through the shooter's window, over the shooter: towards a point just outside it, slightly down
	look = view.origin + fwd * qa_bay_dist( 3, 60 );
	ang = vectortoangles( look - spot );
	self setplayerangles( ( 5, ang[ 1 ], 0 ) );
	self enableweapons();
	p = "-";
	if ( isalive( level.price ) )
		p = int( level.price.origin[ 0 ] ) + " " + int( level.price.origin[ 1 ] ) + " " + int( level.price.origin[ 2 ] );
	setdvar( "coop_qa_sebay", int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) + " price " + p );
}

// QA (coopqaset, both PCs): coop_qa_sebayoff "<away from the shooter> <back from the window> [stance] [look distance]", units
// from MacMillan / in front of the shooter's view
qa_bay_dist( k, def )
{
	if ( getdvar( "coop_qa_sebayoff" ) == "" )
		return def;
	w = strtok( getdvar( "coop_qa_sebayoff" ), " " );
	if ( w.size <= k )
		return def;
	return int( w[ k ] );
}

// sniperescape_exchange exchange_barrett_trigger (@replace): only the shooter's Use; the glide, the turret and the scope text
// are his
exchange_barrett_trigger()
{
	common_scripts\utility::flag_wait( "can_use_turret" );
	s = shooter();
	barrett_trigger = getent( "barrett_trigger", "targetname" );
	if ( coop_on() )
	{
		// the trigger's own prompt would reach whoever stands in it: the prompt is on the shooter's screen instead
		barrett_trigger setcursorhint( "HINT_NOICON" );
		barrett_trigger sethintstring( "" );
		s thread barrett_prompt( barrett_trigger );
	}
	else
		barrett_trigger sethintstring( &"SNIPERESCAPE_BARRETT_USE" );
	turret = getent( "turret2", "targetname" );

	for ( ;; )
	{
		barrett_trigger waittill( "trigger", user );
		if ( !coop_on() || user == s )
			break;
	}
	barrett_trigger notify( "coop_used" );
	barrett_trigger common_scripts\utility::trigger_off();

	blendtime = 5;
	smooth_in = 0.4;
	smooth_out = 0.45;
	level.view_org moveto( ( 781.86, -11719.7, 953.57 ), blendtime, blendtime * smooth_in, blendtime * smooth_out );
	level.view_org rotateto( ( 8.48, -56.48, 0 ), blendtime, blendtime * smooth_in, blendtime * smooth_out );
	thread black_glide( s, blendtime );
	wait( blendtime );

	level.view_org moveto( level.view_org.origin + ( 0, 0, 260 ), 0.1 );
	level.view_org delete();

	s SetPlayerAngles( ( 5.5, -65.06, 0 ) );
	s.original_org = s.origin;

	turret useby( s );
	thread maps\_utility::autosave_now( "beginning", true );

	wait( 1 );
	thread sniper_line( s, &"SNIPERESCAPE_TARGET", 0, 0 );
	wait( 0.5 );
	thread sniper_line( s, &"SNIPERESCAPE_ZAKHAEV", 70, 0 );
	wait( 1.5 );
	thread sniper_line( s, &"SNIPERESCAPE_DISTANCE", 0, 1 );
	wait( 0.85 );
	thread sniper_line( s, &"SNIPERESCAPE_M", 158, 1 );
	wait( 1.5 );
	thread sniper_line( s, &"SNIPERESCAPE_BULLET_TRAVEL", 0, 2 );
	wait( 0.80 );
	thread sniper_line( s, &"SNIPERESCAPE_S", 155, 2 );
}

// the Barrett's "press Use" prompt on the shooter's screen until he uses it
barrett_prompt( trigger )
{
	self coophudnext();
	h = newHudElem();
	h.x = 0;
	h.y = 50;
	h.alignX = "center";
	h.alignY = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.fontScale = 1.4;
	h.hidewheninmenu = true;
	h settext( &"COOP_HINT_BARRETT_USE" ); // (the game's text has a trigger's "&&1", which a HUD element shows as it is)
	h.alpha = 1;
	trigger waittill( "coop_used" );
	h destroy();
}

// sniperescape_exchange exchange_turret (@replace): stance, the view dvars, blur and the dismount on the shooter
exchange_turret()
{
	turret = getent( "turret2", "targetname" );
	targ = getent( turret.target, "targetname" );
	turret MakeTurretUnusable();
	turret hide();
	turret.origin = targ.origin;

	for ( ;; )
	{
		if ( isdefined( turret getturretowner() ) )
			break;
		wait( 0.05 );
	}
	s = shooter();
	setdvar( "coop_qa_seturret", turret getturretowner() getentitynumber() );

	level.player_can_fire_turret_time = gettime() + 1000;
	s coopsetsaveddvar( "sv_znear", "100" );
	s coopsetsaveddvar( "sm_sunShadowCenter", getent( "blood_pool", "targetname" ).origin );
	common_scripts\utility::flag_set( "player_is_on_turret" );
	s allowCrouch( false );
	s allowStand( false );

	if ( !common_scripts\utility::flag( "player_used_zoom" ) )
		s thread hint_for( &"SNIPERESCAPE_PRESS_FORWARDS_OR_BACKWARDS", 6 );

	level.level_specific_dof = true;

	common_scripts\utility::flag_wait( "player_gets_off_turret" );

	s EnableTurretDismount();
	barrett_trigger = getent( "barrett_trigger", "targetname" );
	barrett_trigger delete();
	turret delete();

	setsaveddvar( "compass", 1 );
	SetSavedDvar( "ammoCounterHide", "0" );
	setsaveddvar( "ui_hideMap", "0" );
	SetSavedDvar( "hud_showStance", 1 );
	setsaveddvar( "sv_znear", "0" );
	setsaveddvar( "sm_sunShadowCenter", ( 0, 0, 0 ) );
	common_scripts\utility::flag_clear( "player_is_on_turret" );
	s allowCrouch( true );
	s allowStand( true );
	level.level_specific_dof = false;

	s coopsetblur( 0, 0.05 );

	s setorigin( s.original_org + ( 0, 0, 90 ) );
	setdvar( "coop_qa_seoff", "1" );
}

// sniperescape_exchange exchange_trace_converter (@replace): the shooter's trigger pulls
exchange_trace_converter()
{
	bullet_block = getent( "bullet_block", "targetname" );
	bullet_block hide();
	firetime = -5000;
	for ( ;; )
	{
		common_scripts\utility::flag_wait( "player_is_on_turret" );
		maps\_utility::wait_for_buffer_time_to_pass( firetime, 1.0 );
		if ( !shooter() attackbuttonpressed() && getdvar( "coop_qa_sefire" ) == "" )
		{
			wait( 0.05 );
			continue;
		}
		setdvar( "coop_qa_sefire", "" );
		thread maps\sniperescape_exchange::exchange_player_fires();
		firetime = gettime();
		while ( shooter() attackbuttonpressed() )
			wait( 0.05 );
	}
}

// sniperescape_exchange player_learns_to_zoom (@replace): the game watched the turret's zoom dvar, which changes on the
// shooter's PC only (a level flag set on one PC); now the zoom hint is done after 6 s on the turret, on both PCs at once
player_learns_to_zoom()
{
	common_scripts\utility::flag_wait( "player_is_on_turret" );
	wait 6;
	common_scripts\utility::flag_set( "player_used_zoom" );
}

// ---- shots that count ----

// the Barrett shot's direction (sniperescape_exchange exchange_player_fires): the shooter's view; QA (qa_aim_zak) can set it,
// as setplayerangles does not turn a player who is on a turret
shot_angles()
{
	if ( isdefined( level.coop_qa_shot_angles ) )
		return level.coop_qa_shot_angles;
	return shooter() getplayerangles();
}

// a hit by the player who is not at the Barrett (his own rifle at the bay) does not count (owner: "смотрит в свой прицел";
// his shots don't count); the Barrett's MagicBullet and anything not a player do
not_the_shooters( attacker )
{
	return isdefined( attacker ) && isplayer( attacker ) && attacker != shooter();
}

// sniperescape_exchange (Zakhaev, text patch for `self waittill_either( "damage", "fake_damage" );`): wait for the shooter's
// hit; coop_qa_zakhit: the attacker's entity number ("-" when none, "w" for a non-player)
zak_waits_for_the_shot()
{
	self endon( "death" );
	self thread zak_fake_damage();
	for ( ;; )
	{
		self waittill( "damage", amount, attacker );
		if ( !isdefined( self.coop_zak_hit ) && !not_the_shooters( attacker ) )
			break;
	}
	self.coop_zak_hit = true;
	self notify( "coop_zak_hit" );
	if ( !isdefined( attacker ) )
		setdvar( "coop_qa_zakhit", "-" );
	else if ( isplayer( attacker ) )
		setdvar( "coop_qa_zakhit", attacker getentitynumber() );
	else
		setdvar( "coop_qa_zakhit", "w" );
}

// the game's scripted hit (fake_damage) counts as the shooter's
zak_fake_damage()
{
	self endon( "death" );
	self endon( "coop_zak_hit" );
	self waittill( "fake_damage" );
	self notify( "damage", 0 );
}

// ---- the rappel out of the hotel ----

living_count()
{
	n = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) )
			n++;
	}
	return n;
}

// sniperescape player_rappel (@replace): one rope per player. The first player to hold Use at the rope takes the level's rope
// (player_rappel_node), the second a second rope of the same kind beside it, on the side away from MacMillan's rope; each
// hooks up on his own rig with the level's view lerp and animation. The game blew the hotel 1.2 s after the (only) rappel; now
// 1.2 s after the last living player has hooked up, and a player who has not hooked up 10 s after the first is hooked up on
// the free rope (the falling floor would kill him).
player_rappel()
{
	player_node = getnode( "player_rappel_node", "targetname" );
	n = 1;
	if ( coop_on() )
		n = 2;
	anchors = [];
	anchors[ 0 ] = player_node;
	if ( n > 1 )
		anchors[ 1 ] = second_rope_anchor( player_node );
	ropes = [];
	glows = [];
	for ( i = 0; i < n; i++ )
	{
		ropes[ i ] = maps\_utility::spawn_anim_model( "player_rope" );
		anchors[ i ] thread maps\_anim::anim_first_frame_solo( ropes[ i ], "rappel_for_player" );
		glows[ i ] = maps\_utility::spawn_anim_model( "player_rope_obj" );
		anchors[ i ] thread maps\_anim::anim_first_frame_solo( glows[ i ], "rappel_for_player" );
		glows[ i ] hide();
	}

	rappel_trigger = getent( "rappel_trigger", "targetname" );
	rappel_trigger common_scripts\utility::trigger_on();
	rappel_trigger.origin = ( 481.4, -10823.2, 1068.9 );
	rappel_trigger sethintstring( &"SNIPERESCAPE_HOLD_1_TO_RAPPEL" );
	for ( i = 0; i < n; i++ )
		glows[ i ] show();

	level.coop_rappel_used = 0;
	level.coop_rappel_done = 0;
	level thread rappel_timeout( rappel_trigger );
	for ( ;; )
	{
		rappel_trigger waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || !isalive( who ) || isdefined( who.coop_rappel ) )
			continue;
		k = level.coop_rappel_used;
		level.coop_rappel_used++;
		who.coop_rappel = true;
		glows[ k ] hide();
		if ( !k )
		{
			thread maps\sniperescape::vision_glow_change();
			common_scripts\utility::flag_set( "player_rappels" );
			level.rappel_buffer = gettime();
			level.timer = gettime();
			level thread rappel_blows_the_hotel();
			level thread rappel_finish();
		}
		who thread rappel_one( anchors[ k ], ropes[ k ], k );
		if ( level.coop_rappel_used >= n || level.coop_rappel_used >= living_count() )
			break;
	}
	rappel_trigger delete();
	for ( i = 0; i < n; i++ )
		glows[ i ] hide();
}

// the second rope's anchor: beside the level's node on the side away from MacMillan's rope (his is 45 units to the right), 36
// or 24 units if the line from the node is clear, else the node itself; coop_qa_rope2: its offset from the node
second_rope_anchor( node )
{
	left = anglestoright( node.angles ) * -1;
	spot = node.origin;
	dist = [];
	dist[ 0 ] = 36;
	dist[ 1 ] = 24;
	for ( i = 0; i < dist.size; i++ )
	{
		from = node.origin + ( 0, 0, 32 );
		if ( bullettracepassed( from, from + left * ( dist[ i ] + 16 ), false, undefined ) )
		{
			spot = node.origin + left * dist[ i ];
			break;
		}
	}
	anchor = spawn( "script_origin", spot );
	anchor.angles = node.angles;
	setdvar( "coop_qa_rope2", int( spot[ 0 ] - node.origin[ 0 ] ) + " " + int( spot[ 1 ] - node.origin[ 1 ] ) + " " + int( spot[ 2 ] - node.origin[ 2 ] ) );
	return anchor;
}

// one player down his rope (the game's player_rappel steps, on this player); coop_qa_serappel<n>: "rope<k>", then "down"
rappel_one( anchor, rope, k )
{
	self.coop_rappelling = true;
	setdvar( "coop_qa_serappel" + self getentitynumber(), "rope" + k );
	self thread maps\sniperescape_code::take_weapons();
	model = maps\_utility::spawn_anim_model( "player_rappel" );
	model hide();
	anchor maps\_anim::anim_first_frame_solo( model, "rappel" );
	model maps\_coop_common::lerp_view_to_tag( self, "tag_player", 0.5, 0.9, 5, 5, 45, 0 );
	anchor thread maps\_anim::anim_single_solo( model, "rappel" );
	anchor thread maps\_anim::anim_single_solo( rope, "rappel_for_player" );
	anchor waittill( "rappel" );
	self unlink();
	model delete();
	self.coop_rappelling = undefined;
	self maps\sniperescape_code::give_back_weapons();
	level.coop_rappel_done++;
	setdvar( "coop_qa_serappel" + self getentitynumber(), "down" );
}

// a living player who has not hooked up 10 s after the first is hooked up (sent through the trigger)
rappel_timeout( trigger )
{
	trigger endon( "death" );
	while ( !level.coop_rappel_used )
		wait 0.05;
	for ( t = 0; t < 10 && level.coop_rappel_used < living_count(); t += 0.25 )
		wait 0.25;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !isdefined( p.coop_rappel ) && isdefined( trigger ) )
		{
			setdvar( "coop_qa_serappel_timeout", p getentitynumber() );
			trigger notify( "trigger", p );
			return;
		}
	}
}

// the game: apartment_explosion 1.2 s after the rappel; now after the last living player has hooked up
rappel_blows_the_hotel()
{
	while ( level.coop_rappel_used < living_count() )
		wait 0.05;
	wait 1.2;
	common_scripts\utility::flag_set( "apartment_explosion" );
}

// the game's steps after the rappel (save allowed, objective done, the heli moves on 1.5 s later), once every player is down
rappel_finish()
{
	while ( level.coop_rappel_used < living_count() || level.coop_rappel_done < level.coop_rappel_used )
		wait 0.05;
	common_scripts\utility::flag_set( "can_save" );
	maps\_utility::objective_complete( maps\sniperescape_wounding::getobj( "hotel" ) );
	wait 1.5;
	common_scripts\utility::flag_set( "heli_moves_on" );
}

// sniperescape_exchange deathtouch (@replace): the falling floor hurts every living player who touches it, not only player 1;
// in co-op a player on his rope is spared (the hotel now waits for the last player's rappel, so the first is lower down)
deathtouch()
{
	if ( !living_count() )
		return;
	for ( i = 0; i < 60; i++ )
	{
		for ( j = 0; j < level.players.size; j++ )
		{
			p = level.players[ j ];
			if ( !isalive( p ) || ( coop_on() && isdefined( p.coop_rappelling ) ) || !( p istouching( self ) ) )
				continue;
			radiusdamage( p.origin, 16, 35, 35, p );
			if ( p.health <= 1 )
			{
				p enableHealthShield( false );
				p unlink();
			}
		}
		wait( 0.05 );
	}
}

// ---- carrying MacMillan ----
//
// The game ran the pick-up, the carry and the put-down on level.player, and the drop trigger (moved onto the player each frame)
// ended the carry on anybody's Use. Now the player who holds Use on MacMillan carries him (level.coop_carrier): his weapons,
// stance, speed, rig, carry icon and "put down" prompt; only his Use puts MacMillan down; the other player keeps his weapons and
// covers him. To swap, the carrier puts MacMillan down and the other picks him up. A carrier who goes down drops MacMillan where
// he lies.

// the player carrying MacMillan (or about to), else player 1
carrier()
{
	if ( isdefined( level.coop_carrier ) && isalive( level.coop_carrier ) )
		return level.coop_carrier;
	return level.player;
}

carrier_origin()
{
	c = carrier();
	return c.origin;
}

is_down( p )
{
	return isdefined( p.coop_isdown );
}

// the distance from org to the nearest living player
nearest_dist( org )
{
	best = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !isalive( level.players[ i ] ) )
			continue;
		d = distance( level.players[ i ].origin, org );
		if ( !isdefined( best ) || d < best )
			best = d;
	}
	if ( !isdefined( best ) )
		return 0;
	return best;
}

// the game's room test (price_should_be_useable) for one player: nothing over his head up to standing height
has_stand_room( p )
{
	org = PlayerPhysicsTrace( p.origin + ( 0, 0, 60 ), p.origin + ( 0, 0, 2 ) );
	return maps\sniperescape_code::int_vec_compare( org, p.origin + ( 0, 0, 2 ) );
}

// sniperescape_code price_should_be_useable (@replace): usable while a living, standing player has room to stand up with him
price_should_be_useable()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !is_down( p ) && has_stand_room( p ) )
			return common_scripts\utility::flag( "can_manage_price" );
	}
	return false;
}

// sniperescape_code price_decides_if_he_can_be_picked_up (@replace): the player who used MacMillan carries him (not a downed
// one, not one a dog is mauling, not one without room); coop_qa_secarrier: his entity number
price_decides_if_he_can_be_picked_up()
{
	level.price endon( "death" );
	next_dialogue = 0;
	user = undefined;
	for ( ;; )
	{
		level.price waittill( "trigger", user );
		if ( !isdefined( user ) )
			user = level.player;
		if ( !isplayer( user ) || !isalive( user ) || is_down( user ) || isdefined( user.attacked_by_dog ) || !has_stand_room( user ) )
		{
			setdvar( "coop_qa_secarrier", "refused" );
			continue;
		}
		if ( common_scripts\utility::flag( "price_wants_apartment_cleared" ) && !common_scripts\utility::flag( "apartment_cleared" ) )
		{
			if ( gettime() > next_dialogue )
			{
				next_dialogue = gettime() + 5000;
				thread maps\sniperescape_code::price_line( "wait_make_sure" );
			}
		}
		break;
	}
	level.coop_carrier = user;
	setdvar( "coop_qa_secarrier", user getentitynumber() );
	user.dogs_dont_instant_kill = true;
	level.price notify( "pickup" );
}

// the carrier's moves while he carries (the game: no crouch, prone, sprint or jump)
carry_moves( on )
{
	self allowCrouch( on );
	self allowProne( on );
	self allowsprint( on );
	self allowjump( on );
}

// the carry icon (the game's stance_carry_icon_enable) on the carrier's screen; the game's disable removes it
carry_icon_on( c )
{
	if ( isdefined( level.stance_carry ) )
		level.stance_carry destroy();
	c coopsetsaveddvar( "hud_showStance", "0" );
	c coophudnext();
	h = newHudElem();
	h.x = 100;
	h.y = 10;
	h setshader( "stance_carry", 64, 64 );
	h.alignX = "left";
	h.alignY = "bottom";
	h.horzAlign = "left";
	h.vertAlign = "bottom";
	h.foreground = true;
	h.alpha = 0;
	h fadeOverTime( 0.5 );
	h.alpha = 1;
	level.stance_carry = h;
}

// sniperescape_code player_carries_price_until_he_drops_him (@replace): the game's steps on the carrier
player_carries_price_until_he_drops_him()
{
	c = carrier();
	level.price notify( "price_stops_aiming" );
	maps\sniperescape_code::set_objective_pos_to_extraction_point( maps\sniperescape_wounding::getobj( "wounded" ) );
	c SetMoveSpeedScale( 0.85 );
	if ( !isalive( level.price ) )
		level waittill( "forever and ever" );

	c thread maps\sniperescape_code::take_weapons();
	c carry_moves( false );
	carrier_picks_up_price( c );
	common_scripts\utility::flag_set( "price_picked_up" );
	common_scripts\utility::flag_set( "carry_me_music_resume" );
	carry_icon_on( c );
	if ( maps\sniperescape_code::sufficient_time_remaining() )
		common_scripts\utility::flag_set( "can_save" );
	if ( !common_scripts\utility::flag( "enter_burnt" ) && !common_scripts\utility::flag( "to_the_pool" ) )
		maps\_utility::autosave_by_name( "on_the_run" );
	carried_body_on( c );
	level.price delete();
	setdvar( "coop_qa_secarry", "carrying_" + c getentitynumber() );

	trigger = getent( "price_drop_trigger", "targetname" );
	if ( coop_on() )
	{
		// the trigger's own prompt would reach whoever stands in it: the prompt is on the carrier's screen instead
		trigger setcursorhint( "HINT_NOICON" );
		trigger sethintstring( "" );
		c thread drop_prompt( trigger );
	}
	else
		trigger sethintstring( &"SNIPERESCAPE_HOLD_1_TO_PUT_CPT_MACMILLAN" );
	quick = carrier_waits_to_drop_price( trigger, c );
	trigger notify( "coop_dropped" );
	trigger.origin = ( 0, 0, -1500 );

	carrier_puts_down_price( c, quick );
	setdvar( "coop_qa_secarry", "down_" + c getentitynumber() );
	if ( !isalive( level.price ) )
	{
		maps\sniperescape_code::price_dies();
		level waittill( "foreverevervever" );
	}
	if ( !is_down( c ) )
		c maps\sniperescape_code::give_back_weapons();
	c SetMoveSpeedScale( 1 );
	c.dogs_dont_instant_kill = undefined;
	level.coop_carrier = undefined;
}

// the "hold Use to put MacMillan down" prompt on the carrier's screen while the drop trigger is on him (a good spot)
drop_prompt( trigger )
{
	trigger endon( "coop_dropped" );
	self coophudnext();
	h = newHudElem();
	h.x = 0;
	h.y = 50;
	h.alignX = "center";
	h.alignY = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.fontScale = 1.4;
	h.hidewheninmenu = true;
	h settext( &"COOP_HINT_PUT_MACMILLAN" );
	h.alpha = 0;
	self thread drop_prompt_end( trigger, h );
	for ( ;; )
	{
		if ( distancesquared( trigger.origin, self.origin ) < 1 )
			h.alpha = 1;
		else
			h.alpha = 0;
		wait 0.05;
	}
}

drop_prompt_end( trigger, h )
{
	trigger waittill( "coop_dropped" );
	h destroy();
}

// sniperescape_code wait_for_player_to_drop_price_func on the carrier: the drop trigger sits on him where the game finds a good
// spot in front of him, and only his Use counts. Returns true when he went down (MacMillan drops where he lies).
carrier_waits_to_drop_price( trigger, c )
{
	level.coop_drop_used = undefined;
	c thread carrier_drop_use( trigger );
	for ( ;; )
	{
		trigger.origin = ( 0, 0, -1500 );
		if ( is_down( c ) || !isalive( c ) )
		{
			// (MacMillan drops at his feet: the game's slide to the drop point would take him to the last good spot, maybe far
			// back, through a wall or on another floor)
			level.price_drop_point = undefined;
			return true;
		}
		if ( isdefined( level.coop_drop_used ) )
			return false;

		eyepos = c geteye();
		angles = c getplayerangles();
		pitch = angles[ 0 ] + 15;
		if ( pitch > 54 )
			pitch = 54;
		if ( pitch < 40 )
			pitch = 40;
		level.pitch = pitch;
		angles = ( pitch, angles[ 1 ], 0 );
		forward = anglestoforward( angles );
		endpos = eyepos + forward * 500;
		trace = bullettrace( eyepos, endpos, true, c );
		p_trace = physicsTrace( eyepos, endpos );
		level.price_trace = p_trace;
		if ( p_trace == trace[ "position" ] && trace[ "position" ][ 2 ] <= c.origin[ 2 ] + 26 && distance( c.origin, p_trace ) <= 100
			&& maps\sniperescape_code::upwards_normal( trace[ "normal" ] ) && maps\sniperescape_code::area_is_clear( p_trace, false ) )
		{
			level.price_drop_point = p_trace;
			trigger.origin = c.origin;
		}
		wait( 0.05 );
	}
}

// the drop trigger's uses: the carrier's only (the game ended on anybody's)
carrier_drop_use( trigger )
{
	trigger endon( "coop_dropped" );
	for ( ;; )
	{
		trigger waittill( "trigger", who );
		if ( isdefined( who ) && who == self )
		{
			level.coop_drop_used = true;
			return;
		}
	}
}

// sniperescape_code player_picks_up_price on the carrier: his rig (shown on his PC only), his view lerp; the first pick-up puts
// him out of the crashing Mi-28's way as the game did, and the other player beside him
carrier_picks_up_price( c )
{
	level notify( "price_stops_thinking" );
	pickup_scene = "wounded_pickup";
	if ( !common_scripts\utility::flag( "first_pickup" ) )
	{
		node = getnode( "price_wounding_node", "targetname" );
		common_scripts\utility::flag_set( "first_pickup" );
		pickup_scene = "crash_pickup";
		level.price setanimtime( level.price maps\_utility::getanim( pickup_scene ), 0 );
		c disableweapons();
		model = maps\_utility::spawn_anim_model( "player_carry" );
		model hide();
		node maps\_anim::anim_first_frame_solo( model, pickup_scene );
		wait( 0.1 );
		dist = distance( model gettagorigin( "tag_player" ), c.origin );
		model maps\_coop_common::lerp_view_to_tag( c, "tag_player", dist * 0.011, 1.0, 0, 0, 0, 0 );
		thread maps\sniperescape_wounding::blocking_fence_falls();
		thread maps\sniperescape_code::price_line( "find_good_spot" );
		node notify( "stop_loop" );
		elements = maps\_utility::make_array( model, level.price );
		model show();
		model coopshowonlyto( c getentitynumber() );
		node maps\_anim::anim_single( elements, pickup_scene );
		thread maps\sniperescape_code::price_talks_as_he_is_picked_up();
		c unlink();
		model delete();
		if ( getdvar( "no_heli_protection" ) == "" )
		{
			safe = ( 3577, -8420, 0.125 );
			c setorigin( safe );
			for ( i = 0; i < level.players.size; i++ )
			{
				p = level.players[ i ];
				if ( p == c || !isalive( p ) )
					continue;
				spot = coopspotnear( safe, 0 );
				if ( isdefined( spot ) )
					p setorigin( spot );
			}
		}
		return;
	}
	thread maps\sniperescape_code::price_talks_as_he_is_picked_up();

	org = spawn( "script_origin", ( 0, 0, 0 ) );
	org.origin = level.price.origin;
	org.angles = level.price.angles;
	org maps\sniperescape_code::drop_to_floor();
	level.price notify( "stop_loop" );
	model = maps\_utility::spawn_anim_model( "player_carry" );
	model hide();
	org thread maps\_anim::anim_loop_solo( level.price, "pickup_idle", undefined, "stop_idle" );
	org maps\_anim::anim_first_frame_solo( model, pickup_scene );
	wait( 0.1 );
	tag_player_origin = model getTagOrigin( "tag_player" );
	trace = bullettrace( tag_player_origin + ( 0, 0, 32 ), tag_player_origin, false, undefined );
	if ( trace[ "fraction" ] < 1 )
	{
		org.origin += trace[ "position" ] - tag_player_origin;
		model maps\_anim::set_start_pos( pickup_scene, org.origin, org.angles );
	}
	model maps\_coop_common::lerp_view_to_tag_and_hit_geo( c, "tag_player", 0.4, 1.0, 0, 0, 0, 0 );
	original_player_org = c.origin;
	dif = c.origin - model gettagorigin( "tag_player" );
	model.origin += dif;
	org.origin += dif;
	c playerlinkto( model, "tag_player", 0.5, 1.0, 0, 0, 0, 0 );
	model show();
	model coopshowonlyto( c getentitynumber() );
	org notify( "stop_idle" );
	elements = maps\_utility::make_array( model, level.price );
	org thread maps\_anim::anim_single( elements, pickup_scene );
	wait( 2.0 );
	org notify( pickup_scene );
	trace = bullettrace( c.origin + ( 0, 0, 32 ), c.origin, false, undefined );
	if ( trace[ "fraction" ] < 1 )
	{
		model moveto( model.origin + ( trace[ "position" ] - c.origin ), 0.1 );
		wait( 0.1 );
	}
	c unlink();
	org delete();
	model delete();
	c setorigin( original_player_org );
}

// sniperescape_code player_puts_down_price on the carrier; quick (he went down): MacMillan is put on the floor where he lies,
// without the scene
carrier_puts_down_price( c, quick )
{
	carried_body_off();
	org = spawn( "script_origin", ( 0, 0, 0 ) );
	org.origin = c.origin;
	org.angles = ( 0, c.angles[ 1 ], 0 );
	org maps\sniperescape_code::drop_to_floor();
	price_spawner = getent( "price_spawner", "targetname" );
	price_spawner.animname = "price";
	price_spawner maps\_anim::set_start_pos( "wounded_putdown", org.origin, org.angles );
	price_spawner.count = 1;

	if ( quick )
	{
		price_spawner.origin = org.origin;
		price_spawner.angles = org.angles;
		level.price = price_spawner stalingradspawn();
		maps\_utility::spawn_failed( level.price );
		level.price.animname = "price";
		level.price thread maps\sniperescape_code::wounded_setup();
		// a downed carrier keeps the last stand's limits (_coop get_up gives stand, prone, jump and sprint back)
		if ( !is_down( c ) )
			c carry_moves( true );
		org delete();
	}
	else
	{
		model = maps\_utility::spawn_anim_model( "player_carry" );
		model hide();
		org maps\_anim::anim_first_frame_solo( model, "wounded_putdown" );
		wait( 0.1 );
		tag_player_origin = model getTagOrigin( "tag_player" );
		trace = bullettrace( tag_player_origin + ( 0, 0, 32 ), tag_player_origin, false, undefined );
		if ( trace[ "fraction" ] < 1 )
		{
			org.origin += trace[ "position" ] - tag_player_origin;
			model maps\_anim::set_start_pos( "wounded_putdown", org.origin, org.angles );
			price_spawner maps\_anim::set_start_pos( "wounded_putdown", org.origin, org.angles );
		}
		model maps\_coop_common::lerp_view_to_tag_and_hit_geo( c, "tag_player", 0.25, 1.0, 0, 0, 0, 0 );
		model show();
		model coopshowonlyto( c getentitynumber() );
		original_player_org = c.origin;
		level.price = price_spawner stalingradspawn();
		maps\_utility::spawn_failed( level.price );
		level.price.animname = "price";
		level.price thread maps\sniperescape_code::wounded_setup();
		elements = [];
		elements[ 0 ] = model;
		elements[ 1 ] = level.price;
		thread maps\sniperescape_code::price_talks_as_he_is_picked_up( true );
		c playerlinkto( model, "tag_player", 0.5, 1.0, 0, 0, 0, 0 );
		org maps\_anim::anim_single( elements, "wounded_putdown" );
		c unlink();
		org delete();
		model delete();
		if ( !is_down( c ) ) // (shot down in the put-down: the last stand's limits stay, as on the quick way)
			c carry_moves( true );
		c setorigin( original_player_org );
	}

	if ( common_scripts\utility::flag( "to_the_pool" ) && maps\sniperescape_code::sufficient_time_remaining() )
		common_scripts\utility::flag_set( "can_save" );
	else
		common_scripts\utility::flag_clear( "can_save" );
	if ( common_scripts\utility::flag( "enter_burnt" ) && !common_scripts\utility::flag( "to_the_pool" ) )
		level.price.ignoreme = true;
	common_scripts\utility::flag_clear( "price_picked_up" );
	maps\_hud_util::stance_carry_icon_disable();
	level notify( "price_dropped" );
	thread maps\sniperescape_code::price_asks_to_be_picked_up_when_its_safe();
}

#using_animtree( "generic_human" );
// MacMillan on the carrier for the other player's PC (the game deletes him while he is carried; the carrier sees nothing of
// him either): a model with his look and attachments (not his rifle) playing the game's unused third-person carry loop
// (sniperescape_anim: scr_anim[ "price" ][ "wounded_carry" ], %sniper_escape_price_walk) on the carrier's body (_coop's body
// for the other PC, level.coop_bodies), shown only to the other player: he leans on the carrier and hobbles while the carrier
// moves, the pose held while he stands (the game has no third-person carry over the shoulders). coop_qa_secarried: "<entity>
// on <carrier>".
carried_body_on( c )
{
	carried_body_off();
	if ( !coop_on() || !isdefined( level.coop_bodies ) || !isdefined( level.coop_bodies[ c.coop_index ] ) || !isalive( level.price ) )
		return;
	body = level.coop_bodies[ c.coop_index ];
	m = spawn( "script_model", body.origin );
	m setmodel( level.price.model );
	m useanimtree( #animtree );
	count = level.price getattachsize();
	for ( k = 0; k < count; k++ )
	{
		tag = level.price getattachtagname( k );
		if ( tag == "tag_weapon_right" || tag == "tag_weapon_left" || tag == "tag_inhand" )
			continue;
		m attach( level.price getattachmodelname( k ), tag );
	}
	m notsolid();
	m thread keep_shown_to( partner_of( c ) getentitynumber() );
	// an anchor on the body carries the offset (QA can move it)
	anchor = spawn( "script_model", body.origin );
	anchor setmodel( "tag_origin" );
	anchor linkto( body, "tag_origin", carried_offset(), ( 0, 0, 0 ) );
	m.coop_anchor = anchor;
	m linkto( anchor, "tag_origin", ( 0, 0, 0 ), ( 0, 0, 0 ) );
	m thread carried_loop( c );
	level.coop_carried_body = m;
	setdvar( "coop_qa_secarried", m getentitynumber() + " on " + c getentitynumber() );
}

// QA: coop_qa_secarryoff "<forward> <right> <up>" moves the model on the carrier's body
carried_offset()
{
	if ( getdvar( "coop_qa_secarryoff" ) == "" )
		return ( 0, 0, 0 );
	w = strtok( getdvar( "coop_qa_secarryoff" ), " " );
	return ( int( w[ 0 ] ), int( w[ 1 ] ) * -1, int( w[ 2 ] ) );
}

// the walk loop in place (setanim plays no root motion on a script model), at rate 1 while the carrier c moves (over 20
// units a second), held while he stands
carried_loop( c )
{
	self endon( "death" );
	walk = level.scr_anim[ "price" ][ "wounded_carry" ][ 0 ];
	self setanim( walk, 1, 0, 0 );
	rate = 0;
	last = c.origin;
	for ( ;; )
	{
		wait 0.05;
		if ( !isdefined( c ) )
			return;
		r = 0;
		if ( distancesquared( c.origin, last ) > 1 )
			r = 1;
		last = c.origin;
		if ( r != rate )
		{
			self setanim( walk, 1, 0.2, r );
			rate = r;
		}
	}
}

carried_body_off()
{
	if ( isdefined( level.coop_carried_body ) )
	{
		level.coop_carried_body.coop_anchor delete();
		level.coop_carried_body delete();
	}
	level.coop_carried_body = undefined;
}

// coopshowonlyto again every 0.25 s (as _coop_armada's doubles)
keep_shown_to( n )
{
	self endon( "death" );
	for ( ;; )
	{
		self coopshowonlyto( n );
		wait 0.25;
	}
}

// ---- the fairground ----

// the first living player touching trig
toucher( trig )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && p istouching( trig ) )
			return p;
	}
	return undefined;
}

// sniperescape_wounding check_for_price (@replace): entering the fairground without MacMillan fails the mission. In co-op the
// other player may still be with him: it fails when MacMillan lies on the ground and nobody is within the game's leave distance
// (1500, price_dies_if_player_goes_too_far), checked until he is picked up.
check_for_price()
{
	ai = level.deathflags[ "fair_snipers_died" ][ "ai" ];
	common_scripts\utility::array_thread( ai, maps\_utility::set_default_pathenemy_settings );
	// the game's developer builds skip the check for developer start points (fair, fair_battle, seaknight set the flag)
	if ( !maps\_utility::is_default_start() )
		return;
	if ( !isalive( level.price ) )
		return;
	price_left_check();
}

// the failure of check_for_price; in co-op once MacMillan lies on the ground with nobody within 1500 units, checked each second
// while he is alive (QA: coop_qa_se "faircheck <n>" starts it in a developer start)
price_left_check()
{
	if ( coop_on() )
	{
		while ( isalive( level.price ) )
		{
			if ( nearest_dist( level.price.origin ) > 1500 )
				break;
			wait 1;
		}
		if ( !isalive( level.price ) )
			return;
	}
	setdvar( "ui_deadquote", &"SNIPERESCAPE_YOU_LEFT_YOUR_SPOTTER" );
	maps\_utility::missionFailedWrapper();
}

// claymores a player still holds (the game's getPlayerClaymores, for one player)
player_claymores( p )
{
	return player_clip( p, "claymore" );
}

// C4 a player still holds (the game's getPlayerC4, for one player)
player_c4( p )
{
	return player_clip( p, "c4" );
}

player_clip( p, weapon )
{
	weapons = p getweaponslist();
	for ( i = 0; i < weapons.size; i++ )
	{
		if ( weapons[ i ] == weapon )
		{
			n = p getWeaponAmmoClip( weapon );
			if ( n > 0 )
				return n;
			return 0;
		}
	}
	return 0;
}

// the most claymores one living player holds (MacMillan's "take the rest of my claymores" line: under 9)
most_claymores()
{
	n = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && player_claymores( level.players[ i ] ) > n )
			n = player_claymores( level.players[ i ] );
	}
	return n;
}

// the fair's claymore / C4 hints (sniperescape.gsc fairgrounds_after_prep, text patch). The game showed the claymore hint the
// first time (a dvar remembered it over checkpoint loads) and the C4 hint after a load, both judged by player 1's ammo, on every
// screen. In co-op the dvar is not used (a value left from an earlier game on one PC would split the PCs' scripts): each
// player gets the hint for what he carries, on his screen: claymores, else C4; MacMillan's claymore line as the game's first
// time. coop_qa_sehint: "<player 1's hint> <player 2's>" (claymore, c4 or none).
fair_hints()
{
	if ( !coop_on() )
		return;
	// QA (set on both PCs): coop_qa_senoclay "<n>" takes player n's claymores first (his hint is then the C4 one)
	if ( getdvar( "coop_qa_senoclay" ) != "" && int( getdvar( "coop_qa_senoclay" ) ) < level.players.size )
		level.players[ int( getdvar( "coop_qa_senoclay" ) ) ] setweaponammoclip( "claymore", 0 );
	n = most_claymores();
	if ( n )
	{
		if ( n < 9 )
			thread maps\sniperescape_code::price_line( "take_my_claymores" );
		else
			thread maps\sniperescape_code::price_line( "use_claymores" );
	}
	kinds = "";
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		kind = "none";
		if ( isalive( p ) && player_claymores( p ) > 0 )
		{
			kind = "claymore";
			p thread hint_print_for( level.trigger_hint_string[ "claymore_plant" ], ::claymore_hint_done );
		}
		else if ( isalive( p ) && player_c4( p ) > 0 )
		{
			kind = "c4";
			p thread c4_hint_for();
		}
		if ( i )
			kinds += " ";
		kinds += kind;
	}
	setdvar( "coop_qa_sehint", kinds );
	if ( n )
		wait( 4 );
}

// sniperescape_code c4_hint on one player: the C4 hint until he takes his C4 out, then the throw hint if he holds it unthrown
c4_hint_for()
{
	n = player_c4( self );
	if ( !n )
		return;
	self hint_print_for( level.trigger_hint_string[ "c4" ], ::c4_hint_done );
	wait( 1.5 );
	self.coop_c4_count = player_c4( self );
	if ( self.coop_c4_count == n && self getcurrentweapon() == "c4" && isdefined( level.trigger_hint_string[ "c4_throw" ] ) )
		self hint_print_for( level.trigger_hint_string[ "c4_throw" ], ::c4_throw_hint_done );
}

// the game's should_break_claymores / should_break_c4 / should_break_c4_throw for the player they are called on
claymore_hint_done()
{
	if ( player_claymores( self ) <= 0 || common_scripts\utility::flag( "beacon_placed" ) )
		return true;
	return self getcurrentweapon() == "claymore";
}

c4_hint_done()
{
	if ( player_c4( self ) <= 0 || common_scripts\utility::flag( "beacon_placed" ) )
		return true;
	return self getcurrentweapon() == "c4";
}

c4_throw_hint_done()
{
	if ( player_c4( self ) < self.coop_c4_count || common_scripts\utility::flag( "beacon_placed" ) )
		return true;
	return self getcurrentweapon() != "c4";
}

where_is_he_done()
{
	return common_scripts\utility::flag( "price_picked_up" );
}

// the game's HintPrint (the flashing hint above the middle of the screen) on this player's screen only, until self
// [[ breakfunc ]]() is true; one at a time per player. coop_qa_sehint<n>: "on", then "off".
hint_print_for( text, breakfunc )
{
	if ( !isdefined( text ) || self [[ breakfunc ]]() )
		return;
	while ( isdefined( self.coop_hint_on ) )
		wait 0.05;
	self.coop_hint_on = true;
	setdvar( "coop_qa_sehint" + self getentitynumber(), "on" );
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
	h settext( text );
	h.alpha = 0;
	h fadeovertime( 1 );
	h.alpha = 0.95;
	wait 1;
	for ( ;; )
	{
		h fadeovertime( 0.75 );
		h.alpha = 0.4;
		if ( self hint_wait( breakfunc ) )
			break;
		h fadeovertime( 0.75 );
		h.alpha = 0.95;
		if ( self hint_wait( breakfunc ) )
			break;
	}
	h destroy();
	self.coop_hint_on = undefined;
	setdvar( "coop_qa_sehint" + self getentitynumber(), "off" );
}

// 0.75 s, or less once self [[ breakfunc ]]() is true (its result)
hint_wait( breakfunc )
{
	for ( i = 0; i < 15; i++ )
	{
		if ( self [[ breakfunc ]]() )
			return true;
		wait 0.05;
	}
	return self [[ breakfunc ]]();
}

all_claymores()
{
	n = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) )
			n += player_claymores( level.players[ i ] );
	}
	return n;
}

// every living player prone with his claymores placed
all_prone_and_placed()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && ( p getstance() != "prone" || player_claymores( p ) > 0 ) )
			return false;
	}
	return true;
}

// sniperescape_wounding wait_for_player_to_place_claymores (@replace): the game waited for player 1 prone with his claymores
// placed (30 s, more for each one placed); now for every living player, the claymores counted together. coop_qa_seclaywait:
// "<seconds waited>"
wait_for_player_to_place_claymores()
{
	setdvar( "coop_qa_seclaywait", "waiting" );
	start = gettime();
	claymore_wait();
	setdvar( "coop_qa_seclaywait", int( ( gettime() - start ) / 1000 ) );
}

claymore_wait()
{
	bonus = 0;
	old = all_claymores();
	for ( i = 0; i < 30; i++ )
	{
		now = all_claymores();
		if ( now < old )
			bonus += 3.5;
		old = now;
		if ( all_prone_and_placed() )
			return;
		maps\sniperescape_wounding::go_prone_line_check();
		wait( 1 );
	}
	for ( i = 0; i < bonus; i++ )
	{
		if ( all_prone_and_placed() )
			return;
		maps\sniperescape_wounding::go_prone_line_check();
		wait( 1 );
	}
}

// sniperescape_code fairground_player_visibility (@replace): how far the fair's AI see each player, by his own stance
fairground_player_visibility()
{
	old = [];
	for ( i = 0; i < level.players.size; i++ )
		old[ i ] = level.players[ i ].maxvisibledist;
	for ( ;; )
	{
		if ( common_scripts\utility::flag( "fairbattle_detected" ) )
			break;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			stance = p getstance();
			if ( stance == "stand" )
				p.maxvisibledist = 1800;
			if ( stance == "crouch" )
				p.maxvisibledist = 700;
			if ( stance == "prone" )
				p.maxvisibledist = 128;
		}
		wait( 0.5 );
	}
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ].maxvisibledist = old[ i ];
}

// sniperescape_code fairground_guy_modify_attack_based_on_player (@replace): a fair guy holds fire unless a player is close or
// in his sight, each player by his own stance (the game: player 1 only)
fairground_guy_modify_attack_based_on_player()
{
	self endon( "death" );
	for ( ;; )
	{
		self maps\sniperescape_code::fairguy_cant_fight();
		all_far = true;
		near = false;
		seen = false;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isalive( p ) )
				continue;
			can_see_dist = 200;
			must_hide_dist = 256;
			must_nothide_dist = 128;
			if ( p getstance() != "prone" )
			{
				can_see_dist = 750;
				must_hide_dist = 900;
				must_nothide_dist = 600;
			}
			d = distance( self.origin, p.origin );
			if ( d <= must_hide_dist )
				all_far = false;
			if ( d < must_nothide_dist )
				near = true;
			else if ( d < can_see_dist && self cansee( p ) )
				seen = true;
		}
		if ( all_far )
		{
			wait( 5 );
			continue;
		}
		if ( near )
		{
			self maps\sniperescape_code::fairguy_can_fight();
			wait( 1 );
			continue;
		}
		if ( seen )
		{
			self maps\sniperescape_code::fairguy_can_fight();
			wait( 5 );
			continue;
		}
		wait( 1 );
	}
}

// sniperescape_code enemy_accuracy_assignment (@replace): an enemy near a player shoots well, one a player looks at a little,
// the rest badly (the game: player 1's distance and view only)
enemy_accuracy_assignment()
{
	level.last_callout_direction = "";
	level.next_enemy_call_out = 0;
	level endon( "stop_adjusting_enemy_accuracy" );
	level.callout_near_dist = 250;
	for ( ;; )
	{
		wait( 0.05 );
		ai = getaiarray( "axis" );
		forwards = [];
		for ( j = 0; j < level.players.size; j++ )
			forwards[ j ] = anglesToForward( level.players[ j ] GetPlayerAngles() );
		for ( i = 0; i < ai.size; i++ )
		{
			guy = ai[ i ];
			close = false;
			looked = false;
			best = -1;
			for ( j = 0; j < level.players.size; j++ )
			{
				p = level.players[ j ];
				if ( !isalive( p ) )
					continue;
				if ( distance( p.origin, guy.origin ) < 500 )
					close = true;
				dot = vectorDot( forwards[ j ], vectorNormalize( guy.origin - p.origin ) );
				if ( dot > best )
					best = dot;
				if ( dot > 0.8 )
					looked = true;
			}
			if ( close )
			{
				guy.baseaccuracy = 1;
				continue;
			}
			guy.dot = best;
			if ( looked )
				guy.baseAccuracy = 0.7;
			else
			{
				guy.baseAccuracy = 0.2;
				guy.threatbias = 0;
			}
		}
	}
}

// sniperescape_wounding bus_grenade_think (@replace): grenades thrown at the player hiding at the bus (the game: player 1)
bus_grenade_think()
{
	targs = common_scripts\utility::getstructarray( self.target, "targetname" );
	for ( ;; )
	{
		self waittill( "trigger" );
		wait( 4 );
		if ( !common_scripts\utility::flag( "kill_heli_attacks" ) )
			continue;
		for ( ;; )
		{
			p = toucher( self );
			if ( !isdefined( p ) )
				break;
			new_targs = maps\_utility::get_array_of_closest( p.origin, targs );
			new_targs = maps\sniperescape_wounding::remove_can_sighttrace( p.origin, new_targs );
			if ( !new_targs.size )
			{
				wait( 0.5 );
				continue;
			}
			rand_spots = [];
			for ( i = 0; i < 3; i++ )
			{
				if ( i >= new_targs.size )
					break;
				rand_spots[ rand_spots.size ] = new_targs[ i ];
			}
			spot = maps\_utility::random( rand_spots );
			spot maps\sniperescape_wounding::spot_launches_grenade();
			setdvar( "coop_qa_busgren", "p" + p getentitynumber() ); // QA trace
			wait( randomfloat( 1.0, 2.0 ) );
		}
	}
}

// sniperescape_wounding fair_grenade_trigger_think (@replace): grenades for the player hiding in the trigger too long (the
// game: player 1)
fair_grenade_trigger_think()
{
	targs = common_scripts\utility::getstructarray( self.target, "targetname" );
	safety_times = [];
	safety_times[ 0 ] = 25;
	safety_times[ 1 ] = 20;
	safety_times[ 2 ] = 15;
	safety_times[ 3 ] = 15;
	safety_elapsed = 0;
	for ( ;; )
	{
		p = toucher( self );
		if ( !isdefined( p ) )
		{
			self waittill( "trigger" );
			p = toucher( self );
			if ( !isdefined( p ) )
			{
				wait( 0.05 );
				continue;
			}
		}
		ai = getaiarray( "axis" );
		if ( !ai.size )
		{
			wait( 1 );
			continue;
		}
		guy = maps\_utility::getClosest( p.origin, ai );
		setdvar( "coop_qa_fairnear", ai.size + "_" + int( distance( guy.origin, p.origin ) ) + "_" + safety_elapsed ); // QA trace
		if ( distance( guy.origin, p.origin ) > 1500 )
		{
			wait( 1 );
			continue;
		}
		if ( safety_elapsed < safety_times[ level.gameskill ] )
		{
			safety_elapsed++;
			wait( 1 );
			continue;
		}
		spot = maps\_utility::random( targs );
		spot maps\sniperescape_wounding::spot_launches_grenade();
		setdvar( "coop_qa_fairgren", "p" + p getentitynumber() ); // QA trace
		wait( randomfloat( 5.0, 7.0 ) );
	}
}

// ---- the Sea Knight ----

// sniperescape_wounding player_boards_seaknight (@replace): the carrier brings MacMillan to the ramp and plays the put-down
// (his rig on his PC only) as the game did with player 1; "where's MacMillan" when a player reaches the ramp without him. The
// other player takes a bench seat (escort_boards).
player_boards_seaknight( seaknight, trigger )
{
	asked_for_macmillan = false;
	c = undefined;
	for ( ;; )
	{
		if ( isalive( level.price ) )
			objective_position( maps\sniperescape_wounding::getobj( "seaknight" ), level.price.origin );
		else
			objective_position( maps\sniperescape_wounding::getobj( "seaknight" ), trigger.origin );
		wait( 0.05 );

		at_ramp = undefined;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && distance( p.origin, trigger.origin ) < trigger.radius )
				at_ramp = p;
		}
		if ( !isdefined( at_ramp ) )
			continue;
		if ( !isalive( level.price ) )
		{
			c = carrier();
			if ( distance( c.origin, trigger.origin ) < trigger.radius )
				break;
			continue;
		}
		if ( !asked_for_macmillan )
		{
			thread maps\sniperescape_code::price_line( "where_is_he" );
			asked_for_macmillan = true;
			at_ramp thread where_is_he_hint();
		}
	}
	if ( common_scripts\utility::flag( "seaknight_leaves" ) )
		return;

	thread player_cant_die();
	common_scripts\utility::flag_set( "player_made_it_to_seaknight" );
	setdvar( "coop_qa_seboard", "carrier " + c getentitynumber() );
	carried_body_off();
	maps\_hud_util::stance_carry_icon_disable();
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != c )
			level.players[ i ] thread escort_boards( seaknight, i );
	}

	c disableweapons();
	ePlayerview = maps\_utility::spawn_anim_model( "player_carry" );
	ePlayerview hide();
	seaknight maps\_anim::anim_first_frame_solo( ePlayerview, "wounded_seaknight_putdown", "tag_detach" );
	ePlayerview linkto( seaknight, "tag_detach" );
	level.coop_seaknight_view = ePlayerview;
	ePlayerview maps\_coop_common::lerp_view_to_tag( c, "tag_player", 0.5, 0.9, 35, 35, 45, 0 );

	price_spawner = getent( "price_spawner", "targetname" );
	price_spawner.animname = "price";
	price_spawner.origin = c.origin;
	price_spawner.count = 1;
	level.price = price_spawner stalingradspawn();
	maps\_utility::spawn_failed( level.price );
	level.price.animname = "price";
	guys = [];
	guys[ 0 ] = ePlayerview;
	guys[ 1 ] = level.price;

	maps\_utility::add_global_spawn_function( "axis", maps\sniperescape_wounding::no_accuracy );
	ai = getaiarray( "axis" );
	common_scripts\utility::array_thread( ai, maps\sniperescape_wounding::no_accuracy );

	seaknight maps\_anim::anim_single( guys, "wounded_seaknight_putdown", "tag_detach" );
	level.coop_seaknight_seated = true;
	level.price delete();
	c enableweapons();
	c playerlinktodelta( ePlayerview, "tag_player", 1, 20, 45, 5, 25 );
	setdvar( "coop_qa_seboard", "seated " + c getentitynumber() );
}

// the game's "where is he?" hint (2 s after the crew chief's line) on the screen of the player who came to the ramp alone
where_is_he_hint()
{
	wait 2;
	self hint_print_for( level.trigger_hint_string[ "where_is_he" ], ::where_is_he_done );
}

// the other player's bench seat: when he reaches the ramp, or when the Sea Knight takes off wherever he is. Across the cabin from
// the carrier's seat and 56 units deeper (airlift's bench, the same CH-46 cabin: maps/_coop_airlift.gsc bench_ride).
// QA: coop_qa_benchoff "<forward> <right> <up>" from the carrier's seat tag; coop_qa_bench<n> "<how>_<fwd>_<right>_<up> carrier
// <fwd> <right> <up>" (the Sea Knight's frame).
escort_boards( seaknight, index )
{
	self endon( "death" );
	how = "ramp";
	for ( ;; )
	{
		if ( common_scripts\utility::flag( "seaknight_leaves" ) )
		{
			how = "takeoff";
			break;
		}
		if ( isdefined( level.coop_seaknight_view ) && distance( self.origin, seaknight gettagorigin( "tag_door_rear" ) ) < 96 )
			break;
		wait 0.05;
	}
	// the carrier's seat, once his put-down has ended (its first frame stands on the ramp, lower and wider than the bench:
	// a seat taken from it hung outside, under the hull, after the take-off, run seb7)
	while ( !isdefined( level.coop_seaknight_seated ) )
		wait 0.05;
	base = level.coop_seaknight_view gettagorigin( "tag_player" );
	baseAngles = level.coop_seaknight_view gettagangles( "tag_player" );
	fwd = anglestoforward( ( 0, seaknight.angles[ 1 ], 0 ) );
	right = anglestoright( ( 0, seaknight.angles[ 1 ], 0 ) );
	if ( getdvar( "coop_qa_benchoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_benchoff" ), " " );
		spot = base + fwd * int( w[ 0 ] ) + right * int( w[ 1 ] ) + ( 0, 0, int( w[ 2 ] ) );
	}
	else
	{
		r = vectordot( base - seaknight.origin, right );
		if ( r >= 16 || r <= -16 )
			spot = base - right * ( 2 * r ) + fwd * 56;
		else
			spot = base + right * 48 + fwd * 56;
	}
	anchor = spawn( "script_model", spot );
	anchor setmodel( "tag_origin" );
	anchor.angles = ( 0, baseAngles[ 1 ], 0 );
	// the take-off is an animation (sniperescape.gsc: seaknight_node anim_single_solo( seaknight, "take_off" )): the hull's
	// tags fly, the entity's origin does not follow them; the carrier's rig is on tag_detach, the seat goes there too (run seb8)
	anchor linkto( seaknight, "tag_detach" );
	self.coop_cabin = anchor;
	self EnableInvulnerability();
	if ( distance( self.origin, spot ) < 600 )
		anchor maps\_coop_common::lerp_view_to_tag( self, "tag_origin", 1, 1, 20, 45, 5, 25 );
	else
		self setorigin( spot );
	self playerlinktodelta( anchor, "tag_origin", 1, 20, 45, 5, 25 );
	setdvar( "coop_qa_bench" + self getentitynumber(), how + "_" + int( vectordot( spot - seaknight.origin, fwd ) ) + "_" + int( vectordot( spot - seaknight.origin, right ) ) + "_" + int( spot[ 2 ] - seaknight.origin[ 2 ] ) + " carrier " + int( vectordot( base - seaknight.origin, fwd ) ) + " " + int( vectordot( base - seaknight.origin, right ) ) + " " + int( base[ 2 ] - seaknight.origin[ 2 ] ) );
}

// sniperescape_wounding player_cant_die (@replace): every player is safe once MacMillan is at the Sea Knight (the game: player 1)
player_cant_die()
{
	maps\_utility::arcadeMode_stop_timer();
	for ( ;; )
	{
		setsaveddvar( "player_deathinvulnerabletime", "70000" );
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isalive( p ) )
				continue;
			p EnableInvulnerability();
			p.attackeraccuracy = 0;
		}
		wait( 0.05 );
	}
}

// ---- the Mi-28 crash ----

// sniperescape_wounding kill_player_on_touch (@replace): the crashing Mi-28's blades and body kill every player they touch
// (the game: player 1 only, until he died)
kill_player_on_touch( clip )
{
	clip endon( "death" );
	for ( ;; )
	{
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && clip istouching( p ) )
				p kill_now();
		}
		if ( !living_count() )
			return;
		wait( 0.05 );
	}
}

// the game's kill: health shield off, four times the damage of its die()
kill_now()
{
	self enableHealthShield( false );
	for ( i = 0; i < 4; i++ )
		self dodamage( self.health + 150, ( 0, 0, 0 ) );
}

// sniperescape_wounding final_heli_clip (@replace): the wreck's final clip kills every player inside it when it turns solid
final_heli_clip()
{
	self notsolid();
	common_scripts\utility::flag_wait( "heli_comes_to_rest" );
	level.price_heli.clip delete();
	self solid();
	inside = [];
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] istouching( self ) )
			inside[ inside.size ] = level.players[ i ];
	}
	if ( !inside.size )
		return;
	for ( ;; )
	{
		for ( i = 0; i < inside.size; i++ )
		{
			// (while he is in it and up: a downed one put back beside the other is out of it; before, he was killed wherever he stood)
			if ( isalive( inside[ i ] ) && !isdefined( inside[ i ].coop_isdown ) && inside[ i ] istouching( self ) )
				inside[ i ] kill_now();
		}
		wait( 0.05 );
	}
}

// sniperescape_wounding heli_shot_down_detection (@replace): the Mi-28 goes down after 36 frames of aim at it (the game's
// player_looking_at, 0.995) by either player who is up, a frame counted once (the game: player 1's aim only; player 2 shooting
// at it alone let it kill MacMillan 25 s later: heli_kills_price)
heli_shot_down_detection()
{
	level endon( "heli_shot_down" );
	count = 0;
	for ( ;; )
	{
		qa_heli_look();
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && !isdefined( p.coop_isdown ) && aim_at( p, level.price_heli.origin, 0.995 ) )
			{
				count++;
				setdvar( "coop_qa_heliaim", i + " " + count ); // (QA)
				break;
			}
		}
		if ( count > 35 )
			break;
		wait( 0.05 );
	}
	common_scripts\utility::flag_set( "heli_shot_down" );
}

// QA: coop_qa_heliaimat <n> (set on both PCs): player n looks at the Mi-28 every frame, the other straight away from it
qa_heli_look()
{
	qa = getdvar( "coop_qa_heliaimat" );
	if ( qa == "" || int( qa ) >= level.players.size )
		return;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		dir = level.price_heli.origin - p geteye();
		if ( i != int( qa ) )
			dir = ( 0, 0, 0 ) - dir;
		p setplayerangles( vectortoangles( dir ) );
	}
}

// _utility player_looking_at for this player
aim_at( player, start, dot )
{
	end = player geteye();
	forward = anglestoforward( vectortoangles( start - end ) );
	player_forward = anglestoforward( player getplayerangles() );
	if ( vectordot( forward, player_forward ) < dot )
		return false;
	trace = bullettrace( start, end, false, undefined );
	return trace[ "fraction" ] == 1;
}

// the crash's rumble on every player's pad (the game: player 1's)
players_rumble( name )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] PlayRumbleOnEntity( name );
}

players_rumble_loop( name )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] PlayRumbleLoopOnEntity( name );
}

players_stop_rumble( name )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] StopRumble( name );
}

// ---- QA ----

// coop_qa_se "<command> <player>": usebarrett, aimzak, aimpilot, tpramp (to the Sea Knight's ramp), tpprice (beside
// MacMillan), tpaway (beside the other player), tpenemy (beside the nearest enemy; coop_qa_seacc "<distance> <its
// baseaccuracy>" 0.3 s later), pickprice, dropprice, rappel, faircheck (price_left_check), prone / stand, noclaymores, vis
// (coop_qa_sevis "<player 1's maxvisibledist> <player 2's>"), face (looks at the other player), c4 / primary (takes out
// his C4 / his first primary), rebay (at_the_bay again, after coop_qa_sebayoff), tpfront / tpside
// (150 units in front of / right of the other player, looking at him)
qa_se()
{
	setdvar( "coop_qa_se", "" );
	setdvar( "coop_qa_se_pick", "" );
	setdvar( "coop_qa_sefire", "" );
	setdvar( "coop_qa_seturret", "" );
	setdvar( "coop_qa_seoff", "" );
	setdvar( "coop_qa_sebay", "" );
	setdvar( "coop_qa_zakhit", "" );
	setdvar( "coop_qa_serappel0", "" );
	setdvar( "coop_qa_serappel1", "" );
	setdvar( "coop_qa_serappel_timeout", "" );
	setdvar( "coop_qa_seboom", "" );
	setdvar( "coop_qa_secarrier", "" );
	setdvar( "coop_qa_secarry", "" );
	setdvar( "coop_qa_seboard", "" );
	setdvar( "coop_qa_bench0", "" );
	setdvar( "coop_qa_bench1", "" );
	setdvar( "coop_qa_selz", "" );
	setdvar( "coop_qa_seclaywait", "" );
	setdvar( "coop_qa_sehint", "" );
	setdvar( "coop_qa_sehint0", "" );
	setdvar( "coop_qa_sehint1", "" );
	setdvar( "coop_qa_sevis", "" );
	setdvar( "coop_qa_seacc", "" );
	setdvar( "coop_qa_secarried", "" );
	level thread qa_watch_boom();
	level thread qa_watch_lz();
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_se" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_se", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "usebarrett" )
		{
			trig = getent( "barrett_trigger", "targetname" );
			if ( isdefined( trig ) )
				trig notify( "trigger", p );
			continue;
		}
		if ( w[ 0 ] == "aimzak" )
			p thread qa_aim_zak();
		if ( w[ 0 ] == "aimpilot" )
			p thread qa_aim_pilot();
		if ( w[ 0 ] == "tpramp" && isdefined( level.seaknight ) )
			p setorigin( level.seaknight gettagorigin( "tag_door_rear" ) );
		if ( w[ 0 ] == "tpprice" && isalive( level.price ) )
			qa_tp( p, level.price.origin );
		if ( w[ 0 ] == "pickprice" && isalive( level.price ) )
			level.price notify( "trigger", p );
		if ( w[ 0 ] == "dropprice" )
		{
			trig = getent( "price_drop_trigger", "targetname" );
			if ( isdefined( trig ) )
				trig notify( "trigger", p );
		}
		if ( w[ 0 ] == "rappel" )
		{
			trig = getent( "rappel_trigger", "targetname" );
			if ( isdefined( trig ) )
				trig notify( "trigger", p );
		}
		if ( w[ 0 ] == "faircheck" )
			level thread price_left_check();
		if ( w[ 0 ] == "prone" || w[ 0 ] == "stand" )
			p setstance( w[ 0 ] );
		if ( w[ 0 ] == "noclaymores" )
			p setweaponammoclip( "claymore", 0 );
		if ( w[ 0 ] == "vis" )
			setdvar( "coop_qa_sevis", level.players[ 0 ].maxvisibledist + " " + level.players[ level.players.size - 1 ].maxvisibledist );
		if ( w[ 0 ] == "tpfront" || w[ 0 ] == "tpside" )
		{
			o = partner_of( p );
			yaw = o.angles[ 1 ];
			if ( w[ 0 ] == "tpside" )
				yaw -= 90;
			qa_tp( p, o.origin + anglestoforward( ( 0, yaw, 0 ) ) * 150 );
			wait 0.05;
		}
		if ( w[ 0 ] == "face" || w[ 0 ] == "tpfront" || w[ 0 ] == "tpside" )
			p setplayerangles( vectortoangles( partner_of( p ) geteye() - p geteye() ) );
		if ( w[ 0 ] == "rebay" && isdefined( level.view_org ) )
			p at_the_bay( level.view_org );
		if ( w[ 0 ] == "c4" )
			p switchtoweapon( "c4" );
		if ( w[ 0 ] == "primary" )
		{
			list = p getweaponslistprimaries();
			if ( list.size )
				p switchtoweapon( list[ 0 ] );
		}
		if ( w[ 0 ] == "tpaway" )
			qa_tp( p, partner_of( p ).origin );
		if ( w[ 0 ] == "tpenemy" )
		{
			ai = getaiarray( "axis" );
			if ( ai.size )
				qa_tp( p, maps\_utility::getClosest( p.origin, ai ).origin );
			level thread qa_acc( p );
		}
	}
}

qa_tp( p, org )
{
	spot = coopspotnear( org, 0 );
	if ( isdefined( spot ) )
		p setorigin( spot );
}

qa_acc( p )
{
	wait 0.3;
	ai = getaiarray( "axis" );
	if ( !ai.size )
	{
		setdvar( "coop_qa_seacc", "noai" );
		return;
	}
	guy = maps\_utility::getClosest( p.origin, ai );
	setdvar( "coop_qa_seacc", int( distance( guy.origin, p.origin ) ) + " " + guy.baseaccuracy );
}

// QA: coop_qa_seboom "<ms after the first rappel>" when the hotel blows
qa_watch_boom()
{
	common_scripts\utility::flag_wait( "apartment_explosion" );
	t = "-";
	if ( isdefined( level.rappel_buffer ) )
		t = gettime() - level.rappel_buffer;
	setdvar( "coop_qa_seboom", t );
}

// QA: once the wind has died down, the shooter aims at Zakhaev's chest (leading him) and fires; coop_qa_sehit "1" on the hit
qa_aim_zak()
{
	setdvar( "coop_qa_seaim", "" );
	setdvar( "coop_qa_sehit", "" );
	setdvar( "coop_qa_setrace", "" );
	level thread qa_watch_hit();
	while ( !isdefined( level.wind_setting ) || level.wind_setting != "end" )
		wait 0.05;
	setdvar( "coop_qa_seaim", "wind" );
	wait 1;
	for ( i = 0; i < 20 && isalive( level.zakhaev ); i++ )
		level.coop_qa_shot_angles = self qa_aim_at( level.zakhaev, "J_SpineUpper" );
	if ( isalive( level.zakhaev ) )
		setdvar( "coop_qa_seaimed", "zak " + int( distance( self geteye(), level.zakhaev.origin ) ) );
	else
		setdvar( "coop_qa_seaimed", "nozak" );
	setdvar( "coop_qa_sefire", "1" );
	setdvar( "coop_qa_seaim", "fired" );
	wait 0.2;
	if ( isdefined( level.trace ) )
		setdvar( "coop_qa_setrace", level.trace[ "surfacetype" ] + " " + int( distance( self geteye(), level.trace[ "position" ] ) ) );
}

// QA: the angles from this player's eye to ent's tag, leading it by the Barrett bullet's flight from the bullet block (the
// game's plane in front of the scope, where exchange_player_fires starts the bullet: 314.245 units a frame); takes 0.05 s
qa_aim_at( ent, tag )
{
	a = ent gettagorigin( tag );
	wait 0.05;
	if ( !isalive( ent ) )
		return vectortoangles( a - self geteye() );
	b = ent gettagorigin( tag );
	eye = self geteye();
	dir = anglestoforward( vectortoangles( b - eye ) );
	tr = bullettrace( eye, eye + dir * 15000, false, undefined );
	steps = ( distance( eye, b ) - distance( eye, tr[ "position" ] ) ) / 314.245;
	if ( steps < 0 )
		steps = 0;
	drift = ( 0, 0, 0 );
	if ( isdefined( level.wind_vec ) )
		drift = level.wind_vec * ( 0.025 * steps );
	return vectortoangles( b + ( b - a ) * steps - drift - eye );
}

// QA: where the Barrett bullet stopped (patched into exchange_player_fires): coop_qa_seimpact "<zak|ai|ent|world>/<surface>
// <distance from Zakhaev's chest> <dx> <dy> <dz>" (or "... nozak <x> <y> <z>")
qa_shot_end( org, trace )
{
	if ( !isdefined( org ) )
		return;
	what = "world";
	if ( isdefined( trace ) && isdefined( trace[ "entity" ] ) )
	{
		what = "ent";
		if ( isdefined( level.zakhaev ) && trace[ "entity" ] == level.zakhaev )
			what = "zak";
		else if ( isai( trace[ "entity" ] ) )
			what = "ai";
	}
	if ( isdefined( trace ) && isdefined( trace[ "surfacetype" ] ) )
		what += "/" + trace[ "surfacetype" ];
	if ( isalive( level.zakhaev ) )
	{
		chest = level.zakhaev gettagorigin( "J_SpineUpper" );
		d = org - chest;
		setdvar( "coop_qa_seimpact", what + " " + int( length( d ) ) + " " + int( d[ 0 ] ) + " " + int( d[ 1 ] ) + " " + int( d[ 2 ] ) );
	}
	else
		setdvar( "coop_qa_seimpact", what + " nozak " + int( org[ 0 ] ) + " " + int( org[ 1 ] ) + " " + int( org[ 2 ] ) );
}

// QA: after the hit, the shooter shoots the attack chopper's pilots (one shot every 1.5 s, at most 12) until it goes down;
// coop_qa_sepilot "down_<shots>" or "missed"
qa_aim_pilot()
{
	setdvar( "coop_qa_sepilot", "" );
	common_scripts\utility::flag_wait( "exchange_success" );
	wait 3;
	shots = 0;
	while ( shots < 12 && !common_scripts\utility::flag( "heli_destroyed" ) )
	{
		pilot = undefined;
		ai = getaiarray();
		for ( i = 0; i < ai.size; i++ )
		{
			if ( isalive( ai[ i ] ) && isdefined( ai[ i ].heli ) )
			{
				pilot = ai[ i ];
				break;
			}
		}
		if ( !isdefined( pilot ) )
		{
			wait 0.5;
			continue;
		}
		for ( i = 0; i < 10 && isalive( pilot ); i++ )
			level.coop_qa_shot_angles = self qa_aim_at( pilot, "J_Head" );
		setdvar( "coop_qa_sefire", "1" );
		shots++;
		wait 1.5;
	}
	if ( common_scripts\utility::flag( "heli_destroyed" ) )
		setdvar( "coop_qa_sepilot", "down_" + shots );
	else
		setdvar( "coop_qa_sepilot", "missed" );
}

qa_watch_hit()
{
	common_scripts\utility::flag_wait( "exchange_success" );
	setdvar( "coop_qa_sehit", "1" );
}

// QA: coop_qa_selz "1" once the Sea Knight has landed and MacMillan can be brought to it
qa_watch_lz()
{
	common_scripts\utility::flag_wait( "seaknight_lands" );
	wait 1;
	setdvar( "coop_qa_selz", "1" );
}

// The fair's supplies for the last stand (maps\sniperescape: claymores, C4, grenades, and on the lower difficulties full
// ammo): the game gave them to player 1 only
fair_resupply()
{
	if ( !coop_on() )
		return;
	claymores = 8;
	c4 = 3;
	if ( level.gameskill >= 2 )
	{
		claymores = 10;
		c4 = 6;
	}
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		p giveweapon( "claymore" );
		p giveweapon( "c4" );
		p setweaponammoclip( "claymore", claymores );
		p setweaponammoclip( "c4", c4 );
		p giveweapon( "fraggrenade" );
		p giveweapon( "flash_grenade" );
		p setoffhandsecondaryclass( "flash" );
		if ( level.gameskill > 1 )
			continue;
		list = p getweaponslist();
		for ( k = 0; k < list.size; k++ )
		{
			if ( isdefined( level.legit_weapons[ list[ k ] ] ) && list[ k ] != "rpg" )
				p givemaxammo( list[ k ] );
		}
	}
}

// The fairground zones (fair_zone_trigger): the enemies' flankers head for the zone a player is in. The game's zone turned itself
// off once it was the zone and back on when another took over: a player in each of two zones made them take turns every frame,
// a new zone for the enemies each frame. A zone now takes over only when no other player stands in the zone in force (zones stay
// on; the zone in force just ignores its own trigger).
coop_fair_zone_trigger()
{
	orgs = self maps\_utility::get_linked_structs();
	common_scripts\utility::array_thread( orgs, maps\sniperescape_code::fair_zone_orgs_init );
	for ( ;; )
	{
		self waittill( "trigger", other );
		if ( isdefined( level.fair_zone ) && ( level.fair_zone == self || maps\_coop_common::held_by_other( level.fair_zone, other ) ) )
			continue;
		level.fair_zone = self;
		maps\_coop_common::zone_switched();
		level.fairground_zone_orgs = orgs;
		level notify( "fairground_new_zone" );
	}
}
