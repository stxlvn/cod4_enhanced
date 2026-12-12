// Safehouse (village_assault) for two players (plan: stage 3, row 12). The slam zoom and the radio were done in stage 1.
//
// The game's Al-Asad capture asked level.player only: his presence in the barn's / house's area (player 2 alone there sent
// the squad to the door and back again), his look at Price, his kit strip, his freeze, weapons and teleport under the 18 s of
// black, his place for the interrogation. Text patches in village_assault_code.gsc call this module in a session:
// - the squad goes to the door while any player is in the area, and leaves it only when no player is;
// - Price starts once every living player looks at him (the game's player_looking_at: 60 degrees and a clear trace), or, 8 s
//   after he is ready, once any player does;
// - every player loses his grenades, flashes, smoke and C4, his night vision, his weapons, and is frozen and moved under the
//   black screen: player 1 to the game's spot, the other right behind him facing the chair (Gaz walks in on the right, Price
//   ends on the left), unfrozen with the fade from black, frozen again for the end;
// - enemies sent after the player go after the nearest standing one; the enemies' colour-hint trigger counts any player;
// - a BMP's final explosion hurts every player within 256 units;
// - the developer start points put the other players beside player 1.
// - air support for either player, one call at a time, the game's shared cooldown (see "air support" below).


coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

any_player_touching( trigger )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isalive( level.players[ i ] ) && level.players[ i ] istouching( trigger ) )
			return true;
	}
	return false;
}

nearest_player( org )
{
	best = level.player;
	bestDist = undefined;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isalive( p ) || isdefined( p.coop_isdown ) )
			continue;
		d = distancesquared( p.origin, org );
		if ( !isdefined( bestDist ) || d < bestDist )
		{
			best = p;
			bestDist = d;
		}
	}
	return best;
}

any_player_fov( org, cosine )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && maps\_utility::within_fov( p.origin, p getplayerangles(), org, cosine ) )
			return true;
	}
	return false;
}

// village_assault_code.gsc alasad_sequence_wait (@replace): the game's loop with "any player in the area"
alasad_sequence_wait( struct )
{
	level endon( "alasad_sequence_started" );
	struct.alasad_area = getent( struct.setupAreaTriggerTargetname, "targetname" );
	assert( isdefined( struct.alasad_area ) );
	struct.color_trigger = getent( struct.friendlyColorTriggerTargetname1, "targetname" );
	assert( isdefined( struct.color_trigger ) );
	for ( ;; )
	{
		if ( any_player_touching( struct.alasad_area ) )
		{
			// make all friendlies orange color group and send them to the door
			common_scripts\utility::array_thread( getAIArray( "allies" ), maps\_utility::set_force_color, "o" );
			struct.color_trigger notify( "trigger" );
			setdvar( "coop_qa_alasadarea", "in " + gettime() ); // (QA)
			thread maps\village_assault_code::alasad_sequence_ready( struct );
			while ( any_player_touching( struct.alasad_area ) )
				wait 0.05;
		}
		else
		{
			level notify( "alasad_sequence_canceled" );
			// make all friendlies red color group again because no player is in the area
			common_scripts\utility::array_thread( getAIArray( "allies" ), maps\_utility::set_force_color, "r" );
			while ( !any_player_touching( struct.alasad_area ) )
				wait 0.05;
		}
	}
}

// alasad_sequence_start's "level.price waittill_player_lookat( level.cosine[ "60" ] )", self = Price: every living player's
// look, or any player's 8 s after the wait began
wait_price_seen()
{
	self endon( "death" );
	setdvar( "coop_qa_priceseen", "wait" ); // (QA)
	start = gettime();
	seen = 0;
	alive = 0;
	for ( ;; )
	{
		seen = 0;
		alive = 0;
		org = self geteye();
		for ( i = 0; i < level.players.size; i++ )
		{
			p = level.players[ i ];
			if ( !isalive( p ) )
				continue;
			alive++;
			if ( looking_at( p, org, level.cosine[ "60" ] ) )
				seen++;
		}
		if ( seen > 0 && ( seen == alive || gettime() - start >= 8000 ) )
			break;
		wait 0.1;
	}
	setdvar( "coop_qa_priceseen", seen + "/" + alive + " " + ( gettime() - start ) ); // (QA)
}

