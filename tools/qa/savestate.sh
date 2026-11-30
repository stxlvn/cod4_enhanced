#!/bin/sh
# List the save files of the test copies' profile (name, size, modification time), the profile's own folder and the co-op one:
#   sh tools/qa/savestate.sh > before.txt ; (run) ; sh tools/qa/savestate.sh > after.txt ; diff before.txt after.txt
# A co-op run must change files under save/coop only.
for d in ${COD4COOP_DIRS:-/d/coop-test/cod4-a /d/coop-test/cod4-b}; do
	p="$d/players/profiles/$(cat "$d/players/profiles/active.txt" 2>/dev/null | tr -d '\r\n')/save"
	[ -d "$p" ] || { echo "$d: no save folder"; continue; }
	(cd "$p" && find . -type f -name '*.svg' -printf "$(basename "$d") %p %s %TY-%Tm-%Td_%TH:%TM:%TS\n" | sort)
done
