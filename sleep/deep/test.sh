#!/bin/bash
# test.sh: deep-sleep against a simulated /sys. Needs no tablet and no root.
A=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; n=0 bad=0
ok() { n=$((n + 1)); if [ "$2" = "$3" ]; then echo "ok   $1"; else bad=$((bad + 1)); echo "FAIL $1: '$2', expected '$3'"; fi; }
fresh() {
	rm -rf "$W/r"; export SYSROOT=$W/r RELEASE=x PULSE=0 SETTLE=0 TRIES=2 WAIT=0; M=$SYSROOT/sys/module D=$SYSROOT/sys/kernel/debug
	mkdir -p $M/{mtk_scanout,mt6897_sleep,mt6897_vcp,mtk_smi,mtk_mcupm,clk_mt6897_apmixedsys,mediatek_drm}/parameters $D/{mtk-power-test,spmlog,mt6897-vcp} \
		$SYSROOT/{run,var/lib/sleep-log/x,sys/class/power_supply/mt6375-charger}
	touch $M/mtk_scanout/parameters/{required,pictures} $D/mtk-power-test/{always_on,off} $SYSROOT/var/lib/sleep-log/x/{spmlog,clkoff}.ko
	for p in mt6897_sleep/parameters/{stage,mem_sleep,infra_sleep,wake_timer} mtk_mcupm/parameters/sleep_sync mt6897_vcp/parameters/mmdvfs_init mtk_smi/parameters/gce_idle; do echo 0 >$M/$p; done
	echo Y >$M/clk_mt6897_apmixedsys/parameters/keep_univpll; echo Y >$M/mediatek_drm/parameters/keep_power; echo 0 >$D/mt6897-vcp/hold
	echo 0 >$SYSROOT/sys/class/power_supply/mt6375-charger/online; regs 00000000 00000000; : >$W/calls
}
# regs <hwv 0f90> <spm 800>: the old reading before [now] must not count
regs() { printf 'spm 800 00000020\nhwv 0f90 00000006\n[last] ns 1\nspm 800 00000020\n[now] ns 2\nspm 800 %s\nhwv 0f90 %s\n' "$2" "$1" >$SYSROOT/sys/kernel/debug/spmlog/state; }
for t in modprobe insmod systemctl systemd-run; do printf '#!/bin/sh\necho "%s $*" >>%s\n' $t "$W/calls" >$W/$t; chmod +x $W/$t; done
export MODPROBE=$W/modprobe INSMOD=$W/insmod SYSTEMCTL=$W/systemctl SYSTEMD_RUN=$W/systemd-run DMESG=$W/dmesg NMCLI=$W/nmcli RELEASE_POWER=$A/../../scripts/display-power/release-power
printf '#!/bin/sh\ncat %s\n' "$W/log" >$W/dmesg; printf '#!/bin/sh\ncat %s\n' "$W/net" >$W/nmcli; chmod +x $W/dmesg $W/nmcli; : >$W/log; echo wlan0:connected >$W/net
command -v timeout >/dev/null || { printf '#!/bin/sh\nshift; exec "$@"\n' >$W/timeout; chmod +x $W/timeout; PATH=$PATH:$W; }
ds() { sh "$A/deep-sleep" "$@" >>$W/out 2>&1; }
get() { cat "$M/$1" 2>/dev/null; }
marks() { cat $SYSROOT/var/lib/deep-sleep/marks 2>/dev/null || echo 0; }
stage() { get mt6897_sleep/parameters/stage; }

