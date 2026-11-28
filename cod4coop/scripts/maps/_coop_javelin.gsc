// The Javelin's command launch unit (lock-on) for every player (bog_a, launchfacility_a, village_assault, village_defend).
//
// The game's _javelin.gsc runs one lock-on loop for level.player and keeps its state in level.javelin*: player 2 could carry a
// Javelin but never lock on, so it never fired a guided missile. A text patch at the end of _javelin::init starts this instead
// in a session: each player gets his own loop, with the state on the player and the lock HUD and sounds on his own client
// (his own player methods; the server routes them to his PC).
// The behaviour is the game's: aiming down the sights with the Javelin turns the unit on; a target inside the small box of the
// reticle starts a lock that takes 2 s and holds while the target stays in the larger box; a locked target nearer than 1000
// units, or a launch path blocked within 400 units (five traces around the tube), is shown as such; no missile in the tube
// clears everything.

#include common_scripts\utility;
#include maps\_utility;

start_players()
{
	while ( !isdefined( level.players ) )
		wait 0.05;
	if ( level.players.size < 2 )
	{
		level thread maps\_javelin::JavelinToggleLoop();
		return;
	}
	array_thread( level.players, ::clu_toggle );
}

clu_toggle()
{
	self endon( "death" );
	self clu_clear();
	for ( ;; )
	{
		while ( !self clu_aiming() )
			wait 0.05;
		setdvar( "coop_qa_javclu" + self getentitynumber(), "on" ); // (QA)
		self thread clu_loop();
		while ( self clu_aiming() )
			wait 0.05;
		self notify( "javelin_clu_off" );
		self clu_clear();
	}
}

clu_aiming()
{
	if ( self playerads() < 1.0 )
		return false;
	return self getcurrentweapon() == "javelin";
}

clu_clear()
{
	self notify( "javelin_clu_cleartarget" );
	self notify( "stop_lockon_sound" );
	self.coop_jav_since = 0;
	self.coop_jav_locking = false;
	self.coop_jav_locked = false;
	self.coop_jav_target = undefined;
	self weaponlockfree();
	self weaponlocktargettooclose( false );
	self weaponlocknoclearance( false );
	self stoplocalsound( "javelin_clu_lock" );
	self stoplocalsound( "javelin_clu_aquiring_lock" );
}

// the first lock-on target inside the small box of this player's reticle (every target gets the off-screen arrow)
clu_find_target()
{
	targets = target_getarray();
	found = undefined;
	for ( i = 0; i < targets.size; i++ )
	{
		if ( !isdefined( found ) && target_isinrect( targets[ i ], self, 25, 60, 30 ) )
			found = targets[ i ];
		target_setoffscreenshader( targets[ i ], "javelin_hud_target_offscreen" );
	}
	return found;
}

clu_target_held( ent )
{
	if ( !isdefined( ent ) )
		return false;
	if ( !target_istarget( ent ) )
		return false;
	return target_isinrect( ent, self, 25, 90, 45 );
}

clu_too_close( ent )
{
	self weaponlocktargettooclose( distance2d( self.origin, ent.origin ) < 1000 );
}

clu_clearance()
{
	angles = self getplayerangles();
	forward = anglestoforward( angles );
	right = anglestoright( angles );
	up = anglestoup( angles );
	start = self.origin + ( 0, 0, 60 ) + right * 10;
	// ( right offset, height ) of the five traces
	checks = [];
	checks[ 0 ] = ( 0, 0, 80 );
	checks[ 1 ] = ( -40, 0, 120 );
	checks[ 2 ] = ( 40, 0, 120 );
	checks[ 3 ] = ( -40, 0, 40 );
	checks[ 4 ] = ( 40, 0, 40 );
	blocked = false;
	for ( i = 0; i < checks.size; i++ )
	{
		end = start + forward * 400 + up * checks[ i ][ 2 ] + right * checks[ i ][ 0 ];
		trace = bullettrace( start, end, false, undefined );
		if ( trace[ "fraction" ] < 1 )
		{
			blocked = true;
			break;
		}
	}
	self weaponlocknoclearance( blocked );
}

clu_loop()
{
	self endon( "death" );
	self endon( "javelin_clu_off" );
	for ( ;; )
	{
		wait 0.05;
		clip = self getcurrentweaponclipammo();
		if ( !clip )
		{
			self clu_clear();
			continue;
		}
		if ( self.coop_jav_locked )
		{
			if ( !self clu_target_held( self.coop_jav_target ) )
			{
				self clu_clear();
				continue;
			}
			self clu_too_close( self.coop_jav_target );
			self clu_clearance();
			continue;
		}
		if ( self.coop_jav_locking )
		{
			if ( !self clu_target_held( self.coop_jav_target ) )
			{
				self clu_clear();
				continue;
			}
			if ( gettime() - self.coop_jav_since < 2000 )
				continue;
			self notify( "stop_lockon_sound" );
			self.coop_jav_locked = true;
			setdvar( "coop_qa_javlock" + self getentitynumber(), "locked" ); // (QA)
			self weaponlockfinalize( self.coop_jav_target );
			self playlocalsound( "javelin_clu_lock" );
			self clu_too_close( self.coop_jav_target );
			self clu_clearance();
			continue;
		}
		target = self clu_find_target();
		if ( !isdefined( target ) )
			continue;
		self.coop_jav_target = target;
		self.coop_jav_since = gettime();
		self.coop_jav_locking = true;
		setdvar( "coop_qa_javlock" + self getentitynumber(), "locking" ); // (QA)
		self weaponlockstart( target );
		self thread clu_seek_sound();
	}
}

clu_seek_sound()
{
	self endon( "death" );
	self endon( "stop_lockon_sound" );
	for ( ;; )
	{
		self playlocalsound( "javelin_clu_aquiring_lock" );
		wait 0.6;
	}
}
