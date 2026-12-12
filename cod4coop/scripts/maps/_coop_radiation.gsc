// Radiation for every player (scoutsniper, sniperescape).
//
// The game's _radiation.gsc keeps one dose in level.radiation_* for level.player: his triggers, his shell shock, his Geiger
// counter, his black-out pulses and his radiation death; player 2 walked through it unharmed. A text patch at the start of
// _radiation::main runs this main instead in a session. Each player has his own triggers, rate, dose, shell shock, Geiger loop
// (heard on his PC only), black-out overlay (his HUD only) and blur (coopsetblur, his PC only), and dies of his own dose.
// Shared: the flag _radiation_poisoning (set while any player is poisoned: autosaves wait, MacMillan's warning plays) and
// level.radiation_* / level.player_took_super_radiation_dose, which mirror player 1 for the level scripts that read them.


main()
{
	if ( !isdefined( level.flag[ "_radiation_poisoning" ] ) )
		common_scripts\utility::flag_init( "_radiation_poisoning" );
	precacheString( &"SCOUTSNIPER_MRHR" );
	precacheString( &"SCRIPT_RADIATION_DEATH" );
	precacheShellShock( "radiation_low" );
	precacheShellShock( "radiation_med" );
	precacheShellShock( "radiation_high" );

	level.player_took_super_radiation_dose = false;
	level.radiation_triggers = [];
	level.radiation_rate = 0;
	level.radiation_ratepercent = 0;
	level.radiation_total = 0;
	level.radiation_totalpercent = 0;

	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		p.rad_index = i;
		p.rad_triggers = [];
		p.rad_rate = 0;
		p.rad_ratepercent = 0;
		p.rad_total = 0;
		p.rad_totalpercent = 0;
		p.rad_super = false;
		p.rad_fake = 0;
		p thread rad_dosage();
		p thread rad_shock();
		p thread rad_sound();
		p thread rad_blackout();
	}

	maps\_utility::run_thread_on_targetname( "radiation", ::rad_trigger );
	maps\_utility::run_thread_on_targetname( "super_radiation", ::rad_super_trigger );
	thread rad_flag();
	thread maps\_radiation::first_radiation_dialogue();
}

// a radiation volume: each player who enters is dosed while he stays inside
rad_trigger()
{
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || !isdefined( who.rad_triggers ) )
			continue;
		if ( isdefined( who.rad_in ) && isdefined( who.rad_in[ self getentitynumber() ] ) )
			continue;
		who thread rad_track( self );
	}
}

rad_track( trigger )
{
	self endon( "death" );
	if ( !isdefined( self.rad_in ) )
		self.rad_in = [];
	key = trigger getentitynumber();
	self.rad_in[ key ] = true;
	self.rad_triggers[ self.rad_triggers.size ] = trigger;
	while ( isdefined( trigger ) && self istouching( trigger ) )
		wait 0.05;
	self.rad_triggers = maps\_utility::array_remove( self.rad_triggers, trigger );
	self.rad_in[ key ] = undefined;
}

rad_super_trigger()
{
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) )
			continue;
		who.rad_super = true;
		level.player_took_super_radiation_dose = true;
	}
}

// _radiation updateRadiationDosage for this player (the same numbers)
rad_dosage()
{
	self endon( "death" );
	update_frequency = 1;
	min_rate = 0;
	max_rate = 1100000 / ( 60 * update_frequency );	// 60 REM/PH
	max_total = 200000;	// 200 REM
	range = max_rate - min_rate;

	for ( ;; )
	{
		rate = 0;
		for ( i = 0; i < self.rad_triggers.size; i++ )
		{
			trigger = self.rad_triggers[ i ];
			if ( !isdefined( trigger ) )
				continue;
			dist = ( distance( self.origin, trigger.origin ) - 15 );
			rate = rate + ( max_rate - ( max_rate / trigger.radius ) * dist );
		}
		if ( rate < min_rate )
			rate = min_rate;
		if ( rate > max_rate )
			rate = max_rate;

		self.rad_rate = rate;
		self.rad_ratepercent = ( rate - min_rate ) / range * 100;
		if ( self.rad_super )
		{
			rate = max_rate;
			self.rad_ratepercent = 100;
		}
		if ( self.rad_ratepercent > 25 )
		{
			self.rad_total += rate;
			self.rad_totalpercent = self.rad_total / max_total * 100;
		}
		// QA: the dose of player n in dvar coop_rad<n> ("<rate %> <total %>")
		setdvar( "coop_rad" + self.rad_index, int( self.rad_ratepercent ) + " " + int( self.rad_totalpercent ) );
		if ( self == level.player )
		{
			level.radiation_rate = self.rad_rate;
			level.radiation_ratepercent = self.rad_ratepercent;
			level.radiation_total = self.rad_total;
			level.radiation_totalpercent = self.rad_totalpercent;
		}
		wait update_frequency;
	}
}

rad_shock()
{
	self endon( "death" );
	for ( ;; )
	{
		if ( self.rad_ratepercent >= 75 )
			self shellshock( "radiation_high", 5 );
		else if ( self.rad_ratepercent >= 50 )
			self shellshock( "radiation_med", 5 );
		else if ( self.rad_ratepercent > 25 )
			self shellshock( "radiation_low", 5 );
		wait 1;
	}
}