fresh; ds on
ok "all switches" "$(stage) $(get mt6897_sleep/parameters/mem_sleep) $(get mt6897_vcp/parameters/mmdvfs_init) $(get mtk_smi/parameters/gce_idle) $(get clk_mt6897_apmixedsys/parameters/keep_univpll) $(get mediatek_drm/parameters/keep_power)" "1 1 1 1 0 0"
ok "mm-infra released last" "$(cat $D/mtk-power-test/always_on)" "mm-infra 0"
ok "ready, no mark" "$([ -e $SYSROOT/run/deep-sleep/ready ] && echo yes) $(marks)" "yes 0"
ds pre; ok "battery: stage 3, radios off, mark" "$(stage) $(grep -c 'modprobe -r btmtkbeif mt7921soc' $W/calls) $(marks)" "3 1 1"
ds post; ok "wake-up: stage 1, radios on, no mark" "$(stage) $(grep -c '^modprobe mt7921soc' $W/calls) $(grep -c 'restart.*buntos-bluetooth' $W/calls) $(marks)" "1 1 1 0"
ds post; ok "a second post does nothing" "$(grep -c '^modprobe mt7921soc' $W/calls)" 1
regs 0 00000020; ds pre; ok "wake signal of the radios: stage 1" "$(stage)" 1; ds post
regs 0 ""; ds pre; ok "no reading: stage 1" "$(stage)" 1; ds post
regs 0 000001d0; ds pre; ok "other wake signals: stage 3" "$(stage)" 3; ds post
echo 1 >$SYSROOT/sys/class/power_supply/mt6375-charger/online; : >$W/calls; ds pre; ds post
ok "charger: nothing" "$(stage) $(wc -l <$W/calls | tr -d ' ') $(marks)" "1 0 0"
fresh; regs 00000006 00000000; ds on; ok "vote of the video firmware: univpll stays, rest on" "$(get clk_mt6897_apmixedsys/parameters/keep_univpll) $(stage)" "Y 1"
fresh; rm $SYSROOT/var/lib/sleep-log/x/clkoff.ko; ds on; ds pre; ok "other kernel: nothing changed" "$(stage) $(get mediatek_drm/parameters/keep_power) $(marks)" "0 Y 0"
fresh; echo x >$W/x; rm $M/mtk_scanout/parameters/required; mkdir $M/mtk_scanout/parameters/required; ds on
ok "no picture mapping: no deep sleep, keep_power 0" "$(stage) $(get mediatek_drm/parameters/keep_power) $(marks) $([ -e $SYSROOT/run/deep-sleep/ready ] && echo ready)" "0 0 0 "
fresh; ds on; ds pre; rm -rf $SYSROOT/run/*; ds on; ok "1 failed sleep: tries again, mark stays" "$(stage) $(marks)" "1 1"
ds pre; ok "the sleep after it is deep" "$(stage) $(marks)" "3 2"; rm -rf $SYSROOT/run/*; ds on; ds pre; ok "also after 2" "$(stage) $(marks)" "3 3"
rm -rf $SYSROOT/run/*; echo 0 >$M/mt6897_sleep/parameters/stage; ds on; ds pre
ok "3 failed sleeps with good starts between: off" "$(stage) $(marks)" "0 3"
fresh; ds on; ds pre; rm -rf $SYSROOT/run/*; ds on; ds pre; ds post; ok "a good sleep forgets the failure" "$(marks)" 0
fresh; mkdir -p $SYSROOT/var/lib/deep-sleep; echo 3 >$SYSROOT/var/lib/deep-sleep/marks; ds on; ds pre; ok "3 failures: off" "$(stage) $(get mediatek_drm/parameters/keep_power)" "0 Y"
ds retry; ds on; ok "retry" "$(stage) $(marks)" "1 0"
fresh; SETTLE=30 sh "$A/deep-sleep" on >/dev/null 2>&1 & p=$!; sleep 1; m=$(marks); kill $p; wait $p; ok "shutdown soon after the start: mark gone" "$m $(marks)" "1 0"
infra() { echo "$(get mt6897_sleep/parameters/infra_sleep) $(get mt6897_sleep/parameters/wake_timer) $(get mtk_mcupm/parameters/sleep_sync)"; }
apu() { fresh; mkdir -p $SYSROOT/var/lib/deep-sleep $M/apuboot/parameters; touch $SYSROOT/var/lib/{deep-sleep/infra,sleep-log/x/{apuboot,usbback}.ko}; echo "$1" >$M/apuboot/parameters/result; }
fresh; touch $SYSROOT/var/lib/sleep-log/x/apuboot.ko; ds on; ds pre; ok "without the file infra: no apuboot, INFRA stays" "$(grep -c apuboot $W/calls) $(infra)" "0 0 0 0"
apu 0; ds on; ok "apuboot loaded, nothing set while awake" "$(grep -c apuboot $W/calls) $(infra)" "1 0 0 0"
ok "USB repair loaded, Wi-Fi check after the start" "$(grep -c usbback $W/calls) $(grep -c '^systemd-run.*wifi' $W/calls)" "1 1"
ds pre; ok "INFRA off with the safety timer" "$(stage) $(infra)" "3 2 600 1"; ds post; ok "awake: taken back" "$(stage) $(infra)" "1 0 0 0"
regs 0 00000020; ds pre; ok "wake signal: stage 1, INFRA stays" "$(stage) $(infra)" "1 0 0 0"; ds post
# hang: the tablet stops in this sleep, and starts again
hang() { ds pre; rm -rf $SYSROOT/run/*; for i in infra_sleep wake_timer; do echo 0 >$M/mt6897_sleep/parameters/$i; done; echo 0 >$M/mtk_mcupm/parameters/sleep_sync; ds on; }
regs 0 00000000; hang; ds pre; ok "after 1 failed sleep: INFRA goes off again" "$(stage) $(infra) $(marks)" "3 2 600 1 2"; ds post
hang; hang; ds pre; ok "after 2 in a row: deep, but INFRA stays" "$(stage) $(infra) $(marks)" "3 0 0 0 3"
ds post; rm -rf $SYSROOT/run/*; ds on; ds pre; ok "a good sleep later does not turn INFRA on again" "$(stage) $(infra) $(marks)" "3 0 0 0 1"
ds post; ds retry; rm -rf $SYSROOT/run/*; ds on; ds pre; ok "retry turns it on" "$(infra)" "2 600 1"
apu 0; printf '#!/bin/sh\ncase $* in *usbback*) exit 1 ;; esac\n' >$W/insmod2; chmod +x $W/insmod2; INSMOD=$W/insmod2 ds on; ds pre; ok "no USB repair: deep, INFRA stays" "$(stage) $(infra)" "3 0 0 0"; ds post
apu -110; ds on; ds pre; ok "the APU does not answer: deep, INFRA stays" "$(stage) $(infra)" "3 0 0 0"
ds post; ok "the Wi-Fi check runs after the start and after a wake-up" "$(grep -c '^systemd-run.*wifi' $W/calls)" 2
apu 0; hang; ds pre; ds post; ok "a good sleep forgets the failed one" "$(ls $SYSROOT/var/lib/deep-sleep | grep -c infra-try)" 0
# A restart while the AI processor starts (seen on 2026-12-25): the start ends with TERM, that is no failure
apu 0; printf '#!/bin/sh\ncase $* in *apuboot*) sleep 2 ;; esac\n' >$W/insmod3; chmod +x $W/insmod3
INSMOD=$W/insmod3 sh "$A/deep-sleep" on >/dev/null 2>&1 & p=$!; sleep 1; m=$(ls $SYSROOT/var/lib/deep-sleep | grep -c infra-try); kill $p; wait $p
ok "restart in the start: no failure stays" "$m $(ls $SYSROOT/var/lib/deep-sleep | grep -c infra-try) $(marks)" "1 0 0"
apu 0; rm $SYSROOT/var/lib/sleep-log/x/*.ko; mkdir -p $SYSROOT/lib/modules/x/kernel/drivers/soc/mediatek/tb375fc-sleep; ds on; ds pre
ok "modules of the kernel: loaded by name, INFRA off" "$(grep -c '^insmod' $W/calls) $(grep -cE '^modprobe (spmlog|clkoff mask=8191|usbback|apuboot)$' $W/calls) $(stage) $(infra)" "0 4 3 2 600 1"; ds post
bad3() { for i in 1 2 3; do echo "wlan0: authentication with x timed out"; done; }
: >$W/calls; bad3 >$W/log; ds wifi; ok "Wi-Fi connected: nothing" "$(grep -vc is-active $W/calls)" 0
echo wlan0:disconnected >$W/net; ds wifi; ok "only old timeouts: nothing" "$(grep -vc is-active $W/calls)" 0
# Each load of the driver gives 3 new timeouts, or a connection from load number $W/good on
printf '#!/bin/sh\necho "modprobe $*" >>%s\nn=$(grep -c "^modprobe mt7921soc" %s)\n[ "$n" -ge "$(cat %s)" ] && echo wlan0:connected >%s\nexit 0\n' $W/calls $W/calls $W/good $W/net >$W/modprobe
printf '#!/bin/sh\ncat %s; for i in 1 2 3; do echo "wlan0: authentication with x timed out" >>%s; done\n' $W/log $W/log >$W/dmesg
echo 1 >$W/good; ds wifi; ok "no login: both off and on, one time" "$(grep -c 'modprobe -r btmtkbeif mt7921soc' $W/calls) $(grep -c 'restart buntos-bluetooth' $W/calls)" "1 1"
echo wlan0:disconnected >$W/net; echo 99 >$W/good; : >$W/calls; ds wifi; ok "never a login: stops after 5" "$(grep -c 'modprobe -r btmtkbeif mt7921soc' $W/calls)" 5
echo wlan0:disconnected >$W/net; echo 4 >$W/good; : >$W/calls; ds wifi; ok "login after 4 loads: the log says so" "$(grep -c 'modprobe -r btmtkbeif mt7921soc' $W/calls) $(grep -c 'logs in after 4' $SYSROOT/var/lib/deep-sleep/log)" "4 1"
printf '#!/bin/sh\necho "systemctl $*" >>%s\n[ $1 = is-active ] && [ $(grep -c is-active %s) -lt 5 ] && echo activating\nexit 0\n' $W/calls $W/calls >$W/systemctl
echo wlan0:disconnected >$W/net; echo 1 >$W/good; : >$W/calls; ds wifi; ok "waits for the boot service, then loads" "$(grep -c is-active $W/calls) $(grep -n 'modprobe -r' $W/calls | cut -d: -f1)" "5 7"
echo "$n checks, $bad failed"; [ $bad = 0 ]