// _utility player_looking_at for this player
looking_at( player, start, dot )
{
	end = player geteye();
	forward = anglestoforward( vectortoangles( start - end ) );
	player_forward = anglestoforward( player getplayerangles() );
	if ( vectordot( forward, player_forward ) < dot )
		return false;
	trace = bullettrace( start, end, false, undefined );
	return trace[ "fraction" ] == 1;
}

// village_assault_code.gsc removeWeaponFromPlayer (@replace): from every player
removeWeaponFromPlayer( weaponName )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] HasWeapon( weaponName ) )
			level.players[ i ] takeWeapon( weaponName );
	}
}

players_night_vision_off()
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] NightVisionForceOff();
}

players_freeze( on )
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] freezeControls( on );
}

// under the black screen: every player frozen and stripped; player 1 to the game's spot, the others right behind him
scene_b_players( sTargetname )
{
	players_freeze( true );
	maps\village_assault_code::delete_dropped_weapons();
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] takeAllWeapons();
	maps\village_assault_code::movePlayerToLocation( sTargetname );
	start = getent( sTargetname, "targetname" );
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		spot = scene_b_spot( start, i );
		p setorigin( spot );
		p setplayerangles( ( 0, start.angles[ 1 ], 0 ) );
		setdvar( "coop_qa_sceneb", int( distance( spot, start.origin ) ) + " " + level.coop_qa_scenebhow ); // (QA)
	}
}

// a place for the other player in scene B: behind player 1 (Gaz walks in on player 1's right, Price ends on his left), 48 to 64
// units, else a little to the side, with no wall between them and room for a standing player
scene_b_spot( start, index )
{
	fwd = anglestoforward( ( 0, start.angles[ 1 ], 0 ) );
	right = anglestoright( ( 0, start.angles[ 1 ], 0 ) );
	offsets = [];
	offsets[ offsets.size ] = ( -56, 0, 0 );
	offsets[ offsets.size ] = ( -48, 0, 0 );
	offsets[ offsets.size ] = ( -40, 24, 0 );
	offsets[ offsets.size ] = ( -40, -24, 0 );
	offsets[ offsets.size ] = ( -32, 40, 0 );
	offsets[ offsets.size ] = ( -32, -40, 0 );
	offsets[ offsets.size ] = ( -64, 0, 0 );
	for ( k = 0; k < offsets.size; k++ )
	{
		o = offsets[ k ];
		c = start.origin + maps\_utility::vector_multiply( fwd, o[ 0 ] - ( index - 1 ) * 40 ) + maps\_utility::vector_multiply( right, o[ 1 ] );
		// no wall between (bullet traces: a player hull from player 1's spot starts inside player 1, run va3)
		if ( !bullettracepassed( start.origin + ( 0, 0, 12 ), c + ( 0, 0, 12 ), false, undefined ) )
			continue;
		if ( !bullettracepassed( start.origin + ( 0, 0, 48 ), c + ( 0, 0, 48 ), false, undefined ) )
			continue;
		// room for a standing player there: a hull moved down onto the floor from 24 up must move
		drop = playerphysicstrace( c + ( 0, 0, 24 ), c - ( 0, 0, 40 ) );
		if ( drop[ 2 ] > c[ 2 ] + 20 )
			continue;
		level.coop_qa_scenebhow = "behind " + o[ 0 ] + " " + o[ 1 ];
		return drop;
	}
	level.coop_qa_scenebhow = "near";
	spot = coopspotnear( start.origin, start.angles[ 1 ] );
	if ( isdefined( spot ) )
		return spot;
	return start.origin;
}

