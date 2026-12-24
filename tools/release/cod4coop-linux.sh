#!/bin/sh
# Call of Duty 4: Modern Warfare Enhanced on Linux and Steam Deck (the game runs in Steam's Proton).
#
#   sh cod4coop-linux.sh                install the mod, or update it, and show the one line Steam needs
#   sh cod4coop-linux.sh --uninstall    take the mod out again (your settings, saves and logs stay)
#
#   --game <folder>   the folder with iw3sp.exe, when the script does not find it
#   --zip <archive>   install this -full archive instead of the newest release
#
# What it does: finds the game in your Steam libraries, downloads the newest release from GitHub, checks its SHA-256 and copies its files next to
# iw3sp.exe (no file of the game itself is replaced). The mod's program is iw3sp_mod.exe, so Steam has to start that one: put the line the script shows
# into the game's launch options once. It needs no root and changes nothing outside the game's folder.
set -eu

REPO=stxlvn/cod4_enhanced
APP=7940
OPTION='bash -c '\''exec "${@/iw3sp.exe/iw3sp_mod.exe}"'\'' _ %command%'

case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in ru*) RU=1 ;; *) RU= ;; esac
say() { if [ -n "$RU" ]; then printf '%s\n' "$2"; else printf '%s\n' "$1"; fi; }
die() { say "ERROR: $1" "ОШИБКА: $2" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

MODE=install GAME= ZIP=
while [ $# -gt 0 ]; do
	case "$1" in
	--uninstall) MODE=uninstall ;;
	--game) [ $# -ge 2 ] || die "--game needs a folder" "после --game нужна папка"; GAME=${2%/}; shift ;;
	--zip) [ $# -ge 2 ] || die "--zip needs a file" "после --zip нужен файл"; ZIP=$2; shift ;;
	-h | --help) sed -n '2,/^set -eu/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
	*) die "unknown option $1 (see --help)" "неизвестный ключ $1 (см. --help)" ;;
	esac
	shift
done
for tool in awk sed sha256sum mktemp; do
	have $tool || die "the program '$tool' is missing: install it and try again" "не хватает программы «$tool»: установите её и повторите"
done

TMP=$(mktemp -d)
trap 'rm -rf "${TMP:?}"' EXIT
trap 'exit 1' HUP INT TERM

# ---- the game

# every Steam library of this user: the package's, Flatpak's and Snap's Steam, and the libraries each of them lists (an SD card, a second disk)
libraries() {
	for root in "$HOME/.steam/steam" "$HOME/.steam/root" "$HOME/.local/share/Steam" "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam" \
		"$HOME/.var/app/com.valvesoftware.Steam/data/Steam" "$HOME/snap/steam/common/.local/share/Steam"; do
		[ -d "$root/steamapps" ] || continue
		printf '%s\n' "$root"
		[ -f "$root/steamapps/libraryfolders.vdf" ] || continue
		sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' "$root/steamapps/libraryfolders.vdf"
	done
}

if [ -z "$GAME" ]; then
	libraries > "$TMP/libraries"
	while IFS= read -r lib; do
		manifest=$lib/steamapps/appmanifest_$APP.acf
		[ -f "$manifest" ] || continue
		dir=$(sed -n 's/^[[:space:]]*"installdir"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' "$manifest" | head -n 1)
		if [ -n "$dir" ] && [ -f "$lib/steamapps/common/$dir/iw3sp.exe" ]; then
			GAME=$lib/steamapps/common/$dir
			break
		fi
	done < "$TMP/libraries"
	[ -n "$GAME" ] || die "Call of Duty 4: Modern Warfare (2007) was not found in your Steam libraries: install it, or give its folder with --game" \
		"Call of Duty 4: Modern Warfare (2007) не найдена в библиотеках Steam: установите её или укажите папку ключом --game"
fi
[ -f "$GAME/iw3sp.exe" ] || die "there is no iw3sp.exe in $GAME" "в папке $GAME нет iw3sp.exe"
say "The game: $GAME" "Игра: $GAME"

# is the mod's program running? (its files would be replaced under it)
running() {
	for p in /proc/[0-9]*/cmdline; do
		# (the program's own name, the first word: not another program that has it in its arguments)
		case "$(tr '\0' '\n' < "$p" 2>/dev/null | head -n 1)" in *[iI][wW]3[sS][pP]_[mM][oO][dD].[eE][xX][eE]) return 0 ;; esac
	done
	return 1
}
if running; then
	die "the game is running: quit it and try again" "игра запущена: закройте её и повторите"
fi

