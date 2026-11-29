// Shock and Awe (airlift) for two players: the Sea Knight rides (plan: stage 2 "airlift", stage 3 Shock and Awe, MW2 row
// "vehicle ride: second seat").
//
// The game puts level.player on the Mark 19 at the side door for every ride; player 2 stayed where he spawned, in the desert,
// while the helicopter flew off across the city (QA airlift_look: 26000 units apart after 45 s). Text patches of airlift.gsc
// call this module in a session:
// - every time the gunner mounts the gun (the start, the Smoketown LZ), the other player rides in the cabin behind him on a spot
//   of his own (linked to the helicopter near tag_turret_exit, standing behind the pilots, free to look around): carried in with a
//   view lerp when he is near, put there when he is not (the first ride starts with him at his spawn);
// - when the gunner dismounts (Smoketown, Cobra streets) the other player stands on the cabin floor and walks out himself;
// - the helicopter leaves only when every living player is out: each one is aboard after a dismount until he touches the rear
//   door trigger or walks 400 units from the gun (the game left when level.playerInSeaknight went false, which that trigger set
//   for whoever touched it first);
// - the gun at the Smoketown LZ waits until both players are at the helicopter, at most 30 s;
// - the last take-off after the wounded pilot is put down waits for the other player in the cabin, at most 30 s, then he rides
//   along anyway (seated).

#include common_scripts\utility;
#include maps\_utility;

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

// the cabin spot: behind the gunner's exit spot, in the helicopter's frame (QA: coop_qa_cabinoff "<forward> <right> <up>")
cabin_offset()
{
	// QA frames of five spots: this one stands in the cabin behind the pilots (-48 0 0 was inside a marine, three others outside
	// the hull)
	off = ( -90, -30, 0 );
	if ( getdvar( "coop_qa_cabinoff" ) != "" )
	{
		w = strtok( getdvar( "coop_qa_cabinoff" ), " " );
		off = ( int( w[ 0 ] ), int( w[ 1 ] ), int( w[ 2 ] ) );
	}
	return off;
}

// seaknight_player_mount_gun: the gunner is on the gun, the others ride in the cabin
ride_start()
{
	if ( !coop_on() )
		return;
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread cabin_ride();
}

cabin_ride()
{
	if ( isdefined( self.coop_cabin ) )
		return;
	heli = level.seaknight;
	angles = heli gettagangles( "tag_turret_exit" );
	off = cabin_offset();
	spot = heli gettagorigin( "tag_turret_exit" ) + anglestoforward( angles ) * off[ 0 ] + anglestoright( angles ) * off[ 1 ] + ( 0, 0, off[ 2 ] );
	anchor = spawn( "script_model", spot );
	anchor setmodel( "tag_origin" );
	// facing the helicopter's front (the tag faces the tail: after the lerp his view went into the dark cabin, QA n10; now he
	// looks out of the windshield)
	anchor.angles = heli.angles;
	anchor linkto( heli, "tag_turret_exit" );
	self.coop_cabin = anchor;
	if ( distance( self.origin, spot ) < 600 )
		anchor maps\_coop_common::lerp_view_to_tag( self, "tag_origin", 1, 1, 60, 60, 30, 30 );
	else
		self setorigin( spot - ( 0, 0, 60 ) );
	self playerlinktodelta( anchor, "tag_origin", 1, 60, 60, 30, 30 );
	setdvar( "coop_air" + self getentitynumber(), "cabin" );
	setdvar( "coop_qa_airtag", "tag " + angles + " heli " + heli.angles + " off " + off ); // (QA)
}

// seaknight_player_dismount_gun: the others stand on the cabin floor; everybody is aboard until he leaves by the rear door
ride_end()
{
	if ( !coop_on() )
		return;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread watch_out();
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isdefined( p.coop_cabin ) )
			continue;
		anchor = p.coop_cabin;
		p.coop_cabin = undefined;
		p unlink();
		ground = bullettrace( anchor.origin, anchor.origin - ( 0, 0, 120 ), false, p );
		p setorigin( ground[ "position" ] );
		anchor delete();
		setdvar( "coop_air" + p getentitynumber(), "floor" );
	}
}

// the helicopter's waits for "the player out" (Smoketown, Cobra streets): true while a living player is still aboard
anyone_in_seaknight()
{
	if ( !coop_on() )
		return level.playerInSeaknight;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && in_seaknight( p ) )
			return true;
	}
	return false;
}

in_seaknight( p )
{
	if ( isdefined( p.coop_cabin ) )
		return true;
	return isdefined( p.coop_air_aboard ) && p.coop_air_aboard;
}

// after a dismount a player is aboard until he touches the rear door trigger (the game's own "player out": trigger_seaknight,
// moved to tag_door_rear) or is 400 units from the gun's exit spot (the QA's teleports, a jump out of the side door)
watch_out()
{
	self notify( "coop_air_watch" );
	self endon( "coop_air_watch" );
	self endon( "death" );
	self.coop_air_aboard = true;
	door = getent( "trigger_seaknight", "targetname" );
	for ( ;; )
	{
		wait 0.05;
		if ( isdefined( door ) && self istouching( door ) )
		{
			why = "door";
			break;
		}
		d = distance( self.origin, level.seaknight gettagorigin( "tag_turret_exit" ) );
		if ( d > 400 )
		{
			why = "far " + int( d );
			break;
		}
	}
	setdvar( "coop_qa_airwhy" + self getentitynumber(), why + " at " + self.origin ); // (QA)
	self.coop_air_aboard = false;
	setdvar( "coop_air" + self getentitynumber(), "out" );
}

// before the gun at the Smoketown LZ can be used: both players at the helicopter, at most <seconds>
wait_all_near( dist, seconds )
{
	if ( !coop_on() )
		return;
	for ( t = 0; t < seconds; t += 0.25 )
	{
		far = false;
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( isalive( p ) && distance2d( p.origin, level.seaknight gettagorigin( "tag_turret_exit" ) ) > dist )
				far = true;
		}
		if ( !far )
			return;
		wait 0.25;
	}
	setdvar( "coop_air_waitnear", "timeout" );
}

// after the wounded pilot is put down: the others at the helicopter (at most 30 s), then they ride in the cabin
final_boarding()
{
	if ( !coop_on() )
		return;
	for ( t = 0; t < 30; t += 0.25 )
	{
		out = false;
		list = others();
		for ( i = 0; i < list.size; i++ )
		{
			if ( distance( list[ i ].origin, level.seaknight gettagorigin( "tag_turret_exit" ) ) > 300 )
				out = true;
		}
		if ( !out )
			break;
		wait 0.25;
	}
	list = others();
	for ( i = 0; i < list.size; i++ )
		list[ i ] thread cabin_ride();
}
