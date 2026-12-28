#!/bin/sh
# Keep the libraries of the usual apps ready in RAM. vmtouch-pin.sh list | install | undo | status [--lock] [--max MB]
# Open the usual apps first, then look at "list": it takes the system files (/usr, /opt, /var/cache) that the programs of
# the user have mapped now (/proc/PID/maps), those that the most programs share first, up to --max MB (200).
#   install         no root, no package. library-read.service reads the files once after each login. It takes no RAM
#                   away: the kernel can drop the files again.
#   install --lock  root. A system service locks the files with vmtouch, which must be there (this script never runs
#                   apt). A system service, because a user service may lock only 8 MB.
#   undo            removes the files of install; undo --lock those of install --lock.
#   status          what is installed, and how much of the files is in RAM (needs root: Linux hides this from others)
# Without --lock is the better choice. Libraries that running programs use are in RAM anyway, and with 8-12 GB they
# mostly stay there. The lock helps only when memory is short, and then it costs: these files never go to swap or zram,
# so for each locked MB the kernel moves one more MB of an app out. Use it only if "status" shows that the files leave.
# After an update by apt: read takes the new file at the next login. The lock keeps the old file in RAM until its
# service starts again, which it does every 12 hours by itself. A file with a version in its name (libgallium-26.2.so)
# drops out of the list; "status" counts these, and a new install makes a new list.
# ROOT=<folder> with HOME=<folder> works in a copy, for a test; list then reads ROOT/proc.
set -e
H=$(dirname "$(readlink -f "$0")"); R=${ROOT:-}; N=buntos-library-lock
UL=$HOME/.config/buntos-library-read.list; UD=$HOME/.config/systemd/user
LL=$R/var/lib/$N/list; LD=$R/etc/systemd/system
usage() { sed -n 2,17p "$0"; exit 1; }
c=${1:-}; [ $# = 0 ] || shift
lock=; max=200
while [ $# -gt 0 ]; do
	case $1 in
	--lock) lock=1;;
	--max) max=${2:-}; [ $# -lt 2 ] || shift;;
	*) usage;;
	esac
	shift
done
case $max in ''|0*|*[!0-9]*) echo "--max needs a number of MB" >&2; exit 1;; esac
ram=$(awk '/^MemTotal:/ {print int($2 / 1024)}' "$R/proc/meminfo" 2>/dev/null || true)
if [ -n "$ram" ] && [ "$max" -gt $((ram / 4)) ]; then echo "--max $max is more than a quarter of the RAM ($ram MB)" >&2; exit 1; fi
who() {
	if [ -n "$lock" ]; then [ -n "$R" ] || [ "$(id -u)" = 0 ] || { echo "--lock needs root" >&2; exit 1; }
	else [ -n "$R" ] || [ "$(id -u)" != 0 ] || { echo "run this without sudo, as the user of the desktop" >&2; exit 1; }; fi
}
# programs, processes, bytes in RAM pages, path; the most shared first, then the smaller one.
# A file that is mapped for shared writing is data, not a library. The inode must be the same:
# it differs after an update, and for a file from inside a Flatpak.
pick() {
	python3 - "$R" "$max" "$$" <<'PY'
import os, re, sys

root, max_mb, sh_pid = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
skip = {os.getpid(), os.getppid(), sh_pid}
pg = os.sysconf("SC_PAGESIZE")
pat = re.compile(r"^[^ ]+ r(?:..p|-.s) [^ ]+ [^ ]+ ([0-9]+) +(/(?:usr|opt|var/cache)/.*)$")
proc_dir = os.path.join(root or "/", "proc")
procs = {}
progs = {}

try:
    entries = list(os.scandir(proc_dir))
except OSError:
    entries = []

for ent in entries:
    if not ent.name.isdigit():
        continue
    pid = int(ent.name)
    if not root:
        if pid in skip:
            continue
        try:
            uid = ent.stat().st_uid
        except OSError:
            continue
        if not (999 < uid < 60000):
            continue
    p = ent.path
    try:
        exe = os.readlink(os.path.join(p, "exe"))
        with open(os.path.join(p, "maps"), errors="surrogateescape") as mf:
            seen = set()
            for line in mf:
                m = pat.match(line.rstrip("\n"))
                if m:
                    seen.add((m.group(1), m.group(2)))
    except OSError:
        continue
    for key in seen:
        procs[key] = procs.get(key, 0) + 1
        s = progs.get(key)
        if s is None:
            progs[key] = {exe}
        else:
            s.add(exe)

ranked = []
for (ino, path), nproc in procs.items():
    try:
        st = os.stat(root + path)
    except OSError:
        continue
    if str(st.st_ino) != ino:
        continue
    size = ((st.st_size + pg - 1) // pg) * pg
    if size > 0:
        ranked.append((len(progs[(ino, path)]), nproc, size, path))

ranked.sort(key=lambda r: (-r[0], -r[1], r[2], r[3]))
limit = max_mb * 1048576
total = 0
for g, n, sz, path in ranked:
    if total + sz <= limit:
        total += sz
        mark = "+"
    else:
        mark = "-"
    sys.stdout.write(f"{mark}\t{g}\t{n}\t{sz}\t{path}\n")
PY
}
total() { awk -F '\t' '$1 == "+" {n++; t += $4} END {printf "%d files, %.0f MB\n", n, t / 1048576}' "$1"; }
save() { mkdir -p "$(dirname "$1")"; awk -F '\t' '$1 == "+" {print $5}' "$2" > "$1.new"; chmod 644 "$1.new"; mv "$1.new" "$1"; }
show() {
	[ -e "$1" ] || { echo "$2: not installed"; return 0; }
	gone=$(while IFS= read -r f; do [ -e "$R$f" ] || echo x; done < "$1" | wc -l)
	echo "$2: installed, $(wc -l < "$1") files, $gone of them are gone"
	[ "$gone" = 0 ] || echo "  open the usual apps and install again, for a new list"
	if [ -n "$R" ]; then return 0; fi
	if [ "$(id -u)" != 0 ]; then echo "  how much is in RAM: sudo env HOME=$HOME $H/$(basename "$0") status"; return 0; fi
	# cachestat, system call 451, Linux 6.5: the pages of a file that are in RAM
	python3 -c '
import ctypes, os, sys
r = s = 0
for f in open(sys.argv[1]):
    try: d = os.open(f[:-1], os.O_RDONLY)
    except OSError: continue
    o = (ctypes.c_uint64 * 5)()
    if ctypes.CDLL(None).syscall(451, d, (ctypes.c_uint64 * 2)(), o, 0): sys.exit("  cannot read what is in RAM")
    r += o[0] * os.sysconf("SC_PAGESIZE"); s += os.fstat(d).st_size; os.close(d)
print("  in RAM: %.0f of %.0f MB" % (r / 1048576, s / 1048576))' "$1" || true
}
T=$(mktemp); trap 'rm -f "$T"' EXIT
case $c in
list)
	pick > "$T"
	echo "  programs processes MB file (+ is in the list, - does not fit into $max MB)"
	awk -F '\t' '{printf "%s %8d %9d %5.1f %s\n", $1, $2, $3, $4 / 1048576, $5}' "$T"
	echo "in the list: $(total "$T")";;
