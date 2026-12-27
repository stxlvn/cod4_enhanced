// CoD4 co-op framework (started from maps\_load when the level has two players).
// Phase 3: player bodies. Single player draws no other players (the SP cgame skips ET_PLAYER), so every player gets a body:
// a script model dressed like a friendly soldier of this level, following its player every server frame with AI animations.
// It is part of the simulation (both PCs run this script identically); the native side leaves a PC's own player's body
// out of that PC's view (dvars coop_body0 / coop_body1 = entity numbers).
#using_animtree( "generic_human" );

main()
{
	level.coop_bodies = [];
	level.coop_jump_frac = 0.5; // the jump: traverse_jumpdown_40 held at this moment (knees up, hands up) while he is in the air
	level.coop_jump_rate = 0;
	for ( i = 0; i < level.players.size; i++ )
	{
		level.players[ i ].coop_index = i;
		level.players[ i ] thread body_follow( i );
		level.players[ i ] thread downed_watch();
		level.players[ i ] thread fire_watch();
		level.players[ i ] thread hit_watch();
		level.players[ i ] thread qa_damage_watch();
		level.players[ i ] thread stuck_watch();
		level.players[ i ] thread push_watch();
	}
	for ( i = 1; i < level.players.size; i++ )
	{
		level.players[ i ] thread player_regen();
		level.players[ i ] thread weapon_watch();
		level.players[ i ] thread damage_rumble();
		level.players[ i ] thread flash_watch();
		level.players[ i ] thread blast_watch();
		level.players[ i ] thread threatbias_watch();
	}
	thread loadout_mirror();
	thread qa_commands();
	thread unstack_spawn();
	thread maps\_coop_saves::start_checkpoint();
	thread maps\_coop_ping::init(); // markers for the partner (Z)
	// a level that put player 1 in a threat bias group before level.players existed: the others join it
	group = level.player getthreatbiasgroup();
	if ( isdefined( group ) && group != "" )
	{
		for ( i = 1; i < level.players.size; i++ )
			level.players[ i ] setthreatbiasgroup( group );
	}
}

// ---- start of level: player 2 on player 1's spot ----
// The spawn of player 2 avoids actor spawners' points (a player there kept Griggs from spawning, War Room); where every free spot
// near player 1 is one (the bottom of War Room's vent shaft: Price and Griggs come down around player 1) he spawned on player
// 1's own spot, inside him (mission survey). 3 s in, those actors have spawned: such a player moves to a free spot then.
unstack_spawn()
{
	wait 3;
	if ( isdefined( level.coop_hide_bodies ) )
		return; // (ac130: both at the gunship's tag on purpose)
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( isdefined( p.coop_scene_hide ) || distance( p.origin, level.player.origin ) > 24 )
			continue; // (coup: linked to player 1's rig on purpose)
		spot = coopspotnear( level.player.origin, level.player getplayerangles()[ 1 ], 1 );
		if ( !isdefined( spot ) )
			continue;
		p setorigin( spot );
		setdvar( "coop_qa_unstack" + i, int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) );
	}
}

// A player stuck in something solid (12 December, two PCs: player 2 wedged 170 units down in Crew Expendable's escape for 80 s,
// pressing jump, and a checkpoint saved him there; in War Pig "places where player 2 gets stuck and cannot walk until he
// dies"). MW2 Enhanced's spot_stuck: he cannot take an 8-unit step in any of four directions. A standing player (not linked,
// not down, not in a scene) who stays so for 2 s is put on the nearest free spot (coopspotnear), else beside the other player.
// Crouched or prone players are left alone (under a truck on purpose). Simulation: both PCs run it alike.
stuck_watch()
{
	self endon( "death" );
	held = 0;
	for ( ;; )
	{
		wait 0.5;
		if ( isdefined( level.coop_qa_nounstick ) || !self coop_free_standing() || !spot_stuck( self.origin ) )
		{
			held = 0;
			continue;
		}
		held++;
		if ( held < 4 )
			continue;
		held = 0;
		self unstick( "for 2 s" );
	}
}

// What the traces above do not see (they are against the world: MW2 Enhanced's breached door, where a player stood in the
// solid part of a scene): he pushes his keys or his stick and does not get anywhere. MW2 asks that only beside its door, for half a
// second; here it is asked everywhere, so it takes a player who has tried all four directions (0.2 s each and 2 s in all) and has
// not come 6 units away: nobody does that at a wall, in a corner or in a dead end he can leave.
push_watch()
{
	self endon( "death" );
	from = self.origin;
	pushed = [];
	for ( ;; )
	{
		wait 0.1;
		if ( pushed.size == 0 || distance( self.origin, from ) > 6 || isdefined( level.coop_qa_nounstick ) || self getstance() == "prone"
			|| isdefined( self.coop_isdown ) || isdefined( self.coop_scene_hide ) || self cooplinked() )
		{
			from = self.origin;
			for ( i = 0; i < 4; i++ )
				pushed[ i ] = 0;
			continue;
		}
		way = self cooppush(); // the quarter of the compass he pushes to, -1 none (or nothing he could move by: frozen, at a turret)
		if ( way < 0 )
			continue;
		pushed[ way ]++;
		if ( pushed[ 0 ] < 2 || pushed[ 1 ] < 2 || pushed[ 2 ] < 2 || pushed[ 3 ] < 2 || pushed[ 0 ] + pushed[ 1 ] + pushed[ 2 ] + pushed[ 3 ] < 20 )
			continue;
		pushed = [];
		self unstick( "(pushed in all four directions)" );
	}
}

// a stuck player onto the nearest free spot, else beside the other player
unstick( why )
{
	from = self.origin;
	spot = coopspotnear( from, self getplayerangles()[ 1 ] );
	how = "the nearest free spot";
	if ( !isdefined( spot ) || spot_stuck( spot ) )
	{
		spot = undefined;
		other = coop_other_player( self );
		if ( isdefined( other ) && other coop_free_standing() && !spot_stuck( other.origin ) )
		{
			spot = coopspotnear( other.origin, other getplayerangles()[ 1 ], 1 );
			how = "beside the other player";
		}
	}
	if ( !isdefined( spot ) )
	{
		cooplog( "player " + ( self.coop_index + 1 ) + " stuck at " + from + ": no free spot found" );
		return;
	}
	self setorigin( spot );
	cooplog( "player " + ( self.coop_index + 1 ) + " stuck at " + from + " " + why + ": moved to " + how + " " + spot );
	setdvar( "coop_qa_unstuck" + self.coop_index, int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) );
}

// True when a player standing at spot could not take an 8-unit step in any of four directions (MW2 Enhanced spot_stuck).
spot_stuck( spot )
{
	for ( yaw = 0; yaw < 360; yaw += 90 )
	{
		to = spot + maps\_utility::vector_multiply( anglestoforward( ( 0, yaw, 0 ) ), 8 ) + ( 0, 0, 2 );
		if ( distance( playerphysicstrace( spot + ( 0, 0, 2 ), to ), to ) < 0.5 )
			return false;
	}
	return true;
}

coop_free_standing()
{
	if ( !isalive( self ) || isdefined( self.coop_isdown ) || isdefined( self.coop_scene_hide ) || self cooplinked() )
		return false;
	return self getstance() == "stand";
}

coop_other_player( p )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( level.players[ i ] != p )
			return level.players[ i ];
	}
	return undefined;
}

// ---- Phase 4: start of level ----

// maps\_loadout gives the level's start kit to level.player only: the other players get the same weapons and ammo.
loadout_mirror()
{
	wait 0.05; // after _load's give_loadout
	if ( isdefined( level.coop_no_kit_mirror ) )
	{
		level.coop_kit_done = true;
		return; // a level module gives player 2 his own kit (ac130: the gunship's other gun)
	}
	p1 = level.player;
	list = p1 getweaponslist();
	// the weapon in player 1's hands: _loadout's switchToWeapon has only been sent to his client yet ("none" for a few frames)
	current = p1 getcurrentweapon();
	for ( t = 0; t < 60 && current == "none" && list.size; t++ )
	{
		wait 0.05;
		current = p1 getcurrentweapon();
	}
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		// _load sets maxhealth on level.player only (level.player.maxhealth = level.player.health); 0 here broke the revive
		if ( p.maxhealth <= 0 )
			p.maxhealth = level.player.maxhealth;
		p takeallweapons();
		for ( k = 0; k < list.size; k++ )
			p giveweapon( list[ k ] );
		// ammo after all the weapons: giving an alt mode (gl_m4_grenadier) refills its base weapon's stock
		for ( k = 0; k < list.size; k++ )
		{
			p setweaponammoclip( list[ k ], p1 getweaponammoclip( list[ k ] ) );
			p setweaponammostock( list[ k ], p1 getweaponammostock( list[ k ] ) );
		}
		// the level's offhand class (All In, Heat: smoke; was "flash" always: player 2 could not throw All In's smoke)
		p setoffhandsecondaryclass( p1 getoffhandsecondaryclass() );
		if ( isdefined( current ) && current != "none" )
			p switchtoweapon( current );
	}
	// QA: the same kit (weapons, clip and stock ammo) on every player
	bad = 0;
	detail = "";
	for ( i = 1; i < level.players.size; i++ )
	{
		for ( k = 0; k < list.size; k++ )
		{
			w = list[ k ];
			if ( !level.players[ i ] hasweapon( w ) || level.players[ i ] getweaponammoclip( w ) != p1 getweaponammoclip( w ) || level.players[ i ] getweaponammostock( w ) != p1 getweaponammostock( w ) )
			{
				bad++;
				detail = w + " " + p1 getweaponammoclip( w ) + "/" + p1 getweaponammostock( w ) + " vs " + level.players[ i ] getweaponammoclip( w ) + "/" + level.players[ i ] getweaponammostock( w );
			}
		}
	}
	setdvar( "coop_qa_kit", list.size + " weapons, " + bad + " differ (" + detail + "), in hand " + current );
	// a mission the weapons are carried into (sniperescape, launchfacility_a / _b): the others get their own back
	maps\_coop_loadout::restore_partners();
	level.coop_kit_done = true; // (maps\_coop_looks: the fitting room waits for it)
}

// ---- Phase 4: a weapon in the other players' hands ----
// The weapon in hand is the client's choice: switchToWeapon only sends "sw" to the player's client. After a loaded save the
// partner's client has none selected (its state is not in the save), and a level script may give weapons to level.player only.
// So a player who stands with nothing in his hands but has primaries takes the first one: after his hands were empty for 1 s,
// and not within 2 s of a change of his weapons (MW2 Enhanced's rule: a pickup from the ground leaves the hands "none" for a
// moment between the weapon dropped and the one taken, and the switch then put the picked weapon away).
weapon_watch()
{
	had = "";
	changed = 0;
	empty = 0;
	while ( true )
	{
		wait 0.25;
		list = self getweaponslistprimaries();
		has = "";
		for ( i = 0; i < list.size; i++ )
			has += list[ i ] + " ";
		if ( has != had )
		{
			had = has;
			changed = gettime();
		}
		if ( isdefined( self.coop_isdown ) || self.health <= 0 || !list.size || self getcurrentweapon() != "none" )
		{
			empty = 0;
			continue;
		}
		empty++;
		if ( empty < 4 || gettime() - changed < 2000 )
			continue;
		empty = 0;
		self switchtoweapon( list[ 0 ] );
	}
}

// ---- What the game's scripts do to level.player only: the other players ----
// A flashbang (maps\_utility::flashMonitor: the closer and the more he faces it, the longer, 6 s at most from the enemy and 3 s
// from a friend): player 2 was never blinded. The AI lets a blinded player be by his flashendtime (animscripts\combat_utility).
flash_watch()
{
	while ( true )
	{
		self waittill( "flashbang", near, facing, attacker, team );
		if ( getdvar( "noflash" ) == "1" || isdefined( self.coop_isdown ) )
			continue;
		close = ( near - 0.75 ) * 4;
		if ( close > facing )
			facing = close;
		if ( facing < 0.5 )
			facing = 0.5;
		else if ( facing > 0.8 )
			facing = 1;
		near = near / 0.8;
		if ( near > 1 )
			near = 1;
		seconds = near * facing * 3;
		if ( team == "axis" )
			seconds *= 2;
		if ( seconds < 0.25 )
			continue;
		if ( isdefined( self.maxflashedseconds ) && seconds > self.maxflashedseconds )
			seconds = self.maxflashedseconds;
		self.flashingteam = team;
		self notify( "flashed" );
		self.flashendtime = gettime() + seconds * 1000;
		self shellshock( "flashbang", seconds );
		setdvar( "coop_qa_flashed", self.coop_index + " " + seconds ); // (QA)
		if ( seconds > 2 )
			self thread flash_rumble( 0.75 );
		else
			self thread flash_rumble( 0.25 );
		if ( team != "allies" )
			self thread maps\_utility::flashNearbyAllies( seconds, team );
	}
}

flash_rumble( seconds )
{
	end = gettime() + seconds * 1000;
	while ( gettime() < end )
	{
		self playrumbleonentity( "damage_heavy" );
		wait 0.05;
	}
}

// The shock of an explosion (maps\_load::playerDamageShellshock: 1 to 4 s by the damage)
blast_watch()
{
	while ( true )
	{
		self waittill( "damage", damage, attacker, dir, point, cause );
		if ( isdefined( self.coop_isdown ) || !isdefined( cause ) )
			continue;
		if ( cause != "MOD_EXPLOSIVE" && cause != "MOD_GRENADE" && cause != "MOD_GRENADE_SPLASH" && cause != "MOD_PROJECTILE" && cause != "MOD_PROJECTILE_SPLASH" )
			continue;
		hurt = damage * self.maxhealth / 100;
		seconds = 0;
		if ( hurt >= 90 )
			seconds = 4;
		else if ( hurt >= 50 )
			seconds = 3;
		else if ( hurt >= 25 )
			seconds = 2;
		else if ( hurt > 10 )
			seconds = 1;
		if ( seconds )
		{
			self shellshock( "default", seconds );
			setdvar( "coop_qa_blast", self.coop_index + " " + seconds ); // (QA)
		}
	}
}

// How much the enemies prefer him as a target: the difficulty (and some levels) set it on level.player
threatbias_watch()
{
	while ( true )
	{
		wait 1;
		// (not over a level's own value for him: Game Over's layer of death, player_layer; it was player 1's again within 1 s)
		if ( !isdefined( self.coop_layer ) )
			self.threatbias = int( self skill_own( "threatbias", level.player.threatbias ) );
		if ( isdefined( level.coop_skill ) )
		{
			// (again after a savegame: dvars are not in it)
			body_dvar( "coop_p2_damage", level.coop_own_damage );
			body_dvar( "coop_p2_shield", level.coop_own_shield );
		}
	}
}

// ---- each player's own difficulty (split screen) ----
// MW2 plays a co-op level at the higher of its players' difficulties and gives each player his own health and protection
// (player.gs, _gameskill updateGameSkill). The split screen lobby's picks come in coop_skill_p1 / coop_skill_p2 (empty when they
// are the same), g_gameskill is the higher one. The level's numbers (level.*, set by _gameskill for level.player) become player
// 1's; player 2's are kept in level.coop_own and taken where his own code reads the level's (skill_own), unless the level has
// changed that one since (sniperescape's fairground). His damage: dvars for game.dll (the ratio to player 1's). One for both, as
// in MW2: the enemies' health, grenades, number and accuracy at a distance.
// Called at the end of _gameskill apply_difficulty_frac_with_func (patch).
skills_apply()
{
	if ( !isdefined( level.coop_skill ) )
	{
		one = getdvar( "coop_skill_p1" );
		two = getdvar( "coop_skill_p2" );
		// (not level.players: an AI's init sets the difficulty before _load has made them)
		if ( one == "" || two == "" || one == two || getentarray( "player", "classname" ).size < 2 )
			return;
		level.coop_skill = [];
		level.coop_skill[ 0 ] = int( one );
		level.coop_skill[ 1 ] = int( two );
	}
	level.coop_base = [];
	level.coop_own = [];
	keys = [];
	keys[ keys.size ] = "invulTime_preShield";
	keys[ keys.size ] = "invulTime_onShield";
	keys[ keys.size ] = "invulTime_postShield";
	keys[ keys.size ] = "playerHealth_RegularRegenDelay";
	keys[ keys.size ] = "worthyDamageRatio";
	keys[ keys.size ] = "longRegenTime";
	keys[ keys.size ] = "healthOverlayCutoff";
	keys[ keys.size ] = "threatbias";
	keys[ keys.size ] = "base_enemy_accuracy";
	for ( i = 0; i < keys.size; i++ )
	{
		level.coop_base[ keys[ i ] ] = skill_number( level.coop_skill[ 0 ], keys[ i ] );
		level.coop_own[ keys[ i ] ] = skill_number( level.coop_skill[ 1 ], keys[ i ] );
	}
	level.coop_base[ "threatbias" ] = int( level.coop_base[ "threatbias" ] );
	level.invulTime_preShield = level.coop_base[ "invulTime_preShield" ];
	level.invulTime_onShield = level.coop_base[ "invulTime_onShield" ];
	level.invulTime_postShield = level.coop_base[ "invulTime_postShield" ];
	level.playerHealth_RegularRegenDelay = level.coop_base[ "playerHealth_RegularRegenDelay" ];
	level.worthyDamageRatio = level.coop_base[ "worthyDamageRatio" ];
	level.longRegenTime = level.coop_base[ "longRegenTime" ];
	level.healthOverlayCutoff = level.coop_base[ "healthOverlayCutoff" ];
	anim.player_attacker_accuracy = level.coop_base[ "base_enemy_accuracy" ];
	level.attackeraccuracy = anim.player_attacker_accuracy;
	if ( level.auto_adjust_threatbias )
		level.player.threatbias = level.coop_base[ "threatbias" ];

	health = skill_number( level.coop_skill[ 0 ], "playerDifficultyHealth" );
	shield = skill_number( level.coop_skill[ 0 ], "player_deathInvulnerableTime" );
	setsaveddvar( "player_damageMultiplier", 100 / health );
	setsaveddvar( "player_deathInvulnerableTime", int( shield ) );
	level.coop_own_damage = health / skill_number( level.coop_skill[ 1 ], "playerDifficultyHealth" );
	level.coop_own_shield = skill_number( level.coop_skill[ 1 ], "player_deathInvulnerableTime" ) / shield;
	setdvar( "coop_p2_damage", level.coop_own_damage );
	setdvar( "coop_p2_shield", level.coop_own_shield );
}

// a number of a difficulty (0..3), as _gameskill works it out: easy and normal are points of one scale
skill_number( skill, msg )
{
	if ( skill >= 2 )
		return level.difficultySettings[ msg ][ level.difficultyType[ skill ] ];
	frac = 0.25;
	if ( skill == 1 )
		frac = 0.75;
	return maps\_gameskill::get_blended_difficulty( msg, frac );
}

// on a player: his own number where the level's is player 1's
skill_own( msg, levels )
{
	if ( isdefined( level.coop_own ) && self != level.player && levels == level.coop_base[ msg ] )
		return level.coop_own[ msg ];
	return levels;
}

