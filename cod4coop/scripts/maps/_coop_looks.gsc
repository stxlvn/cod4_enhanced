// The looks add-on (CoopLooks.cpp, MW2 Enhanced's _mw2coop_looks.gsc): the heads and bodies the players wear. Their models come
// from the mod's own zones, loaded with the level; the native side names them in the dvars coop_looks_wear_body<n> and
// coop_looks_wear_head<n> ("" when a player wears the level's own look), the same on both PCs.
// A level with the fitting room has every bundle of the catalog and the room's slots (coop_looks_slots "1"): eight models of
// their own, coop_look_<b|h><player index><a|b>, which cooplooksdress() makes any catalog model while the level runs. A character
// is put into a slot after it is dressed, the pair's other one each time (an entity's model is never changed under it).
// The fitting room (room(), CoopLooksRoom.cpp; MW2 Enhanced's open_room): at the mission's start, before its title, the players
// stand back to back in a quiet place, each before his character, while game.dll holds the level and reads their keys.
// A mission that starts with a player linked (a helicopter, a scene) has its room at the level's first checkpoint with both on
// foot (late_room, MW2's); F.N.G. has none in a session (CoopLooks.cpp LevelZones, MW2's S.S.D.D.).
// Whether a level has the room: the session's coop_looks_session (the host's lobby row "Change of looks", the same on both PCs:
// "1" once a session, "2" before each mission; "0" off and "3" once and done load no slots), or a test's coop_looks_room.
// The first-person hands (MW2 Enhanced's hands row): coop_looks_wear_hands<n>, and in the room the third word of a player's
// choice. Each player wears his own (hands_watch, below), in place of the hands the mission's loadout gave.
// The starting weapons (MW2 Enhanced's Primary weapon / Secondary weapon rows): the level's own player weapons, which game.dll
// lists (cooplooksweapons() / cooplooksweapon( i ), CoopLooksRoom.cpp: the same list in the same order on both PCs), registered
// here while the level starts; the chosen ones are given as the room closes (weapons_give), the mission's own by default. None
// in a "once a session" game: its room is only at the first mission, and each mission after has its own weapons.

#using_animtree( "generic_human" );

// from maps\_coop::players_init (the level's precache time)
precache()
{
	level.coop_looks_body = [];
	level.coop_looks_head = [];
	level.coop_looks_hands = [];
	level.coop_looks_spare = [];
	for ( i = 0; i < 2; i++ )
	{
		// (the head that goes with a chosen body that has none in it, while no head is chosen: head_spare)
		level.coop_looks_spare[ i ] = getdvar( "coop_looks_wear_spare" + i );
		if ( level.coop_looks_spare[ i ] != "" )
			precachemodel( level.coop_looks_spare[ i ] );
		level.coop_looks_body[ i ] = getdvar( "coop_looks_wear_body" + i );
		level.coop_looks_head[ i ] = getdvar( "coop_looks_wear_head" + i );
		level.coop_looks_hands[ i ] = getdvar( "coop_looks_wear_hands" + i );
		if ( level.coop_looks_hands[ i ] != "" )
			precachemodel( level.coop_looks_hands[ i ] );
		if ( level.coop_looks_body[ i ] != "" )
			precachemodel( level.coop_looks_body[ i ] );
		if ( level.coop_looks_head[ i ] != "" )
			precachemodel( level.coop_looks_head[ i ] );
	}
	level thread hands_watch();
	level.coop_looks_weapons = [];
	if ( getdvar( "coop_looks_slots" ) == "1" )
	{
		level.coop_looks_slots = true;
		// the room's weapons: registered now (a weapon is given later only if it was); the list is the zones' own, so each is
		// there
		if ( getdvar( "coop_looks_session" ) != "1" )
		{
			count = cooplooksweapons();
			most = 0;
			most_of = "";
			for ( i = 0; i < count; i++ )
			{
				level.coop_looks_weapons[ i ] = cooplooksweapon( i );
				precacheitem( level.coop_looks_weapons[ i ] );
				bones = cooplooksbones( getweaponmodel( level.coop_looks_weapons[ i ] ) );
				if ( bones > most )
				{
					most = bones;
					most_of = level.coop_looks_weapons[ i ];
				}
			}
			// (a character may have 128 bones with its weapon: bones_of)
			if ( count )
				cooplog( "looks: the room's weapons' models have at most " + most + " bones (" + most_of + ")" );
		}
		for ( i = 0; i < 2; i++ )
		{
			precachemodel( "coop_look_b" + i + "a" );
			precachemodel( "coop_look_b" + i + "b" );
			precachemodel( "coop_look_h" + i + "a" );
			precachemodel( "coop_look_h" + i + "b" );
		}
		level thread try_watch();
		precachemodel( "tag_origin" ); // (the anchor that holds a player in the room)
		level.coop_looks_room_pending = true; // (maps\_introscreen waits for it: intro_wait)
		level thread room();
	}
}

// Each player's first-person hands (MW2 Enhanced's sync_viewmodel and hands_for). The level's scripts give hands to level.player
// only (maps\_loadout's setViewmodel, a scene's own later); game.dll gives player 2 the same while he has none, so that he never
// holds a weapon without hands. From then on, each frame: what the level gave player 1 (any hands this file did not put on him)
// are the mission's; the first ones are the loadout's. A player with a choice wears it in place of the loadout's hands; a
// scene's own hands are everyone's. Level variables only: a saved game has them. The same on both PCs of a network game.
hands_watch()
{
	level.coop_hands_mission = "";
	level.coop_hands_own = "";
	while ( true )
	{
		wait 0.05;
		hands_sync();
	}
}

hands_sync()
{
	if ( !isdefined( level.players ) || level.players.size < 1 || !isdefined( level.coop_hands_mission ) )
		return;
	h = cooplookshands( 0 );
	if ( h != "" && ( !isdefined( level.coop_hands_worn ) || h != level.coop_hands_worn ) && h != level.coop_hands_mission )
	{
		level.coop_hands_mission = h;
		if ( level.coop_hands_own == "" )
			level.coop_hands_own = h;
		cooplog( "looks: the mission's first-person hands: " + h + " (the loadout's: " + level.coop_hands_own + ")" );
	}
	if ( level.coop_hands_mission == "" )
		return;
	for ( n = 0; n < level.players.size && n < 2; n++ )
		hands_put( n );
}

// the hands player index wears now: his choice for the loadout's, else the mission's
hands_for( n )
{
	if ( level.coop_hands_mission == level.coop_hands_own && level.coop_looks_hands[ n ] != "" )
		return level.coop_looks_hands[ n ];
	return level.coop_hands_mission;
}

hands_put( n )
{
	want = hands_for( n );
	if ( want == "" )
		return;
	if ( cooplookshands( n ) != want )
	{
		level.players[ n ] setviewmodel( want );
		cooplog( "looks: player " + ( n + 1 ) + "'s first-person hands: " + want );
	}
	if ( n == 0 )
		level.coop_hands_worn = want;
}

