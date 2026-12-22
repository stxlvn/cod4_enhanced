#!/bin/sh
# Prints the path of the 32-bit steam_api.dll the mod's Steam link loads (src/Components/Modules/Coop/CoopSteam.cpp: the file is
# looked for at <game dir>\cod4coop\steam_api.dll, and without it the mod plays by address only), after checking it against the
# pinned hashes. tools/release/make_release.py puts it into the mod's archives, unchanged.
#   sh tools/steam_api.sh        -> build/steam_api/<version>/x86/steam_api.dll
# The DLL is Valve's (the Steamworks SDK's redistributable), taken from the "Standalone" archive of a Steamworks.NET release, as
# the hub's playbook/networking-steam-spacewar.md does: downloaded once into build/ (or copied from $STEAM_API_ZIP_DIR, a folder
# holding the zip) and checked by SHA-256: the archive's hash as the release page publishes it, and the DLL's own. Nothing that
# does not match is used. Release: https://github.com/rlabrecque/Steamworks.NET/releases/tag/2025.164.1
# It is not copied into the test copies (local tools): a test run uses the stand-in inside the mod, never the Steam client.
set -e
cd "$(dirname "$0")/.."
VER=2025.164.1
ZIP=Steamworks.NET-Standalone_$VER.zip
ZIP_SHA=9412348cc404563be5a43a28347cfeda3c679ee044a14d87a507ed2d796a537d
DLL_SHA=fdafb7c65ec7d4182b42bf92cc8671c68e4dc547cc6e613899d2618a47eb65da
OUT=build/steam_api/$VER/x86
if [ ! -f "$OUT/steam_api.dll" ] || [ "$(sha256sum "$OUT/steam_api.dll" | cut -d' ' -f1)" != "$DLL_SHA" ]; then
	rm -rf "$OUT"
	mkdir -p "$OUT"
	if [ -n "${STEAM_API_ZIP_DIR:-}" ] && [ -f "$STEAM_API_ZIP_DIR/$ZIP" ]; then
		cp "$STEAM_API_ZIP_DIR/$ZIP" "$OUT/$ZIP"
	else
		curl -fsSL -o "$OUT/$ZIP" "https://github.com/rlabrecque/Steamworks.NET/releases/download/$VER/$ZIP"
	fi
	echo "$ZIP_SHA  $OUT/$ZIP" | sha256sum -c - >&2
	python -I -c "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); n = [x for x in z.namelist() if x.replace('\\\\', '/').endswith('Windows-x86/steam_api.dll')]; assert len(n) == 1, n; open(sys.argv[2] + '/steam_api.dll', 'wb').write(z.read(n[0]))" "$OUT/$ZIP" "$OUT"
	rm -f "$OUT/$ZIP"
	echo "$DLL_SHA  $OUT/steam_api.dll" | sha256sum -c - >&2
fi
echo "$OUT/steam_api.dll"
