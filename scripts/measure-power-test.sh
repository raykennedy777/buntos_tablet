#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# measure-power-test.sh: tests measure-power.sh with a simulated charger and gauge (Linux, no root, about 40 s).
cd "$(dirname "$0")" || exit 1; T=$(mktemp -d); trap 'rm -rf $T' EXIT; bad=0
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; bad=1; fi; }
fresh() { mkdir -p $T/g $T/c; echo 58 >$T/g/capacity; echo -500000 >$T/g/current_now; echo "[auto] inhibit-charge" >$T/c/charge_behaviour; echo 3000000 >$T/c/input_current_limit; echo 1 >$T/c/online; }
m() { GAUGE=$T/g CHARGER=$T/c NOTIMER=1 FIRST=0 SETTLE=0 ./measure-power.sh "$@"; }
# The kernel shows "[auto] inhibit-charge", a write of the script leaves "auto"
is_back() { [[ "$(<$T/c/charge_behaviour) $(<$T/c/input_current_limit)" = @("auto"|"[auto] inhibit-charge")" 3000000" ]]; }
fresh; o=$(m run 2 x); ok "run: 500 mA" '[[ $o = *"x: 500 mA, spread 0, 2 readings"* ]]'; ok "run: charger is back" is_back
fresh; o=$(m ab 2 1 y "echo -400000 >$T/g/current_now" "echo -500000 >$T/g/current_now"); ok "ab: -100 mA" '[[ $o = *"RESULT y: A 500 mA, B 400 mA, B-A -100 mA"* ]]'
ok "ab: charger is back" is_back; ok "ab: the change is taken back" '[ "$(<$T/g/current_now)" = -500000 ]'
fresh; echo 34 >$T/g/capacity; o=$(m run 2 x); r=$?; ok "34 %: refused" '[ $r = 1 ] && [[ $o = *"under 35"* ]]'; ok "34 %: nothing changed" is_back
fresh; echo 34 >$T/g/capacity; o=$(MIN=5 m run 2 x); ok "MIN under 35 is not accepted" '[[ $o = *"under 35"* ]]'
fresh; echo "auto [inhibit-charge]" >$T/c/charge_behaviour; o=$(m run 2 x); ok "charging is off already: refused, stays off" '[[ $o = *"off already"* ]] && [ "$(<$T/c/charge_behaviour)" = "auto [inhibit-charge]" ]'
fresh; m run 20 x >/dev/null & sleep 2; ok "in a run: charging off, 100 mA" '[ "$(<$T/c/charge_behaviour) $(<$T/c/input_current_limit)" = "inhibit-charge 100000" ]'
pkill -TERM -f "measure-power.sh run 20 x"; wait; ok "TERM: charger is back" is_back
fresh; (sleep 2; echo 30 >$T/g/capacity) & m run 4 x >/dev/null 2>&1; ok "battery falls under 35 %: charger is back" is_back; wait
exit $bad
