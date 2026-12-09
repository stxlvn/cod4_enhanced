// The weapons each player carries from one mission to the next (scoutsniper -> sniperescape, icbm -> launchfacility_a,
// launchfacility_a -> launchfacility_b).
//
// _loadout's SavePlayerWeaponStatePersistent kept player 1's weapons only (game[ "weaponstates" ][ slot ]), and at the next
// mission _coop's loadout_mirror gave player 2 a copy of player 1's kit. In a session (@replace in _loadout.gsc.patch) player 1's
// state is saved as the game saves it, every other player's in game[ "coop_weaponstates" ][ slot ][ index ]; the restore marks
// which slot it restored (level.coop_carry_slot), and after the kit mirror each other player gets his own saved weapons back by
// the game's own rules (weapons legit in the new mission, no C4 or claymores, full ammo, the one he held; sniperescape's "a
// sniper rifle and a second gun" rule). game[] lives in each PC's process: both PCs played the mission, both hold the same.


// _loadout SavePlayerWeaponStatePersistent (@replace)
SavePlayerWeaponStatePersistent( slot )
{
	current = level.player getCurrentWeapon();
	if ( ( !isdefined( current ) ) || ( current == "none" ) )
		assertmsg( "Player's current weapon is 'none' or undefined. Make sure 'disableWeapons()' has not been called on the player when trying to save weapon states." );
	game[ "weaponstates" ][ slot ][ "current" ] = current;
	game[ "weaponstates" ][ slot ][ "offhand" ] = level.player getcurrentoffhand();
	game[ "weaponstates" ][ slot ][ "list" ] = [];
	weapList = level.player GetWeaponsList();
	for ( weapIdx = 0; weapIdx < weapList.size; weapIdx++ )
		game[ "weaponstates" ][ slot ][ "list" ][ weapIdx ][ "name" ] = weapList[ weapIdx ];

	if ( !isdefined( level.players ) )
		return;
	for ( i = 1; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		game[ "coop_weaponstates" ][ slot ][ i ][ "current" ] = p getCurrentWeapon();
		game[ "coop_weaponstates" ][ slot ][ i ][ "offhand" ] = p getcurrentoffhand();
		game[ "coop_weaponstates" ][ slot ][ i ][ "list" ] = [];
		weapList = p GetWeaponsList();
		for ( weapIdx = 0; weapIdx < weapList.size; weapIdx++ )
			game[ "coop_weaponstates" ][ slot ][ i ][ "list" ][ weapIdx ][ "name" ] = weapList[ weapIdx ];
		setdvar( "coop_qa_carrysave" + i, slot + " " + weapList.size + " " + game[ "coop_weaponstates" ][ slot ][ i ][ "current" ] ); // (QA)
	}
}

// _loadout RestorePlayerWeaponStatePersistent (@replace): the game's restore of player 1, the slot noted for the others
RestorePlayerWeaponStatePersistent( slot )
{
	if ( !isDefined( game[ "weaponstates" ] ) )
		return false;
	if ( !isDefined( game[ "weaponstates" ][ slot ] ) )
		return false;
	level.coop_carry_slot = slot;
	level.player restore_state( game[ "weaponstates" ][ slot ] );
	return true;
}

// the game's restore body on self from a saved state
restore_state( state )
{
	self takeallweapons();
	for ( weapIdx = 0; weapIdx < state[ "list" ].size; weapIdx++ )
	{
		weapName = state[ "list" ][ weapIdx ][ "name" ];
		if ( isdefined( level.legit_weapons ) )
		{
			// weapon doesn't exist in this level
			if ( !isdefined( level.legit_weapons[ weapName ] ) )
				continue;
		}
		// don't carry over C4 or claymores
		if ( weapName == "c4" )
			continue;
		if ( weapName == "claymore" )
			continue;
		self GiveWeapon( weapName );
		self GiveMaxAmmo( weapName );
	}
	if ( isdefined( level.legit_weapons ) )
	{
		weapname = state[ "offhand" ];
		if ( isdefined( level.legit_weapons[ weapname ] ) )
			self switchtooffhand( weapname );
		weapname = state[ "current" ];
		if ( isdefined( level.legit_weapons[ weapname ] ) )
			self SwitchToWeapon( weapname );
	}
	else
	{
		self switchtooffhand( state[ "offhand" ] );
		self SwitchToWeapon( state[ "current" ] );
	}
}

// _coop loadout_mirror, after the copy of player 1's kit: every other player's own carried weapons, where they were saved
restore_partners()
{
	if ( !isdefined( level.coop_carry_slot ) || !isdefined( game[ "coop_weaponstates" ] ) )
		return;
	slot = level.coop_carry_slot;
	if ( !isdefined( game[ "coop_weaponstates" ][ slot ] ) )
		return;
	for ( i = 1; i < level.players.size; i++ )
	{
		if ( !isdefined( game[ "coop_weaponstates" ][ slot ][ i ] ) )
			continue;
		p = level.players[ i ];
		p restore_state( game[ "coop_weaponstates" ][ slot ][ i ] );
		if ( level.script == "sniperescape" )
			p legit_sniper_escape_weapon();
		p regive_level_items();
		p setoffhandsecondaryclass( level.player getoffhandsecondaryclass() );
		list = p getweaponslist();
		setdvar( "coop_qa_carry" + i, slot + " " + list.size + " " + game[ "coop_weaponstates" ][ slot ][ i ][ "current" ] ); // (QA)
	}
}

// the items _loadout gives player 1 after his carried weapons ("regardless": All In's and War Room's C4 and claymores, All In's
// frags and smoke): restore_state took them from self (it skips C4 and claymores, and gives back only what he carried). He gets
// the ones player 1 has, with player 1's ammo. (Their action slots are every player's already: _loadout patch.)
regive_level_items()
{
	items = [];
	items[ 0 ] = "c4";
	items[ 1 ] = "claymore";
	items[ 2 ] = "fraggrenade";
	items[ 3 ] = "smoke_grenade_american";
	for ( k = 0; k < items.size; k++ )
	{
		w = items[ k ];
		if ( !level.player hasweapon( w ) || self hasweapon( w ) )
			continue;
		self giveweapon( w );
		self setweaponammoclip( w, level.player getweaponammoclip( w ) );
		self setweaponammostock( w, level.player getweaponammostock( w ) );
	}
}

// _loadout force_player_to_use_legit_sniper_escape_weapon on self
legit_sniper_escape_weapon()
{
	heldweapons = self getweaponslist();
	held_weapons = [];
	count = 0;
	for ( i = 0; i < heldweapons.size; i++ )
	{
		weapon = heldweapons[ i ];
		held_weapons[ weapon ] = true;
		if ( isdefined( level.legit_weapons[ weapon ] ) )
		{
			count++;
			continue;
		}
		self takeweapon( weapon );
	}
	if ( count == 2 )
		return;
	if ( count == 0 )
	{
		self giveweapon( "ak47" );
		self switchtoWeapon( "ak47" );
	}
	if ( !isdefined( held_weapons[ level.sniperescape_main_weapon ] ) && !isdefined( held_weapons[ "dragunov" ] ) )
	{
		self giveweapon( level.sniperescape_main_weapon );
		self switchtoWeapon( level.sniperescape_main_weapon );
	}
}
