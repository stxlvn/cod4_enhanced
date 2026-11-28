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

#include common_scripts\utility;
#include maps\_utility;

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
	jav thread add_jav_glow( "overpass_baddies_flee" );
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
			jav thread add_jav_glow( "overpass_baddies_flee" );
			level.javweap = jav;
			jav second_javelin();
			if ( !isdefined( level.javelin_helper ) )
				level.javelin_helper = level.price; // (his lines after a hit; the roof guy is set up in the part this skips)
			level thread qa_has_javelin_wait();
			level thread maps\bog_a_code::set_flag_when_bmps_are_dead();
			setdvar( "coop_qa_bogstep", "scene" );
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
				weapons[ i ] thread add_jav_glow( "overpass_baddies_flee" );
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
		other thread ignore_triggers( 1.0 );
		if ( !isplayer( other ) || isdefined( other.coop_shanty_done ) )
			continue;
		other.coop_shanty_done = true;
		done++;
		if ( !removed )
		{
			// the Javelins left on the ground go when the first player runs through, as in the game
			removed = true;
			array_thread( getentarray( "weapon_javelin", "classname" ), ::self_delete );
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
	flag_set( "player_has_javelin" );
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
