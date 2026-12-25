#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run.sh <folder mt76 of a patched kernel>: runs the ownership code of mt7921soc (patch 0391) against a model of the chip, about 75 s.
# "asis" and "slow" (longer races) are the driver as it is and have to pass each run. The others miss one protection each, and the model
# has to notice within three seeds, as a race does not come each time. Each line starts with one of these:
#   ok     as it has to be
#   WRONG  a fault of the driver or of the model: read the log
#   SLOW   the computer was too busy for a result: run it again without other load
# Exit 1 with any WRONG, 3 with any SLOW. Then the logs stay, and the last line says where. V=1 ./model gives the messages of the driver.
# Builds in a temporary folder, at most 4 models at once, as more of them slow each other down.
# A missing "line off during the checks" is not in the list: the register lock and the late check cover it, so the model passes.
H=$(cd "$(dirname "$0")" && pwd) T=$(cd "${1:?folder mt76 of a patched kernel}" && pwd) || exit 2
B=$(mktemp -d "${TMPDIR:-/tmp}/wifi-runtime-pm.XXXXXX"); trap 'rm -rf "$B"' EXIT; cd "$B" || exit 2
build() { mkdir "$1" && (cd "$1" && cp "$H"/shim.h "$H"/model.c . && python3 "$H/extract.py" "$T" "$2" && ${CC:-cc} -std=gnu2x -O1 -g -w -o model model.c -lpthread $3) || exit 2; }
build asis ''; build slow '' -DDAWDLE=2; build nopmwait nopmwait -DDAWDLE=2
for m in nogate handler latework norings nocmdlock noblock nosync noshut nocancel nodmastop noreshut nowatch; do build $m $m; done
one() {
	case $1 in asis | slow) w=0 seeds=$3 ;; *) w=1 seeds='1 2 3' ;; esac
	late=
	for s in $seeds; do V=1 ./$1/model $2 4 $s >$1/$2-$s.log 2>&1; r=$?; [ $r = 1 ] && break; [ $r != 3 ] || late=1; done
	n=ok; [ $r = $w ] || { n=WRONG; [ -z "$late" ] || n=SLOW; }
	echo "$n $1 $2 $s: $(tail -1 $1/$2-$s.log), $(grep -aoE '[^m] sleeps [0-9]+|stray [0-9]+|stuck [0-9]+|commands .*|up to [0-9]+ ms late' $1/$2-$s.log | tr '\n' ' ')"
}
export -f one
{
	for s in 1 2 3; do for m in normal off spurious dead stray late; do echo asis $m $s; done; done
	for s in 1 2; do for m in system sysdead dmafail refuse lostirq wreck unlocked; do echo asis $m $s; done; done
	for m in normal late dead system unlocked; do echo slow $m 1; done
	echo nogate stray; echo norings stray; echo handler normal; echo latework late; echo nocmdlock normal; echo noblock dead
	echo nosync normal; echo noshut sysdead; echo nocancel system; echo nodmastop wreck; echo noreshut dmafail
	echo nopmwait unlocked; echo nowatch lostirq
} | xargs -P4 -L1 bash -c 'one $0 $1 $2' | sort -k2 | tee log
r=0; ! grep -q ^SLOW log || r=3; ! grep -q ^WRONG log || r=1
[ $r = 0 ] || { trap - EXIT; echo "logs: $B/<version>/<mode>-<seed>.log"; }
exit $r
