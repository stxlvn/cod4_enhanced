// Markers for the partner (MW2 Enhanced's maps\_mw2coop_ping.gsc, ported to IW3: no foreach, no utility #includes). The key, the
// wheel and the drawing are native (src/Components/Modules/Coop/CoopPing.cpp); this script decides what a press marks, on both PCs
// alike (the press is a client command the lockstep frames run on both at one tick: "menuresponse" on the player's entity).
//
// A tap marks what the player looks at:
//   a live grenade near the cross hair (8 degrees)                     -> "grenade!", red, follows it until it is gone
//   an enemy under the cross hair, or within 4 degrees of it and in sight -> "enemy!", red, over him, 7 s or until he dies
//   a vehicle: an enemy one (script_team axis) / any other              -> "enemy vehicle!" red / "vehicle" in the player's colour
//   a turret: an enemy at it / nobody or a friend                       -> "enemy gunner!" red / "turret here"
//   a barrel or a car that explodes (not yet exploded)                  -> "explosive!", red, the death screen's barrel or car icon
//   a weapon lying where he looks (64 units)                            -> "<weapon> here", yellow, until picked up
//   anything else                                                       -> "here", his colour at the spot, 12 s
// Tapped again within 0.4 s: his place marker becomes "danger" (red, 10 s). Tapped while looking at his own place or danger marker:
// it goes away ("never mind"). Each player keeps one place marker, up to 3 enemy markers, 2 item markers and 2 danger markers (the
// oldest goes); 5 presses in 3 s at most.
// The wheel (the key held): enemy, attacking, going here, wait here, danger, fall back, watching, covering, on me; "enemy",
// "attacking" and "danger" take what is under the cross hair as a tap does, else the spot. "On me" also brings the partner beside
// the caller (come_to).
//
// The native side gets coopmarkset( slot, kind, owner, entnum, offset_or_pos [, title] ) / coopmarkclear( slot ) /
// coopmarkline( owner, kind [, title] ). Player n's markers use slots n * 8 .. n * 8 + 7.
// QA: coop_ping_n (markers made this level life) and coop_ping_last "<n>_<player>_<kind>_<entnum>" (the same on both PCs).

init()
{
	if ( !isdefined( level.players ) || level.players.size < 2 )
		return;
	level.coop_ping_made = 0;
	level.coop_ping_cancels = 0;
	setdvar( "coop_ping_n", "0" );
	setdvar( "coop_ping_cancels", "0" );
	setdvar( "coop_ping_last", "" );
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		p.coop_pings = [];
		p.coop_ping_times = [];
		p thread listen();
	}
}

listen()
{
	self endon( "death" );
	for ( ;; )
	{
		self waittill( "menuresponse", menu, response );
		if ( response.size < 9 || getsubstr( response, 0, 9 ) != "coop_ping" )
			continue;
		if ( response == "coop_ping_tap" )
			self press();
		else if ( response.size > 12 && getsubstr( response, 0, 12 ) == "coop_ping_w_" )
			self wheel_ping( getsubstr( response, 12, response.size ) );
	}
}

player_n( player )
{
	for ( i = 0; i < level.players.size; i++ )
		if ( level.players[ i ] == player )
			return i;
	return 0;
}

// 5 presses in 3 s at most (a held key's repeats, a spammer); true when this one counts
spam_ok()
{
	now = gettime();
	recent = [];
	for ( i = 0; i < self.coop_ping_times.size; i++ )
		if ( now - self.coop_ping_times[ i ] < 3000 )
			recent[ recent.size ] = self.coop_ping_times[ i ];
	self.coop_ping_times = recent;
	if ( recent.size >= 5 )
		return false;
	self.coop_ping_times[ self.coop_ping_times.size ] = now;
	return true;
}

