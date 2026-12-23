#!/bin/sh
# Test of vmtouch-pin.sh in a temporary folder with a made-up /proc, no root. With vmtouch it also locks two small files.
set -e
D=$(dirname "$(readlink -f "$0")")/..; V=$D/vmtouch-pin.sh; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export ROOT="$T/r" HOME="$T/h"; UL=$HOME/.config/buntos-library-read.list; LL=$ROOT/var/lib/buntos-library-lock/list
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; exit 1; fi; }
list() { (cd "$T" && find r h \( -type f -o -type l \) -printf '%p %m %l\n' | sort; find r h -type f | sort | xargs -d '\n' cat | cksum); }
file() { mkdir -p "$ROOT$(dirname "$1")"; head -c "$2" /dev/zero > "$ROOT$1"; }
# proc <pid> <program>, then lines "<perms> <path> [inode]" from stdin
proc() {
	mkdir -p "$ROOT/proc/$1"; ln -s "$2" "$ROOT/proc/$1/exe"
	while IFS='|' read -r p f i; do echo "7f00-7f10 $p 00000000 00:1b ${i:-$(stat -c %i "$ROOT$f")}                 $f"; done > "$ROOT/proc/$1/maps"
}
mkdir -p "$HOME" "$ROOT/home/u" "$ROOT/usr/bin"; M=1048576
file /usr/lib/libgtk.so $((5 * M)); file /usr/lib/libbig.so $((20 * M)); file /usr/lib/libold.so $M
file "/opt/T3 Code (Nightly)/t3code" $((3 * M)); file /var/cache/fontconfig/a.cache 100; file /home/u/db 100; file /usr/lib/shared.db 100
mkdir -p "$ROOT/proc"; echo 'MemTotal: 8000000 kB' > "$ROOT/proc/meminfo"
if "$V" install > "$T/out" 2>&1; then exit 1; fi; ok "no programs: install changes nothing" "[ ! -e $HOME/.config ]"
printf 'r-xp|/usr/lib/libgtk.so\nr--p|/usr/lib/libgtk.so\nr--s|/var/cache/fontconfig/a.cache\nrw-p|/home/u/db\nr-xp|/usr/lib/libold.so|999\n' | proc 10 /usr/bin/bunt-shell
printf 'r-xp|/usr/lib/libgtk.so\nr-xp|/usr/lib/libbig.so\nrw-s|/usr/lib/shared.db\nrw-p|/memfd:x (deleted)|5\n' | proc 11 /usr/bin/nautilus
for p in 20 21 22; do printf 'r-xp|/opt/T3 Code (Nightly)/t3code\nr-xp|/usr/lib/gone.so|7\n' | proc $p "/opt/T3 Code (Nightly)/t3code"; done
list > "$T/before"
"$V" list --max 10 > "$T/out"; list > "$T/after"
ok "list changes nothing" "cmp $T/before $T/after"
ok "the file that two programs share is first" "sed -n 2p $T/out | grep -q '^+ *2 *2 *5.0 /usr/lib/libgtk.so$'"
ok "then one program with three processes, and a path with spaces" "sed -n 3p $T/out | grep -q '^+ *1 *3 *3.0 /opt/T3 Code (Nightly)/t3code$'"
ok "a file that does not fit is left out, a smaller one still goes in" "grep -q '^-.*libbig' $T/out && grep -q '^+.*a.cache' $T/out && grep -q 'in the list: 3 files, 8 MB' $T/out"
ok "no user data, no replaced or deleted file, no data that is written" "! grep -qE 'home|libold|gone|memfd|shared' $T/out"
for bad in "--max 0" "--max x" "--max" "--max 4000" "--what"; do
	# shellcheck disable=SC2086
	if "$V" install $bad > /dev/null 2>&1; then echo "FAIL $bad"; exit 1; fi
done
list > "$T/after"; ok "bad values are refused, also more than a quarter of the RAM" "cmp $T/before $T/after"

"$V" install --max 10 > /dev/null; list > "$T/one"; "$V" install --max 10 > /dev/null; list > "$T/after"
ok "a second install changes nothing" "cmp $T/one $T/after"
ok "list, unit and link are there" "[ \$(wc -l < $UL) = 3 ] && [ -e $HOME/.config/systemd/user/default.target.wants/library-read.service ]"
# The command of the unit, as systemd runs it: %h, \$\$ and \\\\ are the only things that systemd changes.
# shellcheck disable=SC2016
sed -n "s/^ExecStart=//p" "$D/library-read.service" | sed 's/sleep 15/sleep 0/; s/\$\$/$/g; s/\\\\/\\/g; s#%h#"$H"#; s#> /dev/null#| wc -c#' > "$T/cmd"
sed "s#^#$ROOT#" "$UL" > "$T/real"; mkdir -p "$T/h2/.config"; { echo /nonexistent; cat "$T/real"; } > "$T/h2/.config/buntos-library-read.list"
ok "the unit reads all files, also after one that is gone" "[ \$(H=$T/h2 sh $T/cmd 2>/dev/null) = $((8 * M + 100)) ]"
rm "$ROOT/usr/lib/libgtk.so"; ok "status counts the files that are gone" "$V status | grep -q '3 files, 1 of them are gone'"; file /usr/lib/libgtk.so $((5 * M))
"$V" undo > /dev/null; list > "$T/after"; ok "undo leaves only what was there" "cmp $T/before $T/after"
if "$V" undo > /dev/null 2>&1; then exit 1; fi; ok "a second undo fails" true

if "$V" install --lock > "$T/out" 2>&1; then exit 1; fi; list > "$T/after"
ok "lock without vmtouch: the hint, and no change" "grep -q 'apt-get -s install vmtouch' $T/out && cmp $T/before $T/after"
printf '#!/bin/sh\n' > "$ROOT/usr/bin/vmtouch"; chmod +x "$ROOT/usr/bin/vmtouch"; list > "$T/before"
i=$(stat -c %i "$ROOT/usr/lib/libgtk.so"); sed -i "s#[0-9]* *\(/usr/lib/libgtk.so\)#$i \1#" "$ROOT/proc/10/maps" "$ROOT/proc/11/maps"; list > "$T/before"
"$V" install --lock --max 10 > /dev/null; u=$ROOT/etc/systemd/system/buntos-library-lock.service
ok "lock: list, unit and a limit near --max" "[ \$(wc -l < $LL) = 3 ] && grep -q '^LimitMEMLOCK=12M' $u && [ ! -e $UL ]"
if command -v systemd-analyze > /dev/null; then
	sed 's|/usr/bin/vmtouch|/bin/true|' "$u" > "$T/lock.service"
	ok "systemd accepts the units" "[ -z \"\$(systemd-analyze verify --man=no $T/lock.service $D/library-read.service 2>&1 | grep -E 'lock.service|library-read')\" ]"
else echo "skip systemd-analyze is missing"; fi
if command -v vmtouch > /dev/null; then
	sed "s#^#$ROOT#" "$LL" > "$T/real"; vmtouch -q -l -b "$T/real" & p=$!; sleep 2
	ok "vmtouch locks the whole list" "[ \$(awk '/VmLck/ {print \$2}' /proc/$p/status) = $((8 * 1024 + 4)) ]"; kill $p
else echo "skip vmtouch is missing"; fi
"$V" undo --lock > /dev/null; list > "$T/after"; ok "undo --lock leaves only what was there" "cmp $T/before $T/after"
echo "all passed"
