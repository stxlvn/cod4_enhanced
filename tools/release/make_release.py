"""Build the CoD4 Enhanced archives (mod only, and full with IW3SP-MOD 4.1.5) from the built mod.

    python -I tools/release/make_release.py <version> <commit> --iw3sp <iw3sp_mod_v4.1.5.zip> [--out dist]

Needs build/bin/Release/game.dll (see the README) and the official IW3SP-MOD v4.1.5 release zip
(https://gitea.com/JerryALT/iw3sp_mod/releases/download/v4.1.5/iw3sp_mod_v4.1.5.zip, checked by SHA-256 here).
Writes, each with a <name>.sha256 file next to it:
- <out>/cod4_enhanced-<version>.zip: game.dll, cod4coop/{scripts,patches,fonts,ui_raw,localizedstrings}, cod4coop/looks/catalog.txt, cod4coop/splash.bmp, cod4coop/logo-enhanced.tga, cod4coop/cod4coop-firewall.ps1 (the
  host's Windows Firewall check runs it), cod4coop/cod4coop-linux.sh, cod4coop/dxwrapper/{dxwrapper.dll,
  License.txt} (sh tools/dxwrapper.sh puts them in build/dxwrapper first), cod4coop/{SDL3.dll,SDL3-LICENSE.txt} (sh
  tools/sdl3.sh), cod4coop/steam_api.dll (sh tools/steam_api.sh), cod4coop/release.txt (the manifest the in-game updater reads), README.txt, LICENSE;
- <out>/cod4_enhanced-<version>-full.zip: the IW3SP-MOD zip's files byte for byte, its game.dll as
  game.dll.iw3sp_mod-4.1.5, then this mod's files, README_cod4_enhanced.txt and LICENSE_cod4_enhanced.txt.
README text: tools/release/README.txt with {VERSION}, {COMMIT}, {NOTE}, {INSTALL_EN}, {INSTALL_RU}. A version that starts
with "nightly" gets the test-build warning as {NOTE}. Every file put in is scanned for the Windows user name of the PC that
builds it (none may be in an archive). No game files go in.
"""
import argparse
import hashlib
import os
import sys
import zipfile

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
IW3SP_SHA = "94f07553b3b2b037dc424aa6bd439ca098a4bce833111a29ce06d3ae02774ec7"

INSTALL_MOD_EN = ("2. Install IW3SP-MOD 4.1.5 (https://gitea.com/JerryALT/iw3sp_mod/releases) into the game folder.\n"
                  "3. Copy everything from this archive into the game folder (it replaces IW3SP-MOD's game.dll).")
INSTALL_MOD_RU = ("2. Установить в папку игры IW3SP-MOD 4.1.5 (https://gitea.com/JerryALT/iw3sp_mod/releases).\n"
                  "3. Скопировать всё из этого архива в папку игры (заменит game.dll IW3SP-MOD).")
INSTALL_FULL_EN = ("2. Copy everything from this archive into the game folder (where iw3sp.exe is).\n"
                   "   The archive already holds IW3SP-MOD 4.1.5 (https://gitea.com/JerryALT/iw3sp_mod/releases, the files of its\n"
                   "   official release unchanged), with its game.dll replaced by this mod's; IW3SP-MOD's own is game.dll.iw3sp_mod-4.1.5\n"
                   "   (rename it back to game.dll to play plain IW3SP-MOD).")
INSTALL_FULL_RU = ("2. Скопировать всё из этого архива в папку игры (где iw3sp.exe).\n"
                   "   В архиве уже есть IW3SP-MOD 4.1.5 (https://gitea.com/JerryALT/iw3sp_mod/releases, файлы его официального релиза\n"
                   "   без изменений), только его game.dll заменён на game.dll этого мода; родной лежит как game.dll.iw3sp_mod-4.1.5\n"
                   "   (переименовать обратно в game.dll, чтобы играть в чистый IW3SP-MOD).")
NOTE_NIGHTLY = ("NIGHTLY BUILD: an automatic build of the newest code, tested only by compiling it. Back up your game folder's\n"
                "game.dll and cod4coop folder before you copy it in. Builds for testing: https://github.com/stxlvn/cod4_enhanced/releases\n"
                "НОЧНАЯ СБОРКА: собрана автоматически из свежего кода и проверена только компиляцией. Перед установкой сохраните\n"
                "game.dll и папку cod4coop из папки игры.\n\n")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


DXWRAPPER_DIR = os.path.join(REPO, "build", "dxwrapper", "1.9.8700.25")  # tools/dxwrapper.sh (pinned by SHA-256)
SDL3_DIR = os.path.join(REPO, "build", "sdl3", "3.4.20", "x86")  # tools/sdl3.sh (pinned by SHA-256)
STEAM_API_DIR = os.path.join(REPO, "build", "steam_api", "2025.164.1", "x86")  # tools/steam_api.sh (pinned by SHA-256)


