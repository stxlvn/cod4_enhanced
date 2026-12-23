// The Bog (bog_a): the Javelin defence of the apartment roof for two players.
//
// The game drops one Javelin where the Javelin gunner falls and only asks whether level.player carries it: if player 2 picked it
// up, the squad never moved on (flag player_has_javelin), Price kept nagging and player 1 had nothing to fire. Text patches in
// bog_a.gsc / bog_a_code.gsc call this module in a session:
// - a second Javelin lies beside the first (each player can take one; the lock-on is per player, _coop_javelin.gsc); a player
//   who takes one gets its full ammo, so he does not take the other one as ammo by walking over it; while a living player has
//   no Javelin and the second one is gone, it lies at its spot again (the carriers topped up first);
// - "has the Javelin" and "fires the Javelin" are true for any player;
// - the objective marker points at a Javelin on the ground only while no player carries one (the game moved it to any Javelin
//   on the ground, and asserted that there is only one);
// - at the shanty run each player hands in his own Javelin when he runs through (the game took only player 1's), and gets the
//   M4 with grenade launcher as in the game.
// The rest of the level for two (stage 3):
// - the rush punishment (player_gets_ambushed): the apartment MGs kill the player who ran into the ambush trigger, not player 1;
// - the ZPU: the player who plants the C4 holds the detonator (_c4.gsc patch); it does nothing while the other player is inside
//   the gun's blast (radiusDamage 1000 over 384 units), and "do it" comes once both are out;
// - the final building's MGs, which now and then aim at the player until the IR beacon is planted: the nearest standing player;
// - the tank briefing at the end starts once every player is at the tank; 30 s after the first, the others are put beside him.


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

has_javelin()
{
	weapons = self getweaponslistprimaries();
	for ( i = 0; i < weapons.size; i++ )
	{
		if ( issubstr( weapons[ i ], "avelin" ) )
			return true;
	}
	return false;
}

any_player_has_javelin()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] has_javelin() )
			return true;
	}
	return false;
}

any_player_fires_javelin()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p isfiring() && issubstr( p getcurrentweapon(), "avelin" ) )
			return true;
	}
	return false;
}

// self = the game's Javelin where the gunner fell: the second one 48 units to its side (the first side with a clear line from
// it), at the same height and angles, glowing like it
second_javelin()
{
	self.coop_glow = true;
	right = anglestoright( self.angles );
	forward = anglestoforward( self.angles );
	sides = [];
	sides[ 0 ] = right * 48;
	sides[ 1 ] = right * -48;
	sides[ 2 ] = forward * 48;
	sides[ 3 ] = forward * -48;
	spot = undefined;
	for ( i = 0; i < sides.size; i++ )
	{
		if ( bullettracepassed( self.origin + ( 0, 0, 8 ), self.origin + sides[ i ] + ( 0, 0, 8 ), false, undefined ) )
		{
			spot = self.origin + sides[ i ];
			break;
		}
	}
	if ( !isdefined( spot ) )
		spot = self.origin + ( 0, 0, 6 );
	self.coop_jav_id = 1;
	self thread full_on_pickup();
	spawn_spare( spot, self.angles );
	setdvar( "coop_qa_jav2", int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) );
	thread keep_spare( spot, self.angles );
}

spawn_spare( spot, angles )
{
	jav = spawn( "weapon_javelin", spot, 1 ); // 1 = suspended, as the game's
	jav.angles = angles;
	jav.coop_glow = true;
	jav.coop_jav_id = 2;
	jav thread maps\_utility::add_jav_glow( "overpass_baddies_flee" );
	jav thread full_on_pickup();
	level.coop_javweap2 = jav;
}