// a BMP's final explosion (vehicle death): a third of his health from every player within 256 units (the game: player 1)
bmp_blast_players( org )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isalive( p ) && distancesquared( org, p.origin ) <= ( 256 * 256 ) )
			p dodamage( p.health / 3, ( 0, 0, 0 ) );
	}
}

// ---- QA ----

// coop_qa_va "<command> <player>": "lookprice <n>" player n looks at Price's eye; "away <n>" turns him away from Price;
// "firetrig <n> <targetname>" that trigger fires with player n as its activator; "nearprice <n>" on a free spot by Price,
// looking at him; "airammo <n>" every player's designator ammo -> coop_qa_airammo
qa_va()
{
	setdvar( "coop_qa_va", "" );
	setdvar( "coop_qa_alasadarea", "" );
	setdvar( "coop_qa_priceseen", "" );
	setdvar( "coop_qa_sceneb", "" );
	setdvar( "coop_qa_aircaller", "" );
	setdvar( "coop_qa_aircalled", "" );
	setdvar( "coop_qa_airbusy0", "" );
	setdvar( "coop_qa_airbusy1", "" );
	setdvar( "coop_qa_airrefused0", "" );
	setdvar( "coop_qa_airrefused1", "" );
	setdvar( "coop_qa_airrearm", "" );
	setdvar( "coop_qa_airammo", "" );
	for ( ;; )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_va" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_va", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 || !isdefined( level.players ) || int( w[ 1 ] ) >= level.players.size )
			continue;
		p = level.players[ int( w[ 1 ] ) ];
		if ( w[ 0 ] == "countshots" )
		{
			p thread qa_count_shots();
			continue;
		}
		if ( w[ 0 ] == "weaponwatch" )
		{
			p thread qa_weapon_watch();
			continue;
		}
		if ( w[ 0 ] == "airammo" )
		{
			t = "";
			for ( i = 0; i < level.players.size; i++ )
			{
				q = level.players[ i ];
				cur = q getcurrentweapon();
				t = t + "p" + i + " " + q getAmmoCount( "cobra_air_support" ) + " (" + q getweaponammoclip( "cobra_air_support" ) + "/" + q getweaponammostock( "cobra_air_support" ) + ") " + cur + " " + q getweaponammoclip( cur ) + " ";
			}
			setdvar( "coop_qa_airammo", t );
			continue;
		}
		if ( w[ 0 ] == "firetrig" && w.size >= 3 )
		{
			trig = getent( w[ 2 ], "targetname" );
			if ( isdefined( trig ) )
				trig notify( "trigger", p );
			continue;
		}
		if ( !isdefined( level.price ) )
			continue;
		if ( w[ 0 ] == "nearprice" )
		{
			spot = coopspotnear( level.price.origin, level.price.angles[ 1 ] );
			if ( isdefined( spot ) )
				p setorigin( spot );
			wait 0.05;
		}
		to = vectortoangles( level.price geteye() - p geteye() );
		if ( w[ 0 ] == "lookprice" || w[ 0 ] == "nearprice" )
			p setplayerangles( to );
		else if ( w[ 0 ] == "away" )
			p setplayerangles( ( 0, to[ 1 ] + 180, 0 ) );
	}
}

// ---- air support for either player (owner: "Авиаподдержку вызывает любой игрок, но 1 вызвать оба они не могут одновременно
// ... точно должно присутствовать кд, как в оригинале") ----
// The game watched level.player's weapon only: the partner had the designator (the start kit mirror) but nothing happened, and
// no action slot for it. Now every player has it on his action slot 4; the first one who takes it in hand designates
// (level.coop_air_caller); another one who takes it meanwhile is switched back to his weapon at once and told on his screen
// that his partner is calling it. The call itself, the cooldown and the radio are the game's and shared: a call empties the
// caller's designator (the game) and every other player's, and starts the cooldown for everybody (level.coop_air_cooldown: a
// designator taken in hand then is refused as the game refuses an empty one: back to the weapon, the radio's "refueling" /
// "rearming"); the rearm ("ready to attack") refills every player's and ends it. The target marker, the trace from the eye
// and the chopper's approach side follow the caller; the "fire to call" hint shows on his screen only.

