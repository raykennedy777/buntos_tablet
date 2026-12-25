#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# measure-power.sh: as root on the tablet: the current from the battery, also with the USB cable in.
#   measure-power.sh run <seconds> [name]                 one average
#   measure-power.sh ab <seconds> <pairs> <name> <B> <A>  <B> is the command that makes the change, <A> the one that takes it back.
#                                                         Order A-B-B-A, <pairs> times 2 blocks of each. Prints B minus A
#   measure-power.sh status                               shows the charger, changes nothing
#   measure-power.sh back                                 puts the charger back
# With a cable: charging off (inhibit-charge) and the USB input at its lowest limit (100 mA), so the battery gives the rest.
# So differences are right, and totals are 119 mA too low (measured 2026-12-25, docs/issues/screen-on-power.md).
# The end ALWAYS puts the charger back to "auto" and the full limit, by a trap, and by a timer of systemd if this script is killed.
# Refuses to start, and stops, under MIN % battery. Take scripts/tablet-lock.sh first. SETTLE: seconds between a change and its block.
G=${GAUGE:-/sys/class/power_supply/mm8013} C=${CHARGER:-/sys/class/power_supply/mt6375-charger}
MIN=${MIN:-35} SETTLE=${SETTLE:-15} FULL=3000000 LOW=100000 UNIT=measure-power-back AFTER=
[ "$MIN" -ge 35 ] 2>/dev/null || MIN=35
back() { echo auto >"$C/charge_behaviour"; echo $FULL >"$C/input_current_limit"; }
status() { echo "cable $(<"$C/online"), $(<"$C/charge_behaviour"), input limit $(<"$C/input_current_limit") uA, battery $(<"$G/capacity") %, $(($(<"$G/current_now") / 1000)) mA (+ is into the battery)"; }
finish() {
	trap - EXIT INT TERM HUP
	[ -z "$AFTER" ] || bash -c "$AFTER" >/dev/null 2>&1
	back; [ -n "$NOTIMER" ] || systemctl stop $UNIT.timer 2>/dev/null
	echo "charger: $(status)"
}
start() { # <seconds in all>
	[ "$(<"$G/capacity")" -ge "$MIN" ] || { echo "battery under $MIN %, stop"; exit 1; }
	# The guard against heat uses the same switch: its stop must stay
	case $(<"$C/charge_behaviour") in auto | *"[auto]"*) ;; *) false ;; esac || { echo "charging is off already (heat, or another measurement): look first, then \"back\""; exit 1; }
	trap finish EXIT; trap 'exit 130' INT TERM HUP
	if [ -z "$NOTIMER" ]; then
		systemctl stop $UNIT.timer 2>/dev/null
		systemd-run --quiet --collect --unit=$UNIT --on-active=$(($1 + 60)) "$(readlink -f "$0")" back || exit 1
	fi
	echo inhibit-charge >"$C/charge_behaviour" && echo $LOW >"$C/input_current_limit" || exit 1
	# The driver takes the new limit at its next look, up to 10 s later
	[ "$(<"$C/online")" = 0 ] || { echo "with a cable: add 119 mA to each total, differences are right"; sleep "${FIRST:-25}"; }
}
cpu() { local _ u n s i w q r; read -r _ u n s i w q r _ </proc/stat; echo $((u + n + s + i + w + q + r)) $((i + w)); }
block() { # <seconds>: "<mean mA> <standard deviation> <readings> <CPU idle %>"
	local i v a b t0 i0 t1 i1 list=
	read -r t0 i0 <<<"$(cpu)"
	for ((i = 0; i < $1; i++)); do read -r v <"$G/current_now"; list+="$((-v / 1000)) "; sleep 1; done
	read -r t1 i1 <<<"$(cpu)"
	[ "$(<"$G/capacity")" -ge "$MIN" ] || { echo "battery under $MIN %, stop" >&2; return 1; }
	echo "$list" | awk -v idle=$((1000 * (i1 - i0) / (t1 - t0 + 1))) '{ for (i = 1; i <= NF; i++) { s += $i; q += $i * $i }
		m = s / NF; d = q / NF - m * m; printf "%.0f %.0f %d %.1f\n", m, sqrt(d > 0 ? d : 0), NF, idle / 10 }'
}
show() { echo "$(date +%T) $1: $2 mA, spread $3, $4 readings, CPU $5 % idle"; }
[ "$(id -u)" = 0 ] || [ -n "$GAUGE" ] || { echo "root only"; exit 2; }
case $1 in
run)
	start $(($2 + 90)); r=$(block "$2") || exit 1; show "${3:-now}" $r ;;
ab)
	T=$2 N=$3 NAME=$4 B=$5 AFTER=$6; [ -n "$AFTER" ] || { sed -n 4,14p "$0"; exit 2; }
	start $((N * 4 * (T + SETTLE + 5) + 90)); all=
	for ((k = 0; k < N; k++)); do for x in A B B A; do
		if [ $x = "$last" ]; then sleep 1; else bash -c "$([ $x = A ] && echo "$AFTER" || echo "$B")" >/dev/null || exit 1; sleep "$SETTLE"; fi
		last=$x; r=$(block "$T") || exit 1; show "$NAME $x" $r; all+="$x $r"$'\n'
	done; done
	# The error comes from the spread of the blocks of one kind
	echo "$all" | awk -v name="$NAME" 'NF { n[$1]++; s[$1] += $2; q[$1] += $2 * $2; c[$1] += $5 }
		END { for (x in n) { m[x] = s[x] / n[x]; v[x] = n[x] > 1 ? (q[x] - n[x] * m[x] * m[x]) / (n[x] - 1) / n[x] : 0; if (v[x] < 0) v[x] = 0 }
		printf "RESULT %s: A %.0f mA, B %.0f mA, B-A %+.0f mA, error +-%.0f, idle A %.1f B %.1f %%\n", name, m["A"], m["B"], m["B"] - m["A"], sqrt(v["A"] + v["B"]), c["A"] / n["A"], c["B"] / n["B"] }' ;;
status) status ;;
back) back; status ;;
*) sed -n 3,14p "$0"; exit 2 ;;
esac
