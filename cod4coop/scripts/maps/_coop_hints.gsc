// CoD4 co-op: the levels' hints ("Press ... to ...") for each player.
//
// The game shows a hint to level.player and takes it away once level.player has done what it says (it reads his weapons, his
// goggles, his keys). The HUD element reached both screens, so in co-op player 2 saw player 1's hint, it went away when player 1
// acted, and player 2 was never told what he had not done yet; a hint player 1 no longer needed was not shown to player 2 at all.
// Here each player has his own, on his own screen, until he has done it himself. MW2 Enhanced: display_hint for both players and
// "a hint shown to both players goes away by each one's own action"; hints that belong to one player (who shot at the armour, who
// carries the pilot, who planted the C4) stay with him.
//
// - show_hint / display: maps\_utility::display_hint (the flashing line above the middle, add_hint_string's text and break test).
// - key_hint: the levels' keyHint (the line under the compass, gone at the key): killhouse, cargoship, scoutsniper, armada.
// - top_hint: maps\jake_tools::hint (a line at the top for some seconds) for one player.
// The text of a key hint is picked by this PC's own bindings (getActionBind), so each PC shows its player his own keys. Which key
// was pressed comes through the frames (CoopNet CommandNotify), so both PCs take a hint away at the same tick.
// QA: coop_qa_hint<n> "on_<name>" / "off_<name>" of player n's last hint of any kind.

coop_on()
{
	return isdefined( level.players ) && level.players.size > 1;
}

trace( state, name )
{
	if ( !isdefined( name ) )
		name = "";
	setdvar( "coop_qa_hint" + self getentitynumber(), state + "_" + name );
}

// ---- display_hint ----

// maps\_utility::display_hint( hint ) in a session: true once every player's own is gone (the game's returns then too)
display( hint )
{
	if ( !coop_on() )
		return false;
	if ( getdvar( "chaplincheat" ) == "1" )
		return true;
	left = spawnstruct();
	left.count = level.players.size;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread show_counted( hint, left );
	while ( left.count > 0 )
		wait 0.05;
	return true;
}

show_counted( hint, left )
{
	self show_hint( hint );
	left.count--;
}

// one of add_hint_string's hints to this player only
show_hint( hint )
{
	self print_for( level.trigger_hint_string[ hint ], level.trigger_hint_func[ hint ], true, hint );
}

// two hints of a level, one after the other for each player: 3 s after he has done the first, the second (Blackout's claymores:
// blackout_code shack_signal, "take one out", then "press ... to place it"). The hints' own tests end them once it is too late.
lessons( first, second )
{
	if ( !coop_on() )
		return false;
	for ( i = 0; i < level.players.size; i++ )
		level.players[ i ] thread lessons_for( first, second );
	return true;
}

lessons_for( first, second )
{
	self show_hint( first );
	wait 3;
	self show_hint( second );
}

// The game's HintPrint (maps\_utility_code) on this player's screen: it flashes until its break test is true for him, without a
// test 8.5 s; one at a time per player. games: the test is one of the game's own functions, which asks level.player
print_for( text, breakfunc, games, name )
{
	if ( !isdefined( text ) || self over( breakfunc, games ) )
		return;
	if ( isdefined( self.coop_hint_on ) )
	{
		while ( isdefined( self.coop_hint_on ) )
			wait 0.05;
		if ( self over( breakfunc, games ) )
			return; // (done while the hint before it was up)
	}
	self.coop_hint_on = true;
	self trace( "on", name );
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
	h settext( text );
	h.alpha = 0;
	h fadeovertime( 1 );
	h.alpha = 0.95;
	wait 1;
	for ( i = 0; i < 5 || isdefined( breakfunc ); i++ )
	{
		h fadeovertime( 0.75 );
		h.alpha = 0.4;
		if ( self over_within( breakfunc, games ) )
			break;
		h fadeovertime( 0.75 );
		h.alpha = 0.95;
		if ( self over_within( breakfunc, games ) )
			break;
	}
	h destroy();
	self.coop_hint_on = undefined;
	self trace( "off", name );
}

// 0.75 s, or less once the test is true (its result)
over_within( breakfunc, games )
{
	for ( i = 0; i < 15; i++ )
	{
		if ( self over( breakfunc, games ) )
			return true;
		wait 0.05;
	}
	return self over( breakfunc, games );
}

// Has this player done what the hint says? The game's own tests read level.player and never wait, so for the length of that one
// call he is level.player. A test that asks the co-op scripts about "any player" instead finds him in level.coop_hint_for.
over( breakfunc, games )
{
	if ( !isdefined( breakfunc ) )
		return false;
	if ( !isdefined( games ) || !games )
		return self [[ breakfunc ]]();
	first = level.player;
	level.player = self;
	level.coop_hint_for = self;
	done = [[ breakfunc ]]();
	level.player = first;
	level.coop_hint_for = undefined;
	return isdefined( done ) && done;
}

// a level asks one of those tests before it speaks of the thing at all: nobody needs the hint any more
over_for_all( breakfunc )
{
	if ( !coop_on() )
		return [[ breakfunc ]]();
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( !( level.players[ i ] over( breakfunc, true ) ) )
			return false;
	}
	return true;
}

// _nightvision's two tests ("put them on", "take them off"): his own goggles when the hint is one player's, else anyone's
goggles_on()
{
	if ( isdefined( level.coop_hint_for ) )
		return isdefined( level.coop_hint_for.nightVision_Started );
	return maps\_coop_common::any_nightvision_started();
}

// ---- the levels' key hints ----