// the difficulty a player plays at
skill_of( player )
{
	if ( !isdefined( level.coop_skill ) )
		return level.gameskill;
	if ( player == level.player )
		return level.coop_skill[ 0 ];
	return level.coop_skill[ 1 ];
}

// how long an enemy misses a player at first (_gameskill resetMissTime)
skill_miss_time( player, dist )
{
	if ( !isdefined( level.coop_skill ) )
		return anim.missTimeConstant + dist * anim.missTimeDistanceFactor;
	type = level.difficultyType[ skill_of( player ) ];
	return level.difficultySettings[ "missTimeConstant" ][ type ] + dist * level.difficultySettings[ "missTimeDistanceFactor" ][ type ];
}

// the time to press melee at a dog's throat, and the bites before it kills (dog_combat)
skill_dog_time( player )
{
	if ( !isdefined( level.coop_skill ) )
		return anim.dog_presstime;
	return skill_number( skill_of( player ), "dog_presstime" );
}

skill_dog_hits( player )
{
	if ( !isdefined( level.coop_skill ) )
		return anim.dog_hits_before_kill;
	return level.difficultySettings[ "dog_hits_before_kill" ][ level.difficultyType[ skill_of( player ) ] ];
}

// what the mission counts as finished on (_endmission): the easier of the two
skill_mission()
{
	if ( !isdefined( level.coop_skill ) )
		return level.gameskill;
	if ( level.coop_skill[ 0 ] < level.coop_skill[ 1 ] )
		return level.coop_skill[ 0 ];
	return level.coop_skill[ 1 ];
}

// ---- Phase 4: health regen of the other players ----
// maps\_gameskill::playerHealthRegen runs for level.player only (checked: player 2 stayed at 50 health, player 1 went back to
// 100 in 8 s). The same rules for the others: full health after playerHealth_RegularRegenDelay when not very hurt, slow regen
// (0.1 a frame after longRegenTime) when very hurt, and the difficulty's short protection after a big enough hit
// (playerInvul: attackerAccuracy 0 + ignoreRandomBulletDamage). The red overlay: red_overlay. Not ported: blur and breathing.
player_regen()
{
	while ( !isdefined( level.playerHealth_RegularRegenDelay ) || !isdefined( level.healthOverlayCutoff ) )
		wait 0.05;
	self thread red_overlay();
	self thread maps\_gameskill::playerHurtcheck(); // self.hurtAgain on damage
	if ( isdefined( level.coop_own ) )
		self.attackerAccuracy = level.coop_own[ "base_enemy_accuracy" ];
	regenRate = 0.1;
	oldratio = 1;
	lastinvulratio = 1;
	veryHurt = false;
	hurtTime = 0;
	for ( ;; )
	{
		wait 0.05;
		waittillframeend;
		if ( isdefined( self.coop_isdown ) )
		{
			oldratio = 1;
			lastinvulratio = 1;
			veryHurt = false;
			continue;
		}
		if ( self.health >= self.maxhealth )
		{
			lastinvulratio = 1;
			veryHurt = false;
			continue;
		}
		if ( self.health <= 0 )
			return;

		wasVeryHurt = veryHurt;
		ratio = self.health / self.maxhealth;
		if ( ratio <= self skill_own( "healthOverlayCutoff", level.healthOverlayCutoff ) )
		{
			veryHurt = true;
			if ( !wasVeryHurt )
				hurtTime = gettime();
		}
		if ( self.hurtAgain )
		{
			hurtTime = gettime();
			self.hurtAgain = false;
		}

		if ( ratio >= oldratio )
		{
			if ( gettime() - hurtTime < self skill_own( "playerHealth_RegularRegenDelay", level.playerHealth_RegularRegenDelay ) )
				continue;
			if ( veryHurt )
			{
				newHealth = ratio;
				if ( gettime() > hurtTime + self skill_own( "longRegenTime", level.longRegenTime ) )
					newHealth += regenRate;
			}
			else
				newHealth = 1;
			if ( newHealth > 1.0 )
				newHealth = 1.0;
			if ( newHealth <= 0 )
				return;
			self setnormalhealth( newHealth );
			oldratio = self.health / self.maxhealth;
			continue;
		}

		oldratio = lastinvulratio;
		invulWorthyHealthDrop = oldratio - ratio >= self skill_own( "worthyDamageRatio", level.worthyDamageRatio );
		if ( self.health <= 1 )
		{
			self setnormalhealth( 2 / self.maxhealth );
			invulWorthyHealthDrop = true;
		}
		oldratio = self.health / self.maxhealth;
		hurtTime = gettime();
		if ( !invulWorthyHealthDrop || getdvarfloat( "scr_playerInvulTimeScale" ) <= 0.0 )
			continue;
		if ( isdefined( self.coop_invul ) )
			continue;
		self.coop_invul = true;
		if ( veryHurt && !wasVeryHurt )
			invulTime = self skill_own( "invulTime_onShield", level.invulTime_onShield );
		else if ( veryHurt )
			invulTime = self skill_own( "invulTime_postShield", level.invulTime_postShield );
		else
			invulTime = self skill_own( "invulTime_preShield", level.invulTime_preShield );
		invulTime *= getdvarfloat( "scr_playerInvulTimeScale" );
		lastinvulratio = self.health / self.maxhealth;
		self thread player_invul( invulTime );
	}
}

// the game's red low-health overlay (maps\_gameskill healthOverlay: level.player's, on his screen only in co-op,
// patches/maps/_gameskill.gsc.patch) for this player on his own screen: it pulses (redFlashingOverlay's 0.8 s beat) while
// his health is at or under the difficulty's cutoff (level.healthOverlayCutoff; down: 2 health) and fades out after.
// coop_qa_redov<n>: "on" / "off".
red_overlay()
{
	self coophudnext();
	overlay = newHudElem();
	overlay.x = 0;
	overlay.y = 0;
	overlay setshader( "overlay_low_health", 640, 480 );
	overlay.alignX = "left";
	overlay.alignY = "top";
	overlay.horzAlign = "fullscreen";
	overlay.vertAlign = "fullscreen";
	overlay.alpha = 0;
	on = false;
	for ( ;; )
	{
		wait 0.05;
		if ( self.health <= 0 )
			break;
		if ( self.health > self.maxhealth * self skill_own( "healthOverlayCutoff", level.healthOverlayCutoff ) )
		{
			if ( on )
			{
				overlay fadeovertime( 0.5 );
				overlay.alpha = 0;
				on = false;
				setdvar( "coop_qa_redov" + self.coop_index, "off" );
			}
			continue;
		}
		if ( !on )
			setdvar( "coop_qa_redov" + self.coop_index, "on" );
		on = true;
		overlay fadeovertime( 0.08 );
		overlay.alpha = 1;
		wait 0.3;
		overlay fadeovertime( 0.42 );
		overlay.alpha = 0.55;
		wait 0.42;
	}
	overlay destroy();
}

// maps\_gameskill::playerInvul for this player
player_invul( timer )
{
	if ( timer > 0 )
	{
		self.attackerAccuracy = 0;
		self.ignoreRandomBulletDamage = true;
		wait timer;
	}
	self.attackerAccuracy = self skill_own( "base_enemy_accuracy", anim.player_attacker_accuracy );
	self.ignoreRandomBulletDamage = false;
	self.coop_invul = undefined;
}

// ---- Phase 4: downed and revive = IW4 Spec Ops last stand (MW2 maps\_coop.gsc) ----
// Native side (Coop.cpp): a player whose partner is up does not die, he is marked down in his player state (coopdowned) and is
// kept alive while down (death shield); the marked player moves like IW4 last stand: eye height 22, crawling at 0.2 of the speed
// (coop_crawlscale), prone's bounds and flags (he lies, as in IW4; the native movement keeps him so whatever his stance keys say).
// Script side, as MW2 player_coop_set_down_attributes / _part1 / _part2:
// down -> invulnerable, ignored by the AI, weapons off; 0.3 s later his pistol (when he has one), 0.25 s later vulnerable again,
// the AI sees him again once he fires or after 4 s; the next hit puts the pistol away, shell shock, invulnerable and ignored.
// The partner revives him by holding Use within 128 units for 1.5 s (both frozen, the bleed-out timer paused) -> full health.
// Bleed-out 120 / 120 / 90 / 60 s by difficulty; bleed-out or both down -> mission failed. With the lobby's "If not revived: back
// in action" (cooprespawn) a bleed-out (45 s at most then) brings him back beside his partner instead; both down still fails. The dvars coop_downtime<n> /
// coop_revive<n> feed each PC's on-screen text (native overlay).
downed_watch()
{
	while ( true )
	{
		if ( self coopdowned() && !isdefined( self.coop_isdown ) )
			self downed();
		wait 0.05;
	}
}

fire_watch()
{
	while ( true )
	{
		self waittill( "weapon_fired" );
		self.coop_lastfire = gettime();
	}
}

bleedout_time()
{
	switch ( skill_of( self ) )
	{
		case 2:
			return 90;
		case 3:
			return 60;
	}
	return 120;
}

downed()
{
	self.coop_isdown = true;
	self.coop_down_from = self getstance();
	if ( !isdefined( self.coop_downs ) )
		self.coop_downs = 0;
	self.coop_downs++;
	setdvar( "coop_qa_downs" + self.coop_index, self.coop_downs ); // (QA: how many times he went down in this level)
	self.coop_preincap_weapon = self getcurrentweapon(); // before the weapons go off (MW2 takes it in part 1)
	i = self.coop_index;
	partner = level.players[ 1 - i ];

	// player_coop_set_down_attributes (setting a player's health changes his maxhealth too: MW2 puts the original back)
	if ( !isdefined( self.coop_maxhealth ) )
		self.coop_maxhealth = self.maxhealth;
	if ( self.coop_maxhealth <= 0 )
		self.coop_maxhealth = 100;
	self enableinvulnerability();
	self.health = 2;
	self.maxhealth = self.coop_maxhealth;
	self.ignoreme = true;
	self.ignoreRandomBulletDamage = true;
	self disableweapons();
	// he lies (IW4's last stand: prone); no crouch or stand, so the game's own stance code takes him down to prone (and tells his
	// client, EV_STANCE_FORCE_PRONE) and his stance keys change nothing while he is down
	self allowstand( false );
	self allowprone( true );
	self allowcrouch( false );
	self allowjump( false );
	self allowsprint( false );
	self thread down_part1();

	seconds = bleedout_time();
	respawn = cooprespawn();
	if ( respawn && seconds > 45 )
		seconds = 45;
	left = seconds * 20; // server frames
	held = 0;
	revived = false;
	quote = "A downed player was not revived in time.";
	gotup = false;
	while ( left > 0 || respawn )
	{
		// got up by a scene meanwhile (War Pig's drag at the tanker: get_up_invulnerable): this wait is over; before, the timer
		// ran on and failed the mission in the ending
		if ( !isdefined( self.coop_isdown ) )
		{
			gotup = true;
			break;
		}
		// QA (coop_qa_cmd "revive <player>"): revived as by his partner's 1.5 s of use, wherever the partner is
		if ( isdefined( self.coop_qa_revive ) )
		{
			self.coop_qa_revive = undefined;
			revived = true;
			break;
		}
		if ( isdefined( partner.coop_isdown ) || partner.health <= 0 )
		{
			quote = "Both players went down.";
			break;
		}
		// Use within 128 units (the native side takes it out of the partner's usercmd: coopreviveuse; usebuttonpressed covers a
		// player whose input does not go through it, player 1 in one process)
		// (not by a carrier, MacMillan's or the pilot's: the carry took his weapons, and a revive's end gave them back with the body
		// on his shoulder)
		if ( ( partner coopreviveuse() || partner usebuttonpressed() ) && distance( partner.origin, self.origin ) < 128
			&& !( isdefined( level.coop_carrier ) && level.coop_carrier == partner ) )
		{
			if ( !held )
				self revive_freeze( partner, true );
			held++;
		}
		else
		{
			if ( held )
				self revive_freeze( partner, false );
			held = 0;
			if ( left <= 0 )
			{
				// (he stays down while there is no place beside his partner: a ride, a scene, a jump)
				if ( self back_beside( partner ) )
				{
					revived = true;
					break;
				}
				wait 0.05;
				continue;
			}
			left--; // the bleed-out timer pauses while the partner revives (coop_pause_bleedout_timer)
		}
		setdvar( "coop_downtime" + i, int( ( left + 19 ) / 20 ) );
		setdvar( "coop_revive" + i, int( held * 100 / 30 ) );
		if ( held >= 30 ) // 1.5 s (player_coop_revive_buddy totalTime)
		{
			revived = true;
			break;
		}
		wait 0.05;
	}
	setdvar( "coop_downtime" + i, 0 );
	setdvar( "coop_revive" + i, 0 );
	if ( gotup )
	{
		// (the down effects end; get_up already ran; a revive half held is not let go here: the scene set the partner's controls)
		println( "coop: player " + ( self.coop_index + 1 ) + " got up in a scene while down: his bleed-out ends" );
		self notify( "coop_revived" );
		return;
	}
	if ( held )
		self revive_freeze( partner, false );
	if ( !revived )
	{
		self.coop_bled_out = true; // his body plays its death
		// the fail screen's line: one of the game's own death quotes (localized), the same on both PCs; not over a failure the
		// level already named (its quote stays)
		if ( !level.missionfailed )
			setdvar( "ui_deadquote", coop_dead_quote() );
		println( "coop: mission failed: " + quote );
		// the HUD goes as in single player's failure without a death (maps\_friendlyfire::missionfail: hud.menu hides the weapon,
		// compass and action slots on hud_missionFailed; the checkpoint's saved dvars bring it back with the restart)
		if ( !level.missionfailed && !isdefined( level.nextmission ) && !maps\_utility::arcadeMode() && getdvar( "failure_disabled" ) != "1" )
			setsaveddvar( "hud_missionFailed", 1 );
		maps\_utility::missionFailedWrapper();
		return;
	}
	self notify( "coop_revived" );
	self get_up();
}

// The lobby's "If not revived: back in action": the downed player is put beside his partner (a free spot round him with a clear
// line, coopspotnear: the native hull test), looking where he looks; false while he cannot be (tried again every server frame).
// A player linked to something himself (a ride, a scene's rig) gets up where he is.
back_beside( partner )
{
	if ( self cooplinked() )
	{
		println( "coop: player " + ( self.coop_index + 1 ) + " back in action where he is (linked)" );
		coopmarkline( self.coop_index, "back" );
		return true;
	}
	if ( !( self put_beside( partner ) ) )
		return false;
	println( "coop: player " + ( self.coop_index + 1 ) + " back in action beside the other player" );
	coopmarkline( self.coop_index, "back" );
	return true;
}

// self is moved to a free spot beside the other player, on his floor and with a clear line to him, looking where he looks; false
// (nothing done) while there is none: the other rides, is in a scene or in the air
put_beside( other )
{
	if ( self cooplinked() || other cooplinked() || isdefined( other.coop_scene_hide ) || !( other isonground() ) )
		return false;
	yaw = other getplayerangles()[ 1 ];
	spot = coopspotnear( other.origin, yaw, 1 );
	if ( !isdefined( spot ) )
		return false;
	self setorigin( spot );
	self setplayerangles( ( 0, yaw, 0 ) );
	return true;
}

// player_coop_freeze_players (self = the downed player)
revive_freeze( partner, frozen )
{
	partner freezecontrols( frozen );
	self freezecontrols( frozen );
	if ( frozen )
	{
		partner disableweapons();
		self disableweapons();
		return;
	}
	partner enableweapons();
	if ( isdefined( self.coop_down_armed ) && !isdefined( self.coop_down_part2 ) )
		self enableweapons();
}

// player_coop_set_down_part1 / _part2
down_part1()
{
	self endon( "coop_revived" );
	wait 0.3;
	// player_coop_force_switch_to_pistol (MW2 gives a Beretta when he has none; CoD4 can only give weapons the level loaded)
	pistol = undefined;
	list = self getweaponslistprimaries();
	for ( k = 0; k < list.size; k++ )
	{
		if ( weaponclass( list[ k ] ) == "pistol" )
			pistol = list[ k ];
	}
	if ( isdefined( pistol ) )
	{
		self switchtoweapon( pistol );
		self.coop_down_armed = true;
		self enableweapons();
	}
	wait 0.25;
	self disableinvulnerability();
	self thread down_draw_attention();

	self waittill( "damage" );
	self.coop_down_part2 = true;
	self disableweapons();
	self thread down_dying_effect();
	self.ignoreme = true;
	self.ignoreRandomBulletDamage = true;
	self enableinvulnerability();
}

// player_coop_down_draw_attention: the AI ignores him until he fires, or 4 s
down_draw_attention()
{
	self endon( "coop_revived" );
	self endon( "damage" );
	self maps\_utility::waittill_notify_or_timeout( "weapon_fired", 4 );
	self.ignoreme = false;
	self.ignoreRandomBulletDamage = false;
}

// player_dying_effect
down_dying_effect()
{
	self endon( "coop_revived" );
	while ( true )
	{
		self shellshock( "default", 60 );
		wait 60;
	}
}

// player_coop_set_original_attributes + player_coop_getup
get_up()
{
	self coopsetdowned( 0 ); // native: normal movement again
	self.coop_isdown = undefined;
	self.coop_down_armed = undefined;
	self.coop_down_part2 = undefined;
	self stopshellshock();
	self disableweapons();
	if ( isdefined( self.coop_preincap_weapon ) && self.coop_preincap_weapon != "none" && self hasweapon( self.coop_preincap_weapon ) )
		self switchtoweapon( self.coop_preincap_weapon );
	self.coop_preincap_weapon = undefined;
	self.maxhealth = self.coop_maxhealth;
	self.health = self.coop_maxhealth;
	// (a level that hides every player from the AI, War Pig's dark building: _coop_common players_ignoreme)
	self.ignoreme = isdefined( level.coop_players_ignoreme ) && level.coop_players_ignoreme;
	self.ignoreRandomBulletDamage = false;
	self allowstand( true );
	self allowprone( true );
	self allowcrouch( true );
	self allowjump( true );
	self allowsprint( true );
	self setstance( "stand" );
	self enableweapons();
	wait 1.0;
	self disableinvulnerability();
}

