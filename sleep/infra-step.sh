#!/bin/bash
# infra-step.sh: one step of the ladder in docs/research/mt6897-infra-off.md, as root on the tablet, on battery, without a user.
#   infra-step.sh [-d] <label> [--secs <n>] [<parameter>=<value> ...] ["lpmset:<command>" ...]
#   infra-step.sh read	what is known of all steps, also after a reset by the watchdog
# -d runs it detached: the radios go off, and SSH with them. Parameters: those of mt6897_sleep (0340 to 0345), and sleep_sync.
# After each start it first saves the marks of the last sleep, then does prep.sh. Each step starts from the default values.
# Only a restart takes back "boot_setup" and "lpmset:peri", so the next step then refuses to run without one.
R=${SYSROOT:-} A=$(dirname "$(readlink -f "$0")") O=$R/var/lib/sleep-log/infra
P=$R/sys/module/mt6897_sleep/parameters SYNC=$R/sys/module/mtk_mcupm/parameters/sleep_sync L=$R/sys/kernel/debug/lpmset
AUTO=${AUTO:-$A/auto-test.sh} PREP=${PREP:-$A/prep.sh}
die() { echo "infra-step: $*" >&2; exit 1; }
say() { echo "$(date '+%F %T') $*" | tee -a "$O/log"; sync; }
put() { echo "$1" >"$2" || die "cannot write $1 to $2"; }

[ -n "$1" ] || { sed -n '2,9s/^# \{0,1\}//p' "$0"; exit 1; }
[ "$1" != read ] || { cat "$O/log"; exit; }
[ "$(id -u)" = 0 ] || [ -n "$R" ] || die "run it as root"
if [ "$1" = -d ]; then
	shift
	systemd-run --quiet --collect --unit=infra-step "$(readlink -f "$0")" "$@" && echo "runs as infra-step.service"
	exit
fi
label=$1 secs=15; shift
[[ $label =~ ^[a-z0-9-]+$ ]] || die "a label has only a-z, 0-9 and -"
[ "$1" != --secs ] || { secs=$2; shift 2; }
# Above 20 s auto-test.sh does not arm the watchdog
[ "$secs" -le 20 ] 2>/dev/null || die "not longer than 20 s without a user"
[ -e "$P/infra_sleep" ] || die "this kernel has no patch 0340"
[ ! -e "$R/run/deep-sleep/ready" ] || die "the permanent deep sleep is on"
[ ! -e "$R/run/infra-step.dirty" ] || die "restart first: the last step changed what only a restart takes back"
mkdir -p "$O"

if [ ! -e "$R/run/infra-step.ready" ]; then
	# Before the first sleep of this start, which writes new marks
	last=$(tail -1 "$O/log" 2>/dev/null)
	case $last in *": start"*) say "RESET in ${last#* * }" ;; esac
	f=$O/marks-$(date +%H%M%S)
	put 2 "$P/crumbs"
	dmesg | grep -E 'mt6897-sleep|ramoops' >"$f"
	say "new start, marks in $f"
	"$PREP" >"$O/prep" 2>&1 || { tail -3 "$O/prep"; die "prep.sh failed"; }
	[ -e "$L" ] || insmod "$R/var/lib/sleep-log/$(uname -r)/lpmset.ko" || die "lpmset does not load"
	touch "$R/run/infra-step.ready"
fi

for p in infra_sleep pcm_flags_set pcm_flags1_set wake_timer devapc_restore; do put 0 "$P/$p"; done
put 0 "$SYNC"
put 1 "$P/crumbs"
for a; do
	case $a in
	lpmset:*) case $a in *:peri*) touch "$R/run/infra-step.dirty" ;; esac; put "${a#lpmset:}" "$L" ;;
	sleep_sync=*) put "${a#*=}" "$SYNC" ;;
	infra_sleep=* | pcm_flags_set=* | pcm_flags1_set=* | wake_timer=* | devapc_restore=*) put "${a#*=}" "$P/${a%%=*}" ;;
	boot_setup=*) touch "$R/run/infra-step.dirty"; put "${a#*=}" "$P/boot_setup" ;;
	*) die "unknown: $a" ;;
	esac
done
M="infra-step $$ $label"
echo "$M" >"${KMSG:-/dev/kmsg}"
say "$label: start, $secs s, $*"
"$AUTO" --secs "$secs" step k9-stage3-noradio >"$O/$label.run" 2>&1 && r=PASSED || r="ended with an error"
dmesg | awk -v m="$M" 'n { print } index($0, m) { n = 1 }' >"$O/$label.dmesg"
for p in infra_sleep pcm_flags_set pcm_flags1_set wake_timer devapc_restore; do put 0 "$P/$p"; done
say "$label: awake again, $r. $(grep -oE 'released 0x[0-9a-f]+' "$O/$label.dmesg" | tail -1) $(grep -oE 'woke [0-9]+s before.*' "$O/$label.run" | tail -1)"
grep 'mt6897-sleep' "$O/$label.dmesg" | tail -12 | tee -a "$O/log"
sync