air_caller()
{
	if ( isdefined( level.coop_air_caller ) && isalive( level.coop_air_caller ) )
		return level.coop_air_caller;
	if ( isdefined( level.coop_air_last_caller ) && isalive( level.coop_air_last_caller ) )
		return level.coop_air_last_caller;
	return level.player;
}

air_caller_origin()
{
	p = air_caller();
	return p.origin;
}

air_caller_angles()
{
	p = air_caller();
	return p getplayerangles();
}

air_caller_eye()
{
	p = air_caller();
	return p geteye();
}

// village_assault_code.gsc chopper_air_support (@replace): a watch on every player's hands
chopper_air_support()
{
	level.lastUsedWeapon = undefined;
	level.fake_chopper_ammo = 1;
	common_scripts\utility::flag_init( "ammo_cheat_for_chopper" );
	level.coop_air_dialog = 0;
	while ( !isdefined( level.players ) )
		wait 0.05;
	wait 0.2; // (after _coop's start kit mirror gave the others the designator)
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( p != level.player && p hasweapon( "cobra_air_support" ) )
			p SetActionSlot( 4, "weapon", "cobra_air_support" );
		p thread air_support_watch();
	}
}

// the game's chopper_air_support loop for one player
air_support_watch()
{
	self endon( "death" );
	for ( ;; )
	{
		while ( self getcurrentweapon() != "cobra_air_support" )
		{
			// (not "none" while a weapon changes: then the give-back took the first primary, the shotgun, run vair6)
			cur = self getcurrentweapon();
			if ( cur != "none" )
				self.coop_last_weapon = cur;
			wait 0.05;
		}

		// the other player is designating: back to his weapon, and why
		if ( isdefined( level.coop_air_caller ) && level.coop_air_caller != self )
		{
			self air_give_back_weapon();
			self thread air_busy_hint();
			if ( !isdefined( self.coop_qa_airbusy ) )
				self.coop_qa_airbusy = 0;
			self.coop_qa_airbusy++;
			setdvar( "coop_qa_airbusy" + self getentitynumber(), self.coop_qa_airbusy ); // (QA)
			while ( self getcurrentweapon() == "cobra_air_support" )
				wait 0.05;
			continue;
		}

		if ( getdvar( "player_sustainAmmo" ) == "0" && !common_scripts\utility::flag( "ammo_cheat_for_chopper" ) )
			ammo = self getAmmoCount( "cobra_air_support" );
		else
		{
			common_scripts\utility::flag_set( "ammo_cheat_for_chopper" ); //once cheat has been called maintain fake ammo. going in and out breaks things. - Nate
			ammo = level.fake_chopper_ammo;
		}

		// (the shared cooldown: a player who did not call still has his designator full)
		if ( isdefined( level.coop_air_cooldown ) )
			ammo = 0;
		if ( ( !isdefined( ammo ) ) || ( ammo <= 0 ) )
		{
			// the cooldown: give him his weapon back
			self air_give_back_weapon();
			setdvar( "coop_qa_airrefused" + self getentitynumber(), gettime() ); // (QA)
			if ( common_scripts\utility::flag( "air_support_refueling" ) )
			{
				if ( level.coop_air_dialog == 0 )
				{
					// Negative, we are refueling at this time. Standby.
					thread maps\_utility::radio_dialogue_queue( "refueling" );
					level.coop_air_dialog = 1;
				}
				else
				{
					// We are rearming at this time. Standby.
					thread maps\_utility::radio_dialogue_queue( "rearming" );
					level.coop_air_dialog = 0;
				}
			}
			wait 1;
			continue;
		}

		level.coop_air_caller = self;
		level.coop_air_last_caller = self;
		level.lastUsedWeapon = self.coop_last_weapon;
		setdvar( "coop_qa_aircaller", self getentitynumber() ); // (QA)
		thread maps\village_assault_code::chopper_air_support_activate();

		while ( self getcurrentweapon() == "cobra_air_support" )
			wait 0.05;

		level notify( "air_support_canceled" );
		thread air_deactivate();
		self air_hint_off();
		if ( isdefined( level.coop_air_caller ) && level.coop_air_caller == self )
			level.coop_air_caller = undefined;
	}
}

