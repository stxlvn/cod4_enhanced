// Players who ride in a helicopter as first-person rigs (the ways in of armada, cargoship and hunted, Blackout's evac): the
// other player sees a double of his body that sits in a rider's place and is linked to the helicopter. (The _coop body stands
// upright at the player's origin, through the cabin floor; _coop leaves it out while his coop_scene_hide is set.)

// player <index> gets a double in the helicopter that sits in <animation> with the anchor at <off> (forward, left, up in
// tag_detach's axes) and turned by <yaw>; his weapon in its hands. Waits until he has a body to copy.
seat( p, index, heli, animation, off, yaw )
{
	while ( !isdefined( level.coop_bodies ) || !isdefined( level.coop_bodies[ index ] ) )
		wait 0.05;
	place = spawn( "script_model", heli gettagorigin( "tag_detach" ) );
	place setmodel( "tag_origin" );
	place linkto( heli, "tag_detach", off, ( 0, yaw, 0 ) );
	double = double_of( index, place.origin );
	double.coop_place = place;
	weapon = p getcurrentweapon();
	if ( isdefined( weapon ) && weapon != "none" )
		double attach( getweaponmodel( weapon ), "tag_weapon_right" );
	double linkto( place, "tag_origin", ( 0, 0, 0 ), ( 0, 0, 0 ) );
	double thread sit( place, animation );
	return double;
}

unseat( double )
{
	double.coop_place delete();
	double delete();
}

// the same until his own body is shown again
seat_while_hidden( index, heli, animation, off, yaw )
{
	heli endon( "death" );
	double = seat( self, index, heli, animation, off, yaw );
	if ( getdvar( "coop_qa_ridecam" ) != "" )
		qa_bones( heli, double, "double " + index );
	while ( isdefined( self ) && isdefined( self.coop_scene_hide ) )
		wait 0.05;
	unseat( double );
}


// a copy of player <index>'s body at <origin>, without a weapon, seen by the other player only
#using_animtree( "generic_human" );
double_of( index, origin )
{
	body = level.coop_bodies[ index ];
	double = spawn( "script_model", origin );
	double setmodel( body.model );
	double useanimtree( #animtree );
	count = body getattachsize();
	for ( k = 0; k < count; k++ )
	{
		tag = body getattachtagname( k );
		if ( tag == "tag_weapon_right" || tag == "tag_weapon_left" || tag == "tag_inhand" )
			continue;
		double attach( body getattachmodelname( k ), tag );
	}
	double notsolid();
	double thread shown_to( 1 - index );
	double thread maps\_coop::tpose_watch( index, "helicopter seat double" );
	return double;
}

// coopshowonlyto again and again: the DLL's list of such entities is not in a save, a checkpoint loaded during the ride would
// show each player his own double
shown_to( n )
{
	self endon( "death" );
	for ( ;; )
	{
		if ( getdvar( "coop_qa_ridecam" ) != "" )
			self coopshowonlyto( getdvarint( "coop_qa_ridecam" ) ); // (QA: for the player who is the camera)
		else
			self coopshowonlyto( n );
		wait 0.25;
	}
}

// <animation> on and on at the anchor's tag, until the double is told to stop (notify "coop_seat_end")
sit( anchor, animation )
{
	self endon( "death" );
	self endon( "coop_seat_end" );
	for ( ;; )
		anchor maps\_vehicle_aianim::animontag( self, "tag_origin", animation );
}

// a point in the helicopter's tag_detach axes: forward, right, up
local( heli, point )
{
	ang = heli gettagangles( "tag_detach" );
	d = point - heli gettagorigin( "tag_detach" );
	return "(" + int( vectordot( d, anglestoforward( ang ) ) ) + " " + int( vectordot( d, anglestoright( ang ) ) ) + " " + int( vectordot( d, anglestoup( ang ) ) ) + ")";
}

yaw_in( heli, yaw )
{
	y = int( yaw - heli gettagangles( "tag_detach" )[ 1 ] );
	while ( y > 180 )
		y = y - 360;
	while ( y < -180 )
		y = y + 360;
	return y;
}

// ---- QA (dvar coop_qa_ride) ----
//
// "cam <n> <forward> <left> <up> <pitch> <yaw>": player n becomes a camera fixed to the helicopter there, who sees the doubles
// "eyes": where the players' eyes and the riders' heads, hips and feet are; "probe": the same, then a body in each rider's idle
// in turn ("probe keep": each stays 4 s longer); "track": the players' eyes every half second. All in the dvar coop_qa_log.
qa( heli, anims )
{
	if ( !isdefined( anims ) )
	{
		anims = [];
		for ( seat = 2; seat < 8; seat++ )
			anims[ anims.size ] = level.vehicle_aianims[ "blackhawk" ][ seat ].idle;
	}
	setdvar( "coop_qa_ride", "" );
	setdvar( "coop_qa_ridecam", "" );
	setdvar( "coop_qa_log", "" ); // (a dvar's first set is not in the console log)
	while ( isdefined( heli ) )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_ride" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_ride", "" );
		w = strtok( cmd, " " );
		if ( w[ 0 ] == "cam" && w.size >= 7 )
		{
			p = level.players[ int( w[ 1 ] ) ];
			if ( isdefined( level.coop_qa_cam ) )
				level.coop_qa_cam delete();
			cam = spawn( "script_model", heli gettagorigin( "tag_detach" ) );
			cam setmodel( "tag_origin" );
			cam linkto( heli, "tag_detach", ( int( w[ 2 ] ), int( w[ 3 ] ), int( w[ 4 ] ) ), ( int( w[ 5 ] ), int( w[ 6 ] ), 0 ) );
			level.coop_qa_cam = cam;
			p unlink();
			p disableweapons();
			p playerlinktoabsolute( cam, "tag_origin" );
			setdvar( "coop_qa_ridecam", w[ 1 ] );
		}
		else if ( w[ 0 ] == "probe" )
			qa_probe( heli, anims, w.size > 1 );
		else if ( w[ 0 ] == "track" )
			thread qa_track( heli );
		else if ( w[ 0 ] == "eyes" )
			qa_eyes( heli );
	}
}

