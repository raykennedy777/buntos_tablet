#!/bin/bash
# test.sh: tb375fc-memory-scale against simulated files. Needs no tablet and no root.
A=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; bad=0
ok() { if [ "$2" = "$3" ]; then echo "ok   $1"; else bad=1; echo "FAIL $1: '$2', expected '$3'"; fi; }
export P=$W/p D=$W/d SLEPT=$W/slept DMESG=$W/dmesg SYSTEMCTL=$W/systemctl SYSTEMD_RUN=$W/systemd-run
fresh() { rm -rf "$P" "$D" "$SLEPT"; mkdir -p "$P"; echo 0 | tee "$P/scale" "$P/scale_deep" >"$P/scale_dram"; : >"$W/log"; : >"$W/calls"; echo 0 >"$W/active"; }
printf '#!/bin/sh\ncat %s\n' "$W/log" >"$DMESG"
printf '#!/bin/sh\ncase "$*" in *is-active*) exit $(cat %s) ;; esac; echo "systemctl $*" >>%s\n' "$W/active" "$W/calls" >"$SYSTEMCTL"
printf '#!/bin/sh\necho "run $*" >>%s\n' "$W/calls" >"$SYSTEMD_RUN"; chmod +x "$DMESG" "$SYSTEMCTL" "$SYSTEMD_RUN"
m() { sh "$A/tb375fc-memory-scale" "$@"; }
line() { echo "[ 1.0] mt6897-sleep: stage $1 state 0x20180ff sodi 0 released $2" >>"$W/log"; }
v() { echo "$(cat "$P/scale") $(cat "$P/scale_deep") $([ -e "$D/on" ] && echo mark) $(grep -c '^run' "$W/calls")"; }
fresh; m start >/dev/null; ok "at the boot: waits, no mark" "$(v)" "0 0  0"
line 1 0x0; m post; ok "a sleep at the charger: waits" "$(v)" "0 0  0"
line 3 0x1f; line 2 0x0; m post; ok "the last sleep was light: waits" "$(v)" "0 0  0"
line 3 0x1f; m post; ok "a deep sleep: starts later" "$(v)" "0 0  1"
ok "5 s later, with this script" "$(grep '^run' "$W/calls")" "run --quiet --collect --unit=tb375fc-memory-scale-later --on-active=5 --timer-property=AccuracySec=100ms $(readlink -f "$A/tb375fc-memory-scale") start"
: >"$W/calls"; m pre; ok "a new sleep before that stops it" "$(cat "$W/calls")" "systemctl stop tb375fc-memory-scale-later.timer"
line 1 0x0; m post; ok "after any later sleep it is asked for again" "$(v)" "0 0  1"
m start >/dev/null; ok "then it is on" "$(v)" "2 1 mark 1"
line 3 0x1f; m post; ok "on already: nothing" "$(v)" "2 1 mark 1"
m stop; ok "stop" "$(v)" "0 1  1"
echo 3 >"$W/active"; m post; ok "the service is off: nothing" "$(v)" "0 1  1"
fresh; mkdir "$D"; : >"$D/on"; : >"$SLEPT"; m start >/dev/null; ok "after a hang: stays off, mark stays" "$(v)" "0 0 mark 0"; m stop; ok "stop keeps the mark" "$(v)" "0 0 mark 0"
fresh; rm "$P/scale_deep"; : >"$SLEPT"; m start >/dev/null; ok "old kernel" "$(cat "$P/scale")" 0
exit $bad
