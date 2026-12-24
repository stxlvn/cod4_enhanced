#!/bin/sh
# Tests of the Linux install script (tools/release/cod4coop-linux.sh) on made-up Steam libraries: no game, no Proton, no network.
#   sh tools/qa/test_linux_install.sh          (a few seconds; Linux, or Git Bash on Windows)
#   COD4COOP_TEST_NET=1 sh tools/qa/...        also installs the newest release from GitHub into a made-up library
set -eu
cd "$(dirname "$0")/../.."
SCRIPT=$PWD/tools/release/cod4coop-linux.sh
T=$(mktemp -d)
trap 'rm -rf "${T:?}"' EXIT
FAILS=0
ok() { if [ "$1" = 0 ]; then echo "PASS: $2"; else echo "FAIL: $2"; FAILS=$((FAILS + 1)); fi; }
check() { what=$1; shift; if "$@"; then ok 0 "$what"; else ok 1 "$what"; fi; }
no() { if "$@"; then return 1; else return 0; fi; }
unset LC_ALL LC_MESSAGES; export LANG=C
PY=$(command -v python3 || command -v python)
native() { cygpath -m "$1" 2>/dev/null || printf '%s' "$1"; }

archive() { # archive <version> <folder> <extra script or nothing> [full]: made-up files with a manifest as make_release.py writes it
	mkdir -p "$2/cod4coop/scripts/maps"
	echo "dll $1" > "$2/game.dll"; echo "script $1" > "$2/cod4coop/scripts/maps/_coop.gsc"
	[ -z "$3" ] || echo "only here" > "$2/cod4coop/scripts/maps/$3"
	{
		echo "cod4_enhanced $1 abcdef0"
		( cd "$2" && find . -type f | sed 's/^\.\///' | while read -r f; do printf '%s %s\n' "$(sha256sum < "$f" | cut -d ' ' -f 1)" "$f"; done )
	} > "$T/release.txt"
	mv "$T/release.txt" "$2/cod4coop/release.txt"
	if [ "${4:-}" = full ]; then
		mkdir -p "$2/iw3sp_data/zone"
		echo "exe" > "$2/iw3sp_mod.exe"; echo "their dll" > "$2/game.dll.iw3sp_mod-4.1.5"; echo "zone" > "$2/iw3sp_data/zone/mod.ff"
	fi
	pack "$2" "$2.zip"
}
pack() { "$PY" -I -c 'import os, sys, zipfile
root = sys.argv[1]
with zipfile.ZipFile(sys.argv[2], "w") as z:
    for d, _, files in os.walk(root):
        for f in files:
            p = os.path.join(d, f)
            z.write(p, os.path.relpath(p, root).replace(os.sep, "/"))' "$(native "$1")" "$(native "$2")"; }
steam() { # steam <home> <root of steam> <library>: a library listed in libraryfolders.vdf
	mkdir -p "$1/$2/steamapps" "$3/steamapps/common/Call of Duty 4/main"
	printf '"libraryfolders"\n{\n\t"0"\n\t{\n\t\t"path"\t\t"%s"\n\t}\n\t"1"\n\t{\n\t\t"path"\t\t"%s"\n\t}\n}\n' "$1/$2" "$3" > "$1/$2/steamapps/libraryfolders.vdf"
	printf '"AppState"\n{\n\t"appid"\t\t"7940"\n\t"installdir"\t\t"Call of Duty 4"\n}\n' > "$3/steamapps/appmanifest_7940.acf"
	GAME="$3/steamapps/common/Call of Duty 4"
	echo "the game" > "$GAME/iw3sp.exe"
}
run() { home=$1; shift; HOME=$home sh "$SCRIPT" "$@" > "$T/out" 2>&1; }

archive 9.0.0 "$T/new" "" full; archive 8.0.0 "$T/old" gone.gsc full; archive 9.0.0 "$T/bare" ""

echo "== Steam's own package, the library on another disk"
H=$T/h1; steam "$H" .local/share/Steam "$T/sd card"
run "$H" --zip "$T/old.zip" || cat "$T/out"
check "the game is found through libraryfolders.vdf" grep -q "The game: $GAME" "$T/out"
check "the mod's files are there" cmp -s "$T/old/game.dll" "$GAME/game.dll"
check "IW3SP-MOD's files are there" test -f "$GAME/iw3sp_mod.exe" -a -f "$GAME/iw3sp_data/zone/mod.ff"
check "the game's own exe is as it was" test "$(cat "$GAME/iw3sp.exe")" = "the game"
check "the line for Steam is shown" grep -q 'iw3sp_mod.exe}"' "$T/out"
line=$(sed -n 's/^    \(bash -c .*\) %command%$/\1/p' "$T/out")
printf '#!/bin/sh\nprintf "[%%s]" "$@"\n' > "$T/proton"
got=$(eval "$line" sh '"$T/proton"' waitforexitandrun '"$GAME/iw3sp.exe"' +set a '"b c"')
check "the line starts iw3sp_mod.exe and leaves the other words alone" test "$got" = "[waitforexitandrun][$GAME/iw3sp_mod.exe][+set][a][b c]"
got=$(eval "$line" sh '"$T/proton"' waitforexitandrun '"$GAME/iw3mp.exe"')
check "the multiplayer is started as before" test "$got" = "[waitforexitandrun][$GAME/iw3mp.exe]"
echo "mine" > "$GAME/cod4coop/coop.log"; echo "changed" > "$GAME/cod4coop/scripts/maps/kept.gsc"
run "$H" --zip "$T/new.zip" || cat "$T/out"
check "an update: the new files" cmp -s "$T/new/game.dll" "$GAME/game.dll"
check "an update: a file only the old release had is gone" no test -e "$GAME/cod4coop/scripts/maps/gone.gsc"
check "an update: the log and the player's own files stay" test "$(cat "$GAME/cod4coop/coop.log" "$GAME/cod4coop/scripts/maps/kept.gsc" | tr '\n' ' ')" = "mine changed "
run "$H" --zip "$T/bare.zip" || cat "$T/out"
check "the archive without IW3SP-MOD updates a folder that has it" test -f "$GAME/iw3sp_mod.exe" -a -f "$GAME/game.dll"
run "$H" --uninstall || cat "$T/out"
check "uninstall: game.dll and the scripts are gone" no test -e "$GAME/game.dll" -o -e "$GAME/cod4coop/scripts/maps/_coop.gsc"
check "uninstall: the log and the player's own files stay" test -f "$GAME/cod4coop/coop.log" -a -f "$GAME/cod4coop/scripts/maps/kept.gsc"
check "uninstall: the game stays" test -f "$GAME/iw3sp.exe" -a -d "$GAME/main"

echo "== a manifest that points out of the game's folder"
run "$H" --zip "$T/old.zip" || cat "$T/out"
echo "outside" > "$T/sd card/steamapps/outside.txt"
{ cat "$GAME/cod4coop/release.txt"; echo "$(sha256sum < "$T/sd card/steamapps/outside.txt" | cut -d ' ' -f 1) ../../outside.txt"; } > "$T/release.txt"
mv "$T/release.txt" "$GAME/cod4coop/release.txt"
run "$H" --uninstall || cat "$T/out"
check "a file outside is not touched" test -f "$T/sd card/steamapps/outside.txt"

echo "== Flatpak's Steam; another IW3SP-MOD's game.dll in the folder"
H=$T/h2; steam "$H" .var/app/com.valvesoftware.Steam/.local/share/Steam "$H/.var/app/com.valvesoftware.Steam/.local/share/Steam"
echo "other dll" > "$GAME/game.dll"
run "$H" --zip "$T/new.zip" || cat "$T/out"
check "installed" test -f "$GAME/cod4coop/release.txt"
check "the other game.dll is kept" test "$(cat "$GAME/game.dll.before-cod4coop")" = "other dll"

echo "== refusals"
mkdir -p "$T/h4"; check "no game: an error" no run "$T/h4" --zip "$T/new.zip"; check "... that says so" grep -q "was not found" "$T/out"
H=$T/h3; steam "$H" .steam/steam "$H/.steam/steam"
check "the archive without IW3SP-MOD in a folder without it: an error" no run "$H" --zip "$T/bare.zip"; check "... that names the right one" grep -q -e "-full.zip" "$T/out"
cp -R "$T/new" "$T/bad"; echo "damaged" > "$T/bad/game.dll"; pack "$T/bad" "$T/bad.zip"
check "a damaged archive: an error" no run "$H" --zip "$T/bad.zip"; check "... and nothing is copied" no test -e "$GAME/game.dll"
( LANG=ru_RU.UTF-8; run "$T/h4" --zip "$T/new.zip" || true ); check "a Russian system gets Russian messages" grep -q "не найдена" "$T/out"

if [ "${COD4COOP_TEST_NET:-0}" = 1 ]; then
	echo "== the newest release from GitHub"
	mkdir "$T/limit" "$T/down" # two stand-ins for curl: GitHub's API refuses (60 questions an hour for one address), and no answer at all
	printf '#!/bin/sh\ncase "$*" in *api.github.com*) echo "asked" >> "%s"; exit 22 ;; esac\nexec "%s" "$@"\n' "$T/refused" "$(command -v curl)" > "$T/limit/curl"
	printf '#!/bin/sh\nexit 6\n' > "$T/down/curl"; chmod +x "$T/limit/curl" "$T/down/curl"
	newest() { # newest <name> <folder put before PATH>
		H=$T/net$1; steam "$H" .local/share/Steam "$H/.local/share/Steam"
		( PATH=$2:$PATH; run "$H" ) || return 1
		sed 's/^/   /' "$T/out" | grep -i "downloading\|sha-256\|installed"
		test -f "$GAME/cod4coop/release.txt" -a -f "$GAME/iw3sp_mod.exe"
	}
	check "installed, SHA-256 checked" newest api /nowhere
	check "the API refuses: installed from the release's page, SHA-256 checked" newest page "$T/limit"
	check "... and the API was asked first" test -s "$T/refused"
	check "no network: an error" no newest none "$T/down"; check "... that says so" grep -q "GitHub does not answer" "$T/out"
fi
if [ "$FAILS" = 0 ]; then echo "RESULT: PASS"; else echo "RESULT: FAIL ($FAILS)"; exit 1; fi
