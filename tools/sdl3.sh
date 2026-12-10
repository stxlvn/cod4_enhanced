#!/bin/sh
# Prints the path of SDL3.dll (the gamepads that are not Xbox pads: src/Components/Modules/Coop/CoopPads.cpp), after checking it
# against the pinned hashes.
#   sh tools/sdl3.sh        -> build/sdl3/<version>/x86/SDL3.dll (and LICENSE.txt next to it)
# The DLL comes from the official release archive of SDL (zlib license), downloaded once into build/ (or copied from $SDL3_ZIP_DIR,
# a folder holding the zip) and checked by SHA-256: the archive's hash as the release page publishes it, and the DLL's own. Nothing
# that does not match is used. Release: https://github.com/libsdl-org/SDL/releases/tag/release-3.4.20
set -e
cd "$(dirname "$0")/.."
VER=3.4.20
ZIP=SDL3-$VER-win32-x86.zip
ZIP_SHA=f6fbf5afa42195a01b1da8adf25567377d0e212f4b2b6770923903eb3feea254
DLL_SHA=6d7e653aa9c762ceda4fffc054a504dcce273e016eb9f1fe079b6409a058a9f7
LIC_SHA=1c040b8271b37e5076359f8fd54240e371114112924d2df81ef87c7d6a1dfdfd
OUT=build/sdl3/$VER/x86
if [ ! -f "$OUT/SDL3.dll" ] || [ "$(sha256sum "$OUT/SDL3.dll" | cut -d' ' -f1)" != "$DLL_SHA" ] ||
	[ ! -f "$OUT/LICENSE.txt" ] || [ "$(sha256sum "$OUT/LICENSE.txt" | cut -d' ' -f1)" != "$LIC_SHA" ]; then
	rm -rf "$OUT"
	mkdir -p "$OUT"
	if [ -n "${SDL3_ZIP_DIR:-}" ] && [ -f "$SDL3_ZIP_DIR/$ZIP" ]; then
		cp "$SDL3_ZIP_DIR/$ZIP" "$OUT/$ZIP"
	else
		curl -fsSL -o "$OUT/$ZIP" "https://github.com/libsdl-org/SDL/releases/download/release-$VER/$ZIP"
	fi
	echo "$ZIP_SHA  $OUT/$ZIP" | sha256sum -c - >&2
	python -I -c "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); [open(sys.argv[2] + '/' + n, 'wb').write(z.read(n)) for n in ('SDL3.dll', 'LICENSE.txt')]" "$OUT/$ZIP" "$OUT"
	rm -f "$OUT/$ZIP"
	echo "$DLL_SHA  $OUT/SDL3.dll" | sha256sum -c - >&2
	echo "$LIC_SHA  $OUT/LICENSE.txt" | sha256sum -c - >&2
fi
echo "$OUT/SDL3.dll"