// keyHint in a session, after its clear_hints and its endon of "clearing_hints": the hint to every player, each until his own
// key; true once all of them are gone. text: getActionBind( action ).hint; look: whose keyHint it is
// (killhouse's plain hint( text, timeout ) comes here too, action "text": a player's own key hint takes its place on his screen only)
key_hint( action, text, timeout, double, look )
{
	if ( !coop_on() )
		return false;
	for ( i = 0; i < level.players.size; i++ )
	{
		p = level.players[ i ];
		if ( !isdefined( p.coop_spectating ) ) // (killhouse: the one waiting for his turn on the ship)
			p thread key_hint_for( action, text, timeout, double, look );
	}
	wait 0.05;
	while ( key_hint_up( action ) )
		wait 0.05;
	return true;
}

key_hint_up( action )
{
	for ( i = 0; i < level.players.size; i++ )
	{
		if ( isdefined( level.players[ i ].coop_key_hint ) && level.players[ i ].coop_key_hint.action == action )
			return true;
	}
	return false;
}

// ... to this player only. A new one takes the place of his last one; the level's clear_hints takes it away. donefunc (optional):
// for a hint about a state rather than a key ("aim", "go prone"): gone once self [[ donefunc ]]() is true, whatever he pressed.
// (No endon of "death" in this file: a hint that is up when he goes down must still end.)
key_hint_for( action, text, timeout, double, look, donefunc )
{
	self notify( "coop_key_hint" );
	self endon( "coop_key_hint" );
	self key_hint_off();

	hint = spawnstruct();
	hint.action = action;
	self.coop_key_hint = hint;
	self trace( "on", action );
	self key_hint_draw( hint, text, double, look );
	self thread key_hint_cleared( hint );

	name = "did_action_" + action;
	if ( isdefined( donefunc ) )
		self thread key_hint_state( name, donefunc );
	else if ( isdefined( level.actionBinds ) && isdefined( level.actionBinds[ action ] ) )
	{
		// (the game's table is by command, not by player: CoopNet sends the notify to whoever pressed it)
		for ( i = 0; i < level.actionBinds[ action ].size; i++ )
			level.players[ 0 ] notifyoncommand( name, level.actionBinds[ action ][ i ].binding );
	}
	if ( isdefined( timeout ) )
		self thread key_hint_late( name, timeout );
	self waittill( name );

	for ( i = 0; i < hint.elems.size; i++ )
	{
		hint.elems[ i ] fadeovertime( 0.5 );
		hint.elems[ i ].alpha = 0;
	}
	wait 0.5;
	self key_hint_off();
}

key_hint_late( name, timeout )
{
	self endon( "coop_key_hint" ); // (another hint is up)
	wait( timeout );
	self notify( name );
}

key_hint_state( name, donefunc )
{
	self endon( "coop_key_hint" );
	while ( !( self [[ donefunc ]]() ) )
		wait 0.05;
	self notify( name );
}

key_hint_cleared( hint )
{
	level waittill( "clearing_hints" );
	if ( !isdefined( self.coop_key_hint ) || self.coop_key_hint != hint )
		return; // (gone, or another one is up)
	self key_hint_off();
	self notify( "coop_key_hint" );
}

key_hint_off()
{
	hint = self.coop_key_hint;
	if ( !isdefined( hint ) )
		return;
	self.coop_key_hint = undefined;
	for ( i = 0; i < hint.elems.size; i++ )
	{
		if ( isdefined( hint.elems[ i ] ) )
			hint.elems[ i ] maps\_hud_util::destroyElem();
	}
	self trace( "off", hint.action );
}

// as the levels' own keyHint and add_hint_background draw it
key_hint_draw( hint, text, double, look )
{
	hint.elems = [];
	font = "default";
	y = 130;
	if ( look == "killhouse" )
	{
		font = "objective";
		y = 110;
	}
	else if ( look == "armada" )
		y = 30;

	if ( look != "armada" ) // (no box behind that one)
	{
		height = 30;
		if ( isdefined( double ) )
			height = 50;
		self coophudnext();
		box = maps\_hud_util::createIcon( "popmenu_bg", 650, height );
		box.hidewheninmenu = true;
		box maps\_hud_util::setPoint( "TOP", undefined, 0, y - 5 );
		box.alpha = 0.5;
		box.sort = 0;
		hint.elems[ hint.elems.size ] = box;
	}

	self coophudnext();
	h = maps\_hud_util::createFontString( font, level.hint_text_size );
	h.hidewheninmenu = true;
	h maps\_hud_util::setPoint( "TOP", undefined, 0, y );
	h.sort = 0.5;
	h settext( text );
	hint.elems[ hint.elems.size ] = h;
}

// ---- a line at the top ----

// maps\jake_tools::hint for one player
top_hint( text, seconds )
{
	self notify( "coop_top_hint" );
	self endon( "coop_top_hint" );
	if ( isdefined( self.coop_top_hint ) )
		self.coop_top_hint maps\_hud_util::destroyElem();
	self coophudnext();
	h = maps\_hud_util::createFontString( "default", 1.5 );
	self.coop_top_hint = h;
	self trace( "on", "top" );
	h maps\_hud_util::setPoint( "TOP", undefined, 0, 30 );
	h.color = ( 1, 1, 1 );
	h settext( text );
	h.alpha = 0;
	h fadeovertime( 0.5 );
	h.alpha = 1;
	wait( 0.5 + seconds );
	self top_hint_fade( h );
}

// (from outside: the reason for it is gone)
top_hint_off()
{
	h = self.coop_top_hint;
	self notify( "coop_top_hint" );
	if ( isdefined( h ) )
		self thread top_hint_fade( h );
}

top_hint_fade( h )
{
	self endon( "coop_top_hint" );
	h fadeovertime( 1.5 );
	h.alpha = 0;
	wait 1.5;
	h maps\_hud_util::destroyElem();
	self.coop_top_hint = undefined;
	self trace( "off", "top" );
}
