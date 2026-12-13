// The Stinger's lock-on and its "fired" event for every player (hunted, scoutsniper).
//
// The game's _stinger.gsc runs one lock-on loop for level.player (state in level.stinger*) and sends "stinger_fired" only when
// level.player fires; Hunted's endless Stinger came back only after his shot, and the helicopters reacted only to his. A text
// patch in _stinger::init starts this instead in a session: each player has his own lock-on (state on the player; lock HUD,
// sounds and rumble on his own client), and a Stinger shot of any player sends "stinger_fired" on him and "coop_stinger_fired"
// on level, which the level scripts wait for in a session (text patches of hunted.gsc / scoutsniper_code.gsc).
// The behaviour is the game's: aiming down the sights with the Stinger turns it on; a target inside a 60 degree circle starts
// a 2 s lock that holds while it stays inside 75; locked: the lock tone and rumble, too close under 1000 units, no clearance
// when a trace of 400 units around the tube is blocked.


start_players()
{
	while ( !isdefined( level.players ) )
		wait 0.05;
	if ( level.players.size < 2 )
	{
		level thread maps\_stinger::StingerToggleLoop();
		level.player thread maps\_stinger::StingerFiredNotify();
		return;
	}
	for ( i = 0; i < level.players.size; i++ )
	{
		level.players[ i ] thread irt_toggle();
		level.players[ i ] thread fired_notify();
	}
}

// any player's Stinger shot (the level scripts' "level.player waittill( "stinger_fired" )" in a session)
any_fired()
{
	level waittill( "coop_stinger_fired" );
}

fired_notify()
{
	self endon( "death" );
	for ( ;; )
	{
		self waittill( "weapon_fired" );
		if ( self getcurrentweapon() != "stinger" )
			continue;
		self notify( "stinger_fired" );
		level notify( "coop_stinger_fired", self );
		setdvar( "coop_qa_stifired" + self getentitynumber(), gettime() ); // (QA)
		self thread qa_rocket_probe(); // (QA)
	}
}

// (QA) the most rockets in the level within 1 s after his Stinger shot -> coop_qa_stirockets<entity number>
qa_rocket_probe()
{
	most = 0;
	for ( i = 0; i < 20; i++ )
	{
		n = getentarray( "rocket", "classname" ).size;
		if ( n > most )
			most = n;
		wait 0.05;
	}
	setdvar( "coop_qa_stirockets" + self getentitynumber(), most );
	// and 10 s later the level's helicopter (Hunted): alive, dead or none -> coop_qa_stiheli<entity number>
	wait 10;
	heli = "none";
	if ( isdefined( level.helicopter ) )
	{
		heli = "dead";
		if ( isalive( level.helicopter ) )
			heli = "alive";
	}
	setdvar( "coop_qa_stiheli" + self getentitynumber(), heli );
}

irt_toggle()
{
	self endon( "death" );
	self irt_clear();
	for ( ;; )
	{
		while ( !self irt_aiming() )
			wait 0.05;
		self thread irt_loop();
		while ( self irt_aiming() )
			wait 0.05;
		self notify( "stinger_IRT_off" );
		self irt_clear();
	}
}

irt_aiming()
{
	if ( self getcurrentweapon() != "stinger" )
		return false;
	return self playerads() == 1.0;
}

irt_clear()
{
	self notify( "stinger_irt_cleartarget" );
	self notify( "stop_lockon_sound" );
	self notify( "stop_locked_sound" );
	self.stingerlocksound = undefined;
	self stoprumble( "stinger_lock_rumble" );
	self.coop_sti_since = 0;
	self.coop_sti_locking = false;
	self.coop_sti_locked = false;
	self.coop_sti_target = undefined;
	self weaponlockfree();
	self weaponlocktargettooclose( false );
	self weaponlocknoclearance( false );
	self stoplocalsound( "javelin_clu_lock" );
	self stoplocalsound( "javelin_clu_aquiring_lock" );
}

irt_find_target()
{
	targets = target_getarray();
	for ( i = 0; i < targets.size; i++ )
	{
		if ( target_isincircle( targets[ i ], self, 65, 60 ) )
			return targets[ i ];
	}
	return undefined;
}

irt_target_held( ent )
{
	if ( !isdefined( ent ) )
		return false;
	if ( !target_istarget( ent ) )
		return false;
	return target_isincircle( ent, self, 65, 75 );
}

irt_too_close( ent )
{
	close = distance2d( self.origin, ent.origin ) < 1000;
	level.targettoclose = close;
	self weaponlocktargettooclose( close );
}

irt_clearance()
{
	angles = self getplayerangles();
	forward = anglestoforward( angles );
	right = anglestoright( angles );
	up = anglestoup( angles );
	start = self.origin + ( 0, 0, 60 ) + right * 10;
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
	self.noclearance = blocked;
}

irt_loop()
{
	self endon( "death" );
	self endon( "stinger_IRT_off" );
	for ( ;; )
	{
		wait 0.05;
		if ( self.coop_sti_locked )
		{
			if ( !self irt_target_held( self.coop_sti_target ) )
			{
				self irt_clear();
				continue;
			}
			self thread irt_locked_sound();
			self irt_too_close( self.coop_sti_target );
			self irt_clearance();
			continue;
		}
		if ( self.coop_sti_locking )
		{
			if ( !self irt_target_held( self.coop_sti_target ) )
			{
				self irt_clear();
				continue;
			}
			if ( gettime() - self.coop_sti_since < 2000 )
				continue;
			self notify( "stop_lockon_sound" );
			self.coop_sti_locked = true;
			setdvar( "coop_qa_stilock" + self getentitynumber(), "locked" ); // (QA)
			self weaponlockfinalize( self.coop_sti_target );
			self irt_too_close( self.coop_sti_target );
			self irt_clearance();
			continue;
		}
		target = self irt_find_target();
		if ( !isdefined( target ) )
			continue;
		self.coop_sti_target = target;
		self.coop_sti_since = gettime();
		self.coop_sti_locking = true;
		self thread irt_seek_sound();
	}
}

irt_seek_sound()
{
	self endon( "death" );
	self endon( "stop_lockon_sound" );
	for ( ;; )
	{
		self playlocalsound( "javelin_clu_aquiring_lock" );
		self playrumbleonentity( "stinger_lock_rumble" );
		wait 0.6;
	}
}

irt_locked_sound()
{
	self endon( "death" );
	self endon( "stop_locked_sound" );
	if ( isdefined( self.stingerlocksound ) )
		return;
	self.stingerlocksound = true;
	for ( ;; )
	{
		self playlocalsound( "javelin_clu_lock" );
		self playrumbleonentity( "stinger_lock_rumble" );
		wait 0.25;
		self playrumbleonentity( "stinger_lock_rumble" );
		wait 0.25;
		self playrumbleonentity( "stinger_lock_rumble" );
		wait 0.25;
		self stoprumble( "stinger_lock_rumble" );
	}
}