// the second Javelin stays available while a living player has none: when it is gone (taken as ammo by a carrier walking over
// it: the top-up on pickup came a frame too late in QA, both Javelins went with one Use), the carriers are topped up first (so
// they do not take it again) and it lies at its spot again
keep_spare( spot, angles )
{
	level endon( "overpass_baddies_flee" );
	for ( ;; )
	{
		wait 0.25;
		need = false;
		for ( i = 0; i < level.players.size; i++ )
		{
			if ( isalive( level.players[ i ] ) && !level.players[ i ] has_javelin() )
				need = true;
		}
		if ( !need )
			continue;
		lying = false;
		weapons = getentarray( "weapon_javelin", "classname" );
		for ( i = 0; i < weapons.size; i++ )
		{
			if ( distancesquared( weapons[ i ].origin, spot ) < 40 * 40 )
				lying = true;
		}
		if ( lying )
			continue;
		for ( i = 0; i < level.players.size; i++ )
		{
			if ( level.players[ i ] has_javelin() )
			{
				level.players[ i ].coop_jav_full = true;
				level.players[ i ] givemaxammo( "javelin" );
			}
		}
		wait 0.05;
		spawn_spare( spot, angles );
		level.coop_spare_javelins = 1 + get_int( level.coop_spare_javelins );
		setdvar( "coop_qa_javspare", level.coop_spare_javelins ); // (QA)
	}
}

get_int( v )
{
	if ( !isdefined( v ) )
		return 0;
	return v;
}

