// Helpers shared by the co-op patches of many levels.

#include common_scripts\utility;
#include maps\_utility;

// level.player playLocalSound( alias ) for every other player too. A local sound is an event in that player's playerState,
// which only his own PC plays, so each PC hears it once. For radio and level-wide events (ac130 / bog_b playAliasOverRadio,
// airlift nuke, airplane seatbelt and final explosion); not for one player's own beeps (javelin / stinger locks).
local_sound_partners( alias )
{
	if ( !isdefined( level.players ) )
		return;
	for ( i = 1; i < level.players.size; i++ )
		level.players[ i ] playlocalsound( alias );
}

// _c4.gsc: the player holding the detonator of a C4 target (who planted its last charge), else level.player
c4_detonator_of( c4_target )
{
	if ( isdefined( c4_target ) && isdefined( c4_target.coop_detonator ) )
		return c4_target.coop_detonator;
	return level.player;
}

// _utility radio_dialogue plays the line with play_sound_on_tag on level.player_radio_emitter (linked to level.player), and
// play_sound_on_tag plays it on a new script_origin it spawns for the line: the partner's PC heard that one too (twice with his
// own copy, run radio3). radio_line replaces that call in a session: player 1's line is play_sound_on_tag( alias, undefined,
// true ) with its script_origin kept out of the other PCs' snapshots (coopshowonlyto 0), and every other player hears the line
// from his own emitter, seen by his PC only. One line, one subtitle per PC. self = level.player_radio_emitter.
radio_line( alias )
{
	radio_partners( alias );
	org = spawn( "script_origin", ( 0, 0, 0 ) );
	org endon( "death" );
	thread maps\_utility::delete_on_death_wait_sound( org, "sounddone" );
	org.origin = self.origin;
	org.angles = self.angles;
	org linkto( self );
	org coopshowonlyto( 0 );
	org playsound( alias, "sounddone" );
	// ends_on_death: the line stops if the emitter goes (radio_dialogue_stop)
	maps\_utility_code::wait_for_sounddone_or_death( org );
	org stopsounds();
	wait( 0.05 ); // stopsounds does not work on an entity deleted in the same frame
	org delete();
}

// each other player's radio emitter, linked to him and seen only by his PC (coopshowonlyto is cleared at level start, and a
// save load restores the entities without it: set again before every line)
radio_partners( alias )
{
	if ( !isdefined( level.players ) || level.players.size < 2 )
		return;
	if ( !isdefined( level.coop_radio_emitters ) )
		level.coop_radio_emitters = [];
	for ( i = 1; i < level.players.size; i++ )
	{
		e = level.coop_radio_emitters[ i ];
		if ( !isdefined( e ) )
		{
			e = spawn( "script_origin", ( 0, 0, 0 ) );
			e linkto( level.players[ i ], "", ( 0, 0, 0 ), ( 0, 0, 0 ) );
			level.coop_radio_emitters[ i ] = e;
		}
		e coopshowonlyto( i );
		e playsound( alias );
	}
}

radio_partners_stop()
{
	if ( !isdefined( level.coop_radio_emitters ) )
		return;
	keys = getarraykeys( level.coop_radio_emitters );
	for ( i = 0; i < keys.size; i++ )
	{
		if ( isdefined( level.coop_radio_emitters[ keys[ i ] ] ) )
			level.coop_radio_emitters[ keys[ i ] ] delete();
	}
	level.coop_radio_emitters = undefined;
}