// player index's choice of hands: a catalog model (registered now where the level did not precache it: the room), "" for the
// mission's own
hands_wear( n, hands_model )
{
	if ( hands_model == level.coop_looks_hands[ n ] )
		return;
	if ( hands_model != "" && !cooplooksregister( hands_model ) )
		hands_model = "";
	level.coop_looks_hands[ n ] = hands_model;
	hands_put( n );
}

// QA (CoopLooks.cpp): coop_looks_try "<player index> <body> [<head>]" puts catalog models on the player's character through the
// slots; coop_looks_final the same with the models registered for good (as the room's choice will be when it closes)
try_watch()
{
	setdvar( "coop_looks_try", "" );
	setdvar( "coop_looks_final", "" );
	while ( true )
	{
		wait 0.05;
		for ( f = 0; f < 2; f++ )
		{
			name = "coop_looks_try";
			if ( f )
				name = "coop_looks_final";
			t = getdvar( name );
			if ( t == "" )
				continue;
			setdvar( name, "" );
			a = strtok( t, " " );
			if ( a.size < 2 )
				continue;
			head = "";
			if ( a.size > 2 )
				head = a[ 2 ];
			if ( f )
				wear_final( int( a[ 0 ] ), a[ 1 ], head );
			else
				wear_slots( int( a[ 0 ] ), a[ 1 ], head );
		}
	}
}

// the character of player index (maps\_coop::body_follow's), or undefined
looks_character( index )
{
	if ( !isdefined( level.coop_bodies ) || !isdefined( level.coop_bodies[ index ] ) )
		return undefined;
	return level.coop_bodies[ index ];
}

// ent: a character. Its head off (the soldier's, a catalog head or a head slot)
heads_off( ent )
{
	for ( k = ent getattachsize() - 1; k >= 0; k-- )
	{
		model = ent getattachmodelname( k );
		if ( issubstr( model, "head" ) || issubstr( model, "coop_look_h" ) )
			ent detach( model, ent getattachtagname( k ) );
	}
}

// player index's character wears body and head (catalog models; head "" or a complete body: none) through his slots
wear_slots( index, body_model, head_model )
{
	ent = looks_character( index );
	if ( !isdefined( ent ) )
		return false;
	if ( !isdefined( level.coop_looks_alt ) )
		level.coop_looks_alt = [];
	alt = "a";
	if ( isdefined( level.coop_looks_alt[ index ] ) && level.coop_looks_alt[ index ] == "a" )
		alt = "b";
	slot_b = "coop_look_b" + index + alt;
	slot_h = "coop_look_h" + index + alt;
	if ( !cooplooksdress( slot_b, body_model ) )
		return false;
	if ( head_model == "" )
		head_model = cooplooksheadfor( body_model ); // (the soldier's own head comes off below: nobody walks headless)
	wear_head = "";
	if ( head_model != "" && !complete( body_model ) && cooplooksdress( slot_h, head_model ) )
		wear_head = slot_h;
	level.coop_looks_alt[ index ] = alt;
	heads_off( ent );
	if ( !bones_swap( ent, slot_b ) )
		return false;
	ent setmodel( slot_b );
	if ( wear_head != "" && !bones_fit( ent, wear_head ) )
		wear_head = "";
	if ( wear_head != "" )
		ent attach( wear_head, "", true );
	head_point( ent );
	log_look( index, ent, body_model + " " + head_model );
	return true;
}

// player index's character wears body and head registered for good (precached in the running level: the room's choice)
wear_final( index, body_model, head_model )
{
	ent = looks_character( index );
	if ( !isdefined( ent ) || !cooplooksregister( body_model ) )
		return false;
	if ( head_model == "" )
		head_model = cooplooksheadfor( body_model ); // (as wear_slots)
	wear_head = "";
	if ( head_model != "" && !complete( body_model ) && cooplooksregister( head_model ) )
		wear_head = head_model;
	heads_off( ent );
	if ( !bones_swap( ent, body_model ) )
		return false;
	ent setmodel( body_model );
	if ( wear_head != "" && !bones_fit( ent, wear_head ) )
		wear_head = "";
	if ( wear_head != "" )
		ent attach( wear_head, "", true );
	head_point( ent );
	level.coop_looks_body[ index ] = body_model;
	level.coop_looks_head[ index ] = wear_head;
	log_look( index, ent, "registered" );
	return true;
}

log_look( index, ent, what )
{
	t = "looks: player " + ( index + 1 ) + "'s body " + ent.model;
	count = ent getattachsize();
	for ( k = 0; k < count; k++ )
		t = t + ", " + ent getattachmodelname( k ) + " on " + ent getattachtagname( k );
	cooplog( t + " (" + what + "; " + bones_of( ent ) + " bones)" );
}

// The bones of ent's models together. The game ends the level with an error when an entity would have more than 128 (its
// "dobj for xmodel ... has more than 128 bones": a body with its head in it and another head on it and a rifle with a scope
// and a launcher, QA 2026-12-22), so a model goes on only when it fits (bones_fit).
bones_of( ent )
{
	total = cooplooksbones( ent.model );
	count = ent getattachsize();
	for ( k = 0; k < count; k++ )
		total += cooplooksbones( ent getattachmodelname( k ) );
	return total;
}

// may ent take this model too?
bones_fit( ent, model )
{
	return bones_of( ent ) + cooplooksbones( model ) <= 128;
}

// may ent's own model become this one, with what is attached to it?
bones_swap( ent, model )
{
	total = bones_of( ent ) - cooplooksbones( ent.model ) + cooplooksbones( model );
	if ( total <= 128 )
		return true;
	cooplog( "looks: the body " + model + " is not put on: " + total + " bones with what the character carries, the game takes 128" );
	return false;
}

// has player index's body its head in it: the chosen body, or with none chosen the mission's own (the SAS missions' men)
whole( index, body_model )
{
	if ( body_model != "" )
		return complete( body_model );
	if ( isdefined( level.coop_looks_own ) && isdefined( level.coop_looks_own[ index ] ) )
		return complete( level.coop_looks_own[ index ].model );
	return false;
}

body( index )
{
	if ( !isdefined( level.coop_looks_body ) || !isdefined( level.coop_looks_body[ index ] ) )
		return "";
	return level.coop_looks_body[ index ];
}

head( index )
{
	if ( !isdefined( level.coop_looks_head ) || !isdefined( level.coop_looks_head[ index ] ) )
		return "";
	return level.coop_looks_head[ index ];
}

// a body with its head in it (body_complete_*: the story's men)
complete( model )
{
	return issubstr( model, "body_complete" );
}

// does the chosen look leave out this attachment of the friendly soldier the body copies (his head)?
replaces( index, attachment )
{
	if ( !issubstr( attachment, "head" ) )
		return false;
	if ( head( index ) != "" )
		return true;
	return complete( body( index ) );
}

