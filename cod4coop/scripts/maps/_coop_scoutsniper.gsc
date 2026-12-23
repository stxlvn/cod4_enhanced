// All Ghillied Up (scoutsniper) for two players (plan: stage 3, row 13). Stage 2 gave stealth to both players (_coop_stealth),
// radiation per player (_coop_radiation), the Stinger per player, the pond's detection cap and "no prone in water" per player.
//
// The rest of the level still asked level.player only. Text patches in scoutsniper.gsc / scoutsniper_code.gsc call this module
// in a session:
// - MacMillan's leash (wait_for_player, used by follow_path at every hold of the level): he goes on only when every living
//   player has caught up; his run speed follows the farther player; his creep holds in the field wait for every player;
//   lines gated on hearing distance play when either player is near; the church door waits for both; the hotel end waits for
//   both near each other (30 s, then the late one is put beside the other);
// - "stay right behind me" in the dash: each player near Price gets the slow crawl scale; the easy detection ranges hold only
//   while every living player is within 160 units of Price;
// - the Hind: the hide starts when it nears either player; the player it spotted is the one it hunts (guns, missiles, its
//   circle); its tower rocket knocks down every player near the tower;
// - per player / any player: the field patrol bump (46 units), a field guard's death by any player's hand, the guards'
//   favourite enemy (the nearest), the sleeper waking at 32 units, the cargo hold/go lines, the "Move" when Price sees either,
//   the dog's growl / bark / attack distances (the nearest), the save held by any player's Stinger in hand or grenade, the
//   dash sniper (absent when either player has a silenced weapon with ammo), the memory sound on every player's PC;
// - the field's "left behind" fail only when both players are left behind (the "come on" nag when either lags).


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

players()
{
	if ( isdefined( level.players ) )
		return level.players;
	list = [];
	list[ 0 ] = level.player;
	return list;
}

// the nearest living player (player 1 if none lives)
nearest_living( org )
{
	list = players();
	best = undefined;
	bestDist = undefined;
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( !isalive( p ) )
			continue;
		d = distancesquared( p.origin, org );
		if ( !isdefined( bestDist ) || d < bestDist )
		{
			best = p;
			bestDist = d;
		}
	}
	if ( !isdefined( best ) )
		return level.player;
	return best;
}

// the farthest living player (player 1 if none lives)
farthest_player( org )
{
	list = players();
	best = undefined;
	bestDist = undefined;
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( !isalive( p ) )
			continue;
		d = distancesquared( p.origin, org );
		if ( !isdefined( bestDist ) || d > bestDist )
		{
			best = p;
			bestDist = d;
		}
	}
	if ( !isdefined( best ) )
		return level.player;
	return best;
}

// ---- MacMillan's leash ----

// scoutsniper_code.gsc wait_for_player (@replace), self = Price: the game's three tests (closer to the node than him, ahead of
// him toward the next node, or within dist behind him) for every living player
wait_for_player( node, getfunc, dist )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( !isalive( p ) )
			continue;
		if ( !self caught_up( p, node, getfunc, dist ) )
		{
			setdvar( "coop_qa_leash", "wait " + i + " " + gettime() ); // (QA)
			return false;
		}
	}
	setdvar( "coop_qa_leash", "go " + gettime() ); // (QA)
	return true;
}

caught_up( p, node, getfunc, dist )
{
	if ( distance( p.origin, node.origin ) < distance( self.origin, node.origin ) )
		return true;
	vec = anglestoforward( self.angles );
	vec2 = vectornormalize( ( p.origin - self.origin ) );
	if ( isdefined( node.target ) )
	{
		temp = [[ getfunc ]]( node.target, "targetname" );
		if ( temp.size == 1 )
			vec = vectornormalize( temp[ 0 ].origin - node.origin );
		else
			vec = anglestoforward( node.angles );
	}
	else
		vec = anglestoforward( node.angles );
	if ( vectordot( vec, vec2 ) > 0 )
		return true;
	return distance( p.origin, self.origin ) < dist;
}

// field_waittill_player_near_price (@replace): every living player within 256 of Price or ahead of him
field_waittill_player_near_price()
{
	while ( 1 )
	{
		all = true;
		list = players();
		for ( i = 0; i < list.size; i++ )
		{
			p = list[ i ];
			if ( !isalive( p ) || distance( p.origin, level.price.origin ) < 256 )
				continue;
			vec1 = anglestoforward( level.price.angles );
			vec2 = vectornormalize( p.origin - level.price.origin );
			if ( vectordot( vec1, vec2 ) > .1 )
				continue;
			all = false;
		}
		if ( all )
			return;
		wait .1;
	}
}