// ---- QA (coop_qa_bog, set on both PCs alike with coopqaset; the steps are mirrored into coop_qa_bogstep) ----
//   "tpjav <n> <k>"   player n 36 units from Javelin k (1 = the game's, 2 = the second), looking down at it
//   "aimbmp <n>"      player n on the roof beside the Javelin gunner's node, Javelin in hand, facing the first BMP target
//   "javscene <n>"    the end of the Javelin gunner's scene without the alley fight before it: the game's Javelin dropped on
//                     the roof by his node (the second beside it, as in a session), the wait that sets player_has_javelin,
//                     and the bridge BMPs (the level's set_flag_when_bmps_are_dead)
// coop_qa_bmpkills mirrors level.bmps_killed_by_player.
qa_bog()
{
	// (created here: a dvar's first set is not in the console log, later ones are)
	setdvar( "coop_qa_javpick1", "" );
	setdvar( "coop_qa_javpick2", "" );
	setdvar( "coop_qa_javspare", "" );
	setdvar( "coop_qa_bog", "" );
	setdvar( "coop_qa_bogstep", "" );
	setdvar( "coop_qa_bmpkills", "0" );
	setdvar( "coop_qa_ambushed", "" );
	setdvar( "coop_qa_ambushsave", "" );
	setdvar( "coop_qa_ambushstop", "" );
	setdvar( "coop_qa_c4armed", "" );
	setdvar( "coop_qa_c4blocked", "" );
	setdvar( "coop_qa_zpuclear", "" );
	setdvar( "coop_qa_bldgmg", "" );
	setdvar( "coop_qa_tank", "" );
	setdvar( "coop_qa_bogdist", "" );
	kills = 0;
	for ( ;; )
	{
		wait 0.05;
		if ( isdefined( level.bmps_killed_by_player ) && level.bmps_killed_by_player != kills )
		{
			kills = level.bmps_killed_by_player;
			setdvar( "coop_qa_bmpkills", kills );
		}
		cmd = getdvar( "coop_qa_bog" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_bog", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "tpjav" && w.size >= 3 )
		{
			jav = level.javweap;
			other = level.coop_javweap2;
			if ( w[ 2 ] == "2" )
			{
				jav = level.coop_javweap2;
				other = level.javweap;
			}
			if ( !isdefined( jav ) )
				jav = other; // (that one was taken: the one still on the floor)
			if ( !isdefined( jav ) )
			{
				setdvar( "coop_qa_bogstep", "nojav" + w[ 2 ] );
				continue;
			}
			// the free side: the first of four directions with a clear line from the Javelin
			spot = jav.origin + ( 36, 0, 0 );
			for ( yaw = 0; yaw < 360; yaw += 90 )
			{
				s = jav.origin + anglestoforward( ( 0, yaw, 0 ) ) * 36;
				if ( bullettracepassed( jav.origin + ( 0, 0, 16 ), s + ( 0, 0, 16 ), false, undefined ) )
				{
					spot = s;
					break;
				}
			}
			ground = bullettrace( spot + ( 0, 0, 40 ), spot + ( 0, 0, -80 ), false, undefined );
			p setorigin( ground[ "position" ] );
			look = vectortoangles( jav.origin - ( ground[ "position" ] + ( 0, 0, 60 ) ) );
			p setplayerangles( look );
			setdvar( "coop_qa_bogstep", "tp" + w[ 1 ] + "jav" + w[ 2 ] );
		}
		else if ( w[ 0 ] == "javscene" )
		{
			node = getnode( "friendly_javelin_node", "targetname" );
			jav = spawn( "weapon_javelin", node.origin + anglestoforward( node.angles ) * 48 + ( 0, 0, 8 ), 1 );
			jav.angles = ( 0, node.angles[ 1 ], 0 );
			jav thread maps\_utility::add_jav_glow( "overpass_baddies_flee" );
			level.javweap = jav;
			jav second_javelin();
			if ( !isdefined( level.javelin_helper ) )
				level.javelin_helper = level.price; // (his lines after a hit; the roof guy is set up in the part this skips)
			level thread qa_has_javelin_wait();
			level thread maps\bog_a_code::set_flag_when_bmps_are_dead();
			setdvar( "coop_qa_bogstep", "scene" );
		}
		else if ( w[ 0 ] == "tpc4" )
		{
			// player n 40 units from the ZPU's C4 spot (tag_c4), on the ground, looking at it (the use trigger wants a look)
			zpu = getent( "zpu", "targetname" );
			org = zpu gettagorigin( "tag_c4" );
			spot = org + ( 40, 0, 0 );
			for ( yaw = 0; yaw < 360; yaw += 45 )
			{
				s = org + anglestoforward( ( 0, yaw, 0 ) ) * 40;
				if ( bullettracepassed( org, s, false, zpu ) )
				{
					spot = s;
					break;
				}
			}
			ground = bullettrace( spot + ( 0, 0, 40 ), spot + ( 0, 0, -120 ), false, zpu );
			p setorigin( ground[ "position" ] );
			p setplayerangles( vectortoangles( org - ( ground[ "position" ] + ( 0, 0, 60 ) ) ) );
			setdvar( "coop_qa_bogdist", int( distance( ground[ "position" ], zpu.origin ) ) );
			setdvar( "coop_qa_bogstep", "c4" + w[ 1 ] );
		}
		else if ( w[ 0 ] == "zpuaway" || w[ 0 ] == "tankaway" )
		{
			// player n on a path node 550-900 units from the ZPU / the tank (out of the ZPU's 403-unit blast, out of the tank
			// briefing's 220-unit ring)
			from = level.abrams.origin;
			if ( w[ 0 ] == "zpuaway" )
			{
				zpu = getent( "zpu", "targetname" );
				from = zpu.origin;
			}
			// (player n takes the n-th such node: the two do not stand in each other)
			nodes = getallnodes();
			done = false;
			skip = int( w[ 1 ] );
			for ( k = 0; k < nodes.size && !done; k++ )
			{
				d = distance( nodes[ k ].origin, from );
				if ( d < 550 || d > 900 )
					continue;
				if ( skip > 0 )
				{
					skip--;
					continue;
				}
				p unlink();
				p setorigin( nodes[ k ].origin );
				setdvar( "coop_qa_bogdist", int( d ) );
				setdvar( "coop_qa_bogstep", w[ 0 ] + w[ 1 ] );
				done = true;
			}
			if ( !done )
				setdvar( "coop_qa_bogstep", w[ 0 ] + w[ 1 ] + "none" );
		}
		else if ( w[ 0 ] == "priceanim" )
		{
			// dev start "cobras" leaves Price without his animname: his "LZ is secure" (anim_single_queue) is a script error and
			// cobra_success never comes (run bog7, alone the same: a quirk of the dev start); the level's own way set it earlier
			if ( isdefined( level.price ) )
				level.price.animname = "price";
			// (and Mark: ending_sequence names him "left_guy"; the level's own way sets both in bog_a.gsc, run bog8 had none)
			if ( !isdefined( level.mark ) )
				level.mark = getent( "friendly3", "script_noteworthy" );
			if ( !isdefined( level.mark ) || !isalive( level.mark ) )
			{
				allies = getaiarray( "allies" );
				for ( k = 0; k < allies.size; k++ )
				{
					if ( allies[ k ] != level.price )
					{
						level.mark = allies[ k ];
						break;
					}
				}
			}
			mark = "none";
			if ( isdefined( level.mark ) && isalive( level.mark ) )
				mark = "set";
			setdvar( "coop_qa_bogstep", "priceanim" );
			setdvar( "coop_qa_bogmark", mark );
		}
		else if ( w[ 0 ] == "teamprobe" )
		{
			// the tank team's distances to the tank (Price, Mark, the first other ally) and how many allies there are
			allies = getaiarray( "allies" );
			line = "allies" + allies.size;
			if ( isdefined( level.price ) && isalive( level.price ) )
				line = line + " price" + int( distance( level.price.origin, level.abrams.origin ) );
			if ( isdefined( level.mark ) && isalive( level.mark ) )
				line = line + " mark" + int( distance( level.mark.origin, level.abrams.origin ) );
			for ( k = 0; k < allies.size && k < 4; k++ )
				line = line + " a" + k + "_" + int( distance( allies[ k ].origin, level.abrams.origin ) );
			setdvar( "coop_qa_team", line );
		}
		else if ( w[ 0 ] == "tptank" )
		{
			// player n 150 units from the tank (inside the briefing's ring), on the ground
			spot = level.abrams.origin + anglestoright( level.abrams.angles ) * -150;
			ground = bullettrace( spot + ( 0, 0, 60 ), spot + ( 0, 0, -200 ), false, level.abrams );
			p unlink();
			p setorigin( ground[ "position" ] );
			setdvar( "coop_qa_bogdist", int( distance( ground[ "position" ], level.abrams.origin ) ) );
			setdvar( "coop_qa_bogstep", "tank" + w[ 1 ] );
		}
		else if ( w[ 0 ] == "aimbmp" )
		{
			node = getnode( "friendly_javelin_node", "targetname" );
			targets = target_getarray();
			if ( !isdefined( node ) || !targets.size )
			{
				setdvar( "coop_qa_bogstep", "noaim" + w[ 1 ] );
				continue;
			}
			side = anglestoright( vectortoangles( targets[ 0 ].origin - node.origin ) );
			p setorigin( node.origin + side * ( 40 + 40 * int( w[ 1 ] ) ) );
			p switchtoweapon( "javelin" );
			p thread qa_keep_aim( targets[ 0 ], 8 );
			setdvar( "coop_qa_bogstep", "aim" + w[ 1 ] );
		}
	}
}

// a player who picks up a Javelin gets its full ammo at once: else, still beside the other one, he would take that one as
// ammo by walking over it (seen in QA: both Javelins gone after player 2 picked one)
full_on_pickup()
{
	id = self.coop_jav_id;
	self waittill( "trigger", who );
	if ( isdefined( who ) && isplayer( who ) )
	{
		setdvar( "coop_qa_javpick" + id, who getentitynumber() ); // (QA)
		who.coop_jav_full = true;
		who givemaxammo( "javelin" );
	}
}

// the game's update_obj_on_dropped_jav for two: the roof while any player carries a Javelin, else a Javelin on the ground
dropped_javelin_objective( roof )
{
	level endon( "overpass_baddies_flee" );
	shown = roof;
	for ( ;; )
	{
		wait 0.05;
		weapons = getentarray( "weapon_javelin", "classname" );
		for ( i = 0; i < weapons.size; i++ )
		{
			if ( !isdefined( weapons[ i ].coop_glow ) )
			{
				weapons[ i ].coop_glow = true;
				weapons[ i ] thread maps\_utility::add_jav_glow( "overpass_baddies_flee" );
			}
		}
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isdefined( p.coop_jav_full ) && p has_javelin() )
			{
				p.coop_jav_full = true;
				p givemaxammo( "javelin" );
			}
		}
		target = roof;
		if ( weapons.size && !any_player_has_javelin() )
			target = weapons[ 0 ].origin;
		if ( distancesquared( target, shown ) > 1 )
		{
			objective_position( 4, target );
			shown = target;
		}
	}
}