// has the mission's own man of player index a head of his own to keep under a chosen body (a model on him: the Marines', the
// SAS men of Hunted; not the men who are one model: Gaz, Price and the SAS of Blackout)?
own_head( index )
{
	if ( !isdefined( level.coop_looks_own ) || !isdefined( level.coop_looks_own[ index ] ) )
		return false;
	own = level.coop_looks_own[ index ];
	for ( k = 0; k < own.models.size; k++ )
		if ( issubstr( own.models[ k ], "head" ) )
			return true;
	return false;
}

// maps\_coop's body_follow, a level without the fitting room: the head player index's chosen body wears when it has none in
// it, no head is chosen and the mission's own man has none to keep: the one that goes with the body (game.dll loaded its
// bundle with the level: coop_looks_wear_spare<n>). "" when there is no need, or none came.
head_spare( index )
{
	if ( body( index ) == "" || complete( body( index ) ) || head( index ) != "" || own_head( index ) )
		return "";
	if ( !isdefined( level.coop_looks_spare ) || !isdefined( level.coop_looks_spare[ index ] ) )
		return "";
	return level.coop_looks_spare[ index ];
}

// has ent a bone of that name (its model's own, or one of a model on it: a head's j_head)?
has_bone( ent, bone )
{
	if ( cooplookshasbone( ent.model, bone ) )
		return true;
	count = ent getattachsize();
	for ( k = 0; k < count; k++ )
		if ( cooplookshasbone( ent getattachmodelname( k ), bone ) )
			return true;
	return false;
}

// ent: a player's character whose models changed (a body, a head put on or taken off), or one just made. The nickname's point
// (maps\_coop's anchor, ent.coop_anchor) is put on its head's bone again: the game takes a linked entity off its parent, with
// no word, as soon as the bone it is on leaves the parent's models (KisakCOD g_utils.cpp G_UpdateTagInfo: a head that comes
// off takes j_head with it), and the point then stayed where the body last was (QA 2026-12-22, lpsp3: the nickname at the
// fitting room's place). A character with no head on it (a head left out: the game's 128 bones): the point over its body,
// linked to no bone, as a link to a bone the models have not ends the level with a script error (QA lpsp2).
head_point( ent )
{
	has_head = has_bone( ent, "j_head" );
	was = !isdefined( ent.coop_no_head );
	if ( has_head )
		ent.coop_no_head = undefined;
	else
		ent.coop_no_head = true;
	if ( !isdefined( ent.coop_anchor ) )
		return;
	ent.coop_anchor unlink();
	if ( has_head )
	{
		ent.coop_anchor linkto( ent, "j_head", ( 0, 0, 0 ), ( 0, 0, 0 ) ); // on the bone (an offset here is in the bone's axes: sideways on j_head)
		return;
	}
	ent.coop_anchor.origin = ent.origin + ( 0, 0, 62 );
	ent.coop_anchor linkto( ent );
	if ( was )
		cooplog( "looks: the body " + ent.model + " has no head on it: the nickname's point is over the body" );
}

// maps\_coop's body_follow: the mission's own look of player index, the soldier his body copies (his model and everything on it
// but the weapon), before the choice takes anything off
own_look( index, guy )
{
	if ( !isdefined( level.coop_looks_own ) )
		level.coop_looks_own = [];
	own = spawnstruct();
	own.model = guy.model;
	own.models = [];
	own.tags = [];
	count = guy getattachsize();
	for ( k = 0; k < count; k++ )
	{
		tag = guy getattachtagname( k );
		if ( tag == "tag_weapon_right" || tag == "tag_weapon_left" || tag == "tag_inhand" )
			continue;
		own.models[ own.models.size ] = guy getattachmodelname( k );
		own.tags[ own.tags.size ] = tag;
	}
	level.coop_looks_own[ index ] = own;
}

// ent wears player index's look: body_model / head_model catalog models, "" for the mission's own. alt "a" or "b": through his
// slots of that pair (the room); "": registered for good (the room's choice as it closes). The soldier's gear stays on; his head
// only while no head is chosen and the body is not one with its head in it. A weapon in its hands stays.
dress( ent, index, body_model, head_model, alt )
{
	if ( !isdefined( level.coop_looks_own ) || !isdefined( level.coop_looks_own[ index ] ) )
		return false;
	own = level.coop_looks_own[ index ];
	model = own.model;
	if ( body_model != "" )
	{
		if ( alt != "" && cooplooksdress( "coop_look_b" + index + alt, body_model ) )
			model = "coop_look_b" + index + alt;
		else if ( alt == "" && cooplooksregister( body_model ) )
			model = body_model;
		else
			body_model = "";
	}
	head = "";
	no_head = whole( index, body_model ); // (a body with its head in it wears no other)
	// nobody walks headless: a chosen body with no head in it, no head chosen and none on the mission's own man to keep (he is
	// one model): the head that goes with the body (the catalog's; in a level without the room game.dll loaded its bundle)
	if ( head_model == "" && body_model != "" && !no_head && !own_head( index ) )
		head_model = cooplooksheadfor( body_model );
	if ( head_model != "" && !no_head )
	{
		if ( alt != "" && cooplooksdress( "coop_look_h" + index + alt, head_model ) )
			head = "coop_look_h" + index + alt;
		else if ( alt == "" && cooplooksregister( head_model ) )
			head = head_model;
	}
	// what stays in its hands, the body, the chosen head and the soldier's gear together: within the game's 128 bones (bones_of),
	// the head first, then as much of the gear as fits (a head left out: the soldier's own stays)
	held = 0;
	for ( k = ent getattachsize() - 1; k >= 0; k-- )
	{
		tag = ent getattachtagname( k );
		if ( tag == "tag_weapon_right" || tag == "tag_weapon_left" || tag == "tag_inhand" )
			held += cooplooksbones( ent getattachmodelname( k ) );
	}
	total = held + cooplooksbones( model );
	if ( total > 128 )
	{
		cooplog( "looks: player " + ( index + 1 ) + "'s body " + model + " is not put on: " + total + " bones with what is in its hands, the game takes 128" );
		return false;
	}
	for ( k = ent getattachsize() - 1; k >= 0; k-- )
	{
		tag = ent getattachtagname( k );
		if ( tag != "tag_weapon_right" && tag != "tag_weapon_left" && tag != "tag_inhand" )
			ent detach( ent getattachmodelname( k ), tag );
	}
	if ( head != "" && total + cooplooksbones( head ) > 128 )
	{
		cooplog( "looks: player " + ( index + 1 ) + "'s head " + head_model + " is left out: " + ( total + cooplooksbones( head ) ) + " bones with it, the game takes 128" );
		head = "";
	}
	if ( head != "" )
		total += cooplooksbones( head );
	ent setmodel( model );
	for ( k = 0; k < own.models.size; k++ )
	{
		if ( issubstr( own.models[ k ], "head" ) && ( head != "" || no_head ) )
			continue;
		if ( total + cooplooksbones( own.models[ k ] ) > 128 )
		{
			cooplog( "looks: player " + ( index + 1 ) + "'s " + own.models[ k ] + " is left off: " + ( total + cooplooksbones( own.models[ k ] ) ) + " bones with it, the game takes 128" );
			continue;
		}
		total += cooplooksbones( own.models[ k ] );
		ent attach( own.models[ k ], own.tags[ k ] );
	}
	if ( head != "" )
		ent attach( head, "", true );
	head_point( ent );
	return true;
}