body_follow( index )
{
	// the look of a friendly soldier of this level (first ally there is); a level without living allies names a character script
	// instead (level.coop_body_character, e.g. Aftermath's dead marines' look: with no ally the body never came, and the two players
	// did not see each other there)
	guy = undefined;
	while ( true )
	{
		allies = getaiarray( "allies" );
		if ( allies.size )
		{
			guy = allies[ 0 ];
			// (rather a plain soldier than one of the story's men: in hunted both players flew as two more Nikolais)
			for ( k = 0; k < allies.size; k++ )
			{
				name = allies[ k ].classname;
				if ( isdefined( name ) && !issubstr( name, "vip" ) && !issubstr( name, "hero" ) )
				{
					guy = allies[ k ];
					break;
				}
			}
			break;
		}
		if ( isdefined( level.coop_body_character ) )
		{
			// the character script on a stand-in model, read back below like an ally (its model, then its attachments)
			guy = spawn( "script_model", self.origin );
			guy [[ level.coop_body_character ]]();
			guy hide();
			guy.coop_standin = true;
			break;
		}
		wait 1;
	}

	// the looks add-on (maps\_coop_looks): the body and head the player chose instead of the soldier's (whose own look the
	// fitting room keeps as its first choice)
	maps\_coop_looks::own_look( index, guy );
	look = guy.model;
	if ( maps\_coop_looks::body( index ) != "" )
		look = maps\_coop_looks::body( index );
	bind_model = look;
	bind = body_bind_wrists( bind_model );
	body = spawn( "script_model", self.origin );
	body setmodel( look );
	// the anim tree before any attach (as the game's drones: setmodel, UseAnimTree, attach): attach rebuilds the model with the tree;
	// with the tree set after the attachments the body stayed in its bind pose
	body useAnimTree( #animtree );
	count = guy getattachsize();
	for ( k = 0; k < count; k++ )
	{
		tag = guy getattachtagname( k );
		model = guy getattachmodelname( k );
		if ( tag == "tag_weapon_right" || tag == "tag_weapon_left" || tag == "tag_inhand" )
			continue; // the AI's weapon: the body carries its player's weapon instead
		if ( maps\_coop_looks::replaces( index, model ) )
			continue;
		body attach( model, tag );
	}
	// (the chosen head; or, for a chosen body with no head in it on a mission whose own men have none to keep, the head that
	// goes with the body: maps\_coop_looks head_spare)
	head_model = maps\_coop_looks::head( index );
	if ( head_model == "" )
		head_model = maps\_coop_looks::head_spare( index );
	if ( head_model != "" && !maps\_coop_looks::complete( look ) && maps\_coop_looks::bones_fit( body, head_model ) )
		body attach( head_model, "", true );
	if ( isdefined( guy.coop_standin ) )
		guy delete();
	body notsolid();
	level.coop_bodies[ index ] = body;
	if ( maps\_coop_looks::body( index ) != "" || maps\_coop_looks::head( index ) != "" )
	{
		t = "looks: player " + ( index + 1 ) + "'s body " + body.model;
		count = body getattachsize();
		for ( k = 0; k < count; k++ )
			t = t + ", " + body getattachmodelname( k ) + " on " + body getattachtagname( k );
		setdvar( "coop_qa_log", "-" ); // (the console logs each set of a dvar but a new one's first)
		setdvar( "coop_qa_log", t );
	}
	setdvar( "coop_body" + index, body getentitynumber() );
	setdvar( "coop_tag" + index, 1 ); // the nickname over his head (CoopNet DrawNameTags) while his body is shown
	// the nickname's point (as IW3 MP / IW4 overhead names: j_head, then 10 up): an invisible model on his body's head, read by the other
	// PC's cgame (coop_tagent<n>); whether the other player sees that head: a trace every server frame (coop_tagvis<n>)
	anchor = spawn( "script_model", body.origin );
	anchor setmodel( "tag_origin" );
	// (on the head's bone; put there again whenever the body's models change, and over a body with no head on it:
	// maps\_coop_looks head_point)
	body.coop_anchor = anchor;
	maps\_coop_looks::head_point( body );
	setdvar( "coop_tagent" + index, anchor getentitynumber() );
	setdvar( "coop_tagvis" + index, 0 );

	key = "";
	gun = "";
	gun_big = ""; // (a weapon model the body cannot take: over the game's bone limit with it)
	fall_end = undefined;
	fired = 0;
	last = self.origin;
	while ( true )
	{
		pos = self.origin;
		// a scene can draw the body elsewhere than the player's origin (self.coop_body_origin: Hunted's wake-up, where the
		// origin of a player linked to the lying view rig is under the grass)
		if ( isdefined( self.coop_body_origin ) )
			pos = self.coop_body_origin;
		vel = ( pos - last ) * 20; // units per second (server frames are 50 ms)
		speed = length( ( vel[ 0 ], vel[ 1 ], 0 ) );
		step = pos - last;
		last = pos;
		view = self getplayerangles();
		// (the origin a script reads of a player a vehicle carries is the last frame's: his body rode 50 ms behind it, 30 units
		// behind his place in jeepride's truck, outside Blackout's helicopter. Put where he will be)
		if ( self cooplinked() && length( step ) < 200 )
			pos = pos + step;
		turn = 0; // (moving back at an angle: body_update)
		if ( isdefined( body.coop_turn ) )
			turn = body.coop_turn;
		// (a level's vehicle carries him on a seat, self.coop_ride_seat, an entity, and its tag self.coop_ride_tag: his body is
		// linked to it, so it leans with the vehicle and is where it is in every frame)
		if ( isdefined( self.coop_ride_seat ) )
		{
			seat = self.coop_ride_seat gettagangles( self.coop_ride_tag );
			body linkto( self.coop_ride_seat, self.coop_ride_tag, ( 0, 0, 0 ), ( 0, view[ 1 ] + turn - seat[ 1 ], 0 ) );
			body.coop_on_ride = true;
		}
		else
		{
			if ( isdefined( body.coop_on_ride ) )
			{
				body unlink();
				body.coop_on_ride = undefined;
			}
			body.origin = pos;
			body.angles = ( 0, view[ 1 ] + turn, 0 );
		}
		// is his head in sight of the other player (the nickname shows only then, as IW's CG_CanSeeFriendlyHead)?
		vis = 0;
		other = level.players[ 1 - index ];
		if ( isalive( other ) && !isdefined( body.coop_hidden ) && bullettracepassed( other geteye(), anchor.origin + ( 0, 0, 10 ), false, self ) )
			vis = 1;
		// a level can hide both bodies (ac130: both gunners sit at the same tag, a body would fill the other one's view), a scene one
		// player's (self.coop_scene_hide: he is a first-person rig, e.g. caught by Price on the Seaknight's ramp)
		hide_now = isdefined( level.coop_hide_bodies ) || isdefined( self.coop_scene_hide );
		if ( hide_now != isdefined( body.coop_hidden ) )
		{
			if ( hide_now )
			{
				body hide();
				body.coop_hidden = true;
			}
			else
			{
				body show();
				body.coop_hidden = undefined;
			}
		}
		// what game.dll reads (the body it hides on its player's PC, the nickname's point and state) follows this loop's state every
		// frame: a savegame brings this loop back but not these dvars (run rv1: after "continue from the checkpoint" in a new game
		// process on airlift none of them was set, and each PC showed its own body's model around the camera)
		body_dvar( "coop_body" + index, body getentitynumber() );
		body_dvar( "coop_tagent" + index, anchor getentitynumber() );
		body_dvar( "coop_tagvis" + index, vis );
		shown = 1;
		if ( isdefined( body.coop_hidden ) )
			shown = 0;
		body_dvar( "coop_tag" + index, shown );

		// the player's weapon in the body's hand
		weapon = self getcurrentweapon();
		want_gun = "";
		// (hasweapon: after takeAllWeapons the current weapon still names the last one; Safehouse's interrogation showed player 1's
		// body with his rifle, run va4)
		// (self.coop_scene_nogun: a scene leaves his hands empty, e.g. at the Sea Knight's mounted gun)
		if ( isdefined( weapon ) && weapon != "none" && self.health > 0 && self hasweapon( weapon ) && !isdefined( self.coop_scene_nogun ) )
			want_gun = getweaponmodel( weapon );
		// (a weapon whose model would take the body over the game's 128 bones stays out of its hand: the game ends the level
		// with an error there, maps\_coop_looks bones_of)
		if ( want_gun != "" && gun_big == want_gun )
			want_gun = "";
		if ( want_gun != gun )
		{
			if ( gun != "" )
				body detach( gun, "tag_weapon_right" );
			gun = "";
			if ( want_gun != "" && !maps\_coop_looks::has_bone( body, "tag_weapon_right" ) )
				want_gun = "";
			if ( want_gun != "" && !maps\_coop_looks::bones_fit( body, want_gun ) )
			{
				gun_big = want_gun;
				cooplog( "looks: player " + ( index + 1 ) + "'s body does not hold " + want_gun + ": more than 128 bones with it" );
				want_gun = "";
			}
			if ( want_gun != "" )
				body attach( want_gun, "tag_weapon_right" );
			gun = want_gun;
		}

		// a scene's own animation for the body (self.coop_scene_anim, an AI animation the scene plays for him, e.g. the SAS sliding
		// down the cargoship's fast-rope), looped while it is set
		if ( isdefined( self.coop_scene_anim ) )
		{
			if ( !isdefined( body.coop_scene_anim ) || body.coop_scene_anim != self.coop_scene_anim )
			{
				body.coop_scene_anim = self.coop_scene_anim;
				body setanimknoballrestart( self.coop_scene_anim, %root, 1, 0.2, 1 );
			}
			body.coop_key = "";
			key = "";
			fall_end = undefined;
		}
		// last stand, or a scene that knocks the player down (self.coop_scene_down, e.g. the cargoship explosion): on his back
		else if ( isdefined( self.coop_isdown ) || isdefined( self.coop_scene_down ) )
		{
			body.coop_scene_anim = undefined;
			body.coop_key = ""; // the standing poses start again after a revive
			// last stand: the CoD4 AI's wounded-on-the-back set (animscripts\pain.gsc dying crawl) for IW4's pb_laststand_*:
			// fall from his stance onto the back, then idle / crawl / fire with the pistol, death when he bleeds out
			if ( !isdefined( fall_end ) )
			{
				fall = body_fall_anim( self.coop_down_from );
				body setanimknoballrestart( fall, %root, 1, 0.2, 1 );
				key = "down_fall";
				fall_end = gettime() + int( getanimlength( fall ) * 1000 );
			}
			else if ( gettime() >= fall_end )
			{
				want = "down_idle";
				if ( isdefined( self.coop_bled_out ) )
					want = "down_death";
				else if ( isdefined( self.coop_lastfire ) && gettime() - self.coop_lastfire < 400 )
					want = "down_fire";
				else if ( speed > 5 )
					want = "down_crawl";
				if ( want != key || ( want == "down_fire" && self.coop_lastfire != fired ) )
				{
					key = want;
					if ( want == "down_fire" )
						fired = self.coop_lastfire;
					body setanimknoballrestart( body_anim( key ), %root, 1, 0.2, 1 );
				}
			}
		}
		else
		{
			body.coop_scene_anim = undefined;
			fall_end = undefined;
			key = "";
			smooth = self body_velocity( body, vel );
			self body_update( body, length( ( smooth[ 0 ], smooth[ 1 ], 0 ) ), smooth, view );
		}
		if ( body.model != bind_model )
		{
			bind_model = body.model;
			bind = body_bind_wrists( bind_model );
		}
		// the bind pose (the arms straight out, "T-pose"; 12 December, two PCs: "the second player sometimes stood in a T-pose"):
		// a line in coop.log with what drives the body then, once each time it starts, and a count for QA (coop_qa_tpose<n>)
		if ( !isdefined( body.coop_hidden ) && body body_in_bind_pose( bind ) )
		{
			if ( !isdefined( body.coop_tpose ) )
			{
				body.coop_tpose = true;
				self body_tpose_log( body, index, speed );
			}
		}
		else
			body.coop_tpose = undefined;
		// QA (coop_qa_feet 1): the body's place and its feet, one dvar set a server frame (in the console log): how much the feet
		// slide while they stand on the ground
		if ( getdvar( "coop_qa_feet" ) == "1" )
			body_feet_log( self, body, index, speed );
		wait 0.05;
	}
}

// the two wrists of a model with no animation (its bind pose), in its own axes (x forward, y left, z up): measured on a model
// without an animation tree
body_bind_wrists( model )
{
	w = [];
	tags = [];
	tags[ 0 ] = "j_wrist_le";
	tags[ 1 ] = "j_wrist_ri";
	have = false;
	for ( i = 0; i < 2; i++ )
	{
		if ( cooplookshasbone( model, tags[ i ] ) )
			have = true;
	}
	if ( !have )
		return w;
	m = spawn( "script_model", ( 0, 0, 0 ) );
	m setmodel( model );
	for ( i = 0; i < 2; i++ )
	{
		if ( cooplookshasbone( model, tags[ i ] ) )
			w[ i ] = m gettagorigin( tags[ i ] ) - m.origin;
	}
	m delete();
	return w;
}

// are the body's wrists where the bind pose has them (within 2 units; no animation of the body comes that close to it)?
body_in_bind_pose( bind )
{
	if ( !isdefined( bind[ 0 ] ) && !isdefined( bind[ 1 ] ) )
		return false;
	f = anglestoforward( self.angles );
	r = anglestoright( self.angles );
	tags = [];
	tags[ 0 ] = "j_wrist_le";
	tags[ 1 ] = "j_wrist_ri";
	for ( i = 0; i < 2; i++ )
	{
		if ( !isdefined( bind[ i ] ) )
			continue;
		if ( !cooplookshasbone( self.model, tags[ i ] ) )
			return false;
		d = self gettagorigin( tags[ i ] ) - self.origin;
		l = ( vectordot( d, f ), 0 - vectordot( d, r ), d[ 2 ] );
		if ( distance( l, bind[ i ] ) > 2 )
			return false;
	}
	return true;
}

// a stand-in of player <index>'s body (a helicopter seat's double): the same bind pose line and count
tpose_watch( index, what )
{
	self endon( "death" );
	bind_model = self.model;
	bind = body_bind_wrists( bind_model );
	was = false;
	for ( ;; )
	{
		wait 0.05;
		if ( self.model != bind_model )
		{
			bind_model = self.model;
			bind = body_bind_wrists( bind_model );
		}
		now = self body_in_bind_pose( bind );
		if ( now && !was )
		{
			cooplog( what + " of player " + ( index + 1 ) + " in its bind pose at " + self.origin );
			setdvar( "coop_qa_tpose" + index, getdvarint( "coop_qa_tpose" + index ) + 1 );
		}
		was = now;
	}
}

body_tpose_log( body, index, speed )
{
	what = "key " + body.coop_key;
	if ( isdefined( body.coop_moveset ) && body.coop_moveset != "" )
		what = what + ", move set " + body.coop_moveset;
	if ( isdefined( body.coop_action ) && body.coop_action != "" )
		what = what + ", action " + body.coop_action;
	if ( isdefined( self.coop_scene_anim ) )
		what = what + ", a scene's animation";
	if ( isdefined( self.coop_isdown ) || isdefined( self.coop_scene_down ) )
		what = what + ", down";
	weapon = self getcurrentweapon();
	if ( !isdefined( weapon ) )
		weapon = "none";
	cooplog( "body of player " + ( index + 1 ) + " in its bind pose at " + self.origin + ": " + what + ", stance " + self getstance() + ", speed " + int( speed ) + ", weapon " + weapon + ", weapon state " + self coopweaponstate() + ", flags " + self coopflags() + ", health " + self.health );
	n = getdvarint( "coop_qa_tpose" + index );
	setdvar( "coop_qa_tpose" + index, n + 1 );
}

body_feet_log( player, body, index, speed )
{
	if ( !cooplookshasbone( body.model, "j_ball_le" ) || !cooplookshasbone( body.model, "j_ball_ri" ) )
		return;
	l = body gettagorigin( "j_ball_le" );
	r = body gettagorigin( "j_ball_ri" );
	o = body.origin;
	setdvar( "coop_qa_feetlog", index + " " + gettime() + " " + body.coop_key + " " + speed + " " + body.angles[ 1 ] + " "
		+ o[ 0 ] + " " + o[ 1 ] + " " + o[ 2 ] + " " + l[ 0 ] + " " + l[ 1 ] + " " + l[ 2 ] + " " + r[ 0 ] + " " + r[ 1 ] + " " + r[ 2 ] );
}

// a dvar for game.dll, set only when it differs (a set dvar is "modified" for every reader)
body_dvar( name, value )
{
	value = value + "";
	if ( getdvar( name ) != value )
		setdvar( name, value );
}

// ---- Phase 4: the body's poses = IW4's player animations (mp/playeranim.script: pb_* whole body, pt_* torso) with their
// CoD4 SP analogs, the AI's own tables (animscripts\combat.gsc set_animarray_standing / crouching / prone, pain.gsc, death.gsc).
// IW4 movetype / event                          CoD4 analog
//   idle, idlecr, idleprone (+ pistol)          exposed_aim_5, exposed_crouch_aim_5, prone_aim_5, pistol_stand_aim_5, pistol_crouchaim_idle;
//                                               view pitch on the AI's aim additives (aim_8 up, aim_2 down, +-45 as the AI's limits)
//   walk, walkbk, strafing left / right         walk_lowready_F / B / L / R
//   run, runbk, strafing left / right           run_lowready_F / B / L / R
//   sprint                                      sprint1_loop
//   walkcr, runcr, walkcrbk, runcrbk, strafing  crouch_fastwalk_F / B / L / R
//   walkprone, walkpronebk                      prone_crawl
//   climbup, climbdown (ladder)                 ladder_climbup, ladder_climbdown (rate by the climb speed, still when he stops)
//   mantle_*                                    traverse40
//   jump / land                                 traverse_jumpdown_40
//   crouch_to_prone, prone_to_crouch, ...       crouch_2_prone, prone_2_crouch, stand_2_prone, prone_2_stand, exposed_stand_2_crouch,
//                                               exposed_crouch_2_stand (when the stance changes standing still)
//   fireweapon                                  add_fire (the AI's additive recoil) exposed_shoot_semi1
//   reload                                      exposed_reload, exposed_crouch_reload, prone_reload, pistol_stand_reload_A,
//                                               run_lowready_reload (moving)
//   meleeattack                                 melee_1, prone_melee
//   fireweapon (grenade)                        exposed_grenadeThrowB, crouch_grenade_throw, prone_grenade_A
//   flinch_forward / backward / left / right    minor_pain: minorpain_chest / head _front / _back / _left / _right, weight by damage
//   shellshock, stunned                         exposed_flashbang_v1
//   DEATH (by movetype, explosion by direction) exposed_death, exposed_crouch_death_twist, prone_death_quickdeath, pistol_death_1,
//                                               death_run_forward_crumple, death_explosion_stand_F / B / L / R_v1
//   laststand set                               see the downed branch above
// Inputs (all from the simulation, so both PCs animate alike; GSC has no hex literals: 16384 = 0x4000 ...): stance, the move
// from the origin delta against the view yaw,
// pm_flags (coopflags: mantle 0x4, ladder 0x8, jumping 0x4000, sprinting 0x8000, shellshocked 0x10000), weaponstate
// (coopweaponstate: reload 7-11, melee 12-14, offhand 15-20, sprint 22-24), the weapon class, "weapon_fired", "damage".
body_update( body, speed, vel, view )
{
	t = gettime();
	stance = self getstance();
	flags = self coopflags();
	ws = self coopweaponstate();
	jumptime = self coopjumptime();
	weapon = self getcurrentweapon();
	pistol = false;
	if ( isdefined( weapon ) && weapon != "none" && weaponclass( weapon ) == "pistol" )
		pistol = true;
	if ( !isdefined( body.coop_key ) || !isdefined( body.coop_ws ) )
	{
		body.coop_key = "";
		body.coop_action = "";
		body.coop_action_end = 0;
		body.coop_stance = stance;
		body.coop_ws = ws;
		body.coop_flags = flags;
		body.coop_fired = 0;
		body.coop_hitseen = 0;
		body.coop_aim = false;
		body.coop_jumptime = jumptime;
	}

	if ( self.health <= 0 )
	{
		if ( body.coop_key != "death" )
		{
			body.coop_key = "death";
			body.coop_action = "";
			setdvar( "coop_pose" + self.coop_index, "death" );
			body setanimknoballrestart( self body_death_anim( stance, speed, pistol ), %root, 1, 0.2, 1 );
		}
		return;
	}

	// IW4 events: one-shot animations started by a change of the player's state
	start = "";
	if ( ( flags & 4 ) && !( body.coop_flags & 4 ) )
		start = "mantle";
	else if ( body_in( ws, 7, 11 ) && !body_in( body.coop_ws, 7, 11 ) )
		start = "reload";
	else if ( body_in( ws, 12, 14 ) && !body_in( body.coop_ws, 12, 14 ) )
		start = "melee";
	else if ( body_in( ws, 15, 20 ) && !body_in( body.coop_ws, 15, 20 ) )
		start = "throw";
	else if ( jumptime != body.coop_jumptime && jumptime != 0 && !( flags & 8 ) && stance == "stand" )
		start = "jump"; // a new jumpTime: he just jumped (also right after a landing, when pm_flags 0x4000 is still set)
	else if ( stance != body.coop_stance && speed < 30 )
		start = body.coop_stance + "_2_" + stance;
	else if ( ( flags & 65536 ) && !( body.coop_flags & 65536 ) )
		start = "shock";
	body.coop_flags = flags;
	body.coop_jumptime = jumptime;
	body.coop_ws = ws;
	body.coop_stance = stance;
	if ( start != "" )
	{
		a = body_action_anim( start, stance, speed, pistol );
		if ( isdefined( a ) )
		{
			body.coop_action = start;
			body.coop_action_end = t + int( getanimlength( a ) * 1000 );
			body.coop_key = start;
			body.coop_moveset = "";
			body.coop_aim = false;
			setdvar( "coop_pose" + self.coop_index, start );
			if ( start == "jump" )
				body body_jump_start( a, t );
			else
				body setanimknoballrestart( a, %root, 1, 0.15, 1 );
		}
	}

	// an action holds the body until its animation ends; reload, melee and throw also end with the player's state
	if ( body.coop_action != "" )
	{
		over = t >= body.coop_action_end;
		if ( body.coop_action == "reload" && !body_in( ws, 7, 11 ) )
			over = true;
		if ( body.coop_action == "melee" && !body_in( ws, 12, 14 ) )
			over = true;
		if ( body.coop_action == "throw" && !body_in( ws, 15, 20 ) )
			over = true;
		if ( body.coop_action == "jump" && t > body.coop_jump_t + 250 && self cooponground() )
			over = true; // landed
		if ( ( issubstr( body.coop_action, "_2_" ) || body.coop_action == "shock" ) && speed > 30 )
			over = true;
		if ( !over )
		{
			self body_fire_and_flinch( body, t );
			return;
		}
		body.coop_action = "";
		body.coop_key = "";
	}

	// IW4 movetypes: the base pose
	dir = body_move_dir( vel, view[ 1 ], body.coop_dir );
	body.coop_dir = dir;
	rate = 1;
	if ( flags & 8 )
	{
		key = "ladder_up";
		if ( vel[ 2 ] < -5 )
			key = "ladder_down";
		rate = 0;
		if ( abs( vel[ 2 ] ) > 5 )
			rate = 1;
	}
	else if ( stance == "prone" )
	{
		key = "prone";
		if ( speed > 5 )
			key = "prone_move";
	}
	else if ( stance == "crouch" )
	{
		key = "crouch";
		if ( speed > 15 )
			key = "crouch_" + dir;
	}
	else if ( speed > 15 && ( ( flags & 32768 ) || body_in( ws, 22, 24 ) ) )
		key = "sprint";
	else if ( speed > 15 )
	{
		// run or walk: by the speed he would have forward (the game's strafes are 0.8 and its steps back 0.7 of it)
		ahead = speed;
		if ( dir == "B" )
			ahead = speed / 0.7;
		else if ( dir != "F" )
			ahead = speed / 0.8;
		if ( ahead > 120 || ( ahead > 105 && issubstr( body.coop_key, "run_" ) ) )
			key = "run_" + dir;
		else
			key = "walk_" + dir;
	}
	else
		key = "stand";
	if ( pistol && ( key == "stand" || key == "crouch" ) )
		key = key + "_pistol";
	turn = 0;
	if ( body_is_move( key ) && key != "prone_move" )
	{
		if ( key != body.coop_key )
		{
			body.coop_key = key;
			setdvar( "coop_pose" + self.coop_index, key ); // QA trace
			body.coop_aim = false;
		}
		turn = body body_move( key, vel, view[ 1 ], speed );
	}
	else
	{
		body.coop_moveset = "";
		a = body_anim( key );
		if ( key != body.coop_key )
		{
			body.coop_key = key;
			setdvar( "coop_pose" + self.coop_index, key ); // QA trace
			body setanimknoball( a, %root, 1, 0.2, 1 ); // the whole branch up to the root gets weight 1
			body.coop_aim = body body_aim_setup( key );
		}
	}
	if ( !isdefined( body.coop_turn ) )
		body.coop_turn = 0;
	body.coop_turn = body.coop_turn + ( turn - body.coop_turn ) * 0.4;
	if ( key == "prone_move" )
	{
		a = body_anim( key );
		own = body_anim_speed( key, a );
		if ( own > 1 )
			body setanim( a, 1, 0.2, body_clamp( speed / own, 0.2, 2 ) );
	}
	else if ( key == "ladder_up" || key == "ladder_down" )
		body setanim( body_anim( key ), 1, 0.2, rate );
	if ( body.coop_aim )
		body body_aim_pitch( view[ 0 ] );
	self body_fire_and_flinch( body, t );
}

body_in( value, low, high )
{
	return value >= low && value <= high;
}

// IW4's strafing / back conditions: the move against the view, the bigger of forward and side; the direction it had stays
// until the other part is clearly bigger (diagonal moves flipped between two animations every frame)
body_move_dir( vel, yaw, had )
{
	forward = anglestoforward( ( 0, yaw, 0 ) );
	right = anglestoright( ( 0, yaw, 0 ) );
	f = vel[ 0 ] * forward[ 0 ] + vel[ 1 ] * forward[ 1 ];
	r = vel[ 0 ] * right[ 0 ] + vel[ 1 ] * right[ 1 ];
	if ( isdefined( had ) )
	{
		if ( ( had == "F" || had == "B" ) && abs( f ) * 1.4 >= abs( r ) )
			r = 0;
		else if ( ( had == "L" || had == "R" ) && abs( r ) * 1.4 >= abs( f ) )
			f = 0;
	}
	if ( abs( f ) >= abs( r ) )
	{
		if ( f >= 0 )
			return "F";
		return "B";
	}
	if ( r >= 0 )
		return "R";
	return "L";
}

// The player's move: his velocity as the game has it (at once when he starts and stops; the origin's steps lag and are noisy). A
// player carried by a script (a cinematic) moves with no velocity of his own: then the origin's steps, over about three
// frames, once they have gone on for three. Linked to something (a vehicle, a mover) he stands still on it, whatever its speed
// (24 December: in Game Over's truck the bodies ran on the spot).
body_velocity( body, step )
{
	if ( self cooplinked() )
	{
		body.coop_carried = 0;
		return ( 0, 0, 0 );
	}
	own = self getvelocity();
	if ( !isdefined( body.coop_vel ) )
	{
		body.coop_vel = step;
		body.coop_carried = 0;
	}
	body.coop_vel = ( body.coop_vel + step ) * 0.5;
	if ( length( ( own[ 0 ], own[ 1 ], 0 ) ) < 5 && length( ( step[ 0 ], step[ 1 ], 0 ) ) > 15 )
		body.coop_carried++;
	else
		body.coop_carried = 0;
	if ( body.coop_carried >= 3 )
		return body.coop_vel;
	return own;
}

body_clamp( value, low, high )
{
	if ( value < low )
		return low;
	if ( value > high )
		return high;
	return value;
}

// The move animations, as the AI's (animscripts\run.gsc UpdateRunWeights, generic_human.atr's loopsync): ahead at an angle is the
// forward animation blended with the side one, in step with each other; back is not blended (the feet go the other way round), the
// body turns toward the move instead (returned: degrees, at most 35), as IW's BG_PlayerAngles turns the legs. The weights are by
// the animations' own ground travel, so that the blend travels in the player's direction, and the rate is the one at which it
// travels at his speed (as BG_RunLerpFrameRate: the feet stand on the ground). self = the body
body_move( key, vel, yaw, speed )
{
	forward = anglestoforward( ( 0, yaw, 0 ) );
	right = anglestoright( ( 0, yaw, 0 ) );
	f = ( vel[ 0 ] * forward[ 0 ] + vel[ 1 ] * forward[ 1 ] ) / speed;
	r = ( vel[ 0 ] * right[ 0 ] + vel[ 1 ] * right[ 1 ] ) / speed;
	group = "run";
	if ( key == "sprint" )
		group = "sprint";
	else if ( issubstr( key, "walk_" ) )
		group = "walk";
	else if ( issubstr( key, "crouch_" ) )
		group = "crouch";
	sidegroup = group;
	aheadkey = group + "_F";
	if ( group == "sprint" )
	{
		sidegroup = "run";
		aheadkey = "sprint";
	}

	// back: steeper than 115 degrees off his view (until it is clearly a side step again)
	limit = -0.42;
	if ( isdefined( self.coop_moveset ) && issubstr( self.coop_moveset, "_B" ) )
		limit = -0.2;
	if ( f < limit )
	{
		a = body_anim( sidegroup + "_B" );
		if ( !isdefined( self.coop_moveset ) || self.coop_moveset != sidegroup + "_B" )
		{
			self.coop_moveset = sidegroup + "_B";
			self setanimknoball( a, %root, 1, 0.2, 1 );
		}
		own = body_anim_speed( sidegroup + "_B", a );
		if ( own > 1 )
			self setanim( a, 1, 0.2, body_clamp( speed / own, 0.2, 2 ) );
		return body_clamp( asin( body_clamp( r, -1, 1 ) ), -35, 35 ); // (his right, moving back: the body turns left)
	}

	turn = 0;
	if ( f < 0 )
	{
		// a side step, a little back: the side animation, the body turned with it
		turn = body_clamp( asin( body_clamp( 0 - f, 0, 1 ) ), 0, 35 );
		if ( r > 0 )
			turn = 0 - turn;
		f = 0;
	}
	side = "L";
	other = "R";
	if ( r > 0 )
	{
		side = "R";
		other = "L";
	}
	s = abs( r );
	ahead = body_anim( aheadkey );
	aside = body_anim( sidegroup + "_" + side );
	if ( !isdefined( self.coop_moveset ) || self.coop_moveset != group )
	{
		self.coop_moveset = group;
		self setanimknoball( ahead, %root, 1, 0.2, 1 ); // the whole branch up to the root gets weight 1
	}
	speed_f = body_anim_speed( aheadkey, ahead );
	speed_s = body_anim_speed( sidegroup + "_" + side, aside );
	len_f = getanimlength( ahead );
	len_s = getanimlength( aside );
	wf = 1;
	ws = 0;
	rate = 1;
	if ( speed_f > 1 && speed_s > 1 )
	{
		// travel a cycle: forward and sideways; the weights in inverse proportion to it
		cf = f / ( speed_f * len_f );
		cs = s / ( speed_s * len_s );
		total = cf + cs;
		wf = cf / total;
		ws = cs / total;
		rate = body_clamp( speed * total / ( wf / len_f + ws / len_s ), 0.2, 2 );
	}
	if ( group == "crouch" )
		self setanimlimited( ahead, wf, 0.15, rate );
	else
	{
		self setanimlimited( %combatrun_forward, wf, 0.15, 1 ); // (the forward animations' branch; the side ones stand beside it)
		self setanimlimited( ahead, 1, 0.15, rate );
	}
	self setanimlimited( aside, ws, 0.15, rate );
	self setanimlimited( body_anim( sidegroup + "_" + other ), 0, 0.15, rate );
	return turn;
}

// (the crouch moves by name: "crouch_pistol", a still pose, also has "crouch_" in it. Taken for a move, it went into body_move at
// speed 0 and divided by it: a script error that a game without developer mode skips, and the blend weights it left were all 0,
// the bind pose. 12 December, two PCs: "the second player sometimes stood in a T-pose" = he crouched with his pistol out)
body_is_move( key )
{
	return issubstr( key, "walk_" ) || issubstr( key, "run_" ) || key == "crouch_F" || key == "crouch_B" || key == "crouch_L" || key == "crouch_R" || key == "sprint" || key == "prone_move";
}

// the animation's own ground speed (root motion over its length), cached per key
body_anim_speed( key, a )
{
	if ( !isdefined( level.coop_animspeed ) )
		level.coop_animspeed = [];
	if ( !isdefined( level.coop_animspeed[ key ] ) )
	{
		d = getmovedelta( a, 0, 1 );
		len = getanimlength( a );
		level.coop_animspeed[ key ] = 0;
		if ( len > 0 )
			level.coop_animspeed[ key ] = length( ( d[ 0 ], d[ 1 ], 0 ) ) / len;
	}
	return level.coop_animspeed[ key ];
}

// the AI's aim additives for the still poses (combat.gsc setupAim: add_aim_up / add_aim_down knobs, then the aim_8 / aim_2 weights)
body_aim_setup( key )
{
	up = undefined;
	down = undefined;
	switch ( key )
	{
		case "stand":
			up = %exposed_aim_8;
			down = %exposed_aim_2;
			break;
		case "stand_pistol":
			up = %pistol_stand_aim_8_add;
			down = %pistol_stand_aim_2_add;
			break;
		case "crouch":
			up = %exposed_crouch_aim_8;
			down = %exposed_crouch_aim_2;
			break;
		case "prone":
			up = %prone_aim_8_add;
			down = %prone_aim_2_add;
			break;
	}
	if ( !isdefined( up ) )
		return false;
	self setanimknoblimited( up, 1, 0 );
	self setanimknoblimited( down, 1, 0 );
	return true;
}

// view pitch (positive looks down) on the aim additives, +-45 degrees full weight (the AI's upAimLimit / downAimLimit)
body_aim_pitch( pitch )
{
	up = 0 - pitch;
	if ( up > 0 )
	{
		w = up / 45;
		if ( w > 1 )
			w = 1;
		self setanimlimited( %aim_2, 0, 0.05 );
		self setanimlimited( %aim_8, w, 0.05 );
	}
	else
	{
		w = pitch / 45;
		if ( w > 1 )
			w = 1;
		self setanimlimited( %aim_8, 0, 0.05 );
		self setanimlimited( %aim_2, w, 0.05 );
	}
}

// fireweapon: the AI's additive recoil; flinch: minor_pain by hit direction (hit_watch), weight by damage as pain.gsc PlayHitAnimation
body_fire_and_flinch( body, t )
{
	if ( isdefined( self.coop_lastfire ) && self.coop_lastfire != body.coop_fired )
	{
		body.coop_fired = self.coop_lastfire;
		body setanim( %add_fire, 1, 0.05, 1 );
		body setanimknobrestart( %exposed_shoot_semi1, 1, 0, 1 );
		body.coop_fire_end = t + 250;
	}
	else if ( isdefined( body.coop_fire_end ) && t > body.coop_fire_end )
	{
		body clearanim( %add_fire, 0.2 );
		body.coop_fire_end = undefined;
	}
	if ( isdefined( self.coop_hit ) && self.coop_hit != body.coop_hitseen )
	{
		body.coop_hitseen = self.coop_hit;
		w = self.coop_hit_weight;
		body clearanim( %minor_pain, 0.1 );
		body setanim( self.coop_hit_anim, 1, 0.05, 1 );
		body setanim( %minor_pain, w, 0.05 / w, 1 );
		body.coop_hit_end = t + 350;
	}
	else if ( isdefined( body.coop_hit_end ) && t > body.coop_hit_end )
	{
		body clearanim( %minor_pain, 0.2 );
		body.coop_hit_end = undefined;
	}
}

// IW4 flinch_* / death by hit direction: where the damage came from against the view, and how
// maps\_load::playerDamageRumble for the other players (it waits on level.player only): his pad shakes when he is hurt
damage_rumble()
{
	self endon( "death" );
	while ( true )
	{
		self waittill( "damage" );
		if ( isdefined( self.specialDamage ) )
			continue;
		self PlayRumbleOnEntity( "damage_heavy" );
	}
}

hit_watch()
{
	while ( true )
	{
		self waittill( "damage", amount, attacker, dir, point, type );
		self.coop_lastdamagetype = type;
		self.coop_lastdamagedir = dir;
		if ( self.health <= 0 || isdefined( self.coop_isdown ) || !isdefined( dir ) )
			continue;
		side = body_hit_side( dir, self getplayerangles()[ 1 ] );
		place = "chest";
		if ( isdefined( point ) && self getstance() == "stand" && point[ 2 ] > self.origin[ 2 ] + 52 )
			place = "head";
		self.coop_hit_anim = body_flinch_anim( place, side );
		self.coop_hit_weight = ( amount + 50.0 ) / 250;
		if ( self.coop_hit_weight > 1 )
			self.coop_hit_weight = 1;
		self.coop_hit = gettime();
	}
}

// "front" = the hit came from in front of him
body_hit_side( dir, yaw )
{
	from = vectortoangles( ( 0 - dir[ 0 ], 0 - dir[ 1 ], 0 ) );
	rel = from[ 1 ] - yaw;
	while ( rel > 180 )
		rel -= 360;
	while ( rel < -180 )
		rel += 360;
	if ( rel >= -45 && rel <= 45 )
		return "front";
	if ( rel > 45 && rel < 135 )
		return "left";
	if ( rel < -45 && rel > -135 )
		return "right";
	return "back";
}

body_flinch_anim( place, side )
{
	if ( place == "head" )
	{
		switch ( side )
		{
			case "front":
				return %minorpain_head_front;
			case "back":
				return %minorpain_head_back;
			case "left":
				return %minorpain_head_left;
		}
		return %minorpain_head_right;
	}
	switch ( side )
	{
		case "front":
			return %minorpain_chest_front;
		case "back":
			return %minorpain_chest_back;
		case "left":
			return %minorpain_chest_left;
	}
	return %minorpain_chest_right;
}

body_action_anim( action, stance, speed, pistol )
{
	switch ( action )
	{
		case "reload":
			if ( stance == "prone" )
				return %prone_reload;
			if ( stance == "crouch" )
				return %exposed_crouch_reload;
			if ( pistol )
				return %pistol_stand_reload_A;
			if ( speed > 60 )
				return %run_lowready_reload;
			return %exposed_reload;
		case "melee":
			if ( stance == "prone" )
				return %prone_melee;
			return %melee_1;
		case "throw":
			if ( stance == "prone" )
				return %prone_grenade_A;
			if ( stance == "crouch" )
				return %crouch_grenade_throw;
			return %exposed_grenadeThrowB;
		case "mantle":
			return %traverse40;
		case "jump":
			return %traverse_jumpdown_40;
		case "shock":
			return %exposed_flashbang_v1;
		case "stand_2_crouch":
			return %exposed_stand_2_crouch;
		case "crouch_2_stand":
			return %exposed_crouch_2_stand;
		case "crouch_2_prone":
			return %crouch_2_prone;
		case "prone_2_crouch":
			return %prone_2_crouch;
		case "stand_2_prone":
			return %stand_2_prone;
		case "prone_2_stand":
			return %prone_2_stand;
	}
	return undefined;
}

// IW4 DEATH: by movetype, explosions by the direction of the blast
body_death_anim( stance, speed, pistol )
{
	type = self.coop_lastdamagetype;
	if ( isdefined( type ) && stance != "prone" && ( issubstr( type, "GRENADE" ) || issubstr( type, "EXPLOSIVE" ) || issubstr( type, "PROJECTILE" ) ) && isdefined( self.coop_lastdamagedir ) )
	{
		switch ( body_hit_side( self.coop_lastdamagedir, self getplayerangles()[ 1 ] ) )
		{
			case "front":
				return %death_explosion_stand_B_v1; // blown backwards
			case "back":
				return %death_explosion_stand_F_v1;
			case "left":
				return %death_explosion_stand_R_v1;
		}
		return %death_explosion_stand_L_v1;
	}
	if ( stance == "prone" )
		return %prone_death_quickdeath;
	if ( stance == "crouch" )
		return %exposed_crouch_death_twist;
	if ( speed > 130 )
		return %death_run_forward_crumple;
	if ( pistol )
		return %pistol_death_1;
	return %exposed_death;
}

body_anim( key )
{
	switch ( key )
	{
		case "down_idle":
			return %dying_back_idle;
		case "down_crawl":
			return %dying_crawl_back;
		case "down_fire":
			return %dying_back_fire;
		case "down_death":
			return %dying_back_death_v1;
		case "stand_pistol":
			return %pistol_stand_aim_5;
		case "crouch":
			return %exposed_crouch_aim_5;
		case "crouch_pistol":
			return %pistol_crouchaim_idle;
		case "prone":
			return %prone_aim_5;
		case "prone_move":
			return %prone_crawl;
		case "walk_F":
			return %walk_lowready_F;
		case "walk_B":
			return %walk_lowready_B;
		case "walk_L":
			return %walk_lowready_L;
		case "walk_R":
			return %walk_lowready_R;
		case "run_F":
			return %run_lowready_F;
		case "run_B":
			return %run_lowready_B;
		case "run_L":
			return %run_lowready_L;
		case "run_R":
			return %run_lowready_R;
		case "crouch_F":
			return %crouch_fastwalk_F;
		case "crouch_B":
			return %crouch_fastwalk_B;
		case "crouch_L":
			return %crouch_fastwalk_L;
		case "crouch_R":
			return %crouch_fastwalk_R;
		case "sprint":
			return %sprint1_loop;
		case "ladder_up":
			return %ladder_climbup;
		case "ladder_down":
			return %ladder_climbdown;
	}
	return %exposed_aim_5; // stand (the idle_alert anims are overlays: alone they left the bind pose)
}

// the fall onto the back from the stance he went down in (animscripts\pain.gsc stand_2_back / crouch_2_back / prone_2_back)
body_fall_anim( stance )
{
	if ( stance == "prone" )
		return %dying_crawl_2_back;
	if ( stance == "crouch" )
		return %dying_crouch_2_back;
	return %dying_stand_2_back_v1;
}

// QA: hits per player in the dvars coop_hits<n> (count, the last attacker kind, damage and time); coop_qa_keephealth 1 (set on
// both PCs) puts a standing player back to full health every frame, so a long fight can be counted without anybody going down.
// QA: a checkpoint now, and the mission failed secs after it. This thread is in the save, so every load of the checkpoint fails
// again at the same level time by itself: the checkpoint that leads to the failure (CoopNet DecideReload), or with more
// seconds a level's timer that runs out (which must not start the level again).
qa_savefail( secs )
{
	level thread maps\_coop_saves::qa_savewatch();
	maps\_utility::autosave_now( "qa", true );
	wait secs;
	setdvar( "ui_deadquote", "QA: failed " + secs + " s after the checkpoint" );
	maps\_utility::missionFailedWrapper();
}

qa_damage_watch()
{
	hits = 0;
	ai_hits = 0;
	self thread qa_keep_health();
	while ( true )
	{
		self waittill( "damage", amount, attacker );
		hits++;
		kind = "other";
		if ( isdefined( attacker ) && isai( attacker ) )
		{
			kind = "ai";
			ai_hits++;
		}
		down = 0;
		if ( isdefined( self.coop_isdown ) )
			down = 1;
		setdvar( "coop_hits" + self.coop_index, hits + " ai " + ai_hits + " last " + kind + " " + amount + " down " + down + " at " + gettime() );
	}
}

qa_keep_health()
{
	while ( true )
	{
		wait 0.05;
		if ( getdvar( "coop_qa_keephealth" ) == "1" && !isdefined( self.coop_isdown ) && self.health > 0 && self.health < self.maxhealth )
			self.health = self.maxhealth;
	}
}

// QA (one process / both PCs alike): coop_qa_cmd runs one command and clears itself.
//   "tp <n> <x> <y> <z> <yaw>"   put player n there
//   "shock <n> <seconds>"         shell shock player n ("default")
//   "vision <n> <visionset>"      visionSetNaked for every player (n unused)
//   "blur <n> <radius>"           setBlur for every player (n unused)
//   "ignoreme <n> <0|1>"          enemies (dogs too) ignore player n
//   "animprobe <key> <percent>"   a still copy of player 1's body in front of him in that body animation at that moment
//   "tpnear <n> <m> <dist> <yaw>" put player n dist units from player m in direction yaw, looking at him
//   "give <n> <weapon>"           give player n a weapon and switch to it
//   "switch <n> <weapon>"         switch player n to a weapon he has
//   "notify <n> <message>"        notify player n (e.g. "switch weapons", as his key would)
//   "p2look <word>"               player 2's turn since the last one in the log; freeze / thaw / shock do that to him
//   "scripterror <times>"         a runtime error of a script, that often in one place
//   "ffhit <n>"                   player n hits an allied soldier: the mission fails for friendly fire
//   "notifyall <message>"         the same notify on every player in one frame
//   "nearenemy <n> <dist> <dz>"   player n put dist units in front of the enemy AI nearest to player 1, facing it
//   "aimenemy <n>"               player n looks at the nearest enemy AI he can see (coop_qa_aimenemy = his entity number)
//   "flagwatch <n> <flag>"        mirror a level flag into dvar coop_f_<flag> (0 / 1)
//   "flagset <n> <flag>"          set a level flag
//   "heroes3tp <n> <key> <x> <y> <z>"  move level.heroes3[ key ] there
//   "trigon <n> <script_noteworthy>"   turn those triggers on
//   "killaxis <n>"                every enemy AI dies
//   "tpprice <n> <targetname>"    level.price put at that entity (a trigger he must reach)
//   "tpent <n> <targetname> [dx]" player n on the ground under that entity (a use trigger), dx units along x
//   "tpflag <n> <flag> [dx]"      player n on the ground in the trigger that sets that level flag
//   "tpin <n> <volume>"           player n inside that volume (its origin or the nearest of a 32-unit grid around it that touches
//                                 it) -> coop_qa_tpin "<name> x y z" / "<name> none" / "<name> not found"
//   "aimtarget <n>"               player n looks at the first lock-on target (coop_qa_aimtarget = how many)
//   "countclass <n> <classname>"  how many entities of that class (coop_qa_count_<classname>)
//   "countnear <n> <class> <targetname> <radius>"  how many of that class near that entity (coop_qa_near_<class>)
//   "colorpair <n> [team]"       player 0 in a color trigger, player 1 in one of the same color with another code (allies by
//                                 default) -> coop_qa_colorpair "<color> <code> <code> <x y z> <x y z>" or "none ..."
//   "colororders <n>"             color orders that changed something so far (maps\_coop_common::color_trigger_orders) ->
//                                 coop_qa_colororders
//   "zonepair <n> <a>[:i] <b>[:i]" player 0 on the floor in the entity of targetname a (the i-th, 0 by default), player 1 in b
//                                 -> coop_qa_zonepair "<x y z> <x y z>" or "none ..."
//   "zoneswitches <n>"            how often a zone fought over by two players changed the state so far (maps\_coop_common::
//                                 zone_switched) -> coop_qa_zoneswitches
//   "touchwho <n> <volume>"       who is not inside that volume (players p0 p1, friendly AI by animname) -> coop_qa_touchwho
//   "pushhold <n>"                player n is held where he stands (as in the solid part of a scene) for 12 s, or until push_watch
//                                 has moved him (qa/push_*.txt)
// QA rftest / rfcall: does IW3SP-MOD's ReplaceFunc hold, and does it survive a savegame load?
qa_push_hold()
{
	setdvar( "coop_qa_unstuck" + self.coop_index, "" );
	at = self.origin;
	for ( i = 0; i < 240 && getdvar( "coop_qa_unstuck" + self.coop_index ) == ""; i++ )
	{
		self setorigin( at );
		wait 0.05;
	}
}

// colorpair: two color triggers (trigger_multiple) of one color and different codes, player 0 inside the first and player 1 inside
// the second, neither in the other's
qa_color_pair( team )
{
	if ( !isdefined( level.coop_color_triggers ) || !isdefined( level.coop_color_triggers[ team ] ) || level.players.size < 2 )
		return "none (no color triggers or one player)";
	list = level.coop_color_triggers[ team ];
	p0 = level.players[ 0 ];
	p1 = level.players[ 1 ];
	tries = 0;
	for ( i = 0; i < list.size && tries < 60; i++ )
	{
		a = list[ i ];
		if ( !isdefined( a ) || a.classname != "trigger_multiple" || a.origin[ 2 ] < -5000 )
			continue;	// (trigger_off puts a trigger 10000 units down)
		ca = a.coop_color[ team ];
		keys = getarraykeys( ca );
		for ( k = 0; k < keys.size && tries < 60; k++ )
		{
			color = keys[ k ];
			for ( j = 0; j < list.size && tries < 60; j++ )
			{
				b = list[ j ];
				if ( j == i || !isdefined( b ) || b.classname != "trigger_multiple" || b.origin[ 2 ] < -5000 )
					continue;
				cb = b.coop_color[ team ];
				if ( !isdefined( cb ) || !isdefined( cb[ color ] ) || cb[ color ] == ca[ color ] )
					continue;
				tries++;
				pa = qa_put_inside( p0, a );
				pb = qa_put_inside( p1, b );
				if ( isdefined( pa ) && isdefined( pb ) && !( p0 istouching( b ) ) && !( p1 istouching( a ) ) )
					return color + " " + ca[ color ] + " " + cb[ color ] + " " + int( pa[ 0 ] ) + " " + int( pa[ 1 ] ) + " " + int( pa[ 2 ] ) + " " + int( pb[ 0 ] ) + " " + int( pb[ 1 ] ) + " " + int( pb[ 2 ] );
			}
		}
	}
	return "none (" + list.size + " triggers, " + tries + " pairs tried)";
}

// "targetname" or "targetname:index"
qa_zone_ent( name )
{
	t = strtok( name, ":" );
	es = getentarray( t[ 0 ], "targetname" );
	k = 0;
	if ( t.size > 1 )
		k = int( t[ 1 ] );
	if ( k < es.size )
		return es[ k ];
	return undefined;
}

// put the player on the floor at a point inside the volume (under its origin, else under the nearest of a 32-unit grid around
// it; he stays in it standing there); undefined if none
qa_put_inside( p, e )
{
	from = p.origin;
	for ( r = 0; r <= 384; r += 32 )
	{
		for ( dz = -64; dz <= 192; dz += 64 )
		{
			for ( dx = 0 - r; dx <= r; dx += 32 )
			{
				for ( dy = 0 - r; dy <= r; dy += 32 )
				{
					if ( abs( dx ) != r && abs( dy ) != r )
						continue;
					at = e.origin + ( dx, dy, dz );
					floor = bullettrace( at, at - ( 0, 0, 2000 ), false, undefined )[ "position" ];
					p setorigin( floor + ( 0, 0, 1 ) );
					if ( p istouching( e ) )
						return p.origin;
				}
			}
		}
	}
	p setorigin( from );
	return undefined;
}

qa_rf_a()
{
	return "a";
}

qa_rf_b()
{
	return "b";
}

// QA rfnat: cod4coop/patches/maps/_coop.gsc.patch's @replace makes this run qa_rf_d in a session
qa_rf_c()
{
	return "c";
}

qa_rf_d()
{
	return "d";
}

// maps\_friendlyfire::friendly_fire_think, a player's damage to a friendly (_friendlyfire.gsc.patch): who, whom and with what, for
// the log's line when the mission fails for it (both players' hits count in one score, level.player.participation)
ff_note( entity, attacker, damage, method )
{
	who = "a player's vehicle";
	if ( isplayer( attacker ) )
		who = "player " + ( attacker.coop_index + 1 );
	what = "a friendly";
	if ( isdefined( entity.classname ) )
		what = entity.classname;
	if ( isdefined( entity.name ) )
		what += " '" + entity.name + "'";
	else if ( isdefined( entity.targetname ) )
		what += " (" + entity.targetname + ")";
	text = who + " hurt " + what;
	if ( isdefined( damage ) && damage == -1 )
		text = who + " killed " + what;
	else if ( isdefined( damage ) )
		text += " (" + damage + ")";
	if ( isplayer( attacker ) )
		text += " with " + attacker getcurrentweapon();
	if ( isdefined( method ) )
		text += ", " + method;
	coopffnote( text + ", score " + level.player.participation );
}

// "scripterror": a runtime error inside three calls (the log's call chain)
qa_script_error( n )
{
	for ( i = 0; i < n; i++ )
		qa_script_error_in( i );
}

// the "damage" a bullet of this player's makes on the first vehicle that has the armour hint (_vehicle::damage_hints)
qa_armor_hit()
{
	list = getentarray( "script_vehicle", "classname" );
	for ( i = 0; i < list.size; i++ )
	{
		if ( !isdefined( list[ i ].displayingDamageHints ) )
			continue;
		list[ i ] notify( "damage", 1, self, ( 0, 0, 1 ), list[ i ].origin, "MOD_RIFLE_BULLET" );
		return;
	}
	setdvar( "coop_qa_hint" + self getentitynumber(), "no_vehicle" );
}

qa_script_error_in( i )
{
	nothing = undefined;
	i = i + nothing;
}

// "p2look <word>": how far player 2 turned since the last one, his stance and his melee, under that word in the log; "freeze" and
// "thaw" his controls as a script does it, "shock" 6 s of shell shock (qa/split_layout_one.txt)
qa_p2look( word )
{
	p = level.players[ 1 ];
	if ( !isdefined( p ) )
		return;
	if ( word == "freeze" )
		p freezecontrols( true );
	else if ( word == "thaw" )
		p freezecontrols( false );
	else if ( word == "shock" )
		p shellshock( "default", 6 );
	angles = p getplayerangles();
	yaw = angles[ 1 ];
	if ( !isdefined( level.coop_qa_p2yaw ) )
		level.coop_qa_p2yaw = yaw;
	turned = yaw - level.coop_qa_p2yaw;
	while ( turned > 180 )
		turned -= 360;
	while ( turned < -180 )
		turned += 360;
	level.coop_qa_p2yaw = yaw;
	cooplog( "QA p2look " + word + ": turned " + turned + ", origin " + p.origin + ", stance " + p getstance() );
}

qa_commands()
{
	setdvar( "coop_qa_cmd", "" );
	setdvar( "coop_qa_hint0", "" ); // (maps/_coop_hints.gsc trace)
	setdvar( "coop_qa_hint1", "" );
	setdvar( "coop_qa_hintstep", "" );
	while ( true )
	{
		wait 0.05;
		cmd = getdvar( "coop_qa_cmd" );
		if ( cmd == "" )
			continue;
		setdvar( "coop_qa_cmd", "" );
		w = strtok( cmd, " " );
		if ( w.size < 2 )
			continue;
		if ( w[ 0 ] == "flagwatch" && w.size >= 3 )
		{
			// the level flag w[ 2 ] mirrored into dvar coop_f_<flag> (0 / 1) for the test runner's waitdvar
			thread qa_flag_mirror( w[ 2 ] );
			continue;
		}
		if ( w[ 0 ] == "radio" && w.size >= 3 )
		{
			// the level's radio line w[ 2 ] through _utility radio_dialogue (each player's own emitter, _coop_common)
			if ( isdefined( level.scr_radio ) && isdefined( level.scr_radio[ w[ 2 ] ] ) )
				level thread maps\_utility::radio_dialogue( w[ 2 ] );
			else
				setdvar( "coop_qa_radio", "no radio line " + w[ 2 ] );
			continue;
		}
		if ( w[ 0 ] == "aitoai" && w.size >= 4 )
		{
			// the allied AI with animname w[ 2 ] teleported beside the one with animname w[ 3 ] (a dev start that leaves him behind)
			ai = getaiarray( "allies" );
			mover = undefined;
			target = undefined;
			for ( k = 0; k < ai.size; k++ )
			{
				if ( isdefined( ai[ k ].animname ) && ai[ k ].animname == w[ 2 ] )
					mover = ai[ k ];
				if ( isdefined( ai[ k ].animname ) && ai[ k ].animname == w[ 3 ] )
					target = ai[ k ];
			}
			if ( isdefined( mover ) && isdefined( target ) )
				mover teleport( target.origin + maps\_utility::vector_multiply( anglestoright( target.angles ), 40 ), target.angles );
			continue;
		}
		if ( w[ 0 ] == "vehgroup" )
		{
			level thread maps\_vehicle::scripted_spawn( int( w[ 1 ] ) ); // the vehicles of the level's spawn group w[ 1 ]
			continue;
		}
		if ( w[ 0 ] == "p2look" )
		{
			qa_p2look( w[ 1 ] );
			continue;
		}
		if ( w[ 0 ] == "scripterror" )
		{
			thread qa_script_error( int( w[ 1 ] ) );
			continue;
		}
		if ( w[ 0 ] == "ffhit" && int( w[ 1 ] ) < level.players.size )
		{
			// player w[ 1 ] hits an allied soldier hard enough to fail the mission for friendly fire (what friendly_fire_think hears)
			ai = getaiarray( "allies" );
			if ( ai.size > 0 )
				ai[ 0 ] notify( "friendlyfire_notify", 5000, level.players[ int( w[ 1 ] ) ], ( 0, 0, 1 ), ai[ 0 ].origin, "MOD_RIFLE_BULLET" );
			continue;
		}
		if ( w[ 0 ] == "revive" )
		{
			if ( int( w[ 1 ] ) < level.players.size )
				level.players[ int( w[ 1 ] ) ].coop_qa_revive = true;
			continue;
		}
		if ( w[ 0 ] == "ambzone" && w.size >= 3 )
		{
			// player w[ 1 ]'s ambience to zone w[ 2 ], as an ambient trigger of that zone does
			if ( int( w[ 1 ] ) < level.players.size )
				maps\_coop_ambient::single_for( level.players[ int( w[ 1 ] ) ], w[ 2 ] );
			continue;
		}
		if ( w[ 0 ] == "ambtrig" && w.size >= 3 )
		{
			// player w[ 1 ] put in the w[ 2 ]-th ambient sound trigger (qa_ambient_trigger)
			thread qa_ambient_trigger( int( w[ 1 ] ), int( w[ 2 ] ) );
			continue;
		}
		if ( w[ 0 ] == "downspot" && w.size >= 3 )
		{
			// player w[ 1 ] put on a tight spot near him to go down there: front, back, side (a wall) or slope (qa_down_spot)
			if ( int( w[ 1 ] ) < level.players.size )
				thread qa_down_spot( level.players[ int( w[ 1 ] ) ], w[ 2 ] );
			continue;
		}
		if ( w[ 0 ] == "touchwatch" && w.size >= 3 )
		{
			// who touches the trigger w[ 2 ] (targetname): dvar coop_touch "p0 1 p1 0 price 1 ..." every 0.5 s
			thread qa_touch_watch( w[ 2 ] );
			continue;
		}
		if ( w[ 0 ] == "tpai" && w.size >= 4 )
		{
			// player w[ 2 ] put on a free spot beside the allied AI whose animname is w[ 3 ] (price, grigsby, gaz, ...)
			n = int( w[ 2 ] );
			ai = getaiarray( "allies" );
			for ( k = 0; k < ai.size; k++ )
			{
				if ( isdefined( ai[ k ].animname ) && ai[ k ].animname == w[ 3 ] && n < level.players.size )
				{
					spot = coopspotnear( ai[ k ].origin, ai[ k ].angles[ 1 ] );
					if ( isdefined( spot ) )
						level.players[ n ] setorigin( spot );
					setdvar( "coop_qa_tpai", w[ 3 ] + " " + isdefined( spot ) );
					break;
				}
			}
			continue;
		}
		if ( w[ 0 ] == "seaknightdoor" && w.size >= 3 )
		{
			// player w[ 2 ] put on the rear ramp of the level's rescue Sea Knight (level.seaknight1 / level.seaknight)
			heli = level.seaknight1;
			if ( !isdefined( heli ) )
				heli = level.seaknight;
			n = int( w[ 2 ] );
			if ( isdefined( heli ) && n < level.players.size )
				level.players[ n ] setorigin( heli gettagorigin( "tag_door_rear" ) );
			continue;
		}
		if ( w[ 0 ] == "radzone" && w.size >= 3 )
		{
			// player w[ 2 ] put on a free spot inside the level's first radiation volume (_coop_radiation QA)
			zones = getentarray( "radiation", "targetname" );
			n = int( w[ 2 ] );
			if ( zones.size && n < level.players.size )
			{
				spot = coopspotnear( zones[ 0 ].origin, 0 );
				if ( !isdefined( spot ) )
					spot = zones[ 0 ].origin;
				level.players[ n ] setorigin( spot );
				setdvar( "coop_qa_radzone", int( spot[ 0 ] ) + " " + int( spot[ 1 ] ) + " " + int( spot[ 2 ] ) + " radius " + zones[ 0 ].radius );
			}
			continue;
		}
		if ( w[ 0 ] == "nounstick" && w.size >= 3 )
		{
			// nounstick <n> 1|0: stuck_watch off / on, on both PCs at the same tick (a local dvar would desync them)
			level.coop_qa_nounstick = undefined;
			if ( w[ 2 ] == "1" )
				level.coop_qa_nounstick = true;
			continue;
		}
		if ( w[ 0 ] == "bodyclear" && w.size >= 2 )
		{
			// bodyclear <n>: player n's body loses its animation (its bind pose until its pose changes): the bind pose check's own test
			b = level.coop_bodies[ int( w[ 1 ] ) ];
			if ( isdefined( b ) )
				b clearanim( %root, 0 );
			continue;
		}
		if ( w[ 0 ] == "flagget" && w.size >= 3 )
		{
			// a level flag -> coop_qa_flag_<name>: 1 set, 0 not, -1 no such flag
			v = -1;
			if ( isdefined( level.flag ) && isdefined( level.flag[ w[ 2 ] ] ) )
			{
				v = 0;
				if ( level.flag[ w[ 2 ] ] )
					v = 1;
			}
			setdvar( "coop_qa_flag_" + w[ 2 ], v );
			continue;
		}
		if ( w[ 0 ] == "flagset" && w.size >= 3 )
		{
			common_scripts\utility::flag_set( w[ 2 ] ); // a level flag a test start point leaves unset
			continue;
		}
		if ( w[ 0 ] == "heroes3tp" && w.size >= 6 && isdefined( level.heroes3 ) && isdefined( level.heroes3[ w[ 2 ] ] ) )
		{
			// a hero of the level (level.heroes3[ key ]) moved like the level's own start points do (cargoship jumptoActor)
			level.heroes3[ w[ 2 ] ] thread qa_actor_tp( ( int( w[ 3 ] ), int( w[ 4 ] ), int( w[ 5 ] ) ) );
			continue;
		}
		if ( w[ 0 ] == "trigfire" && w.size >= 3 )
		{
			// the trigger with this targetname fired by player w[ 1 ] (a volume the test cannot find a standing spot in: War
			// Room's teleport_the_team)
			e = getent( w[ 2 ], "targetname" );
			n = int( w[ 1 ] );
			if ( isdefined( e ) && n < level.players.size )
				e notify( "trigger", level.players[ n ] );
			setdvar( "coop_qa_trigfire", w[ 2 ] + " " + isdefined( e ) );
			continue;
		}
		if ( w[ 0 ] == "trigon" && w.size >= 3 )
		{
			// the triggers with this script_noteworthy on (a test start point that skips where the level turns them on)
			trigs = getentarray( w[ 2 ], "script_noteworthy" );
			for ( k = 0; k < trigs.size; k++ )
				trigs[ k ] common_scripts\utility::trigger_on();
			continue;
		}
		if ( w[ 0 ] == "nearenemy" && w.size >= 4 )
		{
			// player n put <dist> units in front of the nearest enemy AI (to player 1), facing it
			ai = getaiarray( "axis" );
			best = undefined;
			for ( k = 0; k < ai.size; k++ )
			{
				if ( !isdefined( best ) || distance( ai[ k ].origin, level.player.origin ) < distance( best.origin, level.player.origin ) )
					best = ai[ k ];
			}
			if ( isdefined( best ) && int( w[ 1 ] ) < level.players.size )
			{
				p = level.players[ int( w[ 1 ] ) ];
				fwd = anglestoforward( ( 0, best.angles[ 1 ], 0 ) );
				p setorigin( best.origin + maps\_utility::vector_multiply( fwd, int( w[ 2 ] ) ) + ( 0, 0, int( w[ 3 ] ) ) );
				p setplayerangles( ( 0, best.angles[ 1 ] + 180, 0 ) );
				setdvar( "coop_qa_nearenemy", best getentitynumber() + " at " + best.origin );
			}
			continue;
		}
		if ( w[ 0 ] == "aimenemy" && w.size >= 2 && int( w[ 1 ] ) < level.players.size )
		{
			// player n looks at the eye of the nearest enemy AI he can see (an actor's teleport fails where a player could see it)
			p = level.players[ int( w[ 1 ] ) ];
			eye = p geteye();
			ai = getaiarray( "axis" );
			best = undefined;
			for ( k = 0; k < ai.size; k++ )
			{
				if ( !isalive( ai[ k ] ) || !sighttracepassed( eye, ai[ k ] geteye(), false, p ) )
					continue;
				if ( !isdefined( best ) || distance( ai[ k ].origin, p.origin ) < distance( best.origin, p.origin ) )
					best = ai[ k ];
			}
			if ( isdefined( best ) )
			{
				p setplayerangles( vectortoangles( best geteye() - eye ) );
				setdvar( "coop_qa_aimenemy", best getentitynumber() );
			}
			else
				setdvar( "coop_qa_aimenemy", "none" );
			continue;
		}
		if ( w[ 0 ] == "aimally" && w.size >= 2 && int( w[ 1 ] ) < level.players.size )
		{
			// player n looks at the chest of the nearest named allied AI he can see (the popup friend name; coop_qa_aimally "<name>")
			p = level.players[ int( w[ 1 ] ) ];
			eye = p geteye();
			ai = getaiarray( "allies" );
			best = undefined;
			for ( k = 0; k < ai.size; k++ )
			{
				if ( !isalive( ai[ k ] ) || !isdefined( ai[ k ].name ) || !sighttracepassed( eye, ai[ k ] geteye(), false, p ) )
					continue;
				if ( !isdefined( best ) || distance( ai[ k ].origin, p.origin ) < distance( best.origin, p.origin ) )
					best = ai[ k ];
			}
			if ( isdefined( best ) )
			{
				p setplayerangles( vectortoangles( best geteye() - ( 0, 0, 12 ) - eye ) );
				setdvar( "coop_qa_aimally", best.name + " " + best getentitynumber() );
			}
			else
				setdvar( "coop_qa_aimally", "none" );
			continue;
		}
		if ( w[ 0 ] == "floorprobe" && w.size >= 8 )
		{
			// floorprobe x0 y0 x1 y1 step ztop zbot: the floor under each grid point (a trace down from ztop to zbot), one row per
			// y into dvar coop_qa_floor ("y: x=z ..."; "-" = no floor); every set lands in the console log
			level thread qa_floor_probe( int( w[ 1 ] ), int( w[ 2 ] ), int( w[ 3 ] ), int( w[ 4 ] ), int( w[ 5 ] ), int( w[ 6 ] ), int( w[ 7 ] ) );
			continue;
		}
		if ( w[ 0 ] == "animprobe" && w.size >= 3 )
		{
			level thread qa_anim_probe( w[ 1 ], int( w[ 2 ] ) / 100.0 ); // the moment in percent
			continue;
		}
		if ( w[ 0 ] == "aiwatch" )
		{
			// the AI count every 2 s in the console log; at <n> or more a dump of every AI (who fills the actor pool)
			thread qa_ai_watch( int( w[ 1 ] ) );
			continue;
		}
		if ( w[ 0 ] == "notifyall" )
		{
			// the same notify on every player in one frame, player 1 first (both keys at one tick)
			msg = w[ 1 ];
			for ( k = 2; k < w.size; k++ )
				msg = msg + " " + w[ k ];
			for ( k = 0; k < level.players.size; k++ )
				level.players[ k ] notify( msg );
			continue;
		}
		n = int( w[ 1 ] );
		if ( n < 0 || n >= level.players.size )
			continue;
		p = level.players[ n ];
		if ( w[ 0 ] == "tp" && w.size >= 6 )
		{
			// (a player still linked, e.g. to an intro rig a dev start skipped, would not move)
			p unlink();
			p setorigin( ( int( w[ 2 ] ), int( w[ 3 ] ), int( w[ 4 ] ) ) );
			pitch = 0;
			if ( w.size >= 7 )
				pitch = int( w[ 6 ] ); // "tp <n> x y z yaw [pitch]"
			p setplayerangles( ( pitch, int( w[ 5 ] ), 0 ) );
		}
		else if ( w[ 0 ] == "ammo" && w.size >= 3 )
			setdvar( "coop_qa_ammo" + w[ 1 ], p getweaponammoclip( w[ 2 ] ) + " " + p getweaponammostock( w[ 2 ] ) + " " + p getcurrentweapon() ); // ammo <n> <weapon>: clip, stock, in hands
		else if ( w[ 0 ] == "stock" && w.size >= 3 )
			p setweaponammostock( p getcurrentweapon(), int( w[ 2 ] ) ); // stock <n> <count>: the reserve of player n's weapon in hand
		else if ( w[ 0 ] == "tpin" && w.size >= 3 )
		{
			// tpin <n> <targetname> [height]: player n put at that entity's origin, inside it (stuck_watch tests: in the tank)
			e = getent( w[ 2 ], "targetname" );
			z = 0;
			if ( w.size >= 4 )
				z = int( w[ 3 ] );
			if ( isdefined( e ) )
			{
				p unlink();
				p setorigin( e.origin + ( 0, 0, z ) );
			}
		}
		else if ( w[ 0 ] == "pushhold" )
			p thread qa_push_hold(); // pushhold <n>: held in place for 12 s, or until push_watch has moved him
		else if ( w[ 0 ] == "shock" && w.size >= 3 )
			p shellshock( "default", int( w[ 2 ] ) );
		else if ( w[ 0 ] == "vision" && w.size >= 3 )
			visionsetnaked( w[ 2 ], 0.5 ); // vision <n> <visionset>: the level's naked vision set (every player)
		else if ( w[ 0 ] == "blur" && w.size >= 3 )
			setblur( int( w[ 2 ] ), 0.3 ); // blur <n> <radius>: the script screen blur (every player)
		else if ( w[ 0 ] == "look" && w.size >= 4 )
			p setplayerangles( ( int( w[ 2 ] ), int( w[ 3 ] ), 0 ) ); // look <n> <pitch> <yaw>
		else if ( w[ 0 ] == "hint" && w.size >= 3 )
			level thread maps\_utility::display_hint( w[ 2 ] ); // hint 0 <name>: one of the level's hints (add_hint_string) to the players
		else if ( w[ 0 ] == "lessons" && w.size >= 4 )
			maps\_coop_hints::lessons( w[ 2 ], w[ 3 ] ); // lessons 0 <hint> <hint>: one after the other for each player
		else if ( w[ 0 ] == "afterrope" )
		{
			// afterrope <n>: what the end of an intro gives back (his crouch, the HUD: _introscreen turns it off, mo_fastrope on
			// again), for a start point that skips it
			p allowcrouch( true );
			p allowprone( true );
			setsaveddvar( "hud_drawhud", 1 );
		}
		else if ( w[ 0 ] == "armorhit" )
			p thread qa_armor_hit(); // armorhit <n>: player n's rifle bullet on a vehicle that tells him it does nothing
		else if ( w[ 0 ] == "faceother" )
			p setplayerangles( vectortoangles( level.players[ 1 - n ].origin + ( 0, 0, 40 ) - p geteye() ) ); // looks at the other player
		else if ( w[ 0 ] == "ignoreme" && w.size >= 3 )
			p.ignoreme = ( int( w[ 2 ] ) != 0 );
		else if ( w[ 0 ] == "nodogkill" ) // player n as MacMillan's carrier: dogs bite him, they do not take him down
			p.dogs_dont_instant_kill = true;
		else if ( w[ 0 ] == "tpnear" && w.size >= 5 && int( w[ 2 ] ) < level.players.size )
		{
			// player n put <dist> units from player m in direction <yaw>, looking at him (15 degrees down)
			m = level.players[ int( w[ 2 ] ) ];
			yaw = int( w[ 4 ] );
			p unlink();
			p setorigin( m.origin + maps\_utility::vector_multiply( anglestoforward( ( 0, yaw, 0 ) ), int( w[ 3 ] ) ) + ( 0, 0, 8 ) );
			p setplayerangles( ( 15, yaw + 180, 0 ) );
		}
		else if ( w[ 0 ] == "give" && w.size >= 3 )
		{
			p giveweapon( w[ 2 ] );
			p switchtoweapon( w[ 2 ] );
		}
		else if ( w[ 0 ] == "switch" && w.size >= 3 )
			p switchtoweapon( w[ 2 ] );
		else if ( w[ 0 ] == "putweapon" && w.size >= 3 )
		{
			// putweapon <n> <weapon>: that weapon on the ground 40 units in front of player n, who looks down at it
			angles = p getplayerangles();
	yaw = angles[ 1 ];
			spawn( "weapon_" + w[ 2 ], p.origin + maps\_utility::vector_multiply( anglestoforward( ( 0, yaw, 0 ) ), 40 ) + ( 0, 0, 16 ) );
			p setplayerangles( ( 50, yaw, 0 ) );
		}
		else if ( w[ 0 ] == "flash" && w.size >= 2 && int( w[ 1 ] ) < level.players.size ) // as a flashbang at his feet
			level.players[ int( w[ 1 ] ) ] notify( "flashbang", 1, 1, level.player, "axis" );
		else if ( w[ 0 ] == "blast" && w.size >= 2 && int( w[ 1 ] ) < level.players.size ) // as a grenade's splash
			level.players[ int( w[ 1 ] ) ] notify( "damage", 60, level.player, ( 0, 0, 1 ), level.players[ int( w[ 1 ] ) ].origin, "MOD_GRENADE_SPLASH" );
		else if ( w[ 0 ] == "inv" )
		{
			// inv <n>: both players' weapons (clip/stock), and the one in hand (dvar coop_qa_inv, in the console log)
			for ( k = 0; k < level.players.size; k++ )
			{
				line = "player " + ( k + 1 ) + " holds " + level.players[ k ] getcurrentweapon() + ":";
				list = level.players[ k ] getweaponslist();
				for ( j = 0; j < list.size; j++ )
					line = line + " " + list[ j ] + " " + level.players[ k ] getweaponammoclip( list[ j ] ) + "/" + level.players[ k ] getweaponammostock( list[ j ] );
				setdvar( "coop_qa_inv", line );
			}
		}
		else if ( w[ 0 ] == "hands" )
		{
			// hands <n> [<model>]: with a model, the level's script gives player 1 these first-person hands as a scene of its
			// own does (ambush's setViewmodel; registered first where the level did not precache them); then, a few frames
			// later, what each player wears (dvar coop_qa_hands)
			if ( w.size >= 3 && cooplooksregister( w[ 2 ] ) )
				level.player setviewmodel( w[ 2 ] );
			wait 0.25;
			line = "";
			for ( k = 0; k < level.players.size; k++ )
				line = line + "player " + ( k + 1 ) + " " + cooplookshands( k ) + " ";
			setdvar( "coop_qa_hands", line );
		}
		else if ( w[ 0 ] == "ammobox" && w.size >= 3 )
		{
			// ammobox <n> <type>: one of the level's boxes of that ammunition, 60 units in front of player n, who has none left
			weapon = p maps\_coop_common::ammo_weapon( w[ 2 ] );
			list = p getweaponslist();
			for ( k = 0; k < list.size; k++ )
				p setweaponammostock( list[ k ], 0 );
			if ( !isdefined( weapon ) )
				weapon = p maps\_coop_common::ammo_weapon( w[ 2 ] );
			setdvar( "coop_qa_ammo", "player " + ( int( w[ 1 ] ) + 1 ) + " can take " + isdefined( weapon ) );
			box = spawn( "script_model", p.origin + maps\_utility::vector_multiply( anglestoforward( ( 0, p getplayerangles()[ 1 ], 0 ) ), 60 ) );
			box setmodel( "tag_origin" );
			box thread maps\_load::ammo_pickup( w[ 2 ] );
		}
		else if ( w[ 0 ] == "manners" && int( w[ 1 ] ) < level.players.size )
			level.players[ int( w[ 1 ] ) ] thread qa_manners();
		else if ( w[ 0 ] == "turret" && int( w[ 1 ] ) < level.players.size )
			level.players[ int( w[ 1 ] ) ] thread qa_turret();
		else if ( w[ 0 ] == "spawnsight" && int( w[ 1 ] ) < level.players.size )
			level.players[ int( w[ 1 ] ) ] thread qa_spawnsight();
		else if ( w[ 0 ] == "nv" )
		{
			line = "lit " + maps\_coop_common::any_nightvision();
			if ( isdefined( level.flag[ "nightvision_on" ] ) )
				line = line + " flag " + common_scripts\utility::flag( "nightvision_on" );
			for ( k = 0; k < level.players.size; k++ )
				line = line + " player " + ( k + 1 ) + " started " + isdefined( level.players[ k ].nightVision_Started ) + " on " + isdefined( level.players[ k ].nightVision_Enabled );
			lasers = 0;
			ai = getaiarray( "allies" );
			for ( k = 0; k < ai.size; k++ )
			{
				if ( isdefined( ai[ k ].a.laserOn ) && ai[ k ].a.laserOn && ai[ k ].a.weaponPos[ "right" ] != "none" && ai[ k ] animscripts\shared::canUseLaser() )
					lasers++;
			}
			setdvar( "coop_qa_nv", line + " lasers " + lasers + " of " + ai.size );
		}
		else if ( w[ 0 ] == "dof" )
		{
			for ( k = 0; k < level.players.size; k++ )
			{
				d = level.players[ k ].dof;
				if ( isdefined( d ) )
					setdvar( "coop_qa_dof", "player " + ( k + 1 ) + " ads " + level.players[ k ] playerads() + " near " + d[ "nearEnd" ] + " far " + d[ "farStart" ] + " blur " + d[ "nearBlur" ] );
				else
					setdvar( "coop_qa_dof", "player " + ( k + 1 ) + " none" );
			}
		}
		else if ( w[ 0 ] == "killaxis" )
		{
			// every enemy AI dies (moves a level past a fight the test does not play)
			axis = getaiarray( "axis" );
			for ( k = 0; k < axis.size; k++ )
			{
				if ( isalive( axis[ k ] ) )
					axis[ k ] dodamage( axis[ k ].health + 1000, axis[ k ].origin );
			}
			setdvar( "coop_qa_killaxis", axis.size );
		}
		else if ( w[ 0 ] == "tpent" && w.size >= 3 )
		{
			// player n on the ground under the entity with that targetname (e.g. a use trigger), side offset <w[ 3 ]> units; with
			// several of that name the one at index <w[ 4 ]> (0 by default)
			es = getentarray( w[ 2 ], "targetname" );
			k = 0;
			if ( w.size >= 5 )
				k = int( w[ 4 ] );
			e = undefined;
			if ( k < es.size )
				e = es[ k ];
			if ( isdefined( e ) )
			{
				side = 0;
				if ( w.size >= 4 )
					side = int( w[ 3 ] );
				spot = e.origin + ( side, 0, 0 );
				ground = bullettrace( spot + ( 0, 0, 32 ), spot + ( 0, 0, -200 ), false, undefined );
				p setorigin( ground[ "position" ] );
				if ( side != 0 )
					p setplayerangles( vectortoangles( e.origin - ( ground[ "position" ] + ( 0, 0, 60 ) ) ) ); // looking at it
				setdvar( "coop_qa_tpent", w[ 2 ] + " " + k + "/" + es.size + " " + int( ground[ "position" ][ 0 ] ) + " " + int( ground[ "position" ][ 1 ] ) + " " + int( ground[ "position" ][ 2 ] ) );
			}
			else
				setdvar( "coop_qa_tpent", w[ 2 ] + " not found" );
		}
		else if ( w[ 0 ] == "tpin" && w.size >= 3 )
		{
			// tpent puts a player on the floor under a volume's origin: Sins of the Father's MG kill zone is above it (QA d3);
			// with several of that name the one at index <w[ 3 ]> (0 by default)
			es = getentarray( w[ 2 ], "targetname" );
			e = undefined;
			k = 0;
			if ( w.size >= 4 )
				k = int( w[ 3 ] );
			if ( k < es.size )
				e = es[ k ];
			res = w[ 2 ] + " not found";
			if ( isdefined( e ) )
			{
				res = w[ 2 ] + " none";
				found = undefined;
				from = p.origin;
				for ( r = 0; r <= 256 && !isdefined( found ); r += 32 )
				{
					for ( dz = -64; dz <= 192 && !isdefined( found ); dz += 32 )
					{
						for ( dx = 0 - r; dx <= r && !isdefined( found ); dx += 32 )
						{
							for ( dy = 0 - r; dy <= r && !isdefined( found ); dy += 32 )
							{
								if ( abs( dx ) != r && abs( dy ) != r )
									continue; // (the ring at r only)
								p setorigin( e.origin + ( dx, dy, dz ) );
								if ( p istouching( e ) )
									found = p.origin;
							}
						}
					}
				}
				if ( isdefined( found ) )
					res = w[ 2 ] + " " + int( found[ 0 ] ) + " " + int( found[ 1 ] ) + " " + int( found[ 2 ] );
				else
					p setorigin( from );
			}
			setdvar( "coop_qa_tpin", res );
		}
		else if ( w[ 0 ] == "tpflag" && w.size >= 3 )
		{
			// player n on the ground in the trigger that sets that level flag (script_flag), dx units along x
			trig = undefined;
			triggers = getentarray( "trigger_multiple", "classname" );
			for ( k = 0; k < triggers.size; k++ )
			{
				if ( isdefined( triggers[ k ].script_flag ) && triggers[ k ].script_flag == w[ 2 ] )
					trig = triggers[ k ];
			}
			if ( isdefined( trig ) )
			{
				side = 0;
				if ( w.size >= 4 )
					side = int( w[ 3 ] );
				spot = trig.origin + ( side, 0, 0 );
				ground = bullettrace( spot + ( 0, 0, 32 ), spot + ( 0, 0, -200 ), false, undefined );
				p setorigin( ground[ "position" ] );
				setdvar( "coop_qa_tpflag", w[ 2 ] );
			}
			else
				setdvar( "coop_qa_tpflag", "none" );
		}
		else if ( w[ 0 ] == "aimtarget" )
		{
			// player n looks at the first lock-on target (Javelin / Stinger tests)
			targets = target_getarray();
			if ( targets.size )
			{
				p setplayerangles( vectortoangles( targets[ 0 ].origin - p geteye() ) );
				setdvar( "coop_qa_aimtarget", targets.size );
			}
			else
				setdvar( "coop_qa_aimtarget", "none" );
		}
		else if ( w[ 0 ] == "countnear" && w.size >= 5 )
		{
			// entities of class w[ 2 ] within w[ 4 ] units of the entity named w[ 3 ] -> coop_qa_near_<class>
			e = getent( w[ 3 ], "targetname" );
			n2 = 0;
			if ( isdefined( e ) )
			{
				list = getentarray( w[ 2 ], "classname" );
				for ( k = 0; k < list.size; k++ )
				{
					if ( distance( list[ k ].origin, e.origin ) < int( w[ 4 ] ) )
						n2++;
				}
			}
			setdvar( "coop_qa_near_" + w[ 2 ], n2 );
		}
		else if ( w[ 0 ] == "colorpair" )
		{
			team = "allies";
			if ( w.size >= 3 )
				team = w[ 2 ];
			setdvar( "coop_qa_colorpair", qa_color_pair( team ) );
		}
		else if ( w[ 0 ] == "zonepair" && w.size >= 4 )
		{
			za = qa_zone_ent( w[ 2 ] );
			zb = qa_zone_ent( w[ 3 ] );
			res = "none (" + w[ 2 ] + " or " + w[ 3 ] + " not found)";
			if ( isdefined( za ) && isdefined( zb ) && level.players.size >= 2 )
			{
				pa = qa_put_inside( level.players[ 0 ], za );
				pb = qa_put_inside( level.players[ 1 ], zb );
				res = "none (no floor inside)";
				if ( isdefined( pa ) && isdefined( pb ) )
					res = int( pa[ 0 ] ) + " " + int( pa[ 1 ] ) + " " + int( pa[ 2 ] ) + " " + int( pb[ 0 ] ) + " " + int( pb[ 1 ] ) + " " + int( pb[ 2 ] );
			}
			setdvar( "coop_qa_zonepair", res );
		}
		else if ( w[ 0 ] == "zoneswitches" )
		{
			n2 = 0;
			if ( isdefined( level.coop_zone_switches ) )
				n2 = level.coop_zone_switches;
			setdvar( "coop_qa_zoneswitches", n2 );
		}
		else if ( w[ 0 ] == "colororders" )
		{
			n2 = 0;
			if ( isdefined( level.coop_color_orders ) )
				n2 = level.coop_color_orders;
			setdvar( "coop_qa_colororders", n2 );
		}
		else if ( w[ 0 ] == "touchwho" && w.size >= 3 )
		{
			// who is not inside the volume w[ 2 ]: players by number, friendly AI by animname (or entity number)
			v = getent( w[ 2 ], "targetname" );
			out = "";
			if ( isdefined( v ) )
			{
				for ( k = 0; k < level.players.size; k++ )
				{
					if ( !level.players[ k ] istouching( v ) )
						out = out + " p" + k;
				}
				allies = getaiarray( "allies" );
				for ( k = 0; k < allies.size; k++ )
				{
					if ( allies[ k ] istouching( v ) )
						continue;
					if ( isdefined( allies[ k ].animname ) )
						out = out + " " + allies[ k ].animname;
					else
						out = out + " ai" + allies[ k ] getentitynumber();
				}
			}
			else
				out = " no volume";
			if ( out == "" )
				out = " all";
			setdvar( "coop_qa_touchwho", getsubstr( out, 1, out.size ) );
		}
		else if ( w[ 0 ] == "countclass" && w.size >= 3 )
			setdvar( "coop_qa_count_" + w[ 2 ], getentarray( w[ 2 ], "classname" ).size );
		else if ( w[ 0 ] == "tpprice" && w.size >= 3 )
		{
			// level.price into the entity with that targetname (a trigger he must reach)
			e = getent( w[ 2 ], "targetname" );
			if ( isdefined( e ) && isdefined( level.price ) )
				level.price teleport( e.origin );
		}
		else if ( w[ 0 ] == "rftest" )
		{
			// IW3SP-MOD's ReplaceFunc: replace qa_rf_a by qa_rf_b now (coop_qa_rf "b" when it took)
			ReplaceFunc( ::qa_rf_a, ::qa_rf_b );
			setdvar( "coop_qa_rf", qa_rf_a() );
		}
		else if ( w[ 0 ] == "rfnat" )
			setdvar( "coop_qa_rf", "nat_" + qa_rf_c() ); // "nat_d": game.dll's @replace holds
		else if ( w[ 0 ] == "rfcall" )
			setdvar( "coop_qa_rf", "call_" + qa_rf_a() ); // after a load: "call_b" = the replacement survived it
		else if ( w[ 0 ] == "autosave" && w.size >= 3 )
		{
			// the game's autosave_by_name (its checks for both players, maps/_coop_saves.gsc); coop_qa_lastsave = level.lastSaveTime
			// whenever a checkpoint is committed from now on (savewatch)
			level thread maps\_coop_saves::qa_savewatch();
			maps\_utility::autosave_by_name( w[ 2 ] );
			setdvar( "coop_qa_autosave", w[ 2 ] );
		}
		else if ( w[ 0 ] == "savefail" && w.size >= 3 )
			level thread qa_savefail( int( w[ 2 ] ) * 0.001 ); // "savefail 0 800": milliseconds (the engine has no float())
		else if ( w[ 0 ] == "entlist" && w.size >= 3 )
		{
			// every entity within w[ 2 ] units of player n whose classname starts with w[ 3 ] (all without it): classname,
			// targetname, script_noteworthy, model, origin, one coop_qa_log line each (the console log has every dvar set)
			ents = getentarray();
			for ( k = 0; k < ents.size; k++ )
			{
				e = ents[ k ];
				if ( !isdefined( e.classname ) || distance( e.origin, p.origin ) > int( w[ 2 ] ) )
					continue;
				if ( w.size >= 4 && getsubstr( e.classname, 0, w[ 3 ].size ) != w[ 3 ] )
					continue;
				t = "ent " + e getentitynumber() + " " + e.classname;
				if ( isdefined( e.targetname ) )
					t = t + " tn " + e.targetname;
				if ( isdefined( e.script_noteworthy ) )
					t = t + " sn " + e.script_noteworthy;
				if ( isdefined( e.model ) && e.model != "" )
					t = t + " model " + e.model;
				setdvar( "coop_qa_log", t + " at " + e.origin );
			}
		}
		else if ( w[ 0 ] == "gameskill" )
		{
			// the level's difficulty as its scripts read it at the start (maps\_gameskill setSkill), into this PC's coop_qa_gameskill
			setdvar( "coop_qa_gameskill", level.gameskill );
		}
		else if ( w[ 0 ] == "nextmission" )
			level thread maps\_utility::nextmission(); // the mission is finished: the level change to the next one
		else if ( w[ 0 ] == "aitp" && w.size >= 6 )
		{
			// the friendly whose animname is w[ 2 ] put at w[ 3 ] w[ 4 ] w[ 5 ]
			guys = getaiarray( "allies" );
			for ( k = 0; k < guys.size; k++ )
			{
				if ( isdefined( guys[ k ].animname ) && guys[ k ].animname == w[ 2 ] )
				{
					// (on a tag: the engine does not teleport a free soldier player 1 could see)
					org = spawn( "script_origin", guys[ k ].origin );
					guys[ k ] linkto( org );
					org.origin = ( int( w[ 3 ] ), int( w[ 4 ] ), int( w[ 5 ] ) );
					wait 0.1;
					guys[ k ] unlink();
					org delete();
					setdvar( "coop_qa_aitp", w[ 2 ] + " " + guys[ k ].origin );
				}
			}
		}
		else if ( w[ 0 ] == "aipos" && w.size >= 2 )
		{
			// where the friendlies are and what they are up to (one coop_qa_log line each)
			guys = getaiarray( "allies" );
			for ( k = 0; k < guys.size; k++ )
			{
				e = guys[ k ];
				t = "ai " + e getentitynumber();
				if ( isdefined( e.animname ) )
					t = t + " " + e.animname;
				if ( isdefined( e.script_forcecolor ) )
					t = t + " color " + e.script_forcecolor;
				if ( isdefined( e.currentcolorcode ) )
					t = t + " code " + e.currentcolorcode;
				if ( isdefined( e.color_node ) )
					t = t + " node " + e.color_node.origin;
				t = t + " goal " + e.goalpos + " r " + e.goalradius;
				setdvar( "coop_qa_log", t + " at " + e.origin );
			}
		}
		else if ( w[ 0 ] == "menuresponse" && w.size >= 4 )
		{
			// what a script menu's scriptMenuResponse sends for player n (e.g. killhouse's select_difficulty "continue")
			p notify( "menuresponse", w[ 2 ], w[ 3 ] );
		}
		else if ( w[ 0 ] == "notify" && w.size >= 3 )
		{
			// a script notify on player n (the rest of the words), e.g. what his key's notifyOnCommand would send
			msg = w[ 2 ];
			for ( k = 3; k < w.size; k++ )
				msg = msg + " " + w[ k ];
			p notify( msg );
		}
	}
}

// QA: the enemies after this player, ten times in 5 s: their accuracy, how long their shots still miss, the pause they make when
// he is protected (a wound just healed) and the player each of them would run to
qa_manners()
{
	for ( t = 0; t < 10; t++ )
	{
		ai = getaiarray( "axis" );
		for ( k = 0; k < ai.size; k++ )
		{
			a = ai[ k ];
			if ( !isalive( a ) || !isdefined( a.enemy ) || a.enemy != self )
				continue;
			line = "ai " + a getentitynumber() + " at player " + ( self.coop_index + 1 ) + " accuracy " + a.accuracy + " of " + a.baseaccuracy;
			if ( isdefined( a.a.misstime ) )
				line = line + " misses for " + ( a.a.misstime - gettime() );
			if ( a maps\_gameskill::pain_protection_check() )
				line = line + " pain protection";
			line = line + " runs to " + ( maps\_coop_common::nearest_player( a.origin ).coop_index + 1 );
			setdvar( "coop_qa_manners", line );
			if ( t == 5 )
			{
				was = self.coop_invul;
				self.coop_invul = true;
				a thread qa_pause();
				wait 0.05;
				self.coop_invul = was;
			}
		}
		wait 0.5;
	}
}

qa_pause()
{
	setdvar( "coop_qa_manners", "ai " + self getentitynumber() + " holds its fire " + self maps\_gameskill::waittimeifplayerishit() + " s" );
}

// turret <n>: a friendly MG (the level's own kind) 100 units behind player n, who faces an enemy ("nearenemy" before): how often it
// fires with him in front of it, then with him 200 units to the side
qa_turret()
{
	mgs = getentarray( "misc_turret", "classname" );
	if ( !mgs.size )
	{
		setdvar( "coop_qa_turret", "no MG in this level" );
		return;
	}
	yaw = ( 0, self getplayerangles()[ 1 ], 0 );
	ahead = anglestoforward( yaw );
	mg = spawnturret( "misc_turret", self.origin - maps\_utility::vector_multiply( ahead, 100 ) + ( 0, 0, 45 ), mgs[ 0 ].weaponinfo );
	mg setmodel( mgs[ 0 ].model );
	mg.angles = yaw;
	mg setturretteam( "allies" );
	mg setmode( "auto_nonai" );
	place = self.origin;
	for ( k = 0; k < 2; k++ )
	{
		if ( k == 1 )
			place = place + maps\_utility::vector_multiply( anglestoright( yaw ), 200 );
		fired = 0;
		for ( t = 0; t < 60; t++ )
		{
			self setorigin( place );
			if ( mg isfiringturret() )
				fired++;
			wait 0.05;
		}
		setdvar( "coop_qa_turret", "player in front " + ( k == 0 ) + ": fires " + fired + " of 60, has a target " + isdefined( mg getturrettarget() ) );
	}
	mg delete();
}

// spawnsight <n>: enemy spawners far from the other players, player n in front of each, then away: may the enemy appear?
qa_spawnsight()
{
	home = self.origin;
	list = getspawnerteamarray( "axis" );
	done = 0;
	for ( i = 0; i < list.size && done < 5; i++ )
	{
		s = list[ i ];
		if ( !isdefined( s.count ) || s.count < 2 || distance( s.origin, level.players[ 0 ].origin ) < 1200 )
			continue;
		spot = s.origin + maps\_utility::vector_multiply( anglestoforward( s.angles ), 120 );
		if ( !sighttracepassed( spot + ( 0, 0, 50 ), s.origin + ( 0, 0, 50 ), false, undefined ) )
			continue;
		done++;
		self setorigin( spot );
		self setplayerangles( ( 0, vectortoangles( s.origin - spot )[ 1 ], 0 ) );
		wait 0.4;
		seen = s dospawn();
		line = "in his sight: " + isdefined( seen );
		if ( isdefined( seen ) )
			seen delete();
		self setorigin( home );
		wait 0.4;
		away = s dospawn();
		line = line + ", out of it: " + isdefined( away );
		if ( isdefined( away ) )
			away delete();
		setdvar( "coop_qa_spawnsight", "spawner " + i + " at " + s.origin + ": appears " + line );
		wait 0.2;
	}
	setdvar( "coop_qa_spawnsight", done + " spawners tried" );
}

qa_ai_watch( limit )
{
	dumped = false;
	while ( true )
	{
		wait 2;
		ai = getaiarray();
		setdvar( "coop_qa_ai", ai.size );
		println( "coop ai " + gettime() + " count " + ai.size );
		if ( ai.size < limit || dumped )
			continue;
		dumped = true;
		for ( k = 0; k < ai.size; k++ )
		{
			a = ai[ k ];
			t = "coop ai dump " + a getentitynumber() + " " + a.classname + " team " + a.team + " at " + a.origin;
			if ( isdefined( a.targetname ) )
				t += " tn " + a.targetname;
			if ( isdefined( a.script_noteworthy ) )
				t += " sn " + a.script_noteworthy;
			if ( isdefined( a.script_deleteai ) )
				t += " del " + a.script_deleteai;
			if ( isdefined( a.animname ) )
				t += " an " + a.animname;
			println( t );
		}
	}
}

// The jump: the AI's jump-down traverse (traverse_jumpdown_40, notetracks traverse_drop 0.29, bodyfall 0.44) held at
// level.coop_jump_frac (0.5: knees and hands up; rate 0) while he is in the air (the body rises and falls with him); the action ends
// when he stands on something again (a played rate showed the mesh sliding forward with the traverse: its root motion).
// QA can try other moments / rates: coop_qa_jumpfrac, coop_qa_jumprate (both PCs alike in a pair: coopqaset).
body_jump_start( a, t )
{
	frac = level.coop_jump_frac;
	rate = level.coop_jump_rate;
	if ( getdvar( "coop_qa_jumpfrac" ) != "" )
		frac = getdvarfloat( "coop_qa_jumpfrac" );
	if ( getdvar( "coop_qa_jumprate" ) != "" )
		rate = getdvarfloat( "coop_qa_jumprate" );
	self setanimknoballrestart( a, %root, 1, 0.1, rate );
	self setanimtime( a, frac );
	self.coop_jump_t = t;
	self.coop_action_end = t + 3000; // a long fall still ends when he lands
	if ( rate > 0 )
		self.coop_action_end = t + int( getanimlength( a ) * ( 1 - frac ) * 1000 / rate );
}

// QA floorprobe: the floor under a grid of points, one dvar set per row (see qa_commands)
qa_floor_probe( x0, y0, x1, y1, step, ztop, zbot )
{
	if ( step < 4 )
		step = 4;
	for ( y = y0; y <= y1; y += step )
	{
		row = y + ":";
		for ( x = x0; x <= x1; x += step )
		{
			t = bullettrace( ( x, y, ztop ), ( x, y, zbot ), false, undefined );
			if ( t[ "fraction" ] < 1 )
				row = row + " " + x + "=" + int( t[ "position" ][ 2 ] );
			else
				row = row + " " + x + "=-";
		}
		setdvar( "coop_qa_floor", row );
		wait 0.05;
	}
	setdvar( "coop_qa_floor", "done" );
}

// QA: a still copy of player 1's body 120 units in front of him, facing him, in an animation at a moment ("animprobe <key> <percent>");
// a negative percent plays it once and logs its notetracks with their times in coop_qa_notes ("<key> len <s>: <note>@<ms> ...")
qa_anim_probe( key, frac )
{
	a = body_action_anim( key, "stand", 0, false );
	if ( !isdefined( a ) || !isdefined( level.coop_bodies ) || !isdefined( level.coop_bodies[ 0 ] ) )
		return;
	if ( !isdefined( level.coop_probe ) )
	{
		level.coop_probe = spawn( "script_model", level.player.origin );
		level.coop_probe setmodel( level.coop_bodies[ 0 ].model );
		level.coop_probe useAnimTree( #animtree );
	}
	m = level.coop_probe;
	yaw = level.player getplayerangles()[ 1 ];
	m.origin = level.player.origin + maps\_utility::vector_multiply( anglestoforward( ( 0, yaw, 0 ) ), 120 );
	m.angles = ( 0, yaw + 180, 0 );
	m notify( "coop_probe" );
	m endon( "coop_probe" );
	if ( frac >= 0 )
	{
		// the still pose at that moment
		m setanimknoballrestart( a, %root, 1, 0, 0 );
		m setanimtime( a, frac );
		setdvar( "coop_qa_probe", key + " " + frac );
		return;
	}
	// a negative moment: play it once and log its notetracks
	m setflaggedanimknoballrestart( "probe", a, %root, 1, 0, 1 );
	start = gettime();
	notes = "";
	for ( ;; )
	{
		m waittill( "probe", note );
		notes += note + "@" + ( gettime() - start ) + " ";
		if ( note == "end" )
			break;
	}
	setdvar( "coop_qa_notes", key + " len " + getanimlength( a ) + ": " + notes );
}

// QA (coop_qa_cmd "ambtrig <player> <k>"): player n put at the middle of the k-th trigger with an ambience ("ambient": _load
// gives it maps\_ambient::ambient_trigger); its zones, place and whether he touches it to the dvar coop_qa_ambtrig
qa_ambient_trigger( n, k )
{
	all = getentarray( "trigger_multiple", "classname" );
	radius = getentarray( "trigger_radius", "classname" );
	for ( i = 0; i < radius.size; i++ )
		all[ all.size ] = radius[ i ];
	trigs = [];
	for ( i = 0; i < all.size; i++ )
	{
		if ( isdefined( all[ i ].ambient ) )
			trigs[ trigs.size ] = all[ i ];
	}
	if ( n >= level.players.size || k >= trigs.size )
	{
		setdvar( "coop_qa_ambtrig", "none: " + trigs.size + " ambient triggers" );
		return;
	}
	t = trigs[ k ];
	p = level.players[ n ];
	p setorigin( t.origin );
	wait 0.1;
	touching = 0;
	if ( p istouching( t ) )
		touching = 1;
	setdvar( "coop_qa_ambtrig", trigs.size + " ambient triggers; " + k + " \"" + t.ambient + "\" at " + t.origin + ", player " + n
		+ " touching " + touching );
}

// QA (coop_qa_cmd "downspot <player> <kind>"): the player put where going down is tight, near where he stands. front: a wall 20 units
// ahead, he faces it; back: the wall at his heels; side: the wall at his left; slope: ground 25..45 degrees steep, he faces uphill.
// dvar coop_qa_spot says what was found ("none" when nothing).
qa_down_spot( p, kind )
{
	setdvar( "coop_qa_spot", "searching" );
	best = undefined;
	bestd = 0;
	yaw = 0;
	if ( kind == "slope" )
	{
		n = undefined;
		for ( x = -1500; x <= 1500; x += 40 )
		{
			for ( y = -1500; y <= 1500; y += 40 )
			{
				d = x * x + y * y;
				if ( isdefined( best ) && d >= bestd )
					continue;
				top = p.origin + ( x, y, 150 );
				t = bullettrace( top, top - ( 0, 0, 500 ), false, p );
				if ( t[ "fraction" ] >= 1 || t[ "normal" ][ 2 ] < 0.7 || t[ "normal" ][ 2 ] > 0.9 )
					continue;
				spot = t[ "position" ] + ( 0, 0, 1 );
				if ( distance( playerphysicstrace( spot + ( 0, 0, 40 ), spot ), spot ) > 1 )
					continue;
				best = spot;
				bestd = d;
				n = t[ "normal" ];
			}
			wait 0.05;
		}
		if ( isdefined( best ) )
			yaw = vectortoangles( ( 0 - n[ 0 ], 0 - n[ 1 ], 0 ) )[ 1 ];
	}
	else
	{
		eye = p.origin + ( 0, 0, 30 );
		wall = 0;
		for ( a = 0; a < 360; a += 10 )
		{
			dir = anglestoforward( ( 0, a, 0 ) );
			t = bullettrace( eye, eye + maps\_utility::vector_multiply( dir, 800 ), false, p );
			if ( t[ "fraction" ] >= 1 || vectordot( t[ "normal" ], dir ) > -0.9 )
				continue;
			d = t[ "fraction" ] * 800;
			if ( d < 60 || ( isdefined( best ) && d >= bestd ) )
				continue;
			spot = t[ "position" ] - maps\_utility::vector_multiply( dir, 20 ) - ( 0, 0, 30 );
			spot = playerphysicstrace( spot + ( 0, 0, 20 ), spot - ( 0, 0, 60 ) );
			best = spot;
			bestd = d;
			wall = a;
		}
		if ( kind == "front" )
			yaw = wall;
		else if ( kind == "back" )
			yaw = wall + 180;
		else
			yaw = wall - 90;
	}
	if ( !isdefined( best ) )
	{
		setdvar( "coop_qa_spot", "none" );
		return;
	}
	p setorigin( best );
	p setplayerangles( ( 0, yaw, 0 ) );
	setdvar( "coop_qa_spot", kind + " at " + best + " yaw " + int( yaw ) );
}

qa_touch_watch( name )
{
	trigger = getent( name, "targetname" );
	if ( !isdefined( trigger ) )
	{
		setdvar( "coop_touch", "no trigger " + name );
		return;
	}
	while ( isdefined( trigger ) )
	{
		s = "";
		for ( i = 0; i < level.players.size; i++ )
			s = s + "p" + i + " " + ( level.players[ i ] istouching( trigger ) ) + " ";
		ai = getaiarray( "allies" );
		for ( k = 0; k < ai.size; k++ )
		{
			if ( isdefined( ai[ k ].animname ) )
				s = s + ai[ k ].animname + " " + ( ai[ k ] istouching( trigger ) ) + " ";
		}
		setdvar( "coop_touch", s );
		wait 0.5;
	}
}

qa_flag_mirror( name )
{
	was = -1;
	while ( true )
	{
		v = 0;
		if ( isdefined( level.flag[ name ] ) && level.flag[ name ] )
			v = 1;
		if ( v != was )
		{
			was = v;
			setdvar( "coop_f_" + name, v );
		}
		wait 0.05;
	}
}

qa_actor_tp( org )
{
	self notify( "overtakenow" );
	self unlink();
	self stopanimscripted();
	link = spawn( "script_origin", self.origin );
	self linkto( link );
	link moveto( org, .2 );
	wait .25;
	self unlink();
	link delete();
	self setgoalpos( org );
}

// level.players / level.player2 next to level.player (IW4 SP has them natively), from _load's main right after
// level.player.a (cod4coop/patches/maps/_load.gsc.patch); then the co-op main
players_init()
{
	level.players = getentarray( "player", "classname" );
	if ( level.players.size > 1 )
	{
		level.player2 = level.players[ 1 ];
		level.player2.a = spawnStruct();
	}
	setdvar( "coop_script_players", level.players.size );
	if ( level.players.size > 1 )
	{
		maps\_coop_looks::precache(); // (the level's precache time: before _load waits)
		thread main();
	}
}

// The game's own death quotes (maps\_quotes::setDeadQuote's table; it waits for level.player's death, and a co-op player bleeds
// out instead): one at random, the same on both PCs (lockstep random numbers), as MW2 Enhanced's co-op failure.
coop_dead_quote()
{
	q = [];
	q[ q.size ] = "@DEADQUOTE_IT_IS_FATAL_TO_ENTER";
	q[ q.size ] = "@DEADQUOTE_IN_WAR_YOU_WIN_OR_LOSE";
	q[ q.size ] = "@DEADQUOTE_SO_LONG_AS_THERE_ARE";
	q[ q.size ] = "@DEADQUOTE_OLDER_MEN_DECLARE_WAR";
	q[ q.size ] = "@DEADQUOTE_WAR_DOES_NOT_DETERMINE";
	q[ q.size ] = "@DEADQUOTE_PATRIOTS_ALWAYS_TALK";
	q[ q.size ] = "@DEADQUOTE_ALL_THAT_IS_NECESSARY";
	q[ q.size ] = "@DEADQUOTE_THE_REAL_AND_LASTING";
	q[ q.size ] = "@DEADQUOTE_WAR_IS_DELIGHTFUL_TO";
	q[ q.size ] = "@DEADQUOTE_YOU_CANT_SAY_CIV";
	q[ q.size ] = "@DEADQUOTE_IF_YOU_KNOW_THE_ENEMY";
	q[ q.size ] = "@DEADQUOTE_COST_B2_BOMBER";
	q[ q.size ] = "@DEADQUOTE_COST_AC130U";
	q[ q.size ] = "@DEADQUOTE_COST_F22";
	q[ q.size ] = "@DEADQUOTE_COST_F117A";
	q[ q.size ] = "@DEADQUOTE_COST_TOMAHAWK";
	q[ q.size ] = "@DEADQUOTE_COST_JAVELIN";
	q[ q.size ] = "@DEADQUOTE_FROM_TIME_TO_TIME_THE";
	q[ q.size ] = "@DEADQUOTE_DIPLOMATS_ARE_JUST_AS";
	q[ q.size ] = "@DEADQUOTE_THE_TYRANT_ALWAYS_TALKS";
	q[ q.size ] = "@DEADQUOTE_NOTHING_IN_LIFE_IS_SO";
	q[ q.size ] = "@DEADQUOTE_EVERY_TYRANT_WHO_HAS";
	q[ q.size ] = "@DEADQUOTE_TYRANTS_HAVE_ALWAYS_SOME";
	q[ q.size ] = "@DEADQUOTE_IN_WAR_TRUTH_IS_THE_FIRST";
	q[ q.size ] = "@DEADQUOTE_ALL_WARFARE_IS_BASED";
	q[ q.size ] = "@DEADQUOTE_A_LEADER_LEADS_BY_EXAMPLE";
	q[ q.size ] = "@DEADQUOTE_LET_YOUR_PLANS_BE_DARK";
	q[ q.size ] = "@DEADQUOTE_WE_SLEEP_SAFELY_IN_OUR";
	q[ q.size ] = "@DEADQUOTE_IF_A_MAN_DOES_HIS_BEST";
	q[ q.size ] = "@DEADQUOTE_THE_BURSTING_RADIUS_OF";
	q[ q.size ] = "@DEADQUOTE_WHEN_THE_PIN_IS_PULLED";
	q[ q.size ] = "@DEADQUOTE_SOME_PEOPLE_LIVE_AN_ENTIRE";
	q[ q.size ] = "@DEADQUOTE_FREEDOM_IS_NOT_FREE_BUT";
	q[ q.size ] = "@DEADQUOTE_THE_DEADLIEST_WEAPON";
	q[ q.size ] = "@DEADQUOTE_IT_IS_GENERALLY_INADVISABLE";
	q[ q.size ] = "@DEADQUOTE_THERE_ARE_ONLY_TWO_KINDS";
	q[ q.size ] = "@DEADQUOTE_FIVE_SECOND_FUSES_ONLY";
	q[ q.size ] = "@DEADQUOTE_ANYONE_WHO_TRULY_WANTS";
	q[ q.size ] = "@DEADQUOTE_AIM_TOWARDS_THE_ENEMY";
	q[ q.size ] = "@DEADQUOTE_TRACERS_WORK_BOTH_WAYS";
	q[ q.size ] = "@DEADQUOTE_CLUSTER_BOMBING_FROM";
	q[ q.size ] = "@DEADQUOTE_IF_THE_ENEMY_IS_IN_RANGE";
	q[ q.size ] = "@DEADQUOTE_TRY_TO_LOOK_UNIMPORTANT";
	q[ q.size ] = "@DEADQUOTE_WHOEVER_SAID_THE_PEN";
	q[ q.size ] = "@DEADQUOTE_IF_YOUR_ATTACK_IS_GOING";
	q[ q.size ] = "@DEADQUOTE_THE_TRUTH_OF_THE_MATTER";
	q[ q.size ] = "@DEADQUOTE_ANY_SOLDIER_WORTH_HIS";
	q[ q.size ] = "@DEADQUOTE_IF_WE_CANT_PERSUADE_NATIONS";
	q[ q.size ] = "@DEADQUOTE_IN_THE_END_IT_WAS_LUCK";
	q[ q.size ] = "@DEADQUOTE_I_THINK_THE_HUMAN_RACE";
	q[ q.size ] = "@DEADQUOTE_THE_INDEFINITE_COMBINATION";
	q[ q.size ] = "@DEADQUOTE_A_SHIP_WITHOUT_MARINES";
	q[ q.size ] = "@DEADQUOTE_ANY_MILITARY_COMMANDER";
	q[ q.size ] = "@DEADQUOTE_THEYLL_BE_NO_LEARNING";
	q[ q.size ] = "@DEADQUOTE_IF_THE_WINGS_ARE_TRAVELING";
	q[ q.size ] = "@DEADQUOTE_THE_PRESS_IS_OUR_CHIEF";
	q[ q.size ] = "@DEADQUOTE_KEEP_LOOKING_BELOW_SURFACE";
	q[ q.size ] = "@DEADQUOTE_IT_DOESNT_TAKE_A_HERO";
	q[ q.size ] = "@DEADQUOTE_INCOMING_FIRE_HAS_THE";
	q[ q.size ] = "@DEADQUOTE_CONCENTRATED_POWER_HAS";
	q[ q.size ] = "@DEADQUOTE_I_THINK_THAT_TECHNOLOGIES";
	q[ q.size ] = "@DEADQUOTE_THE_COMMANDER_IN_THE";
	q[ q.size ] = "@DEADQUOTE_NO_BATTLE_PLAN_SURVIVES";
	q[ q.size ] = "@DEADQUOTE_THE_MORE_MARINES_I_HAVE";
	q[ q.size ] = "@DEADQUOTE_HEROES_MAY_NOT_BE_BRAVER";
	q[ q.size ] = "@DEADQUOTE_WHETHER_YOU_LIKE_IT_OR";
	q[ q.size ] = "@DEADQUOTE_THE_WORLD_WILL_NOT_ACCEPT";
	q[ q.size ] = "@DEADQUOTE_YOU_CAN_MAKE_A_THRONE";
	q[ q.size ] = "@DEADQUOTE_A_MAN_MAY_DIE_NATIONS";
	q[ q.size ] = "@DEADQUOTE_TEAMWORK_IS_ESSENTIAL";
	q[ q.size ] = "@DEADQUOTE_WHOEVER_DOES_NOT_MISS";
	q[ q.size ] = "@DEADQUOTE_WERE_IN_A_NEW_WORLD_WERE";
	q[ q.size ] = "@DEADQUOTE_FRIENDLY_FIRE_ISNT_UNKNOWN";
	q[ q.size ] = "@DEADQUOTE_WHOEVER_STANDS_BY_A_JUST";
	q[ q.size ] = "@DEADQUOTE_IF_YOU_CANT_REMEMBER";
	q[ q.size ] = "@DEADQUOTE_IF_AT_FIRST_YOU_DONT";
	q[ q.size ] = "@DEADQUOTE_NEVER_FORGET_THAT_YOUR";
	q[ q.size ] = "@DEADQUOTE_I_KNOW_NOT_WITH_WHAT";
	q[ q.size ] = "@DEADQUOTE_MANKIND_MUST_PUT_AN_END";
	q[ q.size ] = "@DEADQUOTE_MY_FIRST_WISH_IS_TO_SEE";
	q[ q.size ] = "@DEADQUOTE_NEARLY_ALL_MEN_CAN_STAND";
	return q[ randomint( q.size ) ];
}
