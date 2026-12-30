#!/bin/bash
# normal-restart-test.sh <k> [sleep]: one normal restart (no workaround) with the watchdog on. With "sleep": a deep sleep of 12 s first.
cd "$(dirname "$0")/../.."; . scripts/addresses.sh; IP=$TABLET; k=$1
up() { ping -c1 -t1 $IP >/dev/null 2>&1; }
if [ "$2" = sleep ]; then
	scripts/tablet-root.sh <<'E2' >/dev/null || { echo "$k NOROOT"; exit 1; }
for i in $(seq 90); do [ -e /run/deep-sleep/infra ] && [ -e /run/deep-sleep/ready ] && break; sleep 1; done; sleep 5; systemctl stop afk-awake 2>/dev/null; rtcwake -m no -s 16 >/dev/null; systemd-run --quiet --on-active=1 systemctl suspend
E2
	sleep 20; for i in $(seq 60); do ssh -o ConnectTimeout=2 ray@$IP true 2>/dev/null && break; sleep 1; done
fi
scripts/tablet-root.sh <<'E2' || { echo "$k NOROOT"; exit 1; }
systemd-run --quiet --collect --unit=afk-awake systemd-inhibit --what=sleep:idle --who=tests --why="unattended tests" --mode=block sleep infinity 2>/dev/null
echo "sleep: $(dmesg | grep -oE 'released 0x[0-9a-f]+' | tail -1)"; touch /run/normal-restart; sync; systemd-run --quiet --on-active=1 systemctl reboot
E2
b=0; for i in $(seq 200); do up || { b=$(date +%s); break; }; sleep 0.3; done
while ! up; do [ $(($(date +%s) - b)) -lt 240 ] || { echo "$k NOPING after 240 s"; exit 1; }; sleep 0.3; done; t=$(($(date +%s) - b))
for i in $(seq 20); do r=$(timeout 25 scripts/tablet-root.sh <<'E2'
systemd-run --quiet --collect --unit=afk-awake systemd-inhibit --what=sleep:idle --who=tests --why="unattended tests" --mode=block sleep infinity
f=$(find /run/buntos/pstore /var/lib/systemd/pstore /sys/fs/pstore -name 'console*' -newermt "$(uptime -s) 2 minutes ago" 2>/dev/null | head -1)
echo "$(grep -oE 'lk_bootreason=[^ ]+' /proc/cmdline) | $(grep -aoE 'restart-fix: normal restart[^,]*|reboot: Restarting.*' "$f" 2>/dev/null | tr '\n' ';') | failed: $(systemctl --failed --no-legend | wc -l) | $(grep -c 'authentication with .* timed out' < <(dmesg)) Wi-Fi timeouts"
E2
) && [ -n "$r" ] && break; sleep 2; done
echo "$k${2:+ after a sleep}: network back after $t s | $r"