// maps\_introscreen patch (introscreen_delay, after its two frame ends): the mission's title, and its intro with it, waits for
// the fitting room
intro_wait()
{
	while ( isdefined( level.coop_looks_room_pending ) && level.coop_looks_room_pending )
		level waittill( "coop_looks_done" );
}

room_done()
{
	level.coop_looks_room_pending = false;
	level notify( "coop_looks_done" );
}

// (from precache: a level with the room's slots) the room at the mission's start, or why not
room()
{
	setdvar( "coop_looks_hold", "0" );
	why = "";
	// both characters made (maps\_coop: the soldier they copy may come a second or two into the level)
	for ( t = 0; t < 100; t++ )
	{
		if ( isdefined( level.coop_looks_own ) && isdefined( level.coop_looks_own[ 0 ] ) && isdefined( level.coop_looks_own[ 1 ] )
			&& isdefined( level.players ) && level.players.size > 1 )
			break;
		wait 0.05;
	}
	if ( !isdefined( level.coop_looks_own ) || !isdefined( level.coop_looks_own[ 0 ] ) || !isdefined( level.coop_looks_own[ 1 ] ) )
		why = "the players' characters were not made in 5 s";
	// the other players have their start kit (maps\_coop loadout_mirror): the room's characters hold it, and the weapons chosen
	// in the room are given in its place
	for ( t = 0; t < 80 && !isdefined( level.coop_kit_done ); t++ )
		wait 0.05;
	wait 0.1;
	if ( why == "" && isdefined( level.start_point ) && level.start_point != "default" )
		why = "the mission starts at " + level.start_point + " (the choice stays)";
	if ( why == "" && getdvar( "coop_looks_opened" ) == level.script )
		why = "the room was open in this level already (the choice stays)";
	// a mission that starts in a vehicle or a scene (MW2's Team Player, Takedown; here Crew Expendable, Charlie Don't Surf,
	// Hunted, Shock and Awe): they wear the last choice from the start, and the room opens later, at the level's first
	// checkpoint with both on foot (late_room: the game takes a checkpoint only at a safe moment). Not where the players
	// never walk before the end (Game Over), nor under a clock that runs from the start (Mile High Club: the room's hold
	// stops the script's time, not the clock on the screen)
	late = false;
	for ( n = 0; why == "" && n < 2; n++ )
	{
		p = level.players[ n ];
		if ( !isalive( p ) )
			why = "player " + ( n + 1 ) + " is not alive";
		else if ( cooplinked( p getentitynumber() ) )
		{
			why = "player " + ( n + 1 ) + " is linked at the start (a vehicle or a scene): ";
			if ( level.script == "jeepride" )
				why = why + "the mission is one ride: the choice stays";
			else if ( level.script == "airplane" )
				why = why + "the mission's clock runs from its start: the choice stays";
			else
			{
				why = why + "the room opens at the level's first checkpoint with both on foot";
				late = true;
			}
		}
	}
	if ( why != "" )
	{
		level.coop_looks_late = late;
		late_dvar = "0";
		if ( late )
			late_dvar = "1";
		setdvar( "coop_looks_late", late_dvar ); // (QA)
		level.coop_looks_why = why; // (QA)
		cooplog( "looks: the fitting room is left out: " + why );
		setdvar( "coop_looks_decided", level.script ); // (QA waits for it: the room opens or is left out)
		room_done();
		return;
	}
	open_room();
	room_done();
}

// maps\_autosave patch (tryAutoSave, once its checks have passed, before the checkpoint is taken; MW2's late_room): a room left
// for later (a linked start) opens here when both players are on foot, and the checkpoint is taken after it (a load of it does
// not open the room again). The checks are the game's own for a safe moment, for both players (maps\_coop_saves): no threat
// near, nobody hurt, down or busy. In both PCs' level scripts in the same frame.
late_room()
{
	if ( !isdefined( level.coop_looks_late ) || !level.coop_looks_late || !isdefined( level.coop_looks_slots ) )
		return;
	if ( !isdefined( level.players ) || level.players.size < 2 )
		return;
	for ( n = 0; n < 2; n++ )
	{
		p = level.players[ n ];
		if ( !isalive( p ) || cooplinked( p getentitynumber() ) )
			return;
	}
	level.coop_looks_late = false;
	setdvar( "coop_looks_late", "0" );
	if ( getdvar( "coop_looks_opened" ) == level.script )
	{
		// a checkpoint from before the room, loaded after it (the room's own checkpoint was not kept: a fight right after
		// it): the room is not opened again, the choice made in it is put on again, the weapons too (the checkpoint's
		// characters and kits are the ones from before the room)
		cooplog( "looks: a checkpoint from before the room: the room's choice is put on again" );
		for ( n = 0; n < 2; n++ )
		{
			p = level.players[ n ];
			p.coop_room_gun = p hand_gun();
			p weapons_give( n );
			choice_wear( n );
		}
		setdvar( "coop_looks_reworn", level.script ); // (QA)
		return;
	}
	level.coop_looks_why = undefined;
	cooplog( "looks: the room left for later opens at the level's first checkpoint with both on foot" );
	open_room();
}

