#!/bin/sh
# Prints the folder holding dxwrapper.dll and its License.txt (the game's Direct3D 9 through dxwrapper: src/Components/Modules/Coop/
# CoopDxWrapper.cpp), after checking them against the pinned hashes.
#   sh tools/dxwrapper.sh        -> build/dxwrapper/<version> (dxwrapper.dll, License.txt)
# The files come from the official release archive of dxwrapper (Elisha Riedlinger, zlib-style license), downloaded once into build/
# (or copied from $DXWRAPPER_ZIP_DIR, a folder holding the zip) and checked by SHA-256: the archive's hash as the release page
# publishes it, and the DLL's own. Nothing that does not match is used.
# Release: https://github.com/elishacloud/dxwrapper/releases/tag/v1.9.8700.25 (dx9.games.zip: dxwrapper.dll, a d3d9.dll stub, an ini;
# the mod takes the DLL and the license only and loads the DLL itself).
set -e
cd "$(dirname "$0")/.."
VER=1.9.8700.25
ZIP=dx9.games.zip
ZIP_SHA=4680618ac5563d2c4042e344402eae76a55192634a3746e8fd672789089067e1
DLL_SHA=23a2889e0785a02f17f1ee764254bf22b937fc5bdc6ed6374201a9f50cc7b43d
LIC_SHA=8a586c8e0299cb3b141d589d9e933f58a5abb781e6c8775793ff21872ffee31c
OUT=build/dxwrapper/$VER
if [ ! -f "$OUT/dxwrapper.dll" ] || [ "$(sha256sum "$OUT/dxwrapper.dll" | cut -d' ' -f1)" != "$DLL_SHA" ] ||
	[ ! -f "$OUT/License.txt" ] || [ "$(sha256sum "$OUT/License.txt" | cut -d' ' -f1)" != "$LIC_SHA" ]; then
	rm -rf "$OUT"
	mkdir -p "$OUT"
	if [ -n "${DXWRAPPER_ZIP_DIR:-}" ] && [ -f "$DXWRAPPER_ZIP_DIR/$ZIP" ]; then
		cp "$DXWRAPPER_ZIP_DIR/$ZIP" "$OUT/$ZIP"
	else
		curl -fsSL -o "$OUT/$ZIP" "https://github.com/elishacloud/dxwrapper/releases/download/v$VER/$ZIP"
	fi
	echo "$ZIP_SHA  $OUT/$ZIP" | sha256sum -c - >&2
	python -I -c "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); [open(sys.argv[2] + '/' + n, 'wb').write(z.read(n)) for n in ('dxwrapper.dll', 'License.txt')]" "$OUT/$ZIP" "$OUT"
	rm -f "$OUT/$ZIP"
	echo "$DLL_SHA  $OUT/dxwrapper.dll" | sha256sum -c - >&2
	echo "$LIC_SHA  $OUT/License.txt" | sha256sum -c - >&2
fi
echo "$OUT"