// self = the shanty run trigger (the game's shanty_run_drop_weapon, for every player)
shanty_run_drop_weapons()
{
	removed = false;
	done = 0;
	while ( done < level.players.size )
	{
		self waittill( "trigger", other );
		if ( !isalive( other ) )
			continue;
		other thread maps\_utility::ignore_triggers( 1.0 );
		if ( !isplayer( other ) || isdefined( other.coop_shanty_done ) )
			continue;
		other.coop_shanty_done = true;
		done++;
		if ( !removed )
		{
			// the Javelins left on the ground go when the first player runs through, as in the game
			removed = true;
			common_scripts\utility::array_thread( getentarray( "weapon_javelin", "classname" ), maps\_utility::self_delete );
		}
		other thread hand_in_javelin();
	}
}

hand_in_javelin()
{
	self endon( "death" );
	if ( !self has_javelin() )
		return;
	hasGrenadier = false;
	took = false;
	tookCurrent = false;
	weapons = self getweaponslistprimaries();
	for ( i = 0; i < weapons.size; i++ )
	{
		if ( issubstr( weapons[ i ], "avelin" ) )
		{
			took = true;
			if ( issubstr( self getcurrentweapon(), "avelin" ) )
			{
				tookCurrent = true;
				self disableweapons();
				wait 1.5;
			}
			self takeweapon( "javelin" );
			continue;
		}
		if ( weapons[ i ] == "m4_grenadier" )
			hasGrenadier = true;
	}
	if ( !took )
		return;
	self enableweapons();
	if ( !hasGrenadier )
		self giveweapon( "m4_grenadier" );
	if ( tookCurrent )
		self switchtoweapon( "m4_grenadier" );
}