// The room: the players to a quiet place, each before his character, the level held until both are ready, then back where
// they stood.
open_room()
{
	place = quiet_place();
	moved = triggers_off(); // (after the search, which takes a few frames)
	for ( n = 0; n < 2; n++ )
		level.players[ n ] enter( n, place );
	wait 0.25; // the clients have the room's characters
	for ( n = 0; n < 2; n++ )
		level.players[ n ] camera_tell( n );
	// the hands' row (CoopLooksRoom.cpp): where the level gave the players first-person hands
	hands_sync();
	row = "0";
	if ( level.coop_hands_own != "" )
		row = "1";
	setdvar( "coop_looks_hands_row", row );
	// the weapons' rows: where the level's weapons were registered for the room and every player stands armed (a mission that
	// starts with no weapons gives them itself later, F.N.G.'s range: nothing is given ahead of it)
	weapons_row = "0";
	if ( level.coop_looks_weapons.size )
		weapons_row = "1";
	for ( n = 0; n < 2; n++ )
		if ( level.players[ n ].coop_room_gun == "none" )
			weapons_row = "0";
	setdvar( "coop_looks_weapons_row", weapons_row );
	// a player with no weapon would see nothing on the hands' row: one of the level's weapons in his hands while the room is
	// open (game.dll hides the weapon itself there), taken again as he leaves
	if ( row == "1" && level.coop_looks_weapons.size )
		for ( n = 0; n < 2; n++ )
			level.players[ n ] hands_weapon();
	cooplog( "looks: the fitting room opens at " + place.origin + " (" + place.why + "), " + moved + " triggers out of the way, the level held; the hands' row " + row + ", the weapons' rows " + weapons_row + " (" + level.coop_looks_weapons.size + " weapons)" );
	level.coop_looks_open = true;
	// no compass, stance or ammo while the menu is up (as the level's own intros hide them: put back as they were)
	hud = [];
	hud[ 0 ] = "compass";
	hud[ 1 ] = "hud_showstance";
	hud[ 2 ] = "ammocounterhide";
	hud_was = [];
	for ( i = 0; i < hud.size; i++ )
		hud_was[ i ] = getdvar( hud[ i ] );
	setsaveddvar( "compass", 0 );
	setsaveddvar( "hud_showstance", 0 );
	setsaveddvar( "ammocounterhide", 1 );
	// game.dll holds the level from the end of this frame until both are ready, and the script time stands meanwhile: the first
	// wait may end in the hold's first frame (a thread of the time it stands at), the second only after the hold. So the room
	// closes a frame or two after the hold, in the same frame on both PCs of a network game
	setdvar( "coop_looks_decided", level.script ); // (QA)
	setdvar( "coop_looks_hold", "1" );
	wait 0.05;
	wait 0.05;
	setdvar( "coop_looks_hold", "0" );
	level.coop_looks_open = false;
	for ( i = 0; i < hud.size; i++ )
		setsaveddvar( hud[ i ], hud_was[ i ] );
	for ( n = 0; n < 2; n++ )
		level.players[ n ] leave( n );
	triggers_on();
	setdvar( "coop_looks_opened", level.script );
	// a "once a session" game (the host's lobby row, CoopLooks.cpp): this was its room; the next missions wear the choice without
	// one (both PCs in the same frame; the next session starts at "1" again)
	if ( getdvar( "coop_looks_session" ) == "1" )
		setdvar( "coop_looks_session", "3" );
	cooplog( "looks: the fitting room closed: player 1 " + getdvar( "coop_looks_m1" ) + ", player 2 " + getdvar( "coop_looks_m2" ) );
	if ( !isdefined( level.coop_looks_closed ) )
		level.coop_looks_closed = 0;
	level.coop_looks_closed++; // (QA)
}

