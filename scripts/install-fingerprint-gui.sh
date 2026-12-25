#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Fingerprints in the settings program, "Add User" and the login by finger for all users. On the tablet as root. Needs the user's yes.
# install-fingerprint-gui.sh install <folder with debs/ and host/> <sha256 of its SHA256SUMS>
#                          | undo <folder with the desktop packages of before> <sha256 of the 4 files in one stream> | status
# Start it from the Mac, so that no program of the user can change it (docs/tablet-jobs.md). It works on a copy that only root can change.
# No restart: the service of the reader restarts at once (about 5 s without a finger), the desktop parts count from the next login.
# The compositor and the line in greeter-session stay as they are now. The undo also puts back the other
# files of the packages that were changed by hand (login screen, lock screen).
set -euo pipefail
P=/var/lib/tb375fc-fp L=/usr/local/libexec/tb375fc-fp OLD=$P/before-gui SES=/usr/libexec/buntos/greeter-session COMP=/usr/bin/bunt-comp
PK=(buntos-agent buntos-desktop buntos-face buntos-foot)
LINE='[ -e /dev/dri/renderD128 ] && export GSK_RENDERER=gl'
stop() { echo "$*" >&2; exit 1; }
by_hand() { { dpkg -V "${PK[@]}" 2>/dev/null || true; } | awk '$1 ~ /5/ {print $NF}' | { grep -vxF -e $COMP -e $SES || true; }; }
versions() { dpkg-query -W -f '${Package} ${Version}\n' "${PK[@]}"; }
restart_reader() { # never tb375fc-teei: the secure world accepts it one time in each boot
	systemctl restart tb375fc-fp
	for _ in $(seq 60); do sleep .5; [ "$(systemctl is-active tb375fc-fp)" = active ] && tb375fc-fp list >/dev/null 2>&1 </dev/null && { echo "ok: the reader runs"; return; }; done
	stop "the reader does not answer: journalctl -u tb375fc-fp"
}
packages() { # the debs of a folder. The packages replace two files that somebody changed by hand here
	local c="" v r=0 debs=()
	for p in "${PK[@]}"; do debs+=("$(ls "$1/${p}"_*.deb)"); done
	[ ${#debs[@]} = 4 ] || stop "one file for each package is needed in $1"
	v=$(dpkg -V buntos-desktop 2>/dev/null || true)
	if grep -q " $COMP\$" <<<"$v"; then c=$(mktemp -p /usr/bin .bunt-comp.XXXXXX); cp -a $COMP "$c"; fi
	DEBIAN_FRONTEND=noninteractive apt-get install -y --allow-downgrades --no-remove "${debs[@]}" </dev/null || r=$?
	[ -z "$c" ] || { mv "$c" $COMP; echo "ok: the compositor of before stays"; }
	grep -qxF "$LINE" $SES || { sed "s|^export XDG_SESSION_TYPE=wayland\$|&\n$(sed 's/[&|]/\\&/g' <<<"$LINE")|" $SES >$SES.new; chmod 755 $SES.new; mv $SES.new $SES; }
	grep -qxF "$LINE" $SES && sh -n $SES && echo "ok: greeter-session" || stop "greeter-session needs the line: $LINE"
	[ ! -d /var/lib/bunt-comp-patch ] || { cp -a $COMP /var/lib/bunt-comp-patch/stock; cp -a $SES /var/lib/bunt-comp-patch/; }
	return $r
}
workdir() { t=$(mktemp -d -p $P gui.XXXXXX); trap 'rm -rf "$t"' EXIT; }
is() { [ "$(sha256sum | cut -d' ' -f1)" = "$1" ] || stop "The files are not the ones of the Mac (sha256)."; }
[ "$(id -u)" = 0 ] || stop "This needs root."
case ${1:-} in
install)
	[ -x $L/fpd ] && [ -d $P/root ] || stop "The reader is not installed (fingerprint/install.sh)."
	workdir; cp -RL "${2:?folder}/." "$t/"; cd "$t"; is "${3:?sha256}" <SHA256SUMS; sha256sum -c --quiet SHA256SUMS
	! grep -qa FPKEY_TEST host/fpkey || stop "fpkey is a test program."
	for f in fppass fpkey; do ! ldd host/$f | grep "not found" || stop "$f does not run here."; done
	new=$(dpkg-deb -f "$(ls debs/buntos-desktop_*.deb)" Version); now=$(dpkg-query -W -f '${Version}' buntos-desktop)
	! dpkg --compare-versions "$now" gt "$new" || stop "The tablet has newer desktop packages ($now). Build these again on that base."
	if [ ! -e $OLD/versions ]; then
		rm -rf $OLD.new; install -d -m700 $OLD.new; versions >$OLD.new/versions
		for f in $L/fpd $L/uninstall $L/fpkey /usr/local/bin/tb375fc-fp $P/fingers.json; do [ ! -e $f ] || cp -a $f $OLD.new/; done
		mkdir $OLD.new/hand; by_hand | while read -r f; do cp -a --parents "$f" $OLD.new/hand/; echo "kept for the undo: $f"; done
		sync; rm -rf $OLD; mv $OLD.new $OLD
	fi
	packages "$t/debs"
	udevadm control --reload; udevadm trigger --subsystem-match=dma_heap || true
	install -m644 host/password.pam /etc/pam.d/tb375fc-fp
	for h in userdel useradd; do install -D -m755 host/account-hook /etc/shadow-maint/$h-post.d/tb375fc-fp; done
	for f in fppass fpd uninstall; do install -m755 host/$f $L/$f.new; mv $L/$f.new $L/$f; done
	[ ! -e $L/fpkey ] || { install -m755 host/fpkey $L/fpkey.new; mv $L/fpkey.new $L/fpkey; }
	install -m755 host/tb375fc-fp /usr/local/bin/tb375fc-fp.new; mv /usr/local/bin/tb375fc-fp.new /usr/local/bin/tb375fc-fp
	restart_reader; sync; versions; echo "ready: log out and log in";;
undo)
	[ -s $OLD/versions ] || stop "Nothing to undo."
	workdir; mkdir "$t/debs"
	while read -r p v; do cp -L "${2:?folder}/${p}_${v}"_*.deb "$t/debs/" || stop "missing in $2: $p $v"; done <$OLD/versions
	cat "$t"/debs/buntos-{agent,desktop,face,foot}_*.deb | is "${3:?sha256}"
	packages "$t/debs"
	(cd $OLD/hand; find . -type f -printf '/%P\n') | while read -r f; do cp -a "$OLD/hand$f" "$f.new"; mv "$f.new" "$f"; echo "ok: $f of before"; done
	systemctl stop tb375fc-fp
	# The old service knows only "finger: user", no numbers and no deleted accounts. So a finger stays only if its account is the same one
	# as when it was stored, and had a finger before the install. The new service makes the reader forget the others
	fingers() {
		python3 -I - $P $OLD "$1" <<'E'
import json, os, sys
base, old, step = sys.argv[1:]
def load(p):
    try:
        return json.load(open(p))
    except FileNotFoundError:
        return {}
def user(v):
    return v if isinstance(v, str) else v and v["user"]
f = load(base + "/fingers.json")
if step == "wait":
    sys.exit(None in f.values())
if step == "filter":
    before = {user(v) for v in load(old + "/fingers.json").values()}
    known = {l.split(":")[0]: int(l.split(":")[2]) for l in open("/etc/passwd", errors="replace") if l.count(":") == 6}
    marks = os.listdir(base + "/forget") if os.path.isdir(base + "/forget") else []
    for k, v in f.items():
        u = user(v)
        if u and (u not in before or u in marks or u not in known or isinstance(v, dict) and v["uid"] != known[u]):
            print(f"finger {k} of {u} is removed")
            f[k] = None
if step == "old":
    f = {k: user(v) for k, v in f.items() if v}
with open(base + "/fingers.json.new", "w", opener=lambda p, m: os.open(p, m, 0o600)) as out:
    json.dump(f, out)
    out.flush()
    os.fsync(out.fileno())
os.replace(base + "/fingers.json.new", base + "/fingers.json")
E
	}
	fingers filter; systemctl start tb375fc-fp || true
	for _ in $(seq 40); do fingers wait && break; sleep .5; done; fingers wait || echo "The reader still stores a removed finger. It opens nothing."
	systemctl stop tb375fc-fp; fingers old
	for f in fpd uninstall fpkey; do [ ! -e $OLD/$f ] || install -m755 $OLD/$f $L/$f; done
	install -m755 $OLD/tb375fc-fp /usr/local/bin/tb375fc-fp
	rm -rf $L/fppass /etc/pam.d/tb375fc-fp /etc/shadow-maint/user{del,add}-post.d/tb375fc-fp $P/tries.json $P/forget
	rmdir /etc/shadow-maint/user{del,add}-post.d /etc/shadow-maint 2>/dev/null || true
	udevadm control --reload; restart_reader; rm -rf $OLD; sync; versions; echo "ready: log out and log in. The old service does not see it when an account is deleted: remove the fingers of an account first";;
status)
	versions; systemctl is-active tb375fc-fp tb375fc-keyring || true
	[ -e $OLD/versions ] && echo "installed" || echo "not installed";;
*) sed -n 3,8p "$0"; exit 1;;
esac
