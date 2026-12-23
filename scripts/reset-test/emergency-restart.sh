#!/bin/bash
# emergency-restart.sh --now: test for the restart hang (docs/issues/kernel.md). Root.
# Writes everything to disk, sets the file systems to read-only, then restarts at once. Linux does not
# switch off its devices or the watchdog first, as it does in a normal restart. Open apps are cut off.
set -eu
[ "${1-}" = --now ] && [ "$(id -u)" = 0 ] || { sed -n '2,4s/^# //p' "$0" >&2; exit 2; }
sync
echo "reset-test: emergency restart" > /dev/kmsg
echo u > /proc/sysrq-trigger		# read-only; the kernel does this in the background
for i in $(seq 20); do
	sleep .5
	! grep -qE '^[^ ]+ / [^ ]+ rw[, ]' /proc/mounts || continue
	sleep 1; echo b > /proc/sysrq-trigger
done
echo "The root file system did not become read-only. Nothing was restarted; restart normally." >&2
exit 1