// self: a player. Into the room: his place in it, his character before him, held there (linked to an anchor with no room to
// turn: game.dll reads his keys from the commands the server gets, which a frozen player would not send), no weapons, nobody
// hurts him.
enter( n, place )
{
	self.coop_room_from = self.origin;
	self.coop_room_angles = self getplayerangles();
	self disableweapons();
	self enableinvulnerability();
	self.ignoreme = true;
	spot = self.origin;
	yaw = place.yaw;
	if ( isdefined( place.yaws[ n ] ) )
		yaw = place.yaws[ n ];
	if ( isdefined( place.spots[ n ] ) )
		spot = place.spots[ n ];
	self setorigin( spot );
	// the view a little down to his character's chest (MW2: 5 degrees on flat ground, more where it stands lower)
	pitch = angle_180( vectortoangles( place.mannequins[ n ] + ( 0, 0, 53 ) - ( spot + ( 0, 0, 60 ) ) )[ 0 ] );
	if ( pitch < -10 )
		pitch = -10;
	if ( pitch > 25 )
		pitch = 25;
	anchor = spawn( "script_model", spot );
	anchor setmodel( "tag_origin" );
	anchor.angles = ( pitch, yaw, 0 );
	self.coop_room_anchor = anchor;
	self.coop_room_spot = spot; // (camera_tell: as the anchor was placed; game.dll moves it after)
	self.coop_room_pitch = pitch;
	self.coop_room_yaw = yaw;
	self.coop_room_eye_told = undefined;
	self setplayerangles( ( pitch, yaw, 0 ) );
	self.coop_room_prone = self getstance() == "prone";
	if ( self.coop_room_prone )
		self allowcrouch( true );
	self playerlinktodelta( anchor, "tag_origin", 1, 0, 0, 0, 0 );
	// his character, as it holds his weapon
	gun = self hand_gun();
	self.coop_room_gun = gun;
	m = spawn( "script_model", place.mannequins[ n ] );
	m.angles = ( 0, yaw + 180, 0 );
	m setmodel( level.coop_looks_own[ n ].model );
	m useanimtree( #animtree ); // (before any attach: see maps\_coop's body)
	m.coop_alt = "b";
	m.coop_gun_own = gun;
	m.coop_gun = "";
	m.coop_gun_model = "";
	m.coop_pose = "";
	m.coop_low = true; // (the room opens on the body's row)
	setdvar( "coop_looks_o" + ( n + 1 ), level.coop_looks_own[ n ].model ); // (the menu: a body with its head in it wears no other)
	self.coop_room_mannequin = m;
	m mannequin_dress( n, getdvar( "coop_looks_body" + n ), getdvar( "coop_looks_head" + n ) );
	m mannequin_gun( "" );
	self thread room_watch( n );
}

// self: a player in the room. Where his anchor and his character's head are, for game.dll's camera (MW2's camera_tell: on the
// head's row his view glides close to the head, CoopLooksRoom.cpp): coop_looks_c<n> "<anchor> <x y z of the anchor> <pitch>
// <yaw> <his eye over the anchor> <x y z of the head>". The head: the joint every body has (a head's own tag_eye is not on
// each of them).
camera_tell( n )
{
	a = self.coop_room_anchor;
	m = self.coop_room_mannequin;
	if ( !isdefined( a ) || !isdefined( m ) )
		return;
	head = m.origin + ( 0, 0, 62 ); // (a character with no head on it: where one would be)
	if ( has_bone( m, "j_head" ) )
		head = m gettagorigin( "j_head" );
	eye = self geteye();
	over = eye[ 2 ] - self.origin[ 2 ]; // (he stands at the anchor, wherever it is now)
	setdvar( "coop_looks_c" + ( n + 1 ), a getentitynumber() + " " + self.coop_room_spot[ 0 ] + " " + self.coop_room_spot[ 1 ] + " " + self.coop_room_spot[ 2 ]
		+ " " + self.coop_room_pitch + " " + self.coop_room_yaw + " " + over + " " + head[ 0 ] + " " + head[ 1 ] + " " + head[ 2 ] );
	if ( !isdefined( self.coop_room_eye_told ) )
	{
		self.coop_room_eye_told = true;
		cooplog( "looks: player " + ( n + 1 ) + "'s room camera: the anchor " + a getentitynumber() + " at " + self.coop_room_spot + ", his eye at " + eye
			+ ", his character's head at " + head );
	}
}

// self: a player's character in the room. The weapon in its hands (MW2's gun_show): the one chosen in the weapons' rows, ""
// the player's own; it stands as one who aims a rifle, a pistol or a launcher
mannequin_gun( weapon )
{
	if ( weapon == "" )
		weapon = self.coop_gun_own;
	// how it stands: at ease with the weapon lowered while the look is chosen (self.coop_low: the head's and the body's rows;
	// MW2's characters stand so, and a raised rifle hides the face), else as one who aims that weapon
	pose = "rifle";
	if ( self.coop_low )
		pose = "low";
	else if ( weapon != "none" )
	{
		class = weaponclass( weapon );
		if ( class == "pistol" )
			pose = "pistol";
		else if ( class == "rocketlauncher" )
			pose = "launcher";
	}
	if ( pose != self.coop_pose )
	{
		self.coop_pose = pose;
		if ( pose == "low" )
			self setanimknoball( %casual_stand_idle, %root, 1, 0, 1 );
		else if ( pose == "pistol" )
			self setanimknoball( %pistol_stand_aim_5, %root, 1, 0, 1 );
		else if ( pose == "launcher" )
			self setanimknoball( %RPG_stand_aim_5, %root, 1, 0, 1 );
		else
			self setanimknoball( %exposed_aim_5, %root, 1, 0, 1 );
	}
	if ( weapon == self.coop_gun )
		return;
	if ( self.coop_gun_model != "" )
		self detach( self.coop_gun_model, "tag_weapon_right" );
	self.coop_gun = weapon;
	self.coop_gun_model = "";
	if ( weapon == "none" )
		return;
	gun_model = getweaponmodel( weapon );
	if ( isdefined( gun_model ) && gun_model != "" )
	{
		if ( !has_bone( self, "tag_weapon_right" ) )
			return;
		if ( !bones_fit( self, gun_model ) )
		{
			cooplog( "looks: the room's character does not hold " + weapon + ": " + ( bones_of( self ) + cooplooksbones( gun_model ) ) + " bones with it, the game takes 128" );
			return;
		}
		self attach( gun_model, "tag_weapon_right" );
		self.coop_gun_model = gun_model;
	}
}

// self: a player in the room with no weapon. One of the level's, so that the hands' row has hands to show: a rifle where the
// room has one (both arms in the view)
hands_weapon()
{
	have = self getweaponslistprimaries();
	if ( have.size )
		return;
	w = level.coop_looks_weapons[ 0 ];
	for ( i = 0; i < level.coop_looks_weapons.size; i++ )
		if ( weaponclass( level.coop_looks_weapons[ i ] ) == "rifle" )
		{
			w = level.coop_looks_weapons[ i ];
			break;
		}
	self giveweapon( w );
	self switchtoweapon( w );
	self.coop_room_lent = w;
	cooplog( "looks: " + w + " lent to an unarmed player for the room's hands row" );
}

// self: a player in the room. game.dll notifies him "coop_looks_room" in the held frame his choice changed (coop_looks_m<n>:
// "<body> <head> <hands> <primary> <secondary> <the weapon held> <low | aim>", "-" for the mission's own): his character wears it at once, and he the hands (his weapon is up
// while he has the hands' row)
room_watch( n )
{
	self endon( "coop_looks_room_left" );
	while ( true )
	{
		self waittill( "coop_looks_room" );
		v = strtok( getdvar( "coop_looks_m" + ( n + 1 ) ), " " );
		body_model = "";
		head_model = "";
		if ( v.size > 0 && v[ 0 ] != "-" )
			body_model = v[ 0 ];
		if ( v.size > 1 && v[ 1 ] != "-" )
			head_model = v[ 1 ];
		hands_model = "";
		if ( v.size > 2 && v[ 2 ] != "-" )
			hands_model = v[ 2 ];
		held = "";
		if ( v.size > 5 && v[ 5 ] != "-" )
			held = v[ 5 ];
		low = v.size > 6 && v[ 6 ] == "low";
		look = body_model + " " + head_model;
		if ( isdefined( self.coop_room_mannequin ) && ( !isdefined( self.coop_room_mannequin.coop_look ) || self.coop_room_mannequin.coop_look != look ) )
			self.coop_room_mannequin mannequin_dress( n, body_model, head_model );
		if ( isdefined( self.coop_room_mannequin ) )
		{
			pose_was = self.coop_room_mannequin.coop_pose;
			self.coop_room_mannequin.coop_low = low;
			self.coop_room_mannequin mannequin_gun( held );
			if ( self.coop_room_mannequin.coop_pose != pose_was )
				self camera_tell( n ); // (the head's place in the new stance)
		}
		hands_wear( n, hands_model );
	}
}

// self: a player's character in the room. It wears the look through the other slot of the pair (the one it does not wear)
mannequin_dress( n, body_model, head_model )
{
	alt = "a";
	if ( self.coop_alt == "a" )
		alt = "b";
	self.coop_alt = alt;
	dress( self, n, body_model, head_model, alt );
	self.coop_look = body_model + " " + head_model; // (QA)
	log_look( n, self, "the room's character" );
}

// self: a player. The weapon in his hand, else his first one, else "none"
hand_gun()
{
	gun = self getcurrentweapon();
	if ( !isdefined( gun ) || gun == "none" )
	{
		have = self getweaponslistprimaries();
		gun = "none";
		if ( have.size )
			gun = have[ 0 ];
	}
	return gun;
}

// self: a player. Out of the room, back where he stood, as he was, wearing his choice
leave( n )
{
	self notify( "coop_looks_room_left" );
	if ( isdefined( self.coop_room_mannequin ) )
		self.coop_room_mannequin delete();
	setdvar( "coop_looks_c" + ( n + 1 ), "" );
	self unlink();
	self.coop_room_anchor delete();
	self setorigin( self.coop_room_from );
	self setplayerangles( self.coop_room_angles );
	if ( self.coop_room_prone )
	{
		self allowcrouch( false );
		self setstance( "prone" );
	}
	self.ignoreme = false;
	self disableinvulnerability();
	if ( isdefined( self.coop_room_lent ) )
	{
		self takeweapon( self.coop_room_lent );
		list = self getweaponslistprimaries();
		cooplog( "looks: the lent " + self.coop_room_lent + " taken back from player " + ( n + 1 ) + ", who has " + list.size + " weapons again" );
		self.coop_room_lent = undefined;
	}
	self enableweapons();
	self weapons_give( n );
	choice_wear( n );
}

// player n wears the room's choice (game.dll set it in the held frame: coop_looks_body<n> / coop_looks_head<n> /
// coop_looks_hands<n>, for the next levels too)
choice_wear( n )
{
	body_model = getdvar( "coop_looks_body" + n );
	head_model = getdvar( "coop_looks_head" + n );
	hands_wear( n, getdvar( "coop_looks_hands" + n ) );
	ent = looks_character( n );
	if ( isdefined( ent ) && dress( ent, n, body_model, head_model, "" ) )
	{
		level.coop_looks_body[ n ] = body_model;
		level.coop_looks_head[ n ] = "";
		if ( head_model != "" && !whole( n, body_model ) )
			level.coop_looks_head[ n ] = head_model;
		log_look( n, ent, "the room's choice" );
	}
}

// self: a player out of the room. The weapons he chose (the fourth and fifth words of coop_looks_m<n>, which game.dll set in the
// held frame: the same on both PCs; "-" the mission's own): the primary in the place of the weapon he had in hand, the
// secondary in the place of his other one (or beside it); a weapon he has already is only taken in hand, and a chosen one is
// never taken for the other. (MW2's weapons_give)
weapons_give( n )
{
	self.coop_looks_given = ""; // (QA)
	v = strtok( getdvar( "coop_looks_m" + ( n + 1 ) ), " " );
	if ( v.size < 5 )
		return;
	chosen = [];
	for ( slot = 0; slot < 2; slot++ )
	{
		chosen[ slot ] = "";
		if ( v[ 3 + slot ] != "-" )
			chosen[ slot ] = v[ 3 + slot ];
	}
	if ( chosen[ 0 ] == "" && chosen[ 1 ] == "" )
		return;
	have = self getweaponslistprimaries();
	if ( !have.size )
	{
		// a mission that starts with no weapons gives them itself later: nothing given ahead of it
		cooplog( "looks: player " + ( n + 1 ) + " has no weapons at this mission's start: the chosen ones are not given" );
		self.coop_looks_given = "none: no weapons at the start";
		return;
	}
	// the one he had in hand as the room opened is his first
	for ( i = 1; i < have.size; i++ )
		if ( isdefined( self.coop_room_gun ) && have[ i ] == self.coop_room_gun )
		{
			have[ i ] = have[ 0 ];
			have[ 0 ] = self.coop_room_gun;
		}
	given = "";
	for ( slot = 0; slot < 2; slot++ )
	{
		w = chosen[ slot ];
		if ( w == "" )
			continue;
		if ( !self hasweapon( w ) )
		{
			if ( isdefined( have[ slot ] ) && have[ slot ] != chosen[ 0 ] && have[ slot ] != chosen[ 1 ] && self hasweapon( have[ slot ] ) )
				self takeweapon( have[ slot ] );
			self giveweapon( w );
			self givemaxammo( w );
		}
		if ( slot == 0 || chosen[ 0 ] == "" )
			self switchtoweapon( w );
		given += " " + w;
	}
	kit = "";
	list = self getweaponslistprimaries();
	for ( i = 0; i < list.size; i++ )
		kit += " " + list[ i ];
	cooplog( "looks: player " + ( n + 1 ) + " takes" + given + " (had in hand " + self.coop_room_gun + "; has now" + kit + ")" );
	self.coop_looks_given = given;
}

// Where the room stands (MW2's quiet_place): the nearest path node (within 2500 units of player 1, no higher or lower than 400) at
// least 700 units from every AI, with flat ground for the players back to back and for their characters before them (layout) and
// nothing between; with none that far from the AI the one farthest from them (at least 300). Else where player 1 stands.
quiet_place()
{
	p1 = level.players[ 0 ];
	ai = getaiarray();
	items = []; // (a weapon on the ground)
	ents = getentarray();
	for ( i = 0; i < ents.size; i++ )
		if ( isdefined( ents[ i ].classname ) && getsubstr( ents[ i ].classname, 0, 7 ) == "weapon_" )
			items[ items.size ] = ents[ i ].origin;
	nodes = getallnodes();
	far = [];
	far_d = [];
	near_nodes = 0;
	for ( i = 0; i < nodes.size; i++ )
	{
		if ( i % 500 == 499 )
			wait 0.05;
		o = nodes[ i ].origin;
		if ( abs( o[ 2 ] - p1.origin[ 2 ] ) > 400 || distancesquared( o, p1.origin ) > 2500 * 2500 )
			continue;
		near_nodes++;
		nearest = 1000000000;
		for ( k = 0; k < ai.size; k++ )
		{
			d = distancesquared( ai[ k ].origin, o );
			if ( d < nearest )
				nearest = d;
		}
		if ( nearest < 300 * 300 )
			continue;
		far[ far.size ] = o;
		far_d[ far_d.size ] = nearest;
	}
	// nearest to player 1 first among those 700 away, then the farthest from the AI
	order = [];
	for ( pass = 0; pass < 2; pass++ )
	{
		picked = [];
		for ( k = 0; k < far.size && k < 40; k++ )
		{
			if ( k % 4 == 3 )
				wait 0.05;
			best = -1;
			for ( i = 0; i < far.size; i++ )
			{
				if ( isdefined( picked[ i ] ) )
					continue;
				if ( ( pass == 0 ) != ( far_d[ i ] >= 700 * 700 ) )
					continue;
				better = best < 0;
				if ( !better && pass == 0 )
					better = distancesquared( far[ i ], p1.origin ) < distancesquared( far[ best ], p1.origin );
				else if ( !better )
					better = far_d[ i ] > far_d[ best ];
				if ( better )
					best = i;
			}
			if ( best < 0 )
				break;
			picked[ best ] = true;
			order[ order.size ] = best;
		}
	}
	tried = 0;
	level.coop_looks_misfit = [];
	for ( j = 0; j < order.size; j++ )
	{
		i = order[ j ];
		for ( y = 0; y < 360; y += 45 )
		{
			place = layout( far[ i ], y );
			tried++;
			if ( tried % 16 == 15 )
				wait 0.05;
			if ( !isdefined( place ) || near_item( place.spots, items ) )
				continue;
			place.why = "a path node " + int( distance( far[ i ], p1.origin ) ) + " from player 1, " + int( sqrt( far_d[ i ] ) ) + " from the nearest AI, " + tried + " tried";
			return place;
		}
	}
	misfits = "";
	keys = getarraykeys( level.coop_looks_misfit );
	for ( k = 0; k < keys.size; k++ )
		misfits = misfits + "; " + level.coop_looks_misfit[ keys[ k ] ] + "x " + keys[ k ];
	cooplog( "looks: the places tried did not fit (" + near_nodes + " nodes near, " + far.size + " away from the AI)" + misfits );
	// none: where player 1 stands, the way he looks or the nearest way that fits
	yaw = p1 getplayerangles()[ 1 ];
	turns = [];
	turns[ 0 ] = 0;
	turns[ 1 ] = 45;
	turns[ 2 ] = -45;
	turns[ 3 ] = 90;
	turns[ 4 ] = -90;
	turns[ 5 ] = 135;
	turns[ 6 ] = -135;
	turns[ 7 ] = 180;
	for ( t = 0; t < turns.size; t++ )
	{
		place = layout( p1.origin, yaw + turns[ t ] );
		if ( isdefined( place ) )
		{
			place.why = "no quiet place found (" + tried + " tried): where player 1 stands";
			return place;
		}
	}
	// nor that: where they stand, each turned away from the other, his character as far as the room before him lets it be
	place = spawnstruct();
	place.origin = p1.origin;
	place.yaw = yaw;
	place.spots = [];
	place.yaws = [];
	place.mannequins = [];
	place.why = "no quiet place found (" + tried + " tried): where they stand";
	fwd = anglestoforward( ( 0, yaw, 0 ) );
	for ( n = 0; n < 2; n++ )
	{
		p = level.players[ n ];
		dir = away( n, fwd );
		place.yaws[ n ] = vectortoangles( dir )[ 1 ];
		eye = p.origin + ( 0, 0, 56 );
		clear = bullettrace( eye, eye + vector_scale( dir, 100 ), false, p )[ "fraction" ];
		d = 75;
		if ( clear < 1 )
		{
			d = clear * 100 - 24;
			if ( d < 40 )
				d = 40;
		}
		m = p.origin + vector_scale( dir, d ) + vector_scale( anglestoright( ( 0, place.yaws[ n ], 0 ) ), 8 );
		g = bullettrace( m + ( 0, 0, 48 ), m - ( 0, 0, 96 ), false, p );
		if ( g[ "fraction" ] < 1 )
			m = g[ "position" ];
		place.mannequins[ n ] = m;
	}
	return place;
}

// an angle in -180..180 (animscripts\utility's AngleClamp180 is no builtin in CoD4)
angle_180( a )
{
	while ( a > 180 )
		a -= 360;
	while ( a < -180 )
		a += 360;
	return a;
}

vector_scale( v, s )
{
	return ( v[ 0 ] * s, v[ 1 ] * s, v[ 2 ] * s );
}

// the way player n looks where the players stay where they stand: along fwd or back, away from the other player
away( n, fwd )
{
	along = vectordot( level.players[ n ].origin - level.players[ 1 - n ].origin, fwd );
	if ( along > 4 || ( along >= -4 && n == 0 ) )
		return fwd;
	return vector_scale( fwd, -1 );
}

// the room at o, player 1 looking toward yaw: undefined where it does not fit. The players back to back, player 1 looking toward
// yaw and player 2 the other way, each with his character close before him (75 units) and a little right of the middle (the menu
// is at the left). The other's character and the other player himself are behind him.
layout( o, yaw )
{
	place = spawnstruct();
	place.origin = o;
	place.yaw = yaw;
	place.spots = [];
	place.yaws = [];
	place.mannequins = [];
	for ( n = 0; n < 2; n++ )
	{
		place.yaws[ n ] = yaw + 180 * n;
		fwd = anglestoforward( ( 0, place.yaws[ n ], 0 ) );
		right = anglestoright( ( 0, place.yaws[ n ], 0 ) );
		spot = ground( o + vector_scale( fwd, 18 ), o[ 2 ] );
		if ( !isdefined( spot ) )
			return misfit( "no flat ground for player " + ( n + 1 ) );
		m = ground( spot + vector_scale( fwd, 75 ) + vector_scale( right, 8 ), spot[ 2 ] );
		if ( !isdefined( m ) )
			return misfit( "no flat ground for a character" );
		if ( !bullettracepassed( spot + ( 0, 0, 8 ), spot + ( 0, 0, 76 ), false, undefined ) )
			return misfit( "no room to stand" );
		if ( !bullettracepassed( spot + ( 0, 0, 60 ), m + ( 0, 0, 56 ), false, undefined ) || !bullettracepassed( spot + ( 0, 0, 30 ), m + ( 0, 0, 20 ), false, undefined ) )
			return misfit( "something between a player and his character" );
		// bushes and grass, which a bullet passes and sight does not
		eye = spot + ( 0, 0, 60 );
		if ( !sighttracepassed( eye, m + ( 0, 0, 60 ), false, undefined ) || !sighttracepassed( eye, m + ( 0, 0, 20 ), false, undefined )
			|| !sighttracepassed( eye, m + vector_scale( right, 26 ) + ( 0, 0, 40 ), false, undefined ) || !sighttracepassed( eye, m - vector_scale( right, 26 ) + ( 0, 0, 40 ), false, undefined ) )
			return misfit( "foliage between a player and his character" );
		if ( !bullettracepassed( m + ( 0, 0, 8 ), m + ( 0, 0, 76 ), false, undefined ) )
			return misfit( "no room for a character" );
		place.spots[ n ] = spot;
		place.mannequins[ n ] = m;
	}
	return place;
}

// (counts why a place did not fit; undefined)
misfit( why )
{
	if ( !isdefined( level.coop_looks_misfit ) )
		level.coop_looks_misfit = [];
	if ( !isdefined( level.coop_looks_misfit[ why ] ) )
		level.coop_looks_misfit[ why ] = 0;
	level.coop_looks_misfit[ why ]++;
	return undefined;
}

// flat ground under p, within 24 units of the height z
ground( p, z )
{
	t = bullettrace( p + ( 0, 0, 40 ), p - ( 0, 0, 64 ), false, undefined );
	if ( t[ "fraction" ] >= 1 || t[ "normal" ][ 2 ] < 0.85 || abs( t[ "position" ][ 2 ] - z ) > 24 )
		return undefined;
	return t[ "position" ];
}

// a weapon on the ground within 160 units of a spot (counted as a misfit)
near_item( spots, items )
{
	for ( i = 0; i < spots.size; i++ )
		for ( k = 0; k < items.size; k++ )
			if ( distancesquared( spots[ i ], items[ k ] ) < 160 * 160 )
			{
				misfit( "a weapon on the ground" );
				return true;
			}
	return false;
}

// The level's triggers out of the way while the room is open: 10000 units down, as common_scripts\utility::trigger_off moves one
// (a trigger the level turned off already is left as it is). A player in the room touches none: no flag of the story is set,
// nothing spawns or saves. They come back when the players are back where they stood. Returns how many were moved.
triggers_off()
{
	level.coop_looks_triggers = [];
	ents = getentarray();
	for ( i = 0; i < ents.size; i++ )
	{
		e = ents[ i ];
		if ( !isdefined( e.classname ) || getsubstr( e.classname, 0, 7 ) != "trigger" )
			continue;
		if ( isdefined( e.realorigin ) && e.origin != e.realorigin )
			continue;
		e.coop_looks_origin = e.origin;
		e.origin = e.origin + ( 0, 0, -10000 );
		level.coop_looks_triggers[ level.coop_looks_triggers.size ] = e;
	}
	return level.coop_looks_triggers.size;
}

triggers_on()
{
	for ( i = 0; i < level.coop_looks_triggers.size; i++ )
	{
		e = level.coop_looks_triggers[ i ];
		if ( isdefined( e ) && isdefined( e.coop_looks_origin ) )
		{
			e.origin = e.coop_looks_origin;
			e.coop_looks_origin = undefined;
		}
	}
	level.coop_looks_triggers = undefined;
}
