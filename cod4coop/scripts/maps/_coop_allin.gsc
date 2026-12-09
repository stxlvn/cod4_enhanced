// All In (launchfacility_a): the rope down the vent at the level's end, for two players (plan: stage 1 row 8, "rope: together").
//
// The game had one rope use: whoever pressed it, level.player went down on the level's rope and the level faded 5.2 s later,
// so player 2 stayed on the concrete. A text patch in player_rappel runs rappel_all instead: every player hooks up himself
// with Use at the same trigger; the first takes the level's rope (player_rappel_node), the second a second rope of the same
// kind beside it (36 units to a free side, shown with its idle loop from the moment the rope objective is given), each on his
// own rig with the level's view lerp and animation. The squad follows the first as in the game; the fade waits until every
// living player has been on his rope for the game's 5.2 s; a player who has not hooked up 20 s after the first is hooked up.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

// self = level; trig = trig_rappel, objModel = the glowing rope coil, node = player_rappel_node, rope = the level's rope
rappel_all( trig, objModel, node, rope )
{
	second = second_anchor( node );
	rope2 = maps\_utility::spawn_anim_model( "player_rope" );
	second thread maps\_anim::anim_loop_solo( rope2, "rappel_idle_for_player", undefined, "stop_idle" );
	anchors = [];
	anchors[ 0 ] = node;
	anchors[ 1 ] = second;
	ropes = [];
	ropes[ 0 ] = rope;
	ropes[ 1 ] = rope2;

	level.coop_rappel_used = 0;
	level.coop_rappel_done = 0;
	thread rappel_timeout( anchors, ropes );
	while ( level.coop_rappel_used < level.players.size )
	{
		trig waittill( "trigger", who );
		if ( !isplayer( who ) || isdefined( who.coop_rappel ) )
			continue;
		if ( !level.coop_rappel_used )
		{
			// the level's steps at the first rope use (the coil glows on until the last player hooks up; the late one keeps the
			// rope hint on his own screen: the game's hint and Price's nags end here)
			common_scripts\utility::flag_set( "obj_rappel_complete" );
			thread squad_rappel();
			for ( i = 0; i < level.players.size; i++ )
			{
				if ( level.players[ i ] != who )
					level.players[ i ] thread late_hint();
			}
		}
		k = level.coop_rappel_used;
		who.coop_rappel = true;
		level.coop_rappel_used++;
		who thread rappel_one( anchors[ k ], ropes[ k ], k );
		if ( level.coop_rappel_used >= level.players.size )
		{
			objModel setmodel( "rope_coil" );
			trig common_scripts\utility::trigger_off();
		}
	}
}