// the end of javelin_guy_runs_in (QA javscene): player_has_javelin once any player carries one (patched player_has_javelin)
qa_has_javelin_wait()
{
	while ( !maps\bog_a_code::player_has_javelin() )
		wait 0.05;
	common_scripts\utility::flag_set( "player_has_javelin" );
}

// QA: keep this player's view on a target for a while (it moves)
qa_keep_aim( target, seconds )
{
	self endon( "death" );
	for ( t = 0; t < seconds && isdefined( target ); t += 0.05 )
	{
		self setplayerangles( vectortoangles( target.origin + ( 0, 0, 60 ) - self geteye() ) );
		wait 0.05;
	}
}

// ---- stage 3: the rest of The Bog ----

standing( p )
{
	return isalive( p ) && !isdefined( p.coop_isdown );
}

// the rush punishment (bog_a.gsc player_gets_ambushed, after its flag_wait( "ambush_player" )): the player who ran ahead into the
// ambush trigger is the one the two MGs kill (the game: always level.player, so player 2's rush killed player 1)
player_gets_ambushed()
{
	level endon( "friendlies_take_fire" );
	mgs = getentarray( "apartment_manual_mg", "targetname" );
	gun1 = mgs[ 0 ];
	gun2 = mgs[ 1 ];
	victim = ambush_victim( gun1 );
	setdvar( "coop_qa_ambushed", victim getentitynumber() ); // (QA)

	// the player has moved ahead too far too fast
	level.canSave = false;
	victim endon( "death" );
	gun1 settargetentity( victim );
	gun2 settargetentity( victim );
	gun1 thread maps\bog_a_code::manual_mg_fire();
	wait( 0.15 );
	gun2 thread maps\bog_a_code::manual_mg_fire();
	wait( 1.0 );
	victim thread cansave_after_revive();
	victim enableHealthShield( false );
	victim dodamage( victim.health + 500, ( 0, 0, 0 ) );
	// the guns stop on him once he is down: the game's fire loops ran to the end of the level at the downed player, and whoever
	// came to revive him stood in their line
	for ( i = 0; i < 40 && !isdefined( victim.coop_isdown ); i++ )
		wait 0.05;
	if ( !isdefined( victim.coop_isdown ) )
		return;
	gun1 notify( "stop_firing" );
	gun2 notify( "stop_firing" );
	gun1 cleartargetentity();
	gun2 cleartargetentity();
	setdvar( "coop_qa_ambushstop", 1 ); // (QA)
}

// the game turned saves off for good before the kill (the reload resets it); in a session the victim can be downed and revived
// instead: saves come back then, else no checkpoint would be written for the rest of the level
cansave_after_revive()
{
	self endon( "death" );
	wait 0.5;
	while ( isdefined( self.coop_isdown ) )
		wait 0.25;
	// (the kill turned it off: the game's player died there, a revived one went on without the death protection to the end)
	self enableHealthShield( true );
	level.canSave = true;
	setdvar( "coop_qa_ambushsave", 1 ); // (QA)
}

// the player in the trigger that set ambush_player (a trigger_multiple with script_flag), else the one nearest to the guns
ambush_victim( gun )
{
	triggers = getentarray( "trigger_multiple", "classname" );
	for ( k = 0; k < triggers.size; k++ )
	{
		if ( !isdefined( triggers[ k ].script_flag ) || triggers[ k ].script_flag != "ambush_player" )
			continue;
		for ( i = 0; i < level.players.size; i++ )
		{
			if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( triggers[ k ] ) )
				return level.players[ i ];
		}
	}
	return nearest_standing( gun.origin );
}