install)
	who
	if [ -n "$lock" ] && [ ! -x "$R/usr/bin/vmtouch" ]; then
		echo "vmtouch is missing. Look first at what it changes: apt-get -s install vmtouch" >&2; exit 1
	fi
	pick > "$T"
	grep -q '^+' "$T" || { echo "no mapped system file found, nothing changed" >&2; exit 1; }
	if [ -z "$lock" ]; then
		save "$UL" "$T"; mkdir -p "$UD/default.target.wants"
		cp "$H/library-read.service" "$UD/"; ln -sfn ../library-read.service "$UD/default.target.wants/library-read.service"
		echo "installed: $(total "$T"); it starts with the next login"; exit 0
	fi
	save "$LL" "$T"; mkdir -p "$LD/multi-user.target.wants"
	# The limit is a tenth above --max, for files that grow with an update. Above it vmtouch ends and nothing is locked.
	lim=$((max + max / 10 + 1))
	cat > "$LD/$N.service.new" <<-E
		# Made by speed/vmtouch-pin.sh. Undo: vmtouch-pin.sh undo --lock
		[Unit]
		Description=Lock the libraries of the usual apps in RAM
		StartLimitIntervalSec=10min

		[Service]
		Type=exec
		ExecStart=/usr/bin/vmtouch -q -l -b /var/lib/$N/list
		DynamicUser=yes
		CapabilityBoundingSet=
		LimitMEMLOCK=${lim}M
		MemoryMax=$((lim + 16))M
		MemorySwapMax=0
		Nice=19
		IOSchedulingClass=idle
		# A new start lets go of files that apt has replaced.
		RuntimeMaxSec=12h
		Restart=always
		RestartSec=5

		[Install]
		WantedBy=multi-user.target
	E
	chmod 644 "$LD/$N.service.new"; mv "$LD/$N.service.new" "$LD/$N.service"
	ln -sfn ../$N.service "$LD/multi-user.target.wants/$N.service"
	echo "installed: $(total "$T"); it starts with the next start of the tablet. At once:"
	echo "  systemctl daemon-reload && systemctl restart $N.service";;
undo)
	who
	if [ -z "$lock" ]; then
		[ -e "$UL" ] || { echo "nothing to undo: no $UL" >&2; exit 1; }
		rm -f "$UL" "$UD/library-read.service" "$UD/default.target.wants/library-read.service"; echo "undone"; exit 0
	fi
	[ -e "$LL" ] || { echo "nothing to undo: no $LL" >&2; exit 1; }
	[ -n "$R" ] || systemctl stop $N.service || true
	rm -f "$LD/$N.service" "$LD/multi-user.target.wants/$N.service"; rm -rf "$R/var/lib/$N"
	[ -n "$R" ] || systemctl daemon-reload
	echo "undone; the files are no longer locked. The package vmtouch is still there: apt-get -s remove vmtouch";;
status)
	show "$UL" "read after the login"; show "$LL" "lock"
	if [ -e "$LL" ] && [ -z "$R" ]; then systemctl show -p ActiveState -p Result $N.service; fi;;
*) usage;;
esac
