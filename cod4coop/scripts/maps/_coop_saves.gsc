// Checkpoints for two players (the MW2 Enhanced way: the game's own autosave, taken by both PCs in the same frame, but only when
// it is safe for every player).
//
// CoD4's maps\_autosave.gsc looks at level.player only: a checkpoint could be written while player 2 was down, at low health,
// under fire, meleed, near a live grenade or without ammo, and the next load put him back into that. IW4's _autosave (MW2)
// checks every player of level.players and nobody may be down. Text patches at the top of autoSaveHealthCheck,
// autoSaveAmmoCheck, autoSaveThreatCheck and autoSavePlayerCheck call all_players*() here in a session: the game's check runs
// once per player with level.player set to that player for the moment of the call (the checks never wait, so no other script
// runs in between), and a player who is down or dead fails it.

coop_split()
{
	return isdefined( level.players ) && level.players.size > 1 && !isdefined( level.coop_save_check );
}

// the check for every player; false at the first player who fails it (or is down / dead)
all_players0( check, name )
{
	keep = level.player;
	level.coop_save_check = true;
	failed = -1;
	for ( i = 0; i < level.players.size && failed < 0; i++ )
	{
		p = level.players[ i ];
		ok = player_can_save( p );
		if ( ok )
		{
			level.player = p;
			ok = [[ check ]]();
		}
		if ( !ok )
			failed = i;
	}
	level.player = keep;
	level.coop_save_check = undefined;
	note( name, failed );
	return failed < 0;
}

all_players1( check, arg, name )
{
	keep = level.player;
	level.coop_save_check = true;
	failed = -1;
	for ( i = 0; i < level.players.size && failed < 0; i++ )
	{
		p = level.players[ i ];
		ok = player_can_save( p );
		if ( ok )
		{
			level.player = p;
			ok = [[ check ]]( arg );
		}
		if ( !ok )
			failed = i;
	}
	level.player = keep;
	level.coop_save_check = undefined;
	note( name, failed );
	return failed < 0;
}

// (_load sets maxhealth on level.player only; _coop's loadout_mirror copies it to player 2 a few frames into the level, and a
// level that saves at once, bog_a's dev start "cobras", divided by player 2's 0 in autoSaveHealthCheck: script error, every
// script stopped on both PCs, run bog1 bog_bldg)
player_can_save( p )
{
	if ( p.maxhealth <= 0 && level.player.maxhealth > 0 )
		p.maxhealth = level.player.maxhealth;
	return isalive( p ) && !isdefined( p.coop_isdown ) && p.maxhealth > 0;
}

// (QA) coop_qa_savefail = "<check><player>" of the last failed check (health, ammo, threat, player; the player it stopped at);
// set when it changes only (each set is a console line with developer 1, and a pending autosave checks every 0.25 s)
note( name, failed )
{
	if ( failed < 0 )
		return;
	v = name + failed;
	if ( isdefined( level.coop_save_lastfail ) && level.coop_save_lastfail == v )
		return;
	level.coop_save_lastfail = v;
	setdvar( "coop_qa_savefail", v );
}

// (QA) coop_qa_lastsave = level.lastSaveTime each time a checkpoint is committed (tryAutoSave sets it after commitSave); one
// watcher per level
qa_savewatch()
{
	if ( isdefined( level.coop_qa_savewatch ) )
		return;
	level.coop_qa_savewatch = true;
	setdvar( "coop_qa_lastsave", "none" );
	last = level.lastSaveTime;
	for ( ;; )
	{
		wait 0.05;
		if ( isdefined( level.lastSaveTime ) && ( !isdefined( last ) || level.lastSaveTime != last ) )
		{
			last = level.lastSaveTime;
			setdvar( "coop_qa_lastsave", last );
		}
	}
}

// The saves at the start of a level are checkpoints too: the engine's own (sv_saveOnStartMap, "Start Level Save":
// save\coop\<map>.svg, written while the level waits on its briefing) and, on many levels, a "levelstart" autosave a few seconds in
// (save\coop\autosave\<map>.svg). Neither was ever recorded (runs cp3: no "checkpoint" line for either; the commit patches catch
// only the autosaves with a number), so a session that went on to the next mission and stopped before that mission's first
// numbered autosave continued from the previous mission's last checkpoint. coopstartsave() (Coop.cpp) names this PC's last save
// when it is one of them. A level loaded from a save runs no main, so this runs only at a level's real start (its first minute:
// the "levelstart" autosave waits for the intro screen).
start_checkpoint()
{
	recorded = "";
	for ( i = 0; i < 1200; i++ )
	{
		wait 0.05;
		save = coopstartsave();
		if ( save != "" && save != recorded )
		{
			recorded = save;
			committed();
		}
	}
}

// after the autosave's commitSave (text patch in _autosave.gsc) and the level's start saves (start_checkpoint): the checkpoint's tag,
// the same on both PCs (same frame), goes with the save's name into this PC's save\coop\progress.txt (coopcheckpoint, Coop.cpp),
// for the lobby's "continue from the checkpoint"
committed()
{
	if ( !isdefined( level.players ) || level.players.size < 2 )
		return;
	tag = level.script + "_" + gettime();
	coopcheckpoint( tag );
	setdvar( "coop_qa_checkpoint", tag ); // (QA)
}