nearest_standing( org )
{
	best = level.player;
	bestDist = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !standing( p ) )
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

// self = the ZPU, before its c4_location (bog_a_backhalf zpu_c4): the detonator's press counts only while no other living player
// is inside the gun's blast (radiusDamage( ..., level.zpuBlastRadius, 1000, 50 ) would kill him), with the 5 % the game gives
// player 1 before "do it" (maps\_coop_common::c4_wait_detonate)
zpu_safe_radius()
{
	self.coop_safe_radius = level.zpuBlastRadius * 1.05;
}

// zpu_dialogue's wait before "We're good to go! Jackson - do it!": every living player out of the blast (the game: level.player)
zpu_unsafe( zpu, dist )
{
	if ( !coop_on() )
		return dist <= ( level.zpuBlastRadius * 1.05 );
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && distance( p.origin, zpu.origin ) <= level.zpuBlastRadius * 1.05 )
			return true;
	}
	setdvar( "coop_qa_zpuclear", 1 ); // (QA)
	return false;
}

// dont_show_C4_hint: the "detonate" hint is for the player who planted the C4, until the detonator is in his hands (the game read
// level.player's weapon: if player 2 planted, the hint stayed until the ZPU blew) or the ZPU is gone (the game's test says "show
// it" again from then on: a hint still up at that moment stayed for good)
c4_hint_over()
{
	if ( common_scripts\utility::flag( "zpus_destroyed" ) )
		return true;
	holder = maps\_coop_common::c4_detonator_of( getent( "zpu", "targetname" ) );
	if ( isdefined( level.coop_hint_for ) && level.coop_hint_for != holder )
		return true;
	return holder getcurrentweapon() == "c4";
}

// the final building's MGs (cobra_bldg_mg_targeting): the game turns one on level.player now and then until the beacon is
// planted; in a session on the standing player nearest to that gun
mg_target_player( mg )
{
	if ( !coop_on() )
		return level.player;
	p = nearest_standing( mg.origin );
	d = "";
	for ( i = 0; i < level.players.size; i++ )
		d = d + " " + int( distance( level.players[ i ].origin, mg.origin ) );
	setdvar( "coop_qa_bldgmg", p getentitynumber() + d ); // (QA: the target, then each player's distance to that gun)
	return p;
}

// the tank briefing (bog_a_backhalf ending_sequence, its "while ( distance( level.player.origin, org.origin ) > 220 )"): true
// while it must wait. In a session every living player must be within 220 units of the team's spot; 30 s after the first came,
// the others are put beside him (facing the tank team) and the briefing starts.
ending_wait( org )
{
	if ( !coop_on() )
		return distance( level.player.origin, org.origin ) > 220;
	if ( !isdefined( level.coop_tank_wait ) )
	{
		// (QA: the tank team stands in its idle now, after anim_reach_and_idle; a player standing on their spots keeps them away)
		level.coop_tank_wait = true;
		setdvar( "coop_qa_tank", "wait" );
	}
	near = undefined;
	far = [];
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) )
			continue;
		if ( distance( p.origin, org.origin ) <= 220 )
			near = p;
		else
			far[ far.size ] = p;
	}
	if ( !far.size )
	{
		setdvar( "coop_qa_tank", "all" ); // (QA)
		return false;
	}
	if ( !isdefined( near ) )
		return true;
	if ( !isdefined( level.coop_tank_first ) )
	{
		level.coop_tank_first = gettime();
		setdvar( "coop_qa_tank", "first" + near getentitynumber() ); // (QA)
	}
	if ( gettime() - level.coop_tank_first < 30000 )
		return true;
	for ( i = 0; i < far.size; i++ )
	{
		spot = coopspotnear( near.origin, near getplayerangles()[ 1 ] );
		if ( !isdefined( spot ) )
			spot = near.origin;
		far[ i ] unlink();
		far[ i ] setorigin( spot );
		far[ i ] setplayerangles( ( 0, vectortoangles( org.origin - spot )[ 1 ], 0 ) );
	}
	setdvar( "coop_qa_tank", "late" ); // (QA)
	return false;
}
