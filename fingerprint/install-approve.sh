#!/bin/bash
# install-approve.sh apply|keep|undo: a finger for sudo, su, polkit and the face service (docs/research/fingerprint-first.md).
# Needs root, an installed reader and the output of build.sh and keyring/Makefile. The desktop programs are a separate step.
# "apply" sets a timer: without "keep" in 15 minutes the PAM files go back by themselves. Test sudo in a second terminal first.
set -e
[ "$(id -u)" = 0 ] || { echo "This needs root." >&2; exit 1; }
cd "$(dirname "$(readlink -f "$0")")"
B=${BUILD:-$(getent passwd "${SUDO_USER:-root}" | cut -d: -f6)/buntos-build}; O=$B/out/fingerprint/user K=$B/out/keyring/login
P=/var/lib/tb375fc-fp L=/usr/local/libexec/tb375fc-fp S=$P/before-approve
PAM=(/etc/pam.d/{sudo,sudo-i,su,su-l,polkit-1}) FACE=/etc/pam.d/buntos-face-finger TIMER=tb375fc-fp-pam-undo
files=($L/fpd $L/fppass)
[ ! -e $L/fpkeyd ] || files+=($L/fpkeyd $L/fpkey $P/root/vendor/bin/fphal)	# the keyring link is installed

swap() { install -m755 "$1" "$2.new"; mv "$2.new" "$2"; }
restart() {
	[ ! -e $L/fpkeyd ] || systemctl restart tb375fc-keyring
	systemctl restart tb375fc-fp
	for _ in $(seq 60); do [ -S /run/tb375fc-fp/socket ] && return; sleep .5; done
	echo "The reader does not start: journalctl -u tb375fc-fp" >&2; return 1
}
undo_files() { for f in "${files[@]}"; do [ -e $S/${f##*/} ] || continue; cp -a $S/${f##*/} "$f.new"; mv "$f.new" "$f"; done; }

case $1 in
apply)
	for f in $O/{pam_tb375fc_fp.so,fppass}; do [ -s $f ] || { echo "$f is not built." >&2; exit 1; }; done
	if [ -e $L/fpkeyd ]; then
		for f in fpkeyd fpkey fphal; do
			[ -s $K/$f ] || { echo "$K/$f is not built." >&2; exit 1; }
			! grep -qa FPKEY_TEST $K/$f || { echo "$f is a test program." >&2; exit 1; }
		done
	fi
	# the first state only: a second "apply" must not save our own files
	if [ ! -d $S ]; then
		mkdir -m700 $S.new; cp -a "${files[@]}" $S.new; mkdir $S.new/pam; cp -a "${PAM[@]}" $S.new/pam; mv $S.new $S
	fi
	swap host/fpd $L/fpd; swap $O/fppass $L/fppass; swap host/pam-lines $L/pam-lines
	if [ -e $L/fpkeyd ]; then swap $K/fpkeyd $L/fpkeyd; swap $K/fpkey $L/fpkey; swap $K/fphal $P/root/vendor/bin/fphal; fi
	install -m644 $O/pam_tb375fc_fp.so $L/pam_tb375fc_fp.so.new; mv $L/pam_tb375fc_fp.so.new $L/pam_tb375fc_fp.so
	restart || { undo_files; restart; exit 1; }
	# from here on a mistake could lock everybody out
	systemctl stop $TIMER.timer 2>/dev/null || true
	systemd-run -q --unit=$TIMER --on-active=15min $L/pam-lines remove "${PAM[@]}"
	install -m644 host/face.pam $FACE
	$L/pam-lines add "${PAM[@]}"
	echo "On. Test sudo now, with a finger and with the password. Then: sudo $0 keep. Without it, the PAM files go back at $(date -d '+15 min' +%H:%M)." ;;
keep)
	systemctl stop $TIMER.timer; echo "The PAM files stay." ;;
undo)
	systemctl stop $TIMER.timer 2>/dev/null || true
	[ ! -x $L/pam-lines ] || $L/pam-lines remove "${PAM[@]}"
	rm -f $FACE; undo_files; restart
	rm -f $L/pam_tb375fc_fp.so $L/pam-lines
	echo "Undone. The first state is still in $S." ;;
*) sed -n '2,4s/^# //p' "$0" >&2; exit 2 ;;
esac
