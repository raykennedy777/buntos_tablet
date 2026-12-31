#!/bin/bash
# install.sh install <foot.svg> | undo: put the larger icon over the one of Debian's foot, for all users. Needs root, restarts nothing.
# Local diversions keep it through an update of foot. A buntos-foot with the same icon takes them over (its preinst).
set -euo pipefail
I=/usr/share/icons/hicolor
svg=$I/scalable/apps/foot.svg
png=$I/48x48/apps/foot.png # Goes aside with nothing in its place: at a scale of 100 % GTK takes it before the SVG
owner() { dpkg-divert --listpackage "$1"; }
case ${1:-} in
install)
	[ -s "${2:?foot.svg}" ]
	for f in $svg $png; do
		case $(owner $f) in
		"") dpkg-divert --quiet --local --rename --divert $f.dpkg-dist --add $f ;;
		LOCAL) ;;
		*) echo "$f belongs to a package already: $(owner $f)"; exit 1 ;;
		esac
	done
	install -m 0644 "$2" $svg ;;
undo)
	[ "$(owner $svg)" = LOCAL ] || { echo "not put in by this script: owner '$(owner $svg)'"; exit 1; }
	rm -f $svg
	for f in $svg $png; do dpkg-divert --quiet --local --rename --remove $f; done ;;
*) sed -n 2,3p "$0"; exit 2 ;;
esac
touch $I
gtk-update-icon-cache --quiet --force $I
ls -l $I/scalable/apps/foot.svg* $I/48x48/apps/foot.png* 2>/dev/null || true
