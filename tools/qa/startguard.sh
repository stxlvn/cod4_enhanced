#!/bin/sh
# The guard of a failed start (CoopStartGuard.cpp) on test copy A: starts that die on purpose (COD4COOP_QA_STARTFAIL=kill:<dvar>
# ends the process at its 20th frame while that option is on) and the start after them. Run it from the repo's root:
#   sh tools/qa/startguard.sh [log folder]
# The test copy's config file is put back at the end. Prints OK, or what was not as expected (exit 1).
COPY=${COD4COOP_COPY:-/d/coop-test/cod4-a}
LOGS=${1:-qa-out/logs/startguard}
mkdir -p "$LOGS"
rm -f "$LOGS"/[0-9]*.log
CFG=$(find "$COPY/players/profiles" -name iw3sp_mod_config.cfg | head -n 1)
[ -f "$CFG" ] || { echo "no config file in $COPY"; exit 2; }
cp -p "$CFG" "$LOGS/config.bak"
INI="$COPY/cod4coop/start.ini"
rm -f "$INI"
bad=0
want() { # want <run> <text> [no]: the run's coop.log has (has not) the text
	if grep -qF -- "$2" "$LOGS/$1.log"; then has=1; else has=0; fi
	if [ "$3" = no ]; then wish=0; else wish=1; fi
	[ $has = $wish ] || { echo "run $1: \"$2\" $([ $wish = 1 ] && echo missing || echo "should not be there")"; bad=1; }
}
start() { # start <run> <STARTFAIL value>
	COD4COOP_QA_STARTFAIL=$2 powershell -NoProfile -ExecutionPolicy Bypass -File tools/qa/run_test.ps1 -QA qa/startguard_note.txt -Timeout 90 -Tag startguard$1 > "$LOGS/$1.out" 2>&1
	cp -p "$COPY/cod4coop/coop.log" "$LOGS/$1.log"
}
option() { # option <dvar> <value>: in the config file, as the options page saves it
	sed -i "s/^seta $1 \".*\"/seta $1 \"$2\"/" "$CFG"
	grep -q "^seta $1 \"$2\"" "$CFG" || printf 'seta %s "%s"\r\n' "$1" "$2" >> "$CFG"
}

# 1-2: an option of the player's breaks the start: the next start turns the options that are more than the game's own off, not dxwrapper
option coop_dxw_flip 1
option coop_dxw_aniso 8
start 1 kill:coop_dxw_flip
want 1 "start guard: QA: this start fails"
want 1 "start guard: the last start" no
start 2 kill:coop_dxw_flip
want 2 "first pictures (a crash, a hang, or the game was ended); 1 in a row"
want 2 "start guard: coop_dxw_flip 1 -> 0"
want 2 "start guard: coop_dxw_aniso 8 -> 0"
want 2 "coop_dxwrapper 1 -> 0" no
want 2 "start guard: the main menu says what was turned off (2 option(s))"
want 2 "process: the game has ended (quit)"
# 3: the start after a good one says nothing
start 3 ""
want 3 "start guard:" no
# 4-6: dxwrapper itself breaks it: one failure may be an accident, the second in a row turns dxwrapper and SDL off
start 4 kill:coop_dxwrapper
start 5 kill:coop_dxwrapper
want 5 "nothing to turn off (once"
want 5 "start guard: QA: this start fails"
start 6 kill:coop_dxwrapper
want 6 "2 in a row"
want 6 "start guard: coop_dxwrapper 1 -> 0"
want 6 "start guard: coop_sdl_pads 1 -> 0"
want 6 "process: the game has ended (quit)"
[ -s "$INI" ] && grep -q "pid=\|failed=" "$INI" && { echo "start.ini still has a mark after a good start"; bad=1; }
cp -p "$LOGS/config.bak" "$CFG"
[ $bad = 0 ] && echo "startguard: 6 starts; OK"
exit $bad