def mod_files():
    out = [("game.dll", os.path.join(REPO, "build", "bin", "Release", "game.dll"))]
    # dxwrapper (zlib-style license, its License.txt next to it): the official release's DLL, loaded by the mod
    for n in ("dxwrapper.dll", "License.txt"):
        full = os.path.join(DXWRAPPER_DIR, n)
        if not os.path.isfile(full):
            sys.exit("no " + full + ": run sh tools/dxwrapper.sh first")
        out.append(("cod4coop/dxwrapper/" + n, full))
    # SDL 3 (zlib license): the gamepads that are not Xbox pads
    for n, to in (("SDL3.dll", "SDL3.dll"), ("LICENSE.txt", "SDL3-LICENSE.txt")):
        full = os.path.join(SDL3_DIR, n)
        if not os.path.isfile(full):
            sys.exit("no " + full + ": run sh tools/sdl3.sh first")
        out.append(("cod4coop/" + to, full))
    # Valve's steam_api.dll (the Steamworks SDK's redistributable, unchanged): co-op with a Steam friend through Steam
    # (src/Components/Modules/Coop/CoopSteam.cpp loads it when a co-op menu is used; without it the mod plays by address only)
    full = os.path.join(STEAM_API_DIR, "steam_api.dll")
    if not os.path.isfile(full):
        sys.exit("no " + full + ": run sh tools/steam_api.sh first")
    out.append(("cod4coop/steam_api.dll", full))
    out.append(("cod4coop/cod4coop-firewall.ps1", os.path.join(REPO, "cod4coop", "cod4coop-firewall.ps1")))
    # installs, updates and removes the mod in Steam's copy of the game on Linux and the Steam Deck
    out.append(("cod4coop/cod4coop-linux.sh", os.path.join(REPO, "tools", "release", "cod4coop-linux.sh")))
    # the picture shown while the game starts (drawn by tools/splash/make_splash.py)
    out.append(("cod4coop/splash.bmp", os.path.join(REPO, "cod4coop", "splash.bmp")))
    # ENHANCED as the third line of the main menu's logo (drawn by tools/logo/make_logo_word.py; CoopLogo.cpp)
    out.append(("cod4coop/logo-enhanced.tga", os.path.join(REPO, "cod4coop", "logo-enhanced.tga")))
    # the looks add-on's catalog: names only (each model's own zone is built on the player's PC from his own game files)
    out.append(("cod4coop/looks/catalog.txt", os.path.join(REPO, "cod4coop", "looks", "catalog.txt")))
    for sub in ("scripts", "patches", "fonts", "ui_raw", "localizedstrings"):
        base = os.path.join(REPO, "cod4coop", sub)
        for dirpath, dirnames, names in os.walk(base):
            dirnames.sort()
            for n in sorted(names):
                full = os.path.join(dirpath, n)
                rel = os.path.relpath(full, REPO).replace(os.sep, "/")
                out.append((rel, full))
    return out


def readme(version, commit, full):
    with open(os.path.join(REPO, "tools", "release", "README.txt"), encoding="utf-8") as f:
        text = f.read()
    text = text.replace("{VERSION}", version).replace("{COMMIT}", commit)
    text = text.replace("{NOTE}", NOTE_NIGHTLY if version.startswith("nightly") else "")
    text = text.replace("{INSTALL_EN}", INSTALL_FULL_EN if full else INSTALL_MOD_EN)
    text = text.replace("{INSTALL_RU}", INSTALL_FULL_RU if full else INSTALL_MOD_RU)
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8-sig")


def main():
    ap = argparse.ArgumentParser(description="Build the CoD4 Enhanced archives.")
    ap.add_argument("version")
    ap.add_argument("commit")
    ap.add_argument("--iw3sp", required=True, help="the official iw3sp_mod_v4.1.5.zip")
    ap.add_argument("--out", default=os.path.join(REPO, "dist"))
    a = ap.parse_args()
    for ch in a.version + a.commit:
        if not (ch.isalnum() or ch in "-_."):
            sys.exit("version and commit: letters, digits, - _ . only")

    user = os.environ.get("USERNAME", "").encode()
    with open(a.iw3sp, "rb") as f:
        blob = f.read()
    if sha256(blob) != IW3SP_SHA:
        sys.exit("IW3SP-MOD zip: SHA-256 differs from v4.1.5's, not used")
    with open(os.path.join(REPO, "LICENSE"), "rb") as f:
        licence = f.read()
    mods = []
    for name, path in mod_files():
        with open(path, "rb") as f:
            mods.append((name, f.read()))
    os.makedirs(a.out, exist_ok=True)
    # the manifest of the mod's files: the in-game updater (CoopUpdate.cpp) moves out what a newer release no longer has
    lines = ["cod4_enhanced %s %s" % (a.version, a.commit)] + ["%s %s" % (sha256(d), n) for n, d in mods]
    mods.append(("cod4coop/release.txt", ("\n".join(lines) + "\n").encode("ascii")))

    def write(name, entries):
        path = os.path.join(a.out, name)
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
            for entry, data in entries:
                if user and user.lower() in data.lower():
                    sys.exit("user name found in " + entry + ": not released")
                z.writestr(entry, data)
        with open(path, "rb") as f:
            digest = sha256(f.read())
        with open(path + ".sha256", "w", encoding="ascii", newline="\n") as f:
            f.write("%s  %s\n" % (digest, name))
        print("%s  %d bytes  %d files  SHA-256 %s" % (name, os.path.getsize(path), len(entries), digest))

    write("cod4_enhanced-%s.zip" % a.version,
          mods + [("README.txt", readme(a.version, a.commit, False)), ("LICENSE", licence)])
    base = []
    with zipfile.ZipFile(a.iw3sp) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            name = info.filename  # (the official zip holds the game folder's layout at its root)
            data = z.read(info)
            if name == "game.dll":
                name = "game.dll.iw3sp_mod-4.1.5"
            base.append((name, data))
    write("cod4_enhanced-%s-full.zip" % a.version,
          base + mods + [("README_cod4_enhanced.txt", readme(a.version, a.commit, True)),
                         ("LICENSE_cod4_enhanced.txt", licence)])


if __name__ == "__main__":
    main()
