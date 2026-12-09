#!/bin/sh
# Copy the built game.dll and the mod's cod4coop folder (scripts, fonts, menus) into the test copies made by make_copies.ps1.
# The IW3SP-MOD v4.1.5 game.dll is kept once as game.dll.iw3sp_mod-4.1.5.
#   COD4COOP_DIRS="/d/coop-test/cod4-a /d/coop-test/cod4-b" sh tools/qa/deploy.sh
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
DLL="$REPO/build/bin/Release/game.dll"
[ -f "$DLL" ] || { echo "no $DLL: build first"; exit 1; }
for d in ${COD4COOP_DIRS:-/d/coop-test/cod4-a /d/coop-test/cod4-b}; do
	# only a test copy: IW3SP-MOD's exe and no SteamStub iw3sp.exe
	if [ ! -f "$d/iw3sp_mod.exe" ] || [ -f "$d/iw3sp.exe" ]; then echo "skipping $d: not a test copy"; continue; fi
	[ -f "$d/game.dll.iw3sp_mod-4.1.5" ] || cp "$d/game.dll" "$d/game.dll.iw3sp_mod-4.1.5"
	cp "$DLL" "$d/game.dll" && echo "deployed to $d"
	# the menus folder is replaced whole, so a menu file the mod no longer has does not stay behind
	rm -rf "$d/cod4coop/ui_raw"
	mkdir -p "$d/cod4coop" && rm -rf "$d/cod4coop/patches"
	cp -r "$REPO/cod4coop/scripts" "$REPO/cod4coop/fonts" "$REPO/cod4coop/ui_raw" "$REPO/cod4coop/patches" "$d/cod4coop/" && echo "scripts, patches, fonts and menus to $d"
	cp "$REPO/cod4coop/cod4coop-firewall.ps1" "$d/cod4coop/" && echo "firewall script to $d"
done
