#!/bin/bash
# Root, on the tablet. Puts the parts of the finished desktop that a program does not bring in system folders, so that each
# account has them, also one that is made later. No home folder changes.
#   install.sh system <source folder>   Counts from the next login, the Firefox part from its next start:
#     files-ready.service, Files stays loaded, saver-rate, videos open in mpv, window buttons of Firefox, hardware video
#     and the cameras in Helium (run this again after an update of Helium), the cameras in Firefox,
#     GNOME Camera without shutter sound, the camera of a standard account, and the session script with the
#     window buttons of Helium and Chromium and the automatic brightness
#   install.sh programs <folder>        bunt-comp, bunt-shell, bunt-settings and org.buntos.shell.gschema.xml, from the next login.
#     BASE in the folder has the checksums of the installed programs that they were built on. With other ones it stops,
#     because it would drop the work of somebody else
#   install.sh undo-system | undo-programs
# The files from before are in /var/lib/all-accounts-old, for the programs in last/ there: undo-programs goes back one install.
# ROOT=<folder> works in a copy, for a test.
set -euo pipefail
H=$(dirname "$(readlink -f "$0")"); G=$H/../..; R=${ROOT:-}; O=$R/var/lib/all-accounts-old
S=usr/share/glib-2.0/schemas; X=org.buntos.shell.gschema.xml
live() { [ -n "$R" ] || "$@"; }
# put <list> <new file> <path below /> <mode>: keeps the first old file, or notes in the list that there was none
put() {
	[ -s "$2" ] || { echo "missing: $2"; exit 1; }
	mkdir -p "$O" "$(dirname "$R/$3")"
	if ! grep -qxF "$3" "$O/$1" 2>/dev/null; then
		if [ -e "$R/$3" ]; then mkdir -p "$O/files/$(dirname "$3")"; cp -a "$R/$3" "$O/files/$3"; fi
		echo "$3" >>"$O/$1"
	fi
	install -m "$4" "$2" "$R/$3.new"; sync "$R/$3.new"; mv "$R/$3.new" "$R/$3"
}
back() {
	[ -s "$O/$1" ] || { echo "nothing to put back in $O"; exit 1; }
	while read -r f; do
		rm -f "$R/$f"
		if [ -e "$O/files/$f" ]; then cp -a "$O/files/$f" "$R/$f"; rm "$O/files/$f"; fi
	done <"$O/$1"
	rm "$O/$1"
}
rules() { live udevadm control --reload; live udevadm trigger --action=change --subsystem-match=dma_heap; }
case ${1:-} in
system)
	src=${2:?source folder}; mod=greeter/data/root/usr/libexec/buntos
	[ -s "$src/$mod/browser-buttons" ] || { echo "no $mod/browser-buttons in $src: take a tree of branch up105b"; exit 1; }
	rule=usr/lib/udev/rules.d/70-buntos-tb375fc-dma-heap.rules
	put system "$G/speed/files-ready.service" etc/systemd/user/files-ready.service 644
	put system "$G/speed/files-stay.service" usr/local/share/dbus-1/services/org.gnome.Nautilus.service 644
	put system "$G/scripts/saver-rate/saver-rate" usr/local/bin/saver-rate 755
	put system "$H/root/etc/systemd/user/saver-rate.service" etc/systemd/user/saver-rate.service 644
	mkdir -p "$R/etc/systemd/user/default.target.wants"; ln -sfn /etc/systemd/user/saver-rate.service "$R/etc/systemd/user/default.target.wants/saver-rate.service"
	put system "$H/root/etc/mpv/mpv.conf" etc/mpv/mpv.conf 644
	put system "$H/root/etc/xdg/mimeapps.list" etc/xdg/mimeapps.list 644
	for f in tb375fc-window-buttons.css tb375fc-location.cfg; do put system "$G/gps/service/files/usr/lib/firefox-esr/$f" usr/lib/firefox-esr/$f 644; done
	put system "$src/bsp/lenovo-tb375fc/mkosi.extra/$rule" $rule 644
	put system "$H/root/etc/firefox-esr/tb375fc-camera.js" etc/firefox-esr/tb375fc-camera.js 644
	# Only with GNOME Camera: the strict check in 'programs' fails on settings of an app that is not there
	if [ -e "$R/$S/org.gnome.Snapshot.gschema.xml" ]; then put system "$H/root/$S/90_buntos-camera.gschema.override" $S/90_buntos-camera.gschema.override 644; glib-compile-schemas "$R/$S"; fi
	for f in browser-buttons session; do put system "$src/$mod/$f" usr/libexec/buntos/$f 755; done
	if [ -e "$R/usr/share/applications/helium.desktop" ]; then
		T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
		sed 's|^Exec=helium|& --render-node-override=/dev/dri/renderD128 --enable-features=WebRtcPipeWireCamera|' "$R/usr/share/applications/helium.desktop" >"$T/helium.desktop"
		put system "$T/helium.desktop" usr/local/share/applications/helium.desktop 644
	fi
	rules; echo "installed" ;;
undo-system)
	back system; [ -e "$R/etc/systemd/user/saver-rate.service" ] || rm -f "$R/etc/systemd/user/default.target.wants/saver-rate.service"
	rules; echo "the old files are back" ;;
programs)
	for p in comp shell settings; do [ -x "$2/bunt-$p" ] || { echo "missing: bunt-$p"; exit 1; }; if ldd "$2/bunt-$p" | grep "not found"; then exit 1; fi; done
	(cd "$R/" && sha256sum --quiet -c "$(readlink -f "$2/BASE")") || { echo "Other programs are installed. Build on those."; exit 1; }
	n=before-$(cat "$2"/bunt-{comp,shell,settings} "$2/$X" | sha256sum | cut -c1-8); mkdir -p "$O/$n"; ln -sfn "$n" "$O/last"; O=$O/$n
	T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; cp "$R/$S"/*.xml "$T/"; cp "$R/$S"/*.override "$T/" 2>/dev/null || true; cp "$2/$X" "$T/"
	glib-compile-schemas --strict "$T"
	# The schema first: old programs work with it
	put programs "$2/$X" $S/$X 644; glib-compile-schemas "$R/$S"
	for p in shell settings; do put programs "$2/bunt-$p" usr/bin/bunt-$p 755; done
	sh "$G/speed/install.sh" comp "$2/bunt-comp"
	(cd "$R/usr/bin" && sha256sum bunt-comp bunt-shell bunt-settings) ;;
undo-programs) O=$O/last; back programs; glib-compile-schemas "$R/$S"; sh "$G/speed/install.sh" undo-comp ;;
*) sed -n 2,14p "$0"; exit 2 ;;
esac