// the second rope's anchor: beside the node on a side with a clear line from it (right, left, behind), else the node itself
second_anchor( node )
{
	right = anglestoright( node.angles );
	forward = anglestoforward( node.angles );
	sides = [];
	sides[ 0 ] = right * 36;
	sides[ 1 ] = right * -36;
	sides[ 2 ] = forward * -36;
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

// a player hooks up on his rope (the level's player_rappel steps with this player; the caller counted him)
rappel_one( anchor, rope, index )
{
	setdvar( "coop_rappel" + self getentitynumber(), "rope" + index );
	self enableinvulnerability();
	self disableweapons();
	model = maps\_utility::spawn_anim_model( "player_rappel" );
	model hide();
	anchor maps\_anim::anim_first_frame_solo( model, "rappel" );
	model maps\_coop_common::lerp_view_to_tag( self, "tag_player", 0.5, 0.9, 35, 35, 45, 0 );
	anchor thread maps\_anim::anim_single_solo( model, "rappel" );
	rope notify( "stop_idle" );
	anchor notify( "stop_idle" );
	anchor thread maps\_anim::anim_single_solo( rope, "rappel_for_player" );
	self thread rappel_down();
}

// the game's 5.2 s from the rope use to the fade, per player: weapons back at 4.95 s
rappel_down()
{
	wait 4.95;
	self enableweapons();
	wait 0.25;
	level.coop_rappel_done++;
	setdvar( "coop_rappel" + self getentitynumber(), "down" );
}

// a player who has not hooked up 20 s after the first is hooked up on the free rope
rappel_timeout( anchors, ropes )
{
	while ( !level.coop_rappel_used )
		wait 0.05;
	for ( t = 0; t < 20 && level.coop_rappel_used < living_players(); t += 0.25 )
		wait 0.25;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && !isdefined( p.coop_rappel ) && level.coop_rappel_used < anchors.size )
		{
			k = level.coop_rappel_used;
			p.coop_rappel = true;
			level.coop_rappel_used++;
			setdvar( "coop_rappel_timeout", p getentitynumber() );
			p thread rappel_one( anchors[ k ], ropes[ k ], k );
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

// player_squad_rappel: the squad's part as in the game (timed from the first rope use); the fade waits for every player's
squad_rappel()
{
	wait 1.2;
	level.price notify( "rappel_down_vent" );
	wait 1;
	level.grigsby notify( "rappel_down_vent" );
	maps\_utility::set_vision_set( "launchfacility_a_rappel", 4 );
	wait 2;
	level thread maps\_utility::radio_dialogue( "launchfacility_a_price_inside_facility" );
	wait 1;
	while ( level.coop_rappel_done < living_players() )
		wait 0.05;
	common_scripts\utility::flag_set( "level_fade_out" );
}

// the late player's reminder: the game's rope hint (vent_nag, on both screens, gone at the first rope use) on his own screen
// until he is on a rope (rappel_all or rappel_timeout)
late_hint()
{
	if ( isdefined( self.coop_rappel ) )
		return;
	self coophudnext();
	h = maps\_hud_util::createFontString( "default", 1.5 );
	h maps\_hud_util::setPoint( "TOP", undefined, 0, 30 );
	h.color = ( 1, 1, 1 );
	h settext( &"LAUNCHFACILITY_A_HINTSTR_RAPPEL_DOWN_SHAFT" );
	h.alpha = 1;
	setdvar( "coop_qa_ropehint" + self getentitynumber(), "on" ); // (QA)
	while ( isdefined( self ) && !isdefined( self.coop_rappel ) )
		wait 0.05;
	h maps\_hud_util::destroyElem();
	setdvar( "coop_qa_ropehint" + self getentitynumber(), "off" ); // (QA)
}

// ---- the rest of the level: "the player" is either player ----

// the nearest living player who is not down (player 1 when nobody is)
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

any_player_touching( trigger )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( trigger ) )
			return true;
	}
	return false;
}

any_player_within( org, distSq )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && distancesquared( org, level.players[ i ].origin ) <= distSq )
			return true;
	}
	return false;
}

any_player_fov( org, cosine )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && maps\_utility::within_fov( p geteye(), p getplayerangles(), org, cosine ) )
			return true;
	}
	return false;
}

// lid_kill (@replace), self = a silo lid: while it opens, its hurt trigger kills every player inside (the game: level.player
// only; the co-op death shield makes it a last stand while the partner is up); a downed player is not hit again
lid_kill( iTubeNumber, eLidFxEnt )
{
	while ( eLidFxEnt.opening == true )
	{
		wait( 0.05 );
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isalive( p ) || isdefined( p.coop_isdown ) || !( p istouching( self.trigger ) ) )
				continue;
			level notify( "new_quote_string" );
			setdvar( "ui_deadquote", &"LAUNCHFACILITY_A_DEADQUOTE_KILLED_BY_LID" );
			setdvar( "coop_qa_lidkill" + p getentitynumber(), iTubeNumber ); // (QA)
			p dodamage( p.health + 1000, p.origin );
		}
	}
}

// the Hinds' target (fireMG's default, the attack Hinds' look): the nearest standing player not on a rope
hind_focus( hind )
{
	best = level.player;
	bestDist = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || isdefined( p.coop_isdown ) || isdefined( p.coop_rappel ) )
			continue;
		d = distancesquared( p.origin, hind.origin );
		if ( !isdefined( bestDist ) || d < bestDist )
		{
			best = p;
			bestDist = d;
		}
	}
	return best;
}