// the Geiger counter loop on an origin linked to this player, kept out of the other PCs' snapshots
rad_sound()
{
	self endon( "death" );
	wait 0.05;
	org = spawn( "script_origin", self.origin );
	org.angles = self.angles;
	org linkto( self );
	current = "none";
	for ( ;; )
	{
		percent = self.rad_ratepercent;
		if ( self.rad_fake > percent )
			percent = self.rad_fake;
		if ( percent >= 75 )
			want = "item_geigercouner_level4";
		else if ( percent >= 50 )
			want = "item_geigercouner_level3";
		else if ( percent >= 25 )
			want = "item_geigercouner_level2";
		else if ( percent > 0 )
			want = "item_geigercouner_level1";
		else
			want = "none";
		org coopshowonlyto( self.rad_index );
		if ( want != current )
		{
			org stoploopsound();
			if ( want != "none" )
				org playloopsound( want );
			current = want;
		}
		wait 0.05;
	}
}

// _radiation updateRadiationBlackOut for this player: pulses on his HUD and his PC's blur, then his radiation death
rad_blackout()
{
	self endon( "death" );
	self coophudnext();
	overlay = newHudElem();
	overlay.x = 0;
	overlay.y = 0;
	overlay setshader( "black", 640, 480 );
	overlay.alignX = "left";
	overlay.alignY = "top";
	overlay.horzAlign = "fullscreen";
	overlay.vertAlign = "fullscreen";
	overlay.alpha = 0;

	min_length = 1;
	max_length = 4;
	min_alpha = .25;
	max_alpha = 1;
	min_percent = 25;
	max_percent = 100;
	fraction = 0;

	for ( ;; )
	{
		while ( self.rad_totalpercent > 25 && self.rad_ratepercent > 25 )
		{
			fraction = ( self.rad_totalpercent - min_percent ) / ( max_percent - min_percent );
			if ( fraction < 0 )
				fraction = 0;
			else if ( fraction > 1 )
				fraction = 1;
			length = min_length + ( ( max_length - min_length ) * ( 1 - fraction ) );
			alpha = min_alpha + ( ( max_alpha - min_alpha ) * fraction );
			blur = 7.2 * alpha;
			end_alpha = fraction * 0.5;
			end_blur = 7.2 * end_alpha;
			if ( fraction == 1 )
				break;
			duration = length / 2;
			self rad_fade( overlay, duration, alpha, blur );
			self rad_fade( overlay, duration, end_alpha, end_blur );
			wait( fraction * 0.5 );
		}
		if ( fraction == 1 )
			break;
		if ( overlay.alpha != 0 )
			self rad_fade( overlay, 1, 0, 0 );
		wait 0.05;
	}
	self rad_fade( overlay, 2, 1, 6 );
	self thread rad_kill( overlay );
}

rad_fade( overlay, duration, alpha, blur )
{
	overlay fadeOverTime( duration );
	overlay.alpha = alpha;
	self coopsetblur( blur, duration );
	wait duration;
}

rad_kill( overlay )
{
	self.specialDamage = true;
	self.specialDeath = true;
	damage = 10 * self.health / getdvarfloat( "player_DamageMultiplier" );
	self setcandamage( true );
	self dodamage( damage, self.origin );
	setdvar( "ui_deadquote", &"SCRIPT_RADIATION_DEATH" );
	// in co-op a deadly hit downs the player while the partner stands: once he is up again, his dose starts over
	waittillframeend;
	if ( isalive( self ) )
	{
		self.rad_total = 0;
		self.rad_totalpercent = 0;
		if ( isdefined( overlay ) )
			overlay destroy();
		self coopsetblur( 0, 0.5 );
		self thread rad_blackout();
		self thread rad_flags_off();
	}
}

// the radiation's death marks (no damage rumble, the special death) off again once he is back up: they stayed for the rest of
// the level
rad_flags_off()
{
	self endon( "death" );
	if ( isdefined( self.coop_isdown ) )
		self waittill( "coop_revived" );
	self.specialDamage = undefined;
	self.specialDeath = undefined;
	setdvar( "coop_qa_radflags" + self getentitynumber(), "off" ); // (QA)
}

// the shared flag: set while any player is poisoned
rad_flag()
{
	for ( ;; )
	{
		poisoned = false;
		for ( i = 0; i < level.players.size; i++ )
		{
			if ( isdefined( level.players[ i ].rad_ratepercent ) && level.players[ i ].rad_ratepercent > 25 )
				poisoned = true;
		}
		if ( poisoned )
			common_scripts\utility::flag_set( "_radiation_poisoning" );
		else
			common_scripts\utility::flag_clear( "_radiation_poisoning" );
		wait 0.05;
	}
}

// scoutsniper fake_radiation: the Geiger ticks of a "fake" zone for whoever stands in it
fake_radiation()
{
	for ( ;; )
	{
		self waittill( "trigger", who );
		if ( !isdefined( who ) || !isplayer( who ) || isdefined( who.rad_fake_in ) )
			continue;
		who thread fake_radiation_track( self );
	}
}

fake_radiation_track( trigger )
{
	self endon( "death" );
	self.rad_fake_in = true;
	if ( !isdefined( self.rad_fake ) )
		self.rad_fake = 0;
	while ( self istouching( trigger ) )
	{
		if ( self.rad_fake < 5 )
			self.rad_fake = 5;
		else
			self.rad_fake = 0;
		wait .1;
	}
	self.rad_fake = 0;
	self.rad_fake_in = undefined;
}
