#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# run.sh <folder mt76 of a patched kernel>: runs the ownership code of mt7921soc (patch 0391) against a model of the chip, about 80 s.
# "asis" and "slow" (longer races) are the driver as it is and have to pass each run. The others miss one protection each, and the model
# has to notice within three seeds, as a race does not come each time. Each line starts with "ok" or "WRONG". Exit 1 with any WRONG.
# Builds in a temporary folder, at most 4 models at once: more of them slow each other down, and then a time limit fails for nothing.
# A missing "line off during the checks" is not in the list: the register lock and the late check cover it, so the model passes.
H=$(cd "$(dirname "$0")" && pwd) T=$(cd "${1:?folder mt76 of a patched kernel}" && pwd) || exit 2
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT; cd "$B" || exit 2
build() { mkdir "$1" && (cd "$1" && cp "$H"/shim.h "$H"/model.c . && python3 "$H/extract.py" "$T" "$2" && ${CC:-cc} -std=gnu2x -O1 -g -w -o model model.c -lpthread $3) || exit 2; }
build asis ''; build slow '' -DDAWDLE=2; build nopmwait nopmwait -DDAWDLE=2
for m in nogate handler latework norings nocmdlock noblock nosync noshut nocancel nodmastop noreshut nowatch; do build $m $m; done
one() {
	case $1 in asis | slow) w=0 seeds=$3 ;; *) w=1 seeds='1 2 3' ;; esac
	for s in $seeds; do ./$1/model $2 5 $s >$1/$2-$s.log 2>&1; r=$?; [ $r = 1 ] && break; done
	n=ok; [ $r = $w ] || n=WRONG
	echo "$n $1 $2 $s: $(tail -1 $1/$2-$s.log), $(grep -oE '[^m] sleeps [0-9]+|stray [0-9]+|stuck [0-9]+|commands .*' $1/$2-$s.log | tr '\n' ' ')"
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
! grep -q ^WRONG log
