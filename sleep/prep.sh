#!/bin/bash
# prep.sh: as root, after each restart: every switch that passed on kernel -9 (docs/issues/power.md), for sleep tests.
# A restart takes all of it back. For the deepest set that passes, on kernel -10 and later only the last line. On -9 also:
#   insmod /var/lib/sleep-log/<release>/lpmset.ko
#   for r in 2 3 4; do echo "peri $r 0x7ffed" >/sys/kernel/debug/lpmset; done	(never "peri 1": the tablet does not wake)
#   touch /run/radio-off-test	(before each sleep)
A=$(dirname "$(dirname "$(readlink -f "$0")")") L=/var/lib/sleep-log/$(uname -r)
[ "$(id -u)" = 0 ] || { echo "run it as root" >&2; exit 1; }
lsmod | grep -q ^spmlog || insmod "$L/spmlog.ko" || exit 1
echo 1 >/sys/module/spmlog/parameters/extra
sh "$A/scripts/display-power/release-power" || exit 1
# clkoff always answers "No such device": the work is done and nothing stays loaded
insmod "$L/clkoff.ko" mask="${CLKOFF:-8191}" 2>/dev/null
"$A/sleep/auto-test.sh" step k8-mmdvfs | tail -2
[ "${PIPESTATUS[0]}" = 0 ] || exit 1
echo 1 >/sys/module/mtk_smi/parameters/gce_idle
echo "mm-infra 0" >/sys/kernel/debug/mtk-power-test/always_on
echo 0 >/sys/module/clk_mt6897_apmixedsys/parameters/keep_univpll
[ ! -e /sys/module/mt6897_sleep/parameters/mem_sleep ] || echo 1 >/sys/module/mt6897_sleep/parameters/mem_sleep
# A monitor that went off before keep_power was 0 keeps its power, and with it the memory, on in each sleep
if [ "$(cat /sys/class/drm/card*-DP-1/enabled)" = disabled ] &&
	[ "$(cat /sys/bus/platform/devices/14404000.ovl/power/runtime_status)" = active ]; then
	echo "the monitor output still has power: plug the dock's monitor in and out once" >&2
fi
echo "prep done"