press()
{
	if ( !self spam_ok() || !isalive( self ) )
		return;
	now = gettime();
	eye = self geteye();
	dir = anglestoforward( self getplayerangles() );

	// tapped twice: the place marker he just made is danger
	last = self.coop_ping_last;
	if ( isdefined( last ) && !isdefined( last.gone ) && last.kind == "place" && now - last.made < 400 )
	{
		spot = last.spot;
		last remove();
		self make_spot( "danger", spot );
		return;
	}
	trace = bullettrace( eye, eye + vector_scale( dir, 15000 ), true, self );
	// looking at his own place or danger marker: it goes away (the spot he looks at within 48 units of the marker's, or 3 degrees
	// far away)
	for ( i = 0; i < self.coop_pings.size; i++ )
	{
		ping = self.coop_pings[ i ];
		if ( isdefined( ping.ent ) || !isdefined( ping.spot ) )
			continue;
		if ( distance( trace[ "position" ], ping.spot ) < 48 || vectordot( vectornormalize( ping.spot - eye ), dir ) > 0.9985 )
		{
			ping remove();
			coopmarkline( player_n( self ), "cancel" );
			level.coop_ping_cancels++;
			setdvar( "coop_ping_cancels", level.coop_ping_cancels ); // (QA)
			return;
		}
	}
	target = self target_at( eye, dir, trace );
	if ( isdefined( target ) )
	{
		self make( target.kind, target.ent, target.pos, target.title );
		return;
	}
	self make_spot( "place", trace[ "position" ] );
}

vector_scale( v, s )
{
	return ( v[ 0 ] * s, v[ 1 ] * s, v[ 2 ] * s );
}

// a marker at the spot he looks at, lifted 8 units (the spot itself is kept: the cancel compares with it)
make_spot( kind, spot )
{
	ping = self make( kind, undefined, spot + ( 0, 0, 8 ), undefined );
	if ( isdefined( ping ) )
		ping.spot = spot;
}

// what the cross hair is on, by the order of the list at the top; undefined: nothing to name (a place)
target_at( eye, dir, trace )
{
	ent = trace[ "entity" ];
	t = self aimed_grenade( eye, dir );
	if ( isdefined( t ) )
		return t;
	if ( isdefined( ent ) && is_enemy( ent ) )
		return target( "enemy", ent, undefined );
	ai = self aimed_enemy( eye, dir );
	if ( isdefined( ai ) )
		return target( "enemy", ai, undefined );
	if ( isdefined( ent ) )
	{
		t = self classify( ent );
		if ( isdefined( t ) )
			return t;
	}
	t = self aimed_vehicle( eye, dir );
	if ( isdefined( t ) )
		return t;
	return item_near( trace[ "position" ] );
}

target( kind, ent, title )
{
	t = spawnstruct();
	t.kind = kind;
	t.ent = ent;
	t.pos = ent.origin;
	t.title = title;
	return t;
}

is_enemy( ent )
{
	return isai( ent ) && isalive( ent ) && isdefined( ent.team ) && ent.team == "axis";
}

is_vehicle( ent )
{
	return isdefined( ent.classname ) && ent.classname == "script_vehicle" && !isdefined( ent.coop_ping_dead ) && ( !isdefined( ent.health ) || ent.health > 0 );
}

// a vehicle, a turret, something that explodes or a weapon the trace hit
classify( ent )
{
	if ( is_vehicle( ent ) )
	{
		if ( isdefined( ent.script_team ) && ent.script_team == "axis" )
			return target( "enemy_vehicle", ent, undefined );
		if ( distance( ent.origin, self.origin ) > 200 ) // (not the one he rides or stands by)
			return target( "vehicle", ent, undefined );
		return undefined;
	}
	if ( isdefined( ent.classname ) && ent.classname == "misc_turret" )
	{
		owner = ent getturretowner();
		if ( isdefined( owner ) && is_enemy( owner ) )
			return target( "enemy_turret", ent, undefined );
		if ( !isdefined( owner ) || isplayer( owner ) )
			return target( "turret", ent, undefined );
		return undefined;
	}
	kind = explosive_kind( ent );
	if ( isdefined( kind ) )
		return target( kind, ent, undefined );
	if ( isdefined( ent.classname ) && ent.classname.size > 7 && getsubstr( ent.classname, 0, 7 ) == "weapon_" )
		return target( "weapon", ent, weapon_title( ent.classname ) );
	return undefined;
}

// "explosive_barrel" / "explosive_car" for a barrel (maps\_interactive_objects) or a car (maps\_destructible) not yet exploded
explosive_kind( ent )
{
	if ( isdefined( ent.exploded ) )
		return undefined;
	if ( ( isdefined( ent.targetname ) && ent.targetname == "explodable_barrel" ) || ( isdefined( ent.script_noteworthy ) && ent.script_noteworthy == "explodable_barrel" ) )
		return "explosive_barrel";
	if ( !isdefined( ent.destructible_type ) )
		return undefined;
	type = ent.destructible_type;
	if ( type.size > 8 && getsubstr( type, 0, 8 ) == "vehicle_" )
		return "explosive_car";
	return undefined;
}