// field_waittill_player_passed_guards (@replace): every living player past the field guards
field_waittill_player_passed_guards()
{
	while ( 1 )
	{
		angles = ( 0, 225, 0 );
		vec = anglestoforward( angles );
		ai = maps\_utility::get_living_ai_array( "field_guard", "script_noteworthy" );
		ai = maps\_utility::array_combine( ai, maps\_utility::get_living_ai_array( "field_guard2", "script_noteworthy" ) );
		stop = true;
		list = players();
		for ( k = 0; k < list.size; k++ )
		{
			if ( !isalive( list[ k ] ) )
				continue;
			for ( i = 0; i < ai.size; i++ )
			{
				vec2 = vectornormalize( list[ k ].origin - ai[ i ].origin );
				if ( vectordot( vec2, vec ) < 0 )
					continue;
				stop = false;
			}
		}
		if ( stop )
			return;
		wait .1;
	}
}

// ---- the church ----

any_player_ads()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( isalive( list[ i ] ) && list[ i ] PlayerAds() > 0.85 )
			return true;
	}
	return false;
}

// a scoped-in player looking at org within the cosine
any_player_aims_at( org, cosine )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( !isalive( p ) || p PlayerAds() <= 0.85 )
			continue;
		vec1 = anglestoforward( p getplayerangles() );
		vec2 = vectornormalize( org - p.origin );
		if ( vectordot( vec1, vec2 ) > cosine )
			return true;
	}
	return false;
}

// graveyard_church_breakable: the tower rocket's push on every player within 512 (the game: player 1)
church_breakable_players( origin )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( !isalive( p ) || distance( origin, p.origin ) >= 512 )
			continue;
		if ( !isdefined( level.player_view ) )
			p setstance( "crouch" );
		p setvelocity( ( 0, 1, 0 ) );
		p shellshock( "radiation_med", 3 );
	}
}

// ---- the Hind ----

// the player the Hind hunts: the one it spotted (_coop_stealth coop_hind_spot_enemy), else the nearest living one
hind_target()
{
	t = level.player;
	if ( isdefined( level.coop_hind_spotted ) && isalive( level.coop_hind_spotted ) )
		t = level.coop_hind_spotted;
	else if ( isdefined( level.hind ) )
		t = nearest_living( level.hind.origin );
	setdvar( "coop_qa_hindtarget", t getentitynumber() ); // (QA)
	return t;
}

// ---- the field ----

// field_enemy_patrol_thread2's bump and the other "spotted" marks: the nearest player to the guard is the spotted one
mark_spotted( guy )
{
	p = nearest_living( guy.origin );
	if ( isdefined( p._stealth ) )
		p._stealth.logic.spotted_list[ guy.ai_number ] = 2;
	setdvar( "coop_qa_bump", p getentitynumber() + " " + gettime() ); // (QA)
}

// field_handle_cleanup2 (@replace): the guard goes once he is far from and unseen by every player
field_handle_cleanup2()
{
	self endon( "death" );
	dist = 2500;
	dist2rd = dist * dist;
	for ( ;; )
	{
		near = false;
		list = players();
		for ( i = 0; i < list.size; i++ )
		{
			p = list[ i ];
			if ( !isalive( p ) )
				continue;
			if ( distancesquared( p.origin, self.origin ) < dist2rd || self cansee( p ) )
				near = true;
		}
		if ( !near )
			break;
		wait .5;
	}
	self delete();
}

// ---- cargo ----

price_sees_any()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( isalive( list[ i ] ) && level.price cansee( list[ i ] ) )
			return true;
	}
	return false;
}

// cargo_insane_handle_use (@replace): the use trigger is off while every living player lies prone (the game: player 1)
cargo_insane_handle_use()
{
	self endon( "trigger" );
	self endon( "death" );
	while ( 1 )
	{
		while ( !all_prone() )
			wait .05;
		self common_scripts\utility::trigger_off();
		while ( all_prone() )
			wait .05;
		self common_scripts\utility::trigger_on();
	}
}

all_prone()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		p = list[ i ];
		if ( isalive( p ) && isdefined( p._stealth ) && p._stealth.logic.stance != "prone" )
			return false;
	}
	return true;
}

// ---- the dash ----

