# Patches of the game's scripts

No script of the game is in this repository. In a co-op session `game.dll` changes the game's own scripts in memory, as the
script compiler reads them (`src/Components/Modules/Coop/CoopScripts.cpp`). Alone, the game runs its scripts unchanged.

The changes of one game script are in one file here: `maps/bog_a.gsc.patch` changes `maps/bog_a.gsc`. Most of them only
call into the mod's own scripts (`cod4coop/scripts/maps/_coop_*.gsc`), where the co-op logic is.

## Format

```
# a comment (only outside the blocks)

@find
<the anchor: the game's text to look for, one or more lines>
@with
<what it becomes, zero or more lines>
@end

@find all
<an anchor that is replaced at every place it occurs>
@with
...
@end

@replace <function> <maps\module::function>
```

- `@find` ... `@end`: the anchor must occur exactly once in the script, else the patch is not applied and `coop.log` says
  `patch NOT applied`. With `@find all` every occurrence is replaced, and there must be at least one.
- The lines between the markers are taken as they are, tabs included. A line break in an anchor matches the game's CR LF
  (most of the game's scripts) or a lone LF; the lines of a replacement are joined with LF. The first line of a replacement
  goes where the anchor started, so it has no indentation of its own; the following lines need theirs.
- The patches of one file apply in their order, each to the text the ones before it left.
- `@replace <function> <maps\module::function>`: in a session the game's `<function>` of this script runs the co-op function
  instead, for every caller (IW3SP-MOD's `ReplaceFunc`, registered by `game.dll` after each compile of the level's scripts, so
  also after a savegame load). The co-op function takes the same parameters. `game.dll` loads the co-op module itself when
  nothing else in the level does. Use it where a whole function of the game is different in co-op; use `@find` for a hook
  in the middle of one.
- Before these patches, `game.dll` applies four rules to every script, in code: `getent( "player", "classname" )` becomes the
  first player, `attacker == level.player` becomes `isplayer( attacker )` (with some exceptions), `level.player
  setthreatbiasgroup(` covers every player, and the developer scripts `maps\_debug`, `_createfxmenu`, `_arcademode` are
  replaced by stubs.

## Checking

A patch whose anchor stopped matching (another version of the game or of IW3SP-MOD, a typo) is found without the game by
`tools/qa/check_patches.py`, which applies everything `game.dll` applies to the game's scripts as they load:

1. Run any co-op test once with `COD4COOP_DUMP=1` in the environment (the mission survey covers every level): each copy writes
   the scripts it loaded to `cod4coop/original/` and the patched ones to `cod4coop/patched/`. These are the game's code: they
   stay on your PC.
2. `python -I tools/qa/check_patches.py --original <copy>/cod4coop/original --compare <copy>/cod4coop/patched`

It reports every anchor that is not found (or found twice), every `@replace` whose function does not exist, every
`maps\_coop*::function` that a patch or a co-op script calls but no co-op script defines, and, with `--compare`, every script
whose result differs from what the game did.