// a live grenade within 8 degrees of the cross hair, 1500 units at most, in sight; the nearest the cross hair
aimed_grenade( eye, dir )
{
	best = undefined;
	best_dot = 0.990;
	list = getentarray( "grenade", "classname" );
	for ( i = 0; i < list.size; i++ )
	{
		g = list[ i ];
		if ( !isdefined( g ) || distance( g.origin, eye ) > 1500 )
			continue;
		at = g.origin + ( 0, 0, 4 );
		d = vectordot( vectornormalize( at - eye ), dir );
		if ( d > best_dot && sighttracepassed( eye, at, false, self ) )
		{
			best = g;
			best_dot = d;
		}
	}
	if ( !isdefined( best ) )
		return undefined;
	kind = "grenade";
	if ( isdefined( best.model ) && issubstr( best.model, "claymore" ) )
		kind = "mine";
	return target( kind, best, undefined );
}

// the enemy nearest the cross hair within 4 degrees that the player can see
aimed_enemy( eye, dir )
{
	best = undefined;
	best_dot = 0.9976;
	list = getaiarray( "axis" );
	for ( i = 0; i < list.size; i++ )
	{
		ai = list[ i ];
		if ( !is_enemy( ai ) )
			continue;
		at = ai geteye();
		d = vectordot( vectornormalize( at - eye ), dir );
		if ( d > best_dot && sighttracepassed( eye, at, false, self ) )
		{
			best = ai;
			best_dot = d;
		}
	}
	return best;
}

// a vehicle the cross hair points at though the trace missed it: the line passes within 110 units of its middle, 8000 units at
// most, and the line to the middle is clear (or ends on the vehicle)
aimed_vehicle( eye, dir )
{
	best = undefined;
	best_off = 110;
	list = getentarray( "script_vehicle", "classname" );
	for ( i = 0; i < list.size; i++ )
	{
		v = list[ i ];
		if ( !isdefined( v ) || !is_vehicle( v ) || distance( v.origin, self.origin ) < 200 )
			continue;
		c = v.origin + ( 0, 0, 40 );
		along = vectordot( c - eye, dir );
		if ( along <= 0 || along > 8000 )
			continue;
		off = distance( eye + vector_scale( dir, along ), c );
		if ( off >= best_off )
			continue;
		tr = bullettrace( eye, c, false, self );
		if ( tr[ "fraction" ] > 0.97 || ( isdefined( tr[ "entity" ] ) && tr[ "entity" ] == v ) || distance( tr[ "position" ], c ) < 140 )
		{
			best = v;
			best_off = off;
		}
	}
	if ( !isdefined( best ) )
		return undefined;
	if ( isdefined( best.script_team ) && best.script_team == "axis" )
		return target( "enemy_vehicle", best, undefined );
	return target( "vehicle", best, undefined );
}

// a weapon lying within 64 units of the spot (the trace passes through a lying weapon)
item_near( spot )
{
	best = undefined;
	best_d = 64;
	list = getentarray();
	for ( i = 0; i < list.size; i++ )
	{
		e = list[ i ];
		if ( !isdefined( e.classname ) || e.classname.size <= 7 || getsubstr( e.classname, 0, 7 ) != "weapon_" )
			continue;
		d = distance( e.origin, spot );
		if ( d < best_d )
		{
			best = e;
			best_d = d;
		}
	}
	if ( !isdefined( best ) )
		return undefined;
	return target( "weapon", best, weapon_title( best.classname ) );
}

starts( s, p )
{
	return s.size >= p.size && getsubstr( s, 0, p.size ) == p;
}