# "<sha256> <path>" for each file of the mod in a release's manifest (cod4coop/release.txt)
manifest() { sed 's/\r$//' "$1" | awk 'length($1) == 64 && $1 !~ /[^0-9a-f]/ { print }'; }
sum() { sha256sum < "$1" | cut -d ' ' -f 1; }
# removes a file the release brought, unless it was changed since (never a path that leaves the game's folder)
drop() {
	hash=$1 path=$2
	case "/$path/" in */../* | // | //*) return 0 ;; esac
	if [ -f "${GAME:?}/${path:?}" ] && [ "$(sum "${GAME:?}/${path:?}")" = "$hash" ]; then rm -f "${GAME:?}/${path:?}"; fi
}
drop_list() { # drop_list <manifest> [folder of a newer release: its files stay]
	manifest "$1" > "$TMP/old"
	while read -r was file; do
		[ -n "${2:-}" ] && [ -f "$2/$file" ] || drop "$was" "$file"
	done < "$TMP/old"
}

if [ "$MODE" = uninstall ]; then
	[ -f "$GAME/cod4coop/release.txt" ] || die "cod4coop/release.txt is not there: delete game.dll and the cod4coop folder by hand" \
		"нет файла cod4coop/release.txt: удалите game.dll и папку cod4coop вручную"
	drop_list "$GAME/cod4coop/release.txt"
	rm -f "${GAME:?}/cod4coop/release.txt"
	find "${GAME:?}/cod4coop" -depth -type d -empty -exec rmdir {} \; 2>/dev/null || true
	if [ -f "$GAME/game.dll" ]; then
		say "game.dll is not the release's: it was left in place." "game.dll не из релиза: файл оставлен на месте."
	fi
	say "The mod is out. Take its line out of the game's launch options in Steam: the plain game starts again." \
		"Мод удалён. Уберите его строку из параметров запуска игры в Steam: снова запустится обычная игра."
	if [ -f "$GAME/game.dll.iw3sp_mod-4.1.5" ] && [ ! -f "$GAME/game.dll" ]; then
		say "IW3SP-MOD is still there. To play it without this mod, rename game.dll.iw3sp_mod-4.1.5 to game.dll and keep the line." \
			"IW3SP-MOD остался. Чтобы играть в него без этого мода, переименуйте game.dll.iw3sp_mod-4.1.5 в game.dll и оставьте строку."
	fi
	if [ -d "$GAME/cod4coop" ]; then
		say "Your logs and other files of your own are still in $GAME/cod4coop: delete the folder if you do not want them." \
			"Ваши логи и другие ваши файлы остались в $GAME/cod4coop: удалите папку, если они не нужны."
	fi
	exit 0
fi

fetch() { # fetch <address> <file>
	if have curl; then
		curl -fsSL --proto '=https' -A cod4coop-linux -o "$2" "$1"
	elif have wget; then
		wget -q --https-only -U cod4coop-linux -O "$2" "$1"
	else
		die "neither curl nor wget is installed" "не установлены ни curl, ни wget"
	fi
}
# asks GitHub for the newest release: sets tag, name (its full archive) and want (the archive's SHA-256)
newest() {
	tag= want=
	if fetch "https://api.github.com/repos/$REPO/releases/latest" "$TMP/release.json" 2>/dev/null; then
		# (the answer comes in one line or in many: one "key":"value" a line first)
		tr ',{}' '\n\n\n' < "$TMP/release.json" | sed 's/^[[:space:]]*//; s/^\("[a-z_]*"\)[[:space:]]*:[[:space:]]*/\1:/' > "$TMP/release.txt"
		tag=$(sed -n 's/^"tag_name":"\([A-Za-z0-9._-]*\)".*/\1/p' "$TMP/release.txt" | head -n 1)
		name=cod4_enhanced-${tag#v}-full.zip
		want=$(awk -v name="$name" '
			/^"name":/ { on = $0 == "\"name\":\"" name "\"" }
			on && /^"digest":"sha256:/ { sub(/.*sha256:/, ""); sub(/".*/, ""); print; exit }' "$TMP/release.txt")
	fi
	[ -z "$tag" ] || return 0
	# that service answers 60 times an hour for one address, which many players may share (a provider's, a VPN's): then the release's own page, which has the same
	fetch "https://github.com/$REPO/releases/latest" "$TMP/page" || return 1
	tag=$(tr '"' '\n' < "$TMP/page" | sed -n 's|.*/releases/expanded_assets/\([A-Za-z0-9._-]*\)$|\1|p' | head -n 1)
	[ -n "$tag" ] || return 1
	name=cod4_enhanced-${tag#v}-full.zip
	fetch "https://github.com/$REPO/releases/expanded_assets/$tag" "$TMP/page" || return 1
	want=$(tr '"<>' '\n\n\n' < "$TMP/page" | awk -v path="/releases/download/$tag/$name" '
		/\/releases\/download\// { on = substr($0, length($0) - length(path) + 1) == path }
		on && match($0, /sha256:[0-9a-f]+/) { print substr($0, RSTART + 7, RLENGTH - 7); exit }')
}
if [ -z "$ZIP" ]; then
	newest || die "GitHub does not answer: check the network, or give a downloaded archive with --zip" "GitHub не отвечает: проверьте сеть или укажите скачанный архив ключом --zip"
	[ ${#want} -eq 64 ] || die "the release $tag has no archive $name with a checksum" "в релизе $tag нет архива $name с контрольной суммой"
	say "Downloading $name ..." "Скачиваю $name ..."
	ZIP=$TMP/$name
	fetch "https://github.com/$REPO/releases/download/$tag/$name" "$ZIP" || die "the download failed" "скачать не удалось"
	[ "$(sum "$ZIP")" = "$want" ] || die "the archive's SHA-256 is not the one GitHub gives: nothing was installed" \
		"SHA-256 архива не совпадает с указанной на GitHub: ничего не установлено"
	say "SHA-256 is right: $want" "SHA-256 совпадает: $want"
fi
[ -f "$ZIP" ] || die "there is no file $ZIP" "нет файла $ZIP"

mkdir "$TMP/new"
if have unzip; then
	unzip -q "$ZIP" -d "$TMP/new"
elif have python3; then
	python3 -I -m zipfile -e "$ZIP" "$TMP/new"
elif have bsdtar; then
	bsdtar -xf "$ZIP" -C "$TMP/new"
else
	die "unzip is missing: install it and try again" "не хватает unzip: установите и повторите"
fi
[ -f "$TMP/new/game.dll" ] && [ -f "$TMP/new/cod4coop/release.txt" ] || die "this is not an archive of the mod" "это не архив мода"
if [ ! -f "$TMP/new/iw3sp_mod.exe" ] && [ ! -f "$GAME/iw3sp_mod.exe" ]; then
	die "this archive is without IW3SP-MOD, and the game's folder has no iw3sp_mod.exe: take the archive that ends in -full.zip" \
		"в этом архиве нет IW3SP-MOD, а в папке игры нет iw3sp_mod.exe: возьмите архив с окончанием -full.zip"
fi
manifest "$TMP/new/cod4coop/release.txt" > "$TMP/list"
[ -s "$TMP/list" ] || die "the archive is damaged: its list of files is empty" "архив повреждён: пустой список файлов"
while read -r was file; do
	[ -f "$TMP/new/$file" ] && [ "$(sum "$TMP/new/$file")" = "$was" ] || die "the archive is damaged: $file" "архив повреждён: $file"
done < "$TMP/list"

# a file only the old release had goes (an old script left in cod4coop/scripts would still be used)
if [ -f "$GAME/cod4coop/release.txt" ]; then
	drop_list "$GAME/cod4coop/release.txt" "$TMP/new"
elif [ -f "$GAME/game.dll" ] && [ ! -d "$GAME/cod4coop" ] && [ ! -f "$GAME/game.dll.iw3sp_mod-4.1.5" ]; then
	mv "$GAME/game.dll" "$GAME/game.dll.before-cod4coop" # (another IW3SP-MOD's)
	say "Another game.dll was there: it is now game.dll.before-cod4coop." "Там была другая game.dll: теперь это game.dll.before-cod4coop."
fi
cp -R "$TMP/new/." "$GAME/"
version=$(sed -n '1s/^cod4_enhanced \([^[:space:]]*\).*/\1/p' "$GAME/cod4coop/release.txt")
say "Installed: Call of Duty 4: Modern Warfare Enhanced $version" "Установлено: Call of Duty 4: Modern Warfare Enhanced $version"
say "One step is left, once. In Steam: the game's Properties > General > Launch Options, put in this line:" \
	"Остался один шаг, он нужен один раз. В Steam: Свойства игры > Общие > Параметры запуска, вставьте строку:"
printf '\n    %s\n\n' "$OPTION"
say "Then start the game from Steam (single player). If Steam offers no Proton for it: Properties > Compatibility." \
	"Затем запускайте игру из Steam (одиночная игра). Если Steam не предлагает для неё Proton: Свойства > Совместимость."