// chopper_air_support_deactive for the arrow there is now: the game's deletes whatever arrow there is 50 ms later, and in that
// time the other player could take the designator and make his own (a script error on a removed entity in its loop)
air_deactivate()
{
	thread maps\village_assault_code::delete_attack_coord_hint();
	arrow = level.chopperAttackArrow;
	wait 0.05;
	if ( !isdefined( arrow ) )
		return;
	if ( isdefined( level.chopperAttackArrow ) && level.chopperAttackArrow == arrow )
		level.chopperAttackArrow = undefined;
	arrow delete();
}

// the game's chopper_air_support_giveBackWeapon for this player
air_give_back_weapon()
{
	if ( isdefined( self.coop_last_weapon ) && self.coop_last_weapon != "cobra_air_support" && self HasWeapon( self.coop_last_weapon ) )
	{
		self switchToWeapon( self.coop_last_weapon );
		return;
	}
	weaponList = self GetWeaponsListPrimaries();
	if ( isdefined( weaponList[ 0 ] ) )
		self switchToWeapon( weaponList[ 0 ] );
}

// village_assault_code.gsc chopper_air_support_giveBackWeapon (@replace): the caller's
chopper_air_support_giveBackWeapon()
{
	p = air_caller();
	p air_give_back_weapon();
}

// village_assault_code.gsc chopper_air_support_paint_target (@replace): the caller's shot calls it; every designator empties
chopper_air_support_paint_target()
{
	level endon( "air_support_canceled" );
	p = air_caller();
	p waittill( "weapon_fired" );

	level.fake_chopper_ammo = 0;
	level.playerCalledAirSupport = true;
	// the cooldown is shared (level.coop_air_cooldown until the rearm), and every designator shows it: the others' are emptied
	// too. (Player 1's weapon switched by itself after player 2's call, runs vairB-vair9: not this, but player 2's EV_NOAMMO taken
	// as player 1's own on his PC; Coop.cpp PlayerViewEvent_Stub.)
	level.coop_air_cooldown = true;
	for ( i = 0; i < level.players.size; i++ )
	{
		q = level.players[ i ];
		if ( q != p && q hasweapon( "cobra_air_support" ) )
		{
			q setweaponammoclip( "cobra_air_support", 0 );
			q setweaponammostock( "cobra_air_support", 0 );
		}
	}
	setdvar( "coop_qa_aircalled", p getentitynumber() + " " + gettime() ); // (QA)
	p air_hint_off();

	thread maps\village_assault_code::chopper_air_support_mark();
	chopper_air_support_giveBackWeapon();
	thread maps\village_assault_code::chopper_air_support_call_chopper( level.chopperAttackArrow.origin );
	level notify( "air_support_called" );
	air_deactivate();

	if ( level.chopperSupportCallNextAudio == 0 )
		thread maps\_utility::radio_dialogue_queue( "ontheway" );			// Mosin Two-Five here. We're on the way. Standby for air support.
	else if ( level.chopperSupportCallNextAudio == 1 )
		thread maps\_utility::radio_dialogue_queue( "helicopteronway" );	// Helicopter is on the way. We'll handle it. Out.
	else if ( level.chopperSupportCallNextAudio == 2 )
		thread maps\_utility::radio_dialogue_queue( "wehavetarget" );		// This is Mosin Two-Five, we have the target. Standby.
	level.chopperSupportCallNextAudio++;
	if ( level.chopperSupportCallNextAudio > 2 )
		level.chopperSupportCallNextAudio = 0;
}

