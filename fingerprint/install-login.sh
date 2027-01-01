#!/bin/bash
# install-login.sh apply FOLDER | undo: one more touch for the keyring of another user, and the login screen starts with the
# user who logged in last (patches/to-apply/0012). Needs root. FOLDER has bunt-greeter and BASE: the checksums of the installed
# bunt-greeter and fpd. With other ones it stops, because it would drop the work of somebody else.
# The programs of before are in /var/lib/login-before-second-touch. The login screen counts from the next logout, fpd at once.
# ROOT=<folder> works in a copy, for a test.
set -euo pipefail
H=$(dirname "$(readlink -f "$0")"); R=${ROOT:-}; O=$R/var/lib/login-before-second-touch
G=usr/bin/bunt-greeter F=usr/local/libexec/tb375fc-fp/fpd
swap() { install -m755 "$1" "$2.new"; sync "$2.new"; mv "$2.new" "$2"; }
restart() {
	[ -z "$R" ] || return 0
	systemctl restart tb375fc-fp
	for _ in $(seq 60); do [ -S /run/tb375fc-fp/socket ] && return; sleep .5; done
	echo "The reader does not start: journalctl -u tb375fc-fp" >&2; return 1
}
back() { swap "$O/fpd" "$R/$F"; swap "$O/bunt-greeter" "$R/$G"; restart; }
case ${1:-} in
apply)
	[ -x "$2/bunt-greeter" ] || { echo "missing: bunt-greeter" >&2; exit 1; }
	if ldd "$2/bunt-greeter" | grep "not found"; then exit 1; fi
	if [ ! -d "$O" ]; then
		(cd "$R/" && sha256sum --quiet -c "$(readlink -f "$2/BASE")") || { echo "Other programs are installed. Build on those." >&2; exit 1; }
		mkdir -p "$O.new"; cp -a "$R/$G" "$R/$F" "$O.new/"; mv "$O.new" "$O"
	fi
	swap "$H/host/fpd" "$R/$F"; swap "$2/bunt-greeter" "$R/$G"
	restart || { back; exit 1; } ;;
undo)
	[ -d "$O" ] || { echo "nothing to put back in $O" >&2; exit 1; }
	back; rm -r "$O"; rm -f "$R/var/lib/greetd/.local/state/bunt-greeter/last-user" ;;
*) sed -n '2,7s/^# //p' "$0" >&2; exit 2 ;;
esac
(cd "$R/" && sha256sum $G $F)