// player_token_vehicle_damage (@replace): a third of his health from every player within range of the exploding BMP
player_token_vehicle_damage( org )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && distancesquared( org, p.origin ) <= level.playerVehicleDamageRangeSquared )
			p dodamage( p.health / 3, ( 0, 0, 0 ) );
	}
}

bmp_rumble( org )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( distancesquared( org, level.players[ i ].origin ) <= level.bmpMGrangeSquared )
			level.players[ i ] PlayRumbleOnEntity( "damage_heavy" );
	}
}

// AI_axis_sniper_fodder: a living player close to the enemy has him in view and in line of sight
sniper_spotted( ai, tagOrigin, cosine )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || distancesquared( ai.origin, p.origin ) > level.playerDistanceToAIsquared )
			continue;
		eye = p geteye();
		if ( !maps\_utility::within_fov( eye, p getplayerangles(), tagOrigin, cosine ) )
			continue;
		if ( sighttracepassed( eye, tagOrigin, false, undefined ) )
			return true;
	}
	return false;
}

// teleport_behind_player_back: the node is in some player's view; after 10 s of waiting only player 1's counts (the game's
// rule: the saw teams must reach their nodes for the rope objective)
tp_dest_seen( guy, org, cosine )
{
	if ( !isdefined( guy.coop_tp_since ) )
		guy.coop_tp_since = gettime();
	if ( gettime() - guy.coop_tp_since > 10000 )
		return maps\_utility::within_fov( level.player geteye(), level.player getplayerangles(), org, cosine );
	return any_player_fov( org, cosine );
}

// dialogue_loudspeaker (@replace): the facility PA line at every player, each copy seen by his own PC only (the game played it
// on level.player); returns when player 1's copy ends, as play_sound_on_entity did
dialogue_loudspeaker( sDialogue )
{
	alias = level.scr_sound[ sDialogue ];
	for ( i = 1; i < level.players.size; i++ )
	{
		e = spawn( "script_origin", level.players[ i ].origin );
		e linkto( level.players[ i ] );
		e coopshowonlyto( i );
		e playsound( alias, "sounddone" );
		e thread delete_on_sounddone();
	}
	org = spawn( "script_origin", level.player.origin );
	org linkto( level.player );
	org coopshowonlyto( 0 );
	org playsound( alias, "sounddone" );
	org waittill( "sounddone" );
	org delete();
}

delete_on_sounddone()
{
	self waittill( "sounddone" );
	self delete();
}

// ---- QA (idle unless a test sets coop_qa_allin) ----
//   "killby <n> <k>"   k enemy AI killed by player n (the gate's kill counter counts the attacker)
//   "kit <n> x"        player n's offhand class (coop_qa_offhand<entnum>), weapon in hand (coop_qa_weapon<entnum>), a smoke
//                      grenade thrown (coop_qa_smoke<entnum> 1)
qa_allin()
{
	setdvar( "coop_qa_allin", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_allin" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_allin", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "kit" )
		{
			p thread qa_kit_watch();
			continue;
		}
		if ( w[ 0 ] == "killby" && w.size >= 3 )
		{
			ai = getaiarray( "axis" );
			n = int( w[ 2 ] );
			for ( i = 0; i < ai.size && n > 0; i++ )
			{
				if ( !isalive( ai[ i ] ) )
					continue;
				ai[ i ] dodamage( ai[ i ].health + 1000, ai[ i ].origin, p );
				n--;
			}
		}
	}
}

qa_kit_watch()
{
	n = self getentitynumber();
	setdvar( "coop_qa_offhand" + n, self getoffhandsecondaryclass() );
	setdvar( "coop_qa_smoke" + n, "0" );
	self thread qa_smoke_watch();
	for ( ;; )
	{
		setdvar( "coop_qa_weapon" + n, self getcurrentweapon() );
		wait 0.1;
	}
}

qa_smoke_watch()
{
	for ( ;; )
	{
		self waittill( "grenade_fire", grenade, weapname );
		if ( weapname == "smoke_grenade_american" )
			setdvar( "coop_qa_smoke" + self getentitynumber(), "1" );
	}
}