// the weapon's name as the game shows it, from its class name ("weapon_m4_grenadier" -> "M4A1"); the same in every language
weapon_title( name )
{
	if ( starts( name, "weapon_" ) )
		name = getsubstr( name, 7, name.size );
	if ( starts( name, "m40a3" ) ) return "M40A3";
	if ( starts( name, "m4" ) ) return "M4A1";
	if ( starts( name, "m1014" ) ) return "M1014";
	if ( starts( name, "m14" ) ) return "M14";
	if ( starts( name, "m16" ) ) return "M16A4";
	if ( starts( name, "m21" ) ) return "M21";
	if ( starts( name, "m60" ) ) return "M60E4";
	if ( starts( name, "beretta" ) ) return "M9";
	if ( starts( name, "usp" ) ) return "USP .45";
	if ( starts( name, "deserteagle" ) ) return "Desert Eagle";
	if ( starts( name, "colt45" ) ) return "M1911 .45";
	if ( starts( name, "mp5" ) ) return "MP5";
	if ( starts( name, "p90" ) ) return "P90";
	if ( starts( name, "uzi" ) ) return "Mini-Uzi";
	if ( starts( name, "skorpion" ) ) return "Skorpion";
	if ( starts( name, "ak74u" ) ) return "AK-74u";
	if ( starts( name, "ak47" ) ) return "AK-47";
	if ( starts( name, "g36c" ) ) return "G36C";
	if ( starts( name, "g3" ) ) return "G3";
	if ( starts( name, "mp44" ) ) return "MP44";
	if ( starts( name, "rpd" ) ) return "RPD";
	if ( starts( name, "saw" ) ) return "M249 SAW";
	if ( starts( name, "barrett" ) ) return "Barrett .50cal";
	if ( starts( name, "dragunov" ) ) return "Dragunov";
	if ( starts( name, "remington700" ) ) return "R700";
	if ( starts( name, "winchester1200" ) ) return "W1200";
	if ( starts( name, "rpg" ) ) return "RPG-7";
	if ( starts( name, "at4" ) ) return "AT4";
	if ( starts( name, "stinger" ) ) return "Stinger";
	if ( starts( name, "javelin" ) ) return "Javelin";
	if ( starts( name, "claymore" ) ) return "Claymore";
	if ( starts( name, "c4" ) ) return "C4";
	return name;
}

// the marker's group (its limit): what it follows decides, a spot is the place group
group_of( kind, ent )
{
	if ( !isdefined( ent ) )
	{
		if ( kind == "danger" )
			return "danger";
		return "place";
	}
	if ( kind == "enemy" || kind == "enemy_vehicle" || kind == "enemy_turret" || kind == "attack" )
		return "enemy";
	if ( kind == "weapon" || kind == "vehicle" || kind == "turret" )
		return "item";
	return "danger";
}

group_limit( group )
{
	if ( group == "enemy" )
		return 3;
	if ( group == "place" )
		return 1;
	return 2;
}

// where the icon sits over what it follows: a man's head, a vehicle's roof, a turret's top, a barrel's or a car's top
lift_of( kind, ent )
{
	if ( isai( ent ) || isplayer( ent ) )
		return 78;
	if ( kind == "vehicle" || kind == "enemy_vehicle" )
		return 96;
	if ( kind == "turret" || kind == "enemy_turret" )
		return 32;
	if ( kind == "explosive_barrel" || kind == "explosive_car" )
		return 56;
	if ( kind == "grenade" || kind == "mine" )
		return 6;
	return 16;
}

free_slot()
{
	base = player_n( self ) * 8;
	for ( s = base; s < base + 8; s++ )
	{
		used = false;
		for ( i = 0; i < self.coop_pings.size; i++ )
			if ( self.coop_pings[ i ].slot == s )
				used = true;
		if ( !used )
			return s;
	}
	return undefined;
}

make( kind, ent, pos, title )
{
	// the same entity marked again: one marker
	if ( isdefined( ent ) )
	{
		for ( i = 0; i < self.coop_pings.size; i++ )
			if ( isdefined( self.coop_pings[ i ].ent ) && self.coop_pings[ i ].ent == ent )
			{
				self.coop_pings[ i ] remove();
				break;
			}
	}
	// over the limit the oldest of the group goes
	group = group_of( kind, ent );
	for ( ;; )
	{
		same = [];
		for ( i = 0; i < self.coop_pings.size; i++ )
			if ( self.coop_pings[ i ].group == group )
				same[ same.size ] = self.coop_pings[ i ];
		if ( same.size < group_limit( group ) )
			break;
		same[ 0 ] remove();
	}
	slot = self free_slot();
	if ( !isdefined( slot ) )
		self.coop_pings[ 0 ] remove();
	slot = self free_slot();
	if ( !isdefined( slot ) )
		return undefined;

	ping = spawnstruct();
	ping.kind = kind;
	ping.group = group;
	ping.owner = self;
	ping.ent = ent;
	ping.slot = slot;
	ping.made = gettime();
	ping.ai = isdefined( ent ) && isai( ent );
	n = player_n( self );
	entnum = -1;
	if ( isdefined( ent ) )
	{
		entnum = ent getentitynumber();
		ping.pos = ent.origin;
		coopmarkset( slot, kind, n, entnum, ( 0, 0, lift_of( kind, ent ) ) );
	}
	else
	{
		ping.pos = pos;
		coopmarkset( slot, kind, n, -1, pos );
	}
	if ( isdefined( title ) )
		coopmarkline( n, kind, title );
	else
		coopmarkline( n, kind );
	self.coop_pings[ self.coop_pings.size ] = ping;
	self.coop_ping_last = undefined;
	if ( kind == "place" )
		self.coop_ping_last = ping;
	ping thread life();
	if ( ping.ai )
		ping thread death_watch( ent );
	self thread voice( kind, ping.pos );
	level.coop_ping_made++;
	setdvar( "coop_ping_n", level.coop_ping_made );
	setdvar( "coop_ping_last", level.coop_ping_made + "_" + ( n + 1 ) + "_" + kind + "_" + entnum );
	return ping;
}

