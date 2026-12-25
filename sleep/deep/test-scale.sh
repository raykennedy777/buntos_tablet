#!/bin/bash
# sleep/scale-deep-test.sh against a simulated tablet: test-scale.sh	(Linux, no root, about 00:00:20, the cases run at the same time)
D=$(cd "$(dirname "$0")/.." && pwd) ALL=$(mktemp -d)
trap 'rm -rf "$ALL"' EXIT
export REST=0
ok() { if grep -qE "$2" <<<"$3"; then echo "ok   $1"; else echo "FAIL $1: $3"; fi; }
fresh() {	# a new simulated tablet for one case
	export T=$ALL/$1; export SYSROOT=$T/r RTCWAKE=true SYSTEMCTL=$ALL/systemctl KLOG="eval cat $T/klog.txt #"; r=$T/r
	mkdir -p $r/sys/module/{mtk_dvfsrc,mt6897_sleep,mtk_wdt,apuboot}/parameters $r/sys/power/suspend_stats $r/sys/class/power_supply/x $r/run/deep-sleep $r/usr/lib/systemd/system-sleep $r/var/lib
	for f in mtk_dvfsrc/parameters/{scale,scale_deep,scale_dram} mt6897_sleep/parameters/infra_sleep mtk_wdt/parameters/sleep_timeout apuboot/parameters/result; do echo 0 >$r/sys/module/$f; done
	printf "used 1, init again 0.\nvoltage commands   ${VOLT:-0} different\n" >$r/sys/module/mtk_dvfsrc/parameters/scale_state
	echo 5 >$r/sys/power/suspend_stats/success; echo 0 >$r/sys/power/suspend_stats/fail; echo 0 >$r/sys/class/power_supply/x/online
	touch $r/run/deep-sleep/{ready,infra}; : >$T/klog.txt; echo 0 >$T/n
}
# suspend: the hook of the service and the one of the test run at the same time, then the "kernel" writes its lines
cat >$ALL/systemctl <<'E2'
#!/bin/bash
[ "$1" = suspend ] || { echo inactive; exit 3; }
r=$SYSROOT P=$r/sys/module/mt6897_sleep/parameters/infra_sleep n=$(($(cat $T/n) + 1)); echo $n >$T/n
wd=$(cat $r/sys/module/mtk_wdt/parameters/sleep_timeout)
h=$r/usr/lib/systemd/system-sleep/scale-deep-part; if [ -x $h ]; then $h pre & fi
sleep 0.3; [ ! -e $r/run/deep-sleep/infra ] || echo 2 >$P; wait
case $(cat $P) in 0) rel=0x6 ;; 1) rel=0x1e ;; 2) rel=0x1f ;; esac
rep=$((n % 2)); [ "$NOREP" != 1 ] || rep=0
a="as before" b=; [ "$n" != "$WRONG" ] || a="NOT as before" b="not "
s=3; [ "$n" != "$LIGHT" ] || s=1
[ "$wd" = 31 ] || s="without the watchdog"
{ echo "mtk-dvfsrc x: memory scaling was used, registers $a, $rep repairs, stage 3 ${b}allowed"
echo "mt6897-sleep: stage $s state 0x20180ff sodi 0 released $rel"
[ "$n" != "$FAULT" ] || echo "mtk-dvfsrc x: after the sleep: DRAM_0 is not as before: 0x1, now 0x2"
[ "$n" != "$CMD" ] || for i in 0 5 21 23 $MORE; do echo "mtk-dvfsrc x: after the sleep: voltage command $i is not as before"; done; } >$T/klog.txt
echo 0 >$P; c=$r/sys/power/suspend_stats; if [ "$n" = "$FAIL" ]; then echo 1 >$c/fail; else echo $((5 + n)) >$c/success; fi
E2
chmod +x $ALL/systemctl
run() { "$D/scale-deep-test.sh" "$@" 2>&1; }
clean() { v=$r/sys/module; echo "$(cat $v/mtk_dvfsrc/parameters/{scale,scale_deep} $v/mtk_wdt/parameters/sleep_timeout | tr -d '\n') $(ls $r/usr/lib/systemd/system-sleep | wc -l) $(ls $r/run/deep-sleep | tr '\n' ' ')"; }
C='^000 0 infra ready $'
(fresh a; o=$(run); ok "all good: three parts pass" "ALL PASSED" "$o"; ok "part 1: INFRA, not VCORE" "part-1-1: awake.*released 0x1e" "$o"; ok "part 0: neither" "part-0-1: awake.*released 0x6" "$o"; ok "all is as before" "$C" "$(clean)") >$ALL/a.out &
(fresh b; o=$(NEED=10 run 2); ok "ten sleeps" "PART 2 PASSED: 10 good sleeps, 5 after" "$o") >$ALL/b.out &
(fresh c; o=$(WRONG=2 run); ok "registers not as before: stop" "STOP: part-0-2: not allowed" "$o"; ok "no more sleeps" "^2$" "$(cat $T/n)"; ok "and clean" "$C" "$(clean)") >$ALL/c.out &
(fresh d; o=$(FAULT=2 run 1); ok "a register different after the sleep: stop" "STOP: part-1-2: a fault" "$o"; ok "and the hook is gone" "$C" "$(clean)") >$ALL/d.out &
(fresh e; o=$(LIGHT=1 run 2); ok "not stage 3: stop" "STOP: part-2-1: not the depth" "$o") >$ALL/e.out &
(fresh f; o=$(FAIL=1 run 2); ok "a failed sleep: stop" "STOP: part-2-1: the sleep did not start, or failed" "$o") >$ALL/f.out &
(fresh g; o=$(NOREP=1 MAX=4 run 2); ok "never a repair: no pass" "STOP: part 2: 4 good sleeps, none after a repair" "$o") >$ALL/g.out &
(fresh h; echo 1 >$r/sys/class/power_supply/x/online; o=$(run); ok "a charger: stop" "STOP: a charger" "$o"; ok "no sleep with it" "^0$" "$(cat $T/n)") >$ALL/h.out &
(fresh i; rm $r/run/deep-sleep/infra; o=$(run); ok "service not ready: stop" "STOP: the deep sleep service" "$o"; ok "no sleep without it" "^0$" "$(cat $T/n)") >$ALL/i.out &
(fresh j; echo "DRAM_0 1 2 DIFFERENT" >>$r/sys/module/mtk_dvfsrc/parameters/scale_state; o=$(run); ok "a state that is not clean: stop" "restart first" "$o"; ok "no sleep from it" "^0$" "$(cat $T/n)") >$ALL/j.out &
(fresh k; o=$(CMD=2 run 1); ok "the known voltage commands: go on" "PART 1 PASSED" "$o") >$ALL/k.out &
(fresh l; o=$(CMD=2 MORE=7 run 1); ok "another voltage command: stop" "STOP: part-1-2: a fault" "$o"; ok "and clean" "$C" "$(clean)") >$ALL/l.out &
(VOLT=8; fresh m; o=$(run 1); ok "voltage commands that stay different: stop" "STOP: part-1-1: 8 voltage commands do not come back" "$o") >$ALL/m.out &
wait
cat $ALL/*.out; ! grep -q ^FAIL $ALL/*.out