// the rearm ("ready to attack"): every player's designator full again
air_support_rearm()
{
	for ( i = 0; i < level.players.size; i++ )
	{
		q = level.players[ i ];
		if ( q hasweapon( "cobra_air_support" ) && q getAmmoCount( "cobra_air_support" ) <= 0 )
			q giveStartAmmo( "cobra_air_support" );
	}
	level.coop_air_cooldown = undefined;
	setdvar( "coop_qa_airrearm", gettime() ); // (QA)
}

// the end of air support (the interrogation): from every player
air_support_take_all()
{
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] takeWeapon( "cobra_air_support" );
}

// air_support_hint_print_call (the "fire to call" hint, the game's HintPrint look) on the caller's screen only, 5 s
air_support_hint_call()
{
	if ( maps\village_assault_code::player_called_air_support() )
		return;
	p = air_caller();
	p air_hint_off();
	p coophudnext();
	h = maps\_hud_util::createFontString( "objective", 2 );
	h.x = 0;
	h.y = -68;
	h.alignx = "center";
	h.aligny = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.foreground = false;
	h.hidewhendead = true;
	h setText( &"SCRIPT_PLATFORM_LEARN_CHOPPER_AIR_SUPPORT2" );
	h.alpha = 0;
	h fadeOverTime( 1 );
	h.alpha = 0.95;
	p.coop_airhint = h;
	p endon( "coop_airhint_off" );
	wait 5;
	p air_hint_off();
}

air_hint_off()
{
	self notify( "coop_airhint_off" );
	if ( isdefined( self.coop_airhint ) )
		self.coop_airhint destroy();
	self.coop_airhint = undefined;
}

// the partner is designating: 2.5 s on this player's screen
air_busy_hint()
{
	self notify( "coop_airbusy" );
	self endon( "coop_airbusy" );
	if ( isdefined( self.coop_airbusyhint ) )
		self.coop_airbusyhint destroy();
	self coophudnext();
	h = maps\_hud_util::createFontString( "objective", 2 );
	h.x = 0;
	h.y = -68;
	h.alignx = "center";
	h.aligny = "middle";
	h.horzAlign = "center";
	h.vertAlign = "middle";
	h.foreground = false;
	h.hidewhendead = true;
	h setText( &"COOP_HINT_AIR_SUPPORT_BUSY" );
	h.alpha = 0.95;
	self.coop_airbusyhint = h;
	wait 2;
	h fadeOverTime( 0.5 );
	h.alpha = 0;
	wait 0.5;
	h destroy();
	self.coop_airbusyhint = undefined;
}

// QA countshots: this player's "weapon_fired" -> coop_qa_shots<n> "<count> <weapon>"
qa_count_shots()
{
	self notify( "coop_qa_count_shots" );
	self endon( "coop_qa_count_shots" );
	n = 0;
	for ( ;; )
	{
		self waittill( "weapon_fired" );
		n++;
		setdvar( "coop_qa_shots" + self getentitynumber(), n + " " + self getcurrentweapon() );
	}
}

// QA weaponwatch: every change of this player's weapon in hand -> coop_qa_wpn<n> "<time> <weapon>" (each set is in the log)
qa_weapon_watch()
{
	last = "";
	for ( ;; )
	{
		cur = self getcurrentweapon();
		if ( cur != last )
		{
			setdvar( "coop_qa_wpn" + self getentitynumber(), gettime() + " " + cur );
			last = cur;
		}
		wait 0.05;
	}
}