// the players' eyes every half second for half a minute
qa_track( heli )
{
	start = gettime();
	while ( isdefined( heli ) && gettime() - start < 30000 )
	{
		t = "ride: " + ( gettime() - start );
		for ( i = 0; i < level.players.size; i++ )
			t = t + " p" + i + " " + local( heli, level.players[ i ] geteye() ) + " yaw " + yaw_in( heli, level.players[ i ] getplayerangles()[ 1 ] ) + " angles " + level.players[ i ] getplayerangles() + " heli " + heli gettagangles( "tag_detach" );
		setdvar( "coop_qa_log", t );
		wait 0.5;
	}
}

qa_eyes( heli )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		setdvar( "coop_qa_log", "ride: player " + i + " origin " + local( heli, p.origin ) + " eye " + local( heli, p geteye() ) + " yaw " + yaw_in( heli, p getplayerangles()[ 1 ] ) + " pitch " + int( p getplayerangles()[ 0 ] ) + " stance " + p getstance() );
		wait 0.05;
	}
	ai = getaiarray();
	for ( k = 0; k < ai.size; k++ )
	{
		if ( distance( ai[ k ].origin, heli.origin ) > 250 )
			continue;
		name = "ai";
		if ( isdefined( ai[ k ].animname ) )
			name = name + " " + ai[ k ].animname;
		if ( isdefined( ai[ k ].pos ) )
			name = name + " seat " + ai[ k ].pos;
		qa_bones( heli, ai[ k ], name );
	}
}

qa_bones( heli, guy, name )
{
	setdvar( "coop_qa_log", "ride: " + name + " head " + local( heli, guy gettagorigin( "j_head" ) ) + " hips " + local( heli, guy gettagorigin( "j_mainroot" ) ) + " feet " + local( heli, guy gettagorigin( "j_ankle_le" ) ) + local( heli, guy gettagorigin( "j_ankle_ri" ) ) + " yaw " + yaw_in( heli, guy gettagangles( "j_mainroot" )[ 1 ] ) + " head yaw " + yaw_in( heli, guy gettagangles( "j_head" )[ 1 ] ) );
	wait 0.05;
}

qa_probe( heli, anims, keep )
{
	qa_eyes( heli );
	anchor = spawn( "script_model", heli gettagorigin( "tag_detach" ) );
	anchor setmodel( "tag_origin" );
	anchor linkto( heli, "tag_detach", ( 0, 0, 0 ), ( 0, 0, 0 ) );
	for ( seat = 0; seat < anims.size; seat++ )
	{
		d = double_of( 0, anchor.origin );
		d linkto( anchor, "tag_origin", ( 0, 0, 0 ), ( 0, 0, 0 ) );
		d thread sit( anchor, anims[ seat ] );
		wait 0.5;
		qa_bones( heli, d, "anim " + seat );
		if ( keep )
			wait 4;
		d delete();
	}
	anchor delete();
}