// dash_fake_easy_mode (@replace), "stay right behind me": each player within 160 of Price crawls at the slow scale; the easy
// detection ranges only while every living player is within 160 (the game: player 1's distance for both)
dash_fake_easy_mode()
{
	if ( common_scripts\utility::flag( "_stealth_spotted" ) )
		return;
	level endon( "_stealth_spotted" );
	if ( common_scripts\utility::flag( "dash_sniper" ) )
		return;
	level endon( "dash_sniper" );

	move = [];
	move[ "stand" ] = 0;
	move[ "crouch" ] = 0;
	move[ "prone" ] = 2;
	hidden = [];
	hidden[ "prone" ]	= 70;
	hidden[ "crouch" ]	= 400;
	hidden[ "stand" ]	= 600;
	alert = [];
	alert[ "prone" ]	= 90;
	alert[ "crouch" ]	= 600;
	alert[ "stand" ]	= 900;
	dist = 160;
	distsqrd = dist * dist;
	easy = undefined;

	for ( ;; )
	{
		all = true;
		list = players();
		for ( i = 0; i < list.size; i++ )
		{
			p = list[ i ];
			if ( !isalive( p ) )
				continue;
			near = distancesquared( p.origin, level.price.origin ) <= distsqrd;
			if ( !isdefined( p.coop_dash_near ) || p.coop_dash_near != near )
			{
				if ( near )
					p maps\_stealth_logic::stealth_friendly_movespeed_scale_set( move, move );
				else
					p maps\_stealth_logic::stealth_friendly_movespeed_scale_default();
				p.coop_dash_near = near;
			}
			if ( !near )
				all = false;
		}
		if ( all && !isdefined( easy ) )
		{
			maps\_stealth_logic::stealth_detect_ranges_set( hidden, alert );
			easy = true;
			setdvar( "coop_qa_dasheasy", "on " + gettime() ); // (QA)
		}
		else if ( !all && isdefined( easy ) )
		{
			maps\_stealth_logic::stealth_detect_ranges_default();
			easy = undefined;
			setdvar( "coop_qa_dasheasy", "off " + gettime() ); // (QA)
		}
		wait .1;
	}
}

// dash_sniper_player_weapon_check (@replace): true (the sniper comes) only if no living player has a silenced weapon with ammo
dash_sniper_player_weapon_check()
{
	goodWeap = [];
	goodWeap[ goodWeap.size ] = "m14_scoped_silencer";
	goodWeap[ goodWeap.size ] = "p90_silencer";
	if ( level.gameskill > 0 )
		goodWeap[ goodWeap.size ] = "usp_silencer";
	list = players();
	for ( k = 0; k < list.size; k++ )
	{
		p = list[ k ];
		if ( !isalive( p ) )
			continue;
		weapList = p GetWeaponsList();
		for ( i = 0; i < weapList.size; i++ )
		{
			for ( j = 0; j < goodWeap.size; j++ )
			{
				if ( weapList[ i ] != goodWeap[ j ] )
					continue;
				ammo = p GetWeaponAmmoStock( weapList[ i ] );
				ammo += p GetWeaponAmmoClip( weapList[ i ] );
				if ( ammo <= 0 )
					continue;
				return false;
			}
		}
	}
	return true;
}

// ---- level-wide ----

any_player_stinger()
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( isalive( list[ i ] ) && issubstr( "stinger", list[ i ] getcurrentweapon() ) )
			return true;
	}
	return false;
}

// player_grenade_check (@replace): "player_threw_nade" (it holds the saves) while any player's grenade is in the air. The game
// set it on player 1's grenade key (notifyOnCommand, a key of this PC); here on each player's thrown grenade
player_grenade_check()
{
	common_scripts\utility::flag_init( "player_threw_nade" );
	level.player_nades = 0;
	list = players();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread grenade_watch();
}

grenade_watch()
{
	self endon( "death" );
	for ( ;; )
	{
		self waittill( "grenade_fire", grenade );
		common_scripts\utility::flag_set( "player_threw_nade" );
		thread maps\scoutsniper_code::player_grenade_check2( grenade );
	}
}

players_weapons( on )
{
	list = players();
	for ( i = 0; i < list.size; i++ )
	{
		if ( on )
			list[ i ] enableweapons();
		else
			list[ i ] disableweapons();
	}
}

memory_sound()
{
	level.player playsound( "playground_memory" );
	maps\_coop_common::local_sound_partners( "playground_memory" );
}