life()
{
	self endon( "gone" );
	ms = 12000;
	k = self.kind;
	if ( k == "enemy" || k == "enemy_turret" )
		ms = 7000;
	else if ( k == "weapon" || k == "mine" )
		ms = 15000;
	else if ( k == "danger" || k == "enemy_vehicle" || k == "vehicle" || k == "attack" )
		ms = 10000;
	else if ( k == "grenade" )
		ms = 8000;
	end = gettime() + ms;
	while ( gettime() < end )
	{
		if ( self.group != "place" && self.group != "danger" || isdefined( self.ent ) )
		{
			e = self.ent;
			if ( !isdefined( e ) )
				break; // picked up, exploded, deleted
			if ( self.ai && !isalive( e ) )
				break;
			if ( ( k == "enemy_vehicle" || k == "vehicle" ) && !is_vehicle( e ) )
				break;
			if ( ( k == "explosive_barrel" || k == "explosive_car" ) && isdefined( e.exploded ) )
				break;
			if ( k == "enemy_turret" )
			{
				owner = e getturretowner();
				if ( !isdefined( owner ) || !is_enemy( owner ) )
					break; // the gunner left or died
			}
		}
		wait 0.25;
	}
	self remove();
}

// a marked man's death ends his marker at once
death_watch( ent )
{
	self endon( "gone" );
	ent waittill( "death" );
	self remove();
}

// (the notify "gone" comes last: remove() is called from life() and death_watch(), which end on it)
remove()
{
	if ( isdefined( self.gone ) )
		return;
	self.gone = true;
	coopmarkclear( self.slot );
	owner = self.owner;
	if ( isdefined( owner ) && isdefined( owner.coop_pings ) )
	{
		rest = [];
		for ( i = 0; i < owner.coop_pings.size; i++ )
			if ( owner.coop_pings[ i ] != self )
				rest[ rest.size ] = owner.coop_pings[ i ];
		owner.coop_pings = rest;
		if ( isdefined( owner.coop_ping_last ) && owner.coop_ping_last == self )
			owner.coop_ping_last = undefined;
	}
	self notify( "gone" );
}

// the wheel's choice where he looks: "enemy", "attack" and "danger" take what is under the cross hair as a tap does, else the spot
wheel_ping( kind )
{
	if ( !self spam_ok() || !isalive( self ) )
		return;
	// "on me": a marker where he stands, and the partner is brought beside him where the game lets
	if ( kind == "come" )
	{
		self make( "come", undefined, self.origin + ( 0, 0, 8 ), undefined );
		self thread come_to();
		return;
	}
	if ( kind != "enemy" && kind != "attack" && kind != "go" && kind != "wait" && kind != "danger" && kind != "fallback" && kind != "watch" && kind != "cover" )
		return;
	eye = self geteye();
	dir = anglestoforward( self getplayerangles() );
	trace = bullettrace( eye, eye + vector_scale( dir, 15000 ), true, self );
	if ( kind == "enemy" || kind == "attack" || kind == "danger" )
	{
		t = self target_at( eye, dir, trace );
		if ( isdefined( t ) )
		{
			enemy = t.kind == "enemy" || t.kind == "enemy_vehicle" || t.kind == "enemy_turret";
			danger = t.kind == "grenade" || t.kind == "mine" || t.kind == "explosive_barrel" || t.kind == "explosive_car";
			if ( kind == "attack" && enemy )
			{
				self make( "attack", t.ent, undefined, undefined );
				return;
			}
			if ( ( kind == "enemy" && enemy ) || ( kind == "danger" && danger ) )
			{
				self make( t.kind, t.ent, undefined, t.title );
				return;
			}
		}
	}
	self make_spot( kind, trace[ "position" ] );
}

