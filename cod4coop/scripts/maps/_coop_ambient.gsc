// Each player's own ambience (cod4coop/patches/maps/_ambient.gsc.patch: @replace of the game's maps\_ambient functions).
//
// The game ran the ambience on level.player: the random ambient sounds (wind, insects, distant gunfire, fly-overs: an entity
// linked to him plays them), the reverb of the ambience zone and its EQ, and the ambient triggers that change them. Player 2
// heard player 1's ambient sounds from where player 1 was, and player 1's zone. Here:
// - each player has his own sound entity, linked to him and shown on his own PC only (coopshowonlyto): each PC hears its
//   own player's ambient sounds, from his own place, and nothing of the other's;
// - each player has his own zone: an ambient trigger changes the ambience of the player who touches it; the level's own
//   calls (the level start, an "action moment", a scripted blend) change both; his zone again changes nothing (single_for);
// - reverb and EQ go to the player's own PC (coopsetreverb, coopdeactivatereverb, coopseteq, coopdeactivateeq, coopseteqlerp:
//   the game's builtins on that PC only).
// Both PCs run all of it alike (the same random numbers in the same order); only what reaches each PC's sound differs.
// Left level-wide: the ambient track itself (ambientPlay, a configstring: set_ambient, activateAmbient).

// set_ambience_single( ambience ): every player
set_ambience_single( ambience )
{
	for ( i = 0; i < level.players.size; i++ )
		single_for( level.players[ i ], ambience );
}

// set_ambience_blend( progress, inner_ambience, outer_ambience ): every player
set_ambience_blend( progress, inner_ambience, outer_ambience )
{
	for ( i = 0; i < level.players.size; i++ )
		blend_for( level.players[ i ], progress, inner_ambience, outer_ambience );
}

// start_ambient_event( track ): every player
start_ambient_event( track )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread player_events( track );
}

// (a zone he is in already changes nothing: an ambient trigger with one zone fires each frame while he stands in it, and the
// game started the ambience over each time, 20 times a second: no ambient sound played there and the reverb was set and
// taken off each frame)
single_for( p, ambience )
{
	if ( isdefined( p.coop_amb_zone ) && p.coop_amb_zone == ambience )
		return;
	p.coop_amb_zone = ambience;
	qa_log( p, "zone " + ambience );
	if ( isdefined( level.ambientEventEnt[ ambience ] ) )
		p thread player_events( ambience );
	eq_for( p, ambience, level.eq_main_track );
	p coopseteqlerp( 1, level.eq_main_track );
}

blend_for( p, progress, inner_ambience, outer_ambience )
{
	eq_for( p, outer_ambience, level.eq_main_track );
	eq_for( p, inner_ambience, level.eq_mix_track );
	p coopseteqlerp( progress, level.eq_main_track );
}

// the game's setup_eq_channels for one player (the game keeps level.eq_track[ index ] for level.player)
eq_for( p, track, eqIndex )
{
	if ( !isdefined( p.coop_eq_track ) )
	{
		p.coop_eq_track = [];
		p.coop_eq_track[ level.eq_main_track ] = "";
		p.coop_eq_track[ level.eq_mix_track ] = "";
	}
	if ( p.coop_eq_track[ eqIndex ] == track )
		return;

	p.coop_eq_track[ eqIndex ] = "exterior";
	if ( !isdefined( level.ambient_eq[ track ] ) )
	{
		p coopdeactivateeq( eqIndex );
		return;
	}
	p.coop_eq_track[ eqIndex ] = track;

	channels = getArrayKeys( level.ambient_eq[ track ] );
	for ( i = 0; i < channels.size; i++ )
	{
		channel = channels[ i ];
		filter = maps\_equalizer::getFilter( level.ambient_eq[ track ][ channel ] );
		if ( !isdefined( filter ) )
			continue;
		for ( band = 0; band < 3; band++ )
		{
			if ( isdefined( filter[ "type" ][ band ] ) )
				p coopseteq( channel, eqIndex, band, filter[ "type" ][ band ], filter[ "gain" ][ band ], filter[ "freq" ][ band ], filter[ "q" ][ band ] );
			else
				p coopdeactivateeq( eqIndex, channel, band );
		}
	}
}