// level_complete, after its flag: every living player within 600 units of the one nearest to Price (Price walks on ahead to
// look at the hotel), at most 30 s; then a player still away is put on a free spot beside that one
end_wait_all()
{
	if ( !coop_on() )
		return;
	start = gettime();
	for ( ;; )
	{
		anchor = nearest_living( level.price.origin );
		far = undefined;
		list = players();
		for ( i = 0; i < list.size; i++ )
		{
			if ( isalive( list[ i ] ) && list[ i ] != anchor && distance( list[ i ].origin, anchor.origin ) > 600 )
				far = list[ i ];
		}
		if ( !isdefined( far ) )
			break;
		if ( gettime() - start >= 30000 )
		{
			spot = coopspotnear( anchor.origin, anchor.angles[ 1 ] );
			if ( isdefined( spot ) )
				far setorigin( spot );
			setdvar( "coop_qa_endbrought", far getentitynumber() ); // (QA)
			break;
		}
		wait .25;
	}
	setdvar( "coop_qa_end", "all " + gettime() ); // (QA)
}

// ---- QA ----

// coop_qa_ss "<command> <player> [args]": "toprice <n> [dist]" player n on a free spot near Price (dist: put him that far
// behind Price instead); "away <n> <dist>" player n dist units from Price, on a free spot near that point; "prone <n>";
// "firetrig <n> <targetname>" that trigger fires with player n as its activator; "nearbmp <n>" by the field's first BMP
qa_ss()
{
	setdvar( "coop_qa_ss", "" );
	setdvar( "coop_qa_leash", "" );
	setdvar( "coop_qa_dasheasy", "" );
	setdvar( "coop_qa_hindtarget", "" );
	setdvar( "coop_qa_bump", "" );
	setdvar( "coop_qa_end", "" );
	setdvar( "coop_qa_endbrought", "" );
	setdvar( "coop_qa_bmptarget", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_ss" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_ss", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size || !isdefined( level.price ) )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "prone" )
		{
			p setstance( "prone" );
			continue;
		}
		if ( w[ 0 ] == "nearbmp" && isdefined( level.bmps ) && isdefined( level.bmps[ 0 ] ) )
		{
			spot = coopspotnear( level.bmps[ 0 ].origin, level.bmps[ 0 ].angles[ 1 ] );
			if ( isdefined( spot ) )
				p setorigin( spot );
			setdvar( "coop_qa_sstp", "nearbmp " + int( distance( p.origin, level.bmps[ 0 ].origin ) ) );
			continue;
		}
		if ( w[ 0 ] == "firetrig" && w.size >= 3 )
		{
			trig = getent( w[ 2 ], "targetname" );
			if ( isdefined( trig ) )
				trig notify( "trigger", p );
			continue;
		}
		org = level.price.origin;
		if ( w[ 0 ] == "away" && w.size >= 3 )
			org = level.price.origin - maps\_utility::vector_multiply( anglestoforward( ( 0, level.price.angles[ 1 ], 0 ) ), int( w[ 2 ] ) );
		spot = coopspotnear( org, level.price.angles[ 1 ] );
		if ( isdefined( spot ) )
			p setorigin( spot );
		setdvar( "coop_qa_sstp", w[ 0 ] + " " + int( distance( p.origin, level.price.origin ) ) );
	}
}

// QA: the BMP turret's player target (vehicle_turret_think) -> coop_qa_bmptarget; true
qa_target( ent )
{
	setdvar( "coop_qa_bmptarget", ent getentitynumber() );
	return true;
}

// player_prone_DOF: what is near blurs for a player lying in the grass. The game changes the level's default for it, which is
// every player's now (_art.gsc): each player's own here.
players_prone_dof()
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread prone_dof();
}

prone_dof()
{
	prone = false;
	while ( true )
	{
		if ( ( self getstance() == "prone" ) != prone )
		{
			prone = !prone;
			if ( prone )
			{
				self.coop_dof_near = level.dofProne;
				self setviewmodeldepthoffield( 10, 50 );
			}
			else
			{
				self.coop_dof_near = undefined;
				self setviewmodeldepthoffield( 0, 0 );
			}
			self maps\_art::setdefaultdepthoffield();
		}
		wait 0.05;
	}
}

// ---- hints ----

// scoutsniper_code pronehint ("go prone" as the first patrol comes) for each player who has not lain down yet
prone_hints()
{
	if ( !coop_on() )
		return false;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread prone_hint();
	return true;
}

prone_hint()
{
	self endon( "death" );
	while ( !common_scripts\utility::flag( "prone_hint" ) )
	{
		if ( self is_prone() )
			return;
		wait 0.2;
	}
	text = maps\scoutsniper_code::getActionBind( "prone" ).hint;
	self thread maps\_coop_hints::key_hint_for( "prone", text, 8, undefined, "scoutsniper", ::is_prone );
}

is_prone()
{
	return self getstance() == "prone";
}