// "On me" (MW2 Enhanced's maps\_mw2coop_partner come_to: a player stuck where the game cannot follow stays stuck otherwise): the
// partner, farther than 8 m, is put beside the caller; tried for 4 s (the caller jumps, no free spot). Not while either is down,
// rides or is held by a scene (linked); then the line "<partner>: cannot come over now". QA: coop_ping_come "<n>_<moved|no|near>".
come_to()
{
	if ( isdefined( self.coop_coming ) )
		return;
	n = player_n( self );
	other = level.players[ 1 - n ];
	if ( distance( self.origin, other.origin ) <= 320 )
	{
		setdvar( "coop_ping_come", ( n + 1 ) + "_near" );
		return;
	}
	self.coop_coming = true;
	wait 0.5; // (the line and the voice first)
	moved = false;
	for ( t = 0; t < 80 && !moved; t++ )
	{
		if ( isdefined( self.coop_isdown ) || isdefined( other.coop_isdown ) || !isalive( self ) || !isalive( other ) || self cooplinked() || other cooplinked() || isdefined( other.coop_scene_hide ) )
			break;
		moved = other maps\_coop::put_beside( self );
		if ( !moved )
			wait 0.05;
	}
	self.coop_coming = undefined;
	if ( moved )
	{
		setdvar( "coop_ping_come", ( n + 1 ) + "_moved" );
		return;
	}
	setdvar( "coop_ping_come", ( n + 1 ) + "_no" );
	coopmarkline( 1 - n, "come_no" );
}

// ---- the voice: the squad's own battle chatter (animscripts\battlechatter), in the voice of the players' side, player 1 with one
// voice and player 2 with another; only lines the level loads (soundexists); not more than one line every 1.5 s from one player.
// The sound plays once on each PC: playlocalsound on each player (a player's local sound goes to his own PC).
voice( kind, pos )
{
	if ( isdefined( self.coop_voice_at ) && gettime() - self.coop_voice_at < 1500 )
		return;
	c = voice_country();
	if ( c == "" )
		return;
	v = c + "_" + ( player_n( self ) + 1 ) + "_";
	lines = [];
	switch ( kind )
	{
		case "enemy":
		case "enemy_vehicle":
			lines[ lines.size ] = v + "threat_infantry_exposed";
			lines[ lines.size ] = v + "threat_infantry_generic";
			break;
		case "enemy_turret":
			lines[ lines.size ] = v + "threat_mg_generic";
			lines[ lines.size ] = v + "threat_infantry_generic";
			break;
		case "grenade":
			lines[ lines.size ] = v + "inform_incoming_grenade";
			break;
		case "attack":
			lines[ lines.size ] = v + "order_attack_infantry";
			break;
		case "go":
			lines[ lines.size ] = v + "order_move_forward";
			break;
		case "come":
			lines[ lines.size ] = v + "order_move_follow";
			lines[ lines.size ] = v + "order_move_forward";
			break;
		case "cover":
			lines[ lines.size ] = v + "order_cover_generic";
			break;
	}
	for ( i = 0; i < lines.size; i++ )
	{
		if ( !soundexists( lines[ i ] ) )
			continue;
		self.coop_voice_at = gettime();
		for ( p = 0; p < level.players.size; p++ )
			level.players[ p ] playlocalsound( lines[ i ] );
		setdvar( "coop_ping_voice", lines[ i ] );
		return;
	}
}

// the side whose voices the markers use: the one most allied soldiers speak with (their countryID), else the first of UK / US the
// level loads both voices of; "" when none
voice_country()
{
	if ( isdefined( level.coop_voice_country ) )
		return level.coop_voice_country;
	ids = [];
	count = [];
	best = undefined;
	list = getaiarray( "allies" );
	for ( i = 0; i < list.size; i++ )
	{
		ai = list[ i ];
		if ( !isdefined( ai.countryID ) || !isalive( ai ) )
			continue;
		id = ai.countryID;
		if ( !isdefined( count[ id ] ) )
			count[ id ] = 0;
		count[ id ]++;
		if ( !isdefined( best ) || count[ id ] > count[ best ] )
			best = id;
	}
	if ( isdefined( best ) )
		ids[ ids.size ] = best;
	ids[ ids.size ] = "UK";
	ids[ ids.size ] = "US";
	level.coop_voice_country = "";
	for ( i = 0; i < ids.size; i++ )
		if ( soundexists( ids[ i ] + "_1_threat_infantry_generic" ) && soundexists( ids[ i ] + "_2_threat_infantry_generic" ) )
		{
			level.coop_voice_country = ids[ i ];
			break;
		}
	setdvar( "coop_ping_country", level.coop_voice_country );
	return level.coop_voice_country;
}