// the game's start_ambient_event for one player (self): his own sound entity, his PC only
player_events( track )
{
	self notify( "coop_ambient_track" );
	self endon( "coop_ambient_track" );

	if ( !isdefined( self.coop_amb_ent ) )
	{
		self.coop_amb_ent = spawn( "script_origin", ( 0, 0, 0 ) );
		self.coop_amb_ent.playingSound = false;
	}
	else if ( self.coop_amb_ent.playingSound )
		self.coop_amb_ent waittill( "sounddone" );

	ent = self.coop_amb_ent;
	min = level.ambientEventEnt[ track ].min;
	range = level.ambientEventEnt[ track ].range;

	lastIndex = 0;
	index = 0;
	if ( isdefined( level.ambient_reverb[ track ] ) )
		self thread player_reverb( track );

	for ( ;; )
	{
		wait( min + randomfloat( range ) );
		while ( index == lastIndex )
			index = maps\_ambient::ambientWeight( track );

		lastIndex = index;
		ent.origin = self.origin;
		ent linkto( self );
		ent coopshowonlyto( self getentitynumber() ); // (again each time: a savegame load clears the list)
		ent playsound( level.ambientEventEnt[ track ].event_alias[ index ], "sounddone" );
		ent.playingSound = true;
		ent waittill( "sounddone" );
		ent.playingSound = false;
	}
}

// the game's ambientReverb for one player (self)
player_reverb( type )
{
	r = level.ambient_reverb[ type ];
	self coopsetreverb( r[ "priority" ], r[ "roomtype" ], r[ "drylevel" ], r[ "wetlevel" ], r[ "fadetime" ] );
	self waittill( "coop_ambient_track" );
	self coopdeactivatereverb( r[ "priority" ], 2 );
}

// ambient_trigger(): the ambience of the player who touches it (the game: level.player's)
ambient_trigger()
{
	tokens = strtok( self.ambient, " " );
	if ( tokens.size == 1 )
	{
		ambience = tokens[ 0 ];
		for ( ;; )
		{
			self waittill( "trigger", other );
			if ( isplayer( other ) )
				single_for( other, ambience );
		}
	}

	ent = getent( self.target, "targetname" );
	start = ent.origin;
	end = undefined;
	if ( isdefined( ent.target ) )
	{
		target_ent = getent( ent.target, "targetname" );
		end = target_ent.origin;
	}
	else
		end = start + common_scripts\utility::vectorScale( self.origin - start, 2 );
	dist = distance( start, end );

	inner_ambience = tokens[ 0 ];
	outer_ambience = tokens[ 1 ];

	cap = 0.5;
	if ( isdefined( self.targetname ) && self.targetname == "ambient_exit" )
		cap = 0;

	self.coop_amb_in = [];
	for ( ;; )
	{
		self waittill( "trigger", other );
		if ( !isplayer( other ) )
			continue;
		n = other getentitynumber();
		if ( isdefined( self.coop_amb_in[ n ] ) )
			continue;
		self.coop_amb_in[ n ] = true;
		qa_log( other, "in the trigger \"" + self.ambient + "\"" );
		self thread trigger_player( other, n, start, end, dist, inner_ambience, outer_ambience, cap );
	}
}

// one player in a blending ambient trigger (self): the game's loop on level.player
trigger_player( p, n, start, end, dist, inner_ambience, outer_ambience, cap )
{
	progress = undefined;
	while ( isdefined( p ) && p istouching( self ) )
	{
		progress = maps\_ambient::get_progress( start, end, dist, p.origin );
		if ( progress < 0 )
			progress = 0;
		if ( progress > 1 )
			progress = 1;
		blend_for( p, progress, inner_ambience, outer_ambience );
		wait( 0.05 );
	}
	self.coop_amb_in[ n ] = undefined;
	if ( !isdefined( p ) )
		return;

	// left the trigger: whichever end was closer (or the inner one for ambient_exit; a teleport out: the inner one)
	if ( isdefined( progress ) && progress > cap )
		progress = 1;
	else
		progress = 0;
	qa_log( p, "out of the trigger \"" + self.ambient + "\", end " + progress );
	blend_for( p, progress, inner_ambience, outer_ambience );
}

// QA (coop_qa_soundlog 1, the same on both PCs): ambience changes to coop.log
qa_log( p, text )
{
	if ( getdvar( "coop_qa_soundlog" ) == "1" )
		cooplog( "ambient: player " + p getentitynumber() + ": " + text );
}
