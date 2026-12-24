#!/usr/bin/env bash
# Unattended rtcwake sleep-test runner for Lenovo Xiaoxin Pad Pro 12.7 (TB375FC).
#
# Designed to be launched detached over Wi-Fi/Tailscale while the tablet is
# unplugged on battery (USB triggers charge-sleep 10 s wakes, skips sleep-log,
# and holds mtu3 / PERISYS bit 17 / univpll).
#
# Example remote launch from Mac or Legion:
#   ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach k8'
#   ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach k9'
#   ssh ray@xiaoxin-pad 'sudo /home/ray/Projects/buntos_tablet/sleep/auto-test.sh --detach soak 1800'
#
# After the tablet wakes (or auto-reboots via mtk_wdt sleep_timeout), inspect:
#   /var/lib/sleep-log/auto-latest/report.log
#   /var/lib/sleep-log/auto-latest/state

set -euo pipefail

SELF=$(readlink -f "$0")
SCRIPT_DIR=$(dirname "$SELF")
REPO_DIR=$(dirname "$SCRIPT_DIR")

# Overridable environment for offline mock testing
SYSROOT=${SYSROOT:-}
SYS="${SYSROOT}/sys"
RUN_DIR="${SYSROOT}/run"
SLEEP_LOG_DIR=${SLEEP_LOG_DIR:-"${SYSROOT}/var/lib/sleep-log"}
SYSTEM_SLEEP_DIR=${SYSTEM_SLEEP_DIR:-"${SYSROOT}/usr/lib/systemd/system-sleep"}
RTCWAKE_CMD=${RTCWAKE_CMD:-rtcwake}
SYSTEMCTL_CMD=${SYSTEMCTL_CMD:-systemctl}
SYSTEMD_RUN_CMD=${SYSTEMD_RUN_CMD:-systemd-run}
INHIBIT_CMD=${INHIBIT_CMD:-systemd-inhibit}
DMESG_CMD=${DMESG_CMD:-dmesg}
SYNC_CMD=${SYNC_CMD:-sync}
PYTHON_CMD=${PYTHON_CMD:-python3}
ALLOW_NONROOT=${ALLOW_NONROOT:-0}

# Defaults
SHORT_SECS=15
WDT_TIMEOUT=31
CONSOLE_SUSPEND_MODE="auto" # auto | force-no | keep
WAIT_INHIBIT=90
START_WAIT=60 # seconds awake that a sleep may take to start and to finish
POST_SETTLE=5
WIFI_WAIT=25
ALLOW_USB=0
MIN_BATTERY=20
SPM_REG_H=""
RELEASE_DISPLAY=0
DETACH=0
DRY_RUN=0

# Runtime state (for EXIT trap cleanup)
RUN_OUT_DIR=""
REPORT_FILE=""
STATE_FILE=""
WDT_ARMED_BY_US=0
CONSOLE_SUSPEND_SAVED=""
WOKE_AT=0
RADIO_OFF_ARMED_BY_US=0

usage() {
	cat <<'EOF'
Usage: sleep/auto-test.sh [options] <command> [args...]

Commands:
  status               Show battery/USB, sleep switches, inhibitors, and latest run
  k8                   Run kernel -8 ladder (mmdvfs_init, gce_idle, mm-infra, keep_univpll)
  k9                   Run kernel -9 ladder (vufs_vccq, mt6897_sleep 1/2/3, btmtkbeif,
                       mt7921soc, combined stage=3, mtk_connsys lp_mode)
  soak [secs]          Run one unattended battery-current soak sleep (default: 1800 s;
                       watchdog sleep_timeout is never armed for >20 s sleeps)
  step <name>          Run a single named step (see `list`)
  list                 List available named steps
  last                 Print /var/lib/sleep-log/auto-latest/report.log

Options:
  --secs <N>           Duration for short pass/fail sleeps (default: 15)
  --wdt <N>            One-shot mtk_wdt sleep_timeout in seconds for short sleeps <=20 s
                       (default: 31; 0 disables watchdog arming)
  --no-wdt             Alias for --wdt 0
  --no-console-suspend Disable printk.console_suspend during every sleep step
  --keep-console-suspend Never modify printk.console_suspend
  --wait-inhibit <N>   Max seconds to wait for blocking sleep inhibitors (default: 90)
  --settle <N>         Seconds to wait after resume before checking state (default: 5)
  --wifi-wait <N>      Seconds to wait for Wi-Fi interface after resume (default: 25; 0 skips)
  --allow-usb          Allow running with USB charger online (use only for awake checks)
  --min-battery <N>    Minimum battery % to start (default: 20)
  --spm-reg-h <path>   Path to stock spm_reg.h for spm-requests.py (default: auto or '-')
  --release-display    Run scripts/display-power/release-power before sleep steps
  --detach             Re-exec detached via systemd-run (safe when launching over SSH)
  --dry-run            Log every action without mutating sysfs or suspending
  -h, --help           Show this help
EOF
}

list_steps() {
	cat <<'EOF'
Available steps:
  baseline             One short sleep with current switches unchanged
  spmlog-extra         Enable spmlog extra=1 (SRCLKEN_RC + DVFSRC reads)
  k8-mmdvfs            Kernel -8: mmdvfs_init=1 + VCP hold/release + check hwv 0xf90
  k8-gce-idle          Kernel -8: gce_idle=1 + short sleep + check GCE in [last]
  k8-mm-infra          Kernel -8: release mm-infra + short sleep (risky, console_suspend=N)
  k8-univpll           Kernel -8: keep_univpll=0 (requires 0xf90==0) + short sleep (highest risk)
  k9-vufs              Kernel -9: awake check that vufs_vccq mode errors are gone in dmesg
  k9-audio-0290        Kernel -9: short sleep check for AUDIO absence in [last]
  k9-stage1            Kernel -9: mt6897_sleep stage=1 + short sleep
  k9-stage2            Kernel -9: mt6897_sleep stage=2 + short sleep
  k9-stage3-noradio    Kernel -9: mt6897_sleep stage=3 via radio-off-test hook + short sleep
  k9-bt-awake          Kernel -9: awake /sys/kernel/debug/btmtkbeif/own cycle test
  k9-bt-sleep          Kernel -9: btmtkbeif sleep_fw_own=1 + short sleep (stage=1)
  k9-bt-sleep-blank    Kernel -9: btmtkbeif sleep_fw_own=2 (WMT blank) + short sleep
  k9-wifi-sleep        Kernel -9: mt7921soc sleep_fw_own=1 + short sleep (stage=1)
  k9-radios-stage3     Kernel -9: BT + Wi-Fi sleep_fw_own=1 + mt6897_sleep stage=3 + short sleep
  k9-connsys-lp        Kernel -9: mtk_connsys lp_mode=1 awake check + short sleep
EOF
}

ts() { date '+%F %T'; }

log() {
	local line
	line="[$(ts)] $*"
	echo "$line"
	if [ -n "$REPORT_FILE" ]; then
		echo "$line" >> "$REPORT_FILE"
	fi
}

die() {
	log "ERROR: $*"
	if [ -n "$STATE_FILE" ]; then
		write_state "${CURRENT_STEP:-preflight}" "failed" "$*"
	fi
	exit 1
}

write_state() {
	local step=$1 phase=$2 note=${3:-}
	[ -n "$STATE_FILE" ] || return 0
	{
		echo "TIMESTAMP=$(ts)"
		echo "STEP=$step"
		echo "PHASE=$phase"
		echo "NOTE=$note"
	} > "$STATE_FILE"
	if [ "$DRY_RUN" -eq 0 ]; then
		"$SYNC_CMD" 2>/dev/null || true
	fi
}

sys_read() {
	local p=$1
	if [ -r "$p" ]; then
		cat "$p" 2>/dev/null || true
	fi
}

sys_write() {
	local p=$1 val=$2
	if [ "$DRY_RUN" -eq 1 ]; then
		log "[dry-run] echo '$val' > $p"
		return 0
	fi
	[ -e "$p" ] || die "missing sysfs/debugfs path: $p"
	printf '%s\n' "$val" > "$p" || die "failed writing '$val' to $p"
}

wdt_param() {
	echo "$SYS/module/mtk_wdt/parameters/sleep_timeout"
}

stage_param() {
	if [ -e "$SYS/module/mt6897_sleep/parameters/stage" ]; then
		echo "$SYS/module/mt6897_sleep/parameters/stage"
	elif [ -e "$SYS/module/stocksleep/parameters/stage" ]; then
		echo "$SYS/module/stocksleep/parameters/stage"
	else
		echo ""
	fi
}

disarm_wdt() {
	local p
	p=$(wdt_param)
	if [ -w "$p" ] && [ "$DRY_RUN" -eq 0 ]; then
		printf '0\n' > "$p" 2>/dev/null || true
	elif [ "$DRY_RUN" -eq 1 ] && [ "$WDT_ARMED_BY_US" -eq 1 ]; then
		log "[dry-run] echo '0' > $p"
	fi
	WDT_ARMED_BY_US=0
}

restore_console_suspend() {
	local p="$SYS/module/printk/parameters/console_suspend"
	if [ -n "$CONSOLE_SUSPEND_SAVED" ]; then
		if [ "$DRY_RUN" -eq 1 ]; then
			log "[dry-run] restore $p=$CONSOLE_SUSPEND_SAVED"
		elif [ -w "$p" ]; then
			printf '%s\n' "$CONSOLE_SUSPEND_SAVED" > "$p" 2>/dev/null || true
		fi
		CONSOLE_SUSPEND_SAVED=""
	fi
}

cleanup() {
	disarm_wdt
	restore_console_suspend
	if [ "$RADIO_OFF_ARMED_BY_US" -eq 1 ] && [ -e "$RUN_DIR/radio-off-test" ]; then
		rm -f "$RUN_DIR/radio-off-test" 2>/dev/null || true
	fi
	if [ "$DRY_RUN" -eq 0 ]; then
		"$SYNC_CMD" 2>/dev/null || true
	fi
}
trap cleanup EXIT

find_spm_reg_h() {
	if [ -n "$SPM_REG_H" ]; then
		echo "$SPM_REG_H"
		return
	fi
	local cand
	for cand in \
		"$REPO_DIR/sleep/spm_reg.h" \
		"/home/ray/buntos-build/ref/lmod/drivers/misc/mediatek/lpm/modules/include/mt6897/spm_reg.h" \
		"/home/ray/buntos-build/spm_reg.h"; do
		if [ -r "$cand" ]; then
			echo "$cand"
			return
		fi
	done
	echo "-"
}

init_run_dir() {
	local tag=$1
	local stamp
	stamp=$(date '+%Y%m%d-%H%M%S')
	mkdir -p "$SLEEP_LOG_DIR"
	RUN_OUT_DIR="$SLEEP_LOG_DIR/auto-${stamp}-${tag}"
	mkdir -p "$RUN_OUT_DIR"
	REPORT_FILE="$RUN_OUT_DIR/report.log"
	STATE_FILE="$RUN_OUT_DIR/state"
	ln -sfn "$(basename "$RUN_OUT_DIR")" "$SLEEP_LOG_DIR/auto-latest"
	: > "$REPORT_FILE"
	chmod 644 "$REPORT_FILE" 2>/dev/null || true
	log "=== sleep/auto-test.sh ($tag) ==="
	log "kernel: $(uname -r 2>/dev/null || echo unknown), dry_run=$DRY_RUN, secs=$SHORT_SECS, wdt=$WDT_TIMEOUT"
	log "output dir: $RUN_OUT_DIR"
}

require_root() {
	if [ "$DRY_RUN" -eq 1 ] || [ "$ALLOW_NONROOT" -eq 1 ]; then
		return 0
	fi
	[ "$(id -u)" -eq 0 ] || die "must run as root (use sudo)"
}

check_battery_and_usb() {
	local online_p="$SYS/class/power_supply/mt6375-charger/online"
	local cap_p="$SYS/class/power_supply/mm8013/capacity"
	local online cap

	if [ -r "$online_p" ]; then
		online=$(tr -d '[:space:]' < "$online_p")
		if [ "$online" != "0" ] && [ "$ALLOW_USB" -eq 0 ]; then
			die "USB charger is connected ($online_p=$online). Unplug USB before sleep tests (charge-sleep wakes every 10 s, sleep-log skips USB sleeps, and mtu3 holds univpll/PERISYS), or pass --allow-usb for awake-only checks."
		fi
		log "charger online=$online"
	else
		log "note: $online_p not readable; skipping USB check"
	fi

	if [ -r "$cap_p" ]; then
		cap=$(tr -d '[:space:]' < "$cap_p")
		if [ -n "$cap" ] && [ "$cap" -lt "$MIN_BATTERY" ]; then
			die "battery capacity ${cap}% is below minimum ${MIN_BATTERY}%"
		fi
		log "battery capacity=${cap}%"
	fi
}

blocking_sleep_inhibitors() {
	# systemd-inhibit --list --no-legend columns end with: ... <WHAT> <WHY> <MODE>
	# Mode is the last whitespace-separated token ('block' or 'delay').
	# We only fail on 'block' inhibitors covering 'sleep'.
	"$INHIBIT_CMD" --list --no-legend --no-pager 2>/dev/null | awk '
		$NF == "block" {
			for (i = 1; i < NF; i++) {
				if ($i ~ /(^|:)sleep(:|$)/) {
					print $0
					break
				}
			}
		}
	' || true
}

wait_for_inhibitors() {
	if ! command -v "$INHIBIT_CMD" >/dev/null 2>&1; then
		log "note: $INHIBIT_CMD not found; skipping inhibitor check"
		return 0
	fi
	local waited=0 blockers
	while :; do
		blockers=$(blocking_sleep_inhibitors)
		if [ -z "$blockers" ]; then
			return 0
		fi
		if [ "$waited" -ge "$WAIT_INHIBIT" ]; then
			log "blocking sleep inhibitors still active after ${waited}s:"
			log "$blockers"
			die "sleep blocked by active systemd inhibitor(s)"
		fi
		log "waiting for blocking sleep inhibitor(s) (${waited}/${WAIT_INHIBIT}s): $(echo "$blockers" | tr '\n' '; ')"
		if [ "$DRY_RUN" -eq 1 ]; then
			return 0
		fi
		sleep 5
		waited=$((waited + 5))
	done
}

read_hwv_0f90() {
	local spm="$SYS/kernel/debug/spmlog/state" val
	[ -r "$spm" ] || { echo "unknown"; return; }
	val=$(awk '/^\[now\]/ { n = 1; next } /^\[/ { n = 0 } n && $1 == "hwv" && $2 == "0f90" { print $3; exit }' "$spm")
	echo "${val:-unknown}"
}

latest_state_file() {
	ls -1 "$SLEEP_LOG_DIR"/state-* 2>/dev/null | sort | tail -n 1 || true
}

capture_dmesg() {
	local out=$1
	if command -v "$DMESG_CMD" >/dev/null 2>&1; then
		"$DMESG_CMD" > "$out" 2>/dev/null || : > "$out"
	else
		: > "$out"
	fi
}

# The new lines, by time stamp. Not by line count: the kernel log is a ring and loses old lines.
diff_dmesg() {
	local pre=$1 post=$2 delta=$3
	awk '
		function t(l) { return match(l, /^\[ *[0-9]+\.[0-9]+\]/) ? substr(l, 2, RLENGTH - 2) + 0 : -1 }
		NR == FNR { if (t($0) >= 0) last = t($0); next }
		t($0) > last { on = 1 }
		on
	' "$pre" "$post" > "$delta"
}

check_dmesg_faults() {
	local step=$1 delta=$2
	local pattern='off failed|bus_prot timeout|driver own after sleep failed|WFDMA reinit after sleep failed|firmware own (for sleep failed|timed out)|does not wake up|1e8[01]0000\.iommu.*fault|Unhandled context fault|hardware voter did not|no driver own|BUG:|Oops:|Kernel panic|Internal error:|Unable to handle kernel|Call trace:'
	local hits
	hits=$(grep -E "$pattern" "$delta" || true)
	if [ -n "$hits" ]; then
		log "FATAL kernel error detected in dmesg during step '$step':"
		echo "$hits" | head -n 30 | while IFS= read -r l; do log "  dmesg: $l"; done
		die "aborting after dmesg fault in step '$step' (full delta in $delta)"
	fi
}

check_wifi_back() {
	[ "$WIFI_WAIT" -gt 0 ] || return 0
	[ "$DRY_RUN" -eq 0 ] || { log "[dry-run] skip Wi-Fi wait"; return 0; }
	local waited=0 iface state carrier found_any=0
	while :; do
		found_any=0
		for iface in "$SYS"/class/net/wl*; do
			[ -d "$iface" ] || continue
			found_any=1
			state=$(sys_read "$iface/operstate")
			carrier=$(sys_read "$iface/carrier")
			if [ "$state" = "up" ] || [ "$carrier" = "1" ]; then
				log "Wi-Fi back: $(basename "$iface") operstate=$state carrier=${carrier:-?} (after ${waited}s)"
				return 0
			fi
		done
		if [ "$waited" -ge "$WIFI_WAIT" ]; then
			if [ "$found_any" -eq 0 ]; then
				die "Wi-Fi interface ($SYS/class/net/wl*) did not reappear within ${WIFI_WAIT}s"
			fi
			log "WARN: Wi-Fi interface present but not up after ${WIFI_WAIT}s (may still be associating)"
			return 0
		fi
		sleep 2
		waited=$((waited + 2))
	done
}

maybe_release_display() {
	[ "$RELEASE_DISPLAY" -eq 1 ] || return 0
	local script="$REPO_DIR/scripts/display-power/release-power"
	if [ -x "$script" ]; then
		log "ensuring display/ADSP domains are released via $script"
		if [ "$DRY_RUN" -eq 1 ]; then
			log "[dry-run] $script"
		else
			SYSROOT="$SYSROOT" "$script" >> "$REPORT_FILE" 2>&1 || die "release-power failed"
		fi
	fi
}

sleeps_done() { sys_read "$SYS/power/suspend_stats/success"; }

# Seconds that this system has slept since it started
slept_total() {
	"$PYTHON_CMD" -c 'import time; print(int(time.clock_gettime(time.CLOCK_BOOTTIME) - time.monotonic()))'
}

# `systemctl suspend` returns before the sleep starts. Wait for the kernel to count one more sleep,
# and then for the job to end, with its hooks. The time asleep does not count.
wait_for_sleep() {
	local step=$1 before=$2 waited=0
	while [ "$(sleeps_done)" = "$before" ]; do
		[ "$waited" -lt "$START_WAIT" ] || die "no sleep within ${START_WAIT}s awake in step '$step'"
		sleep 1
		waited=$((waited + 1))
	done
	WOKE_AT=$(date +%s)
	# The kernel stopped the watchdog in its resume. This also covers a kernel where it did not
	disarm_wdt
	while case $("$SYSTEMCTL_CMD" is-active systemd-suspend.service 2>/dev/null) in active|activating|deactivating) true ;; *) false ;; esac; do
		[ "$waited" -lt "$START_WAIT" ] || die "the sleep job did not end within ${START_WAIT}s in step '$step'"
		sleep 1
		waited=$((waited + 1))
	done
}

# Run one timed rtcwake + systemctl suspend cycle with full guards and post-checks.
# Args: <step_name> <sleep_secs> <risky_0_or_1> <expect_wifi_0_or_1>
do_sleep_cycle() {
	local step=$1 secs=$2 risky=${3:-0} expect_wifi=${4:-1}
	local pre_dmesg="$RUN_OUT_DIR/dmesg-${step}-pre.log"
	local post_dmesg="$RUN_OUT_DIR/dmesg-${step}-post.log"
	local delta_dmesg="$RUN_OUT_DIR/dmesg-${step}.log"
	local prev_state new_state wdt_p cs_p arm_wdt=0 count0 slept0 slept alarm_at

	CURRENT_STEP="$step"
	check_battery_and_usb
	wait_for_inhibitors

	# Decide whether to arm mtk_wdt one-shot sleep_timeout (patch 0295)
	wdt_p=$(wdt_param)
	if [ "$WDT_TIMEOUT" -gt 0 ] && [ -e "$wdt_p" ]; then
		if [ "$secs" -le 20 ]; then
			if [ "$WDT_TIMEOUT" -lt $((secs + 8)) ] || [ "$WDT_TIMEOUT" -gt 31 ]; then
				die "invalid --wdt $WDT_TIMEOUT for ${secs}s sleep (must be >= secs+8 and <= 31)"
			fi
			arm_wdt=1
		else
			# Never arm hardware watchdog (max 31 s) for long sleeps!
			log "watchdog sleep_timeout NOT armed for ${secs}s sleep (> 20 s); ensuring sleep_timeout=0"
			sys_write "$wdt_p" "0"
		fi
	elif [ "$WDT_TIMEOUT" -gt 0 ] && [ "$secs" -le 20 ]; then
		log "note: $wdt_p absent (kernel without patch 0295); hard hangs will not auto-reboot"
	fi

	# Optionally disable console_suspend on risky steps
	cs_p="$SYS/module/printk/parameters/console_suspend"
	if [ "$CONSOLE_SUSPEND_MODE" = "force-no" ] || { [ "$CONSOLE_SUSPEND_MODE" = "auto" ] && [ "$risky" -eq 1 ]; }; then
		if [ -r "$cs_p" ]; then
			CONSOLE_SUSPEND_SAVED=$(tr -d '[:space:]' < "$cs_p")
			log "setting console_suspend=N (was $CONSOLE_SUSPEND_SAVED) for step '$step'"
			sys_write "$cs_p" "N"
		fi
	fi

	capture_dmesg "$pre_dmesg"
	prev_state=$(latest_state_file)

	if [ "$arm_wdt" -eq 1 ]; then
		log "arming mtk_wdt one-shot sleep_timeout=${WDT_TIMEOUT}s before ${secs}s sleep"
		sys_write "$wdt_p" "$WDT_TIMEOUT"
		WDT_ARMED_BY_US=1
	fi

	# Persist state BEFORE suspending so a hard crash/reboot leaves exact evidence
	write_state "$step" "pre-suspend" "secs=${secs} wdt=${arm_wdt}:${WDT_TIMEOUT}"
	log "programming RTC alarm (+${secs}s) and suspending (step=$step)"

	if [ "$DRY_RUN" -eq 1 ]; then
		log "[dry-run] $RTCWAKE_CMD -m no -s $secs"
		log "[dry-run] $SYSTEMCTL_CMD suspend"
	else
		count0=$(sleeps_done)
		slept0=$(slept_total)
		alarm_at=$(($(date +%s) + secs))
		"$RTCWAKE_CMD" -m no -s "$secs" || die "rtcwake -m no -s $secs failed"
		"$SYNC_CMD" 2>/dev/null || true
		if ! "$SYSTEMCTL_CMD" suspend; then
			disarm_wdt
			die "systemctl suspend returned non-zero in step '$step'"
		fi
		wait_for_sleep "$step" "$count0"
	fi

	# Always clear watchdog & restore console_suspend after the wake-up
	disarm_wdt
	restore_console_suspend
	write_state "$step" "post-resume" "settling"

	if [ "$DRY_RUN" -eq 0 ] && [ "$POST_SETTLE" -gt 0 ]; then
		sleep "$POST_SETTLE"
	fi

	capture_dmesg "$post_dmesg"
	diff_dmesg "$pre_dmesg" "$post_dmesg" "$delta_dmesg"
	rm -f "$pre_dmesg" "$post_dmesg"

	check_dmesg_faults "$step" "$delta_dmesg"
	if [ "$arm_wdt" -eq 1 ] && [ "$DRY_RUN" -eq 0 ] && ! grep -q 'watchdog armed for one sleep' "$delta_dmesg"; then
		log "WARN: the kernel did not report that it armed the watchdog in this sleep"
	fi
	if [ "$expect_wifi" -eq 1 ]; then
		check_wifi_back
	fi

	# Summarize newest sleep-log entry + spm-requests.py output
	if [ -r "$SLEEP_LOG_DIR/log" ]; then
		log "sleep-log: $(tail -n 1 "$SLEEP_LOG_DIR/log")"
	fi
	new_state=$(latest_state_file)
	if [ -n "$new_state" ] && [ "$new_state" != "$prev_state" ]; then
		local spm_h
		spm_h=$(find_spm_reg_h)
		log "decoding $new_state with spm-requests.py ($spm_h):"
		if [ "$DRY_RUN" -eq 0 ] && [ -r "$REPO_DIR/sleep/spm-requests.py" ]; then
			"$PYTHON_CMD" "$REPO_DIR/sleep/spm-requests.py" "$spm_h" "$new_state" 2>&1 \
				| tee -a "$REPORT_FILE" || log "WARN: spm-requests.py failed"
		fi
	else
		log "note: no new $SLEEP_LOG_DIR/state-* file produced (USB connected or sleep-log hook not installed)"
	fi

	# Log notable lines from dmesg delta for quick review
	local notes
	notes=$(grep -E 'mt6897-sleep:|mt7921|btmtkbeif:|mtk-connsys|mtk_wdt|command queue request|mtk-power-test|vufs_vccq|PM: suspend' "$delta_dmesg" | head -n 40 || true)
	if [ -n "$notes" ]; then
		log "notable dmesg lines ($step):"
		echo "$notes" | while IFS= read -r l; do log "  $l"; done
	fi

	if [ "$DRY_RUN" -eq 0 ]; then
		slept=$(($(slept_total) - slept0))
		log "asleep ${slept}s of ${secs}s, wake-up at alarm $((WOKE_AT - alarm_at))s"
		[ "$slept" -ge 3 ] || die "asleep for only ${slept}s in step '$step': not a valid test"
		[ "$WOKE_AT" -ge $((alarm_at - 1)) ] || die "woke $((alarm_at - WOKE_AT))s before the alarm in step '$step'"
	fi

	write_state "$step" "passed" "ok"
	log "=== step '$step' PASSED ==="
}

# --- Individual steps ---

step_baseline() {
	maybe_release_display
	do_sleep_cycle "baseline" "$SHORT_SECS" 0 1
}

# The sleep-log hook loads spmlog only at the first sleep on battery
ensure_spmlog() {
	local ko
	ko="$SLEEP_LOG_DIR/$(uname -r)/spmlog.ko"
	[ -d "$SYS/module/spmlog" ] && return 0
	if [ "$DRY_RUN" -eq 1 ]; then log "[dry-run] insmod $ko"; return 0; fi
	insmod "$ko" || die "cannot load $ko"
}

step_spmlog_extra() {
	CURRENT_STEP="spmlog-extra"
	ensure_spmlog
	local p="$SYS/module/spmlog/parameters/extra"
	[ -e "$p" ] || die "spmlog module not loaded or old build without extra parameter ($p)"
	log "enabling spmlog extra=1 (SRCLKEN_RC + DVFSRC passive reads)"
	sys_write "$p" "1"
	# First read of these registers: awake, not inside a sleep
	if [ "$DRY_RUN" -eq 0 ]; then
		write_state "spmlog-extra" "first-read" "SRCLKEN_RC and DVFSRC"
		awk '/^\[/ { n = $1 == "[now]" } n && ($1 == "rc" || $1 == "dvfsrc")' "$SYS/kernel/debug/spmlog/state" \
			| while IFS= read -r l; do log "  $l"; done
	fi
	write_state "spmlog-extra" "passed" "extra=1"
}

step_k8_mmdvfs() {
	CURRENT_STEP="k8-mmdvfs"
	local p="$SYS/module/mt6897_vcp/parameters/mmdvfs_init"
	local hold="$SYS/kernel/debug/mt6897-vcp/hold"
	local before after
	[ -e "$p" ] || die "missing $p (needs kernel -8+ / patch 0288)"
	ensure_spmlog
	before=$(read_hwv_0f90)
	log "k8-mmdvfs: hwv 0xf90 before=$before; setting mmdvfs_init=1"
	sys_write "$p" "1"
	if [ -e "$hold" ]; then
		sys_write "$hold" "1"
		[ "$DRY_RUN" -eq 1 ] || sleep 1
		sys_write "$hold" "0"
		[ "$DRY_RUN" -eq 1 ] || sleep 1
	else
		log "WARN: $hold not present; skipped VCP hold pulse"
	fi
	after=$(read_hwv_0f90)
	log "k8-mmdvfs: hwv 0xf90 after=$after"
	if [ "$DRY_RUN" -eq 0 ] && [ "$after" != "00000000" ]; then
		die "video firmware still votes for PLLs: hwv 0xf90=$after"
	fi
	write_state "k8-mmdvfs" "passed" "0xf90:$before->$after"
}

step_k8_gce_idle() {
	CURRENT_STEP="k8-gce-idle"
	local p="$SYS/module/mtk_smi/parameters/gce_idle"
	[ -e "$p" ] || die "missing $p (needs kernel -8+ / patch 0289)"
	maybe_release_display
	log "k8-gce-idle: enabling mtk_smi.gce_idle=1"
	sys_write "$p" "1"
	do_sleep_cycle "k8-gce-idle" "$SHORT_SECS" 0 1
}

step_k8_mm_infra() {
	CURRENT_STEP="k8-mm-infra"
	local always_on="$SYS/kernel/debug/mtk-power-test/always_on"
	local gce_p="$SYS/module/mtk_smi/parameters/gce_idle"
	[ -e "$always_on" ] || die "missing $always_on (needs patch 0280)"
	if [ -r "$gce_p" ]; then
		local gval
		gval=$(tr -d '[:space:]' < "$gce_p")
		if [ "$gval" != "Y" ] && [ "$gval" != "1" ] && [ "$DRY_RUN" -eq 0 ]; then
			log "k8-mm-infra: enabling mtk_smi.gce_idle=1 first so GCE drops memory request"
			sys_write "$gce_p" "1"
		fi
	fi
	maybe_release_display
	log "k8-mm-infra: releasing mm-infra (0) in $always_on"
	sys_write "$always_on" "mm-infra 0"
	do_sleep_cycle "k8-mm-infra" "$SHORT_SECS" 1 1
}

step_k8_univpll() {
	CURRENT_STEP="k8-univpll"
	local p="$SYS/module/clk_mt6897_apmixedsys/parameters/keep_univpll"
	local f90
	[ -e "$p" ] || die "missing $p (needs kernel -8+ / patch 0287)"
	ensure_spmlog
	f90=$(read_hwv_0f90)
	log "k8-univpll: current hwv 0xf90=$f90"
	if [ "$DRY_RUN" -eq 0 ] && [ "$f90" != "00000000" ]; then
		die "refusing keep_univpll=0 while video firmware still holds hwv 0xf90=$f90 (run k8-mmdvfs first)"
	fi
	maybe_release_display
	log "k8-univpll: setting keep_univpll=0 (highest risk; console_suspend=N + watchdog armed)"
	sys_write "$p" "0"
	do_sleep_cycle "k8-univpll" "$SHORT_SECS" 1 1
}

step_k9_vufs() {
	CURRENT_STEP="k9-vufs"
	local tmp="$RUN_OUT_DIR/dmesg-k9-vufs.log"
	capture_dmesg "$tmp"
	local errs
	errs=$(grep -E 'vufs_vccq.*mode operation not allowed' "$tmp" || true)
	if [ -n "$errs" ]; then
		log "FAIL: vufs_vccq mode error still present in dmesg:"
		echo "$errs" | head -n 10 | while IFS= read -r l; do log "  $l"; done
		die "vufs_vccq mode operation not allowed detected"
	fi
	log "k9-vufs: 0 'vufs_vccq: mode operation not allowed' errors in dmesg"
	write_state "k9-vufs" "passed" "0 errors"
}

step_k9_audio_0290() {
	CURRENT_STEP="k9-audio-0290"
	maybe_release_display
	log "k9-audio-0290: running short sleep (check AUDIO absent in [last] and sound returns)"
	do_sleep_cycle "k9-audio-0290" "$SHORT_SECS" 0 1
}

step_k9_stage1() {
	CURRENT_STEP="k9-stage1"
	local sp
	sp=$(stage_param)
	[ -n "$sp" ] || die "neither mt6897_sleep nor stocksleep stage parameter found"
	maybe_release_display
	log "k9-stage1: setting $sp=1"
	sys_write "$sp" "1"
	do_sleep_cycle "k9-stage1" "$SHORT_SECS" 0 1
}

step_k9_stage2() {
	CURRENT_STEP="k9-stage2"
	local sp
	sp=$(stage_param)
	[ -n "$sp" ] || die "neither mt6897_sleep nor stocksleep stage parameter found"
	maybe_release_display
	log "k9-stage2: setting $sp=2"
	sys_write "$sp" "2"
	do_sleep_cycle "k9-stage2" "$SHORT_SECS" 0 1
}

step_k9_stage3_noradio() {
	CURRENT_STEP="k9-stage3-noradio"
	local sp hook="$SYSTEM_SLEEP_DIR/radio-off-test"
	sp=$(stage_param)
	[ -n "$sp" ] || die "neither mt6897_sleep nor stocksleep stage parameter found"
	if [ ! -x "$hook" ]; then
		log "SKIP k9-stage3-noradio: $hook not installed/executable"
		write_state "k9-stage3-noradio" "skipped" "no radio-off-test hook"
		return 0
	fi
	maybe_release_display
	log "k9-stage3-noradio: arming $RUN_DIR/radio-off-test for one stage=3 sleep with radios unloaded"
	if [ "$DRY_RUN" -eq 1 ]; then
		log "[dry-run] touch $RUN_DIR/radio-off-test"
	else
		mkdir -p "$RUN_DIR"
		: > "$RUN_DIR/radio-off-test"
		RADIO_OFF_ARMED_BY_US=1
	fi
	do_sleep_cycle "k9-stage3-noradio" "$SHORT_SECS" 0 1
	RADIO_OFF_ARMED_BY_US=0
}

step_k9_bt_awake() {
	CURRENT_STEP="k9-bt-awake"
	local own="$SYS/kernel/debug/btmtkbeif/own"
	local pre="$RUN_OUT_DIR/dmesg-k9-bt-awake-pre.log"
	local post="$RUN_OUT_DIR/dmesg-k9-bt-awake-post.log"
	local delta="$RUN_OUT_DIR/dmesg-k9-bt-awake.log"
	[ -e "$own" ] || die "missing $own (needs kernel -9+ / patch 0293 and btmtkbeif loaded)"
	log "k9-bt-awake: initial status: $(sys_read "$own" | tr '\n' ' ')"
	capture_dmesg "$pre"
	# "cycle" waits only 50 ms: the chip is not asleep then, and it passes without a wake-up
	sys_write "$own" "fw"
	[ "$DRY_RUN" -eq 1 ] || sleep 3
	sys_write "$own" "drv"
	[ "$DRY_RUN" -eq 1 ] || sleep 1
	capture_dmesg "$post"
	diff_dmesg "$pre" "$post" "$delta"
	rm -f "$pre" "$post"
	log "k9-bt-awake: post-cycle status: $(sys_read "$own" | tr '\n' ' ')"
	local bt_notes
	bt_notes=$(grep -E 'btmtkbeif:' "$delta" | head -n 30 || true)
	if [ -n "$bt_notes" ]; then
		echo "$bt_notes" | while IFS= read -r l; do log "  $l"; done
	fi
	check_dmesg_faults "k9-bt-awake" "$delta"
	write_state "k9-bt-awake" "passed" "cycle ok"
}

step_k9_bt_sleep() {
	CURRENT_STEP="k9-bt-sleep"
	local p="$SYS/module/btmtkbeif/parameters/sleep_fw_own"
	local sp
	[ -e "$p" ] || die "missing $p (needs kernel -9+ / patch 0293)"
	sp=$(stage_param)
	if [ -n "$sp" ]; then
		sys_write "$sp" "1"
	fi
	maybe_release_display
	log "k9-bt-sleep: enabling btmtkbeif.sleep_fw_own=1"
	sys_write "$p" "1"
	do_sleep_cycle "k9-bt-sleep" "$SHORT_SECS" 0 1
}

step_k9_bt_sleep_blank() {
	CURRENT_STEP="k9-bt-sleep-blank"
	local p="$SYS/module/btmtkbeif/parameters/sleep_fw_own"
	local sp
	[ -e "$p" ] || die "missing $p (needs kernel -9+ / patch 0293)"
	sp=$(stage_param)
	if [ -n "$sp" ]; then
		sys_write "$sp" "1"
	fi
	maybe_release_display
	log "k9-bt-sleep-blank: enabling btmtkbeif.sleep_fw_own=2 (WMT_MISC_BLANK + fw_own)"
	sys_write "$p" "2"
	do_sleep_cycle "k9-bt-sleep-blank" "$SHORT_SECS" 0 1
}

step_k9_wifi_sleep() {
	CURRENT_STEP="k9-wifi-sleep"
	local p="$SYS/module/mt7921soc/parameters/sleep_fw_own"
	local sp
	[ -e "$p" ] || die "missing $p (needs kernel -9+ / patch 0291)"
	sp=$(stage_param)
	if [ -n "$sp" ]; then
		sys_write "$sp" "1"
	fi
	maybe_release_display
	log "k9-wifi-sleep: enabling mt7921soc.sleep_fw_own=1"
	sys_write "$p" "1"
	do_sleep_cycle "k9-wifi-sleep" "$SHORT_SECS" 0 1
}

step_k9_radios_stage3() {
	CURRENT_STEP="k9-radios-stage3"
	local bt_p="$SYS/module/btmtkbeif/parameters/sleep_fw_own"
	local wf_p="$SYS/module/mt7921soc/parameters/sleep_fw_own"
	local sp
	sp=$(stage_param)
	[ -n "$sp" ] || die "missing mt6897_sleep/stocksleep stage parameter"
	[ -e "$bt_p" ] || die "missing $bt_p"
	[ -e "$wf_p" ] || die "missing $wf_p"
	maybe_release_display
	log "k9-radios-stage3: bt sleep_fw_own=1, wifi sleep_fw_own=1, stage=3"
	sys_write "$bt_p" "1"
	sys_write "$wf_p" "1"
	sys_write "$sp" "3"
	do_sleep_cycle "k9-radios-stage3" "$SHORT_SECS" 0 1
}

step_k9_connsys_lp() {
	CURRENT_STEP="k9-connsys-lp"
	local p="$SYS/module/mtk_connsys/parameters/lp_mode"
	local pre="$RUN_OUT_DIR/dmesg-k9-connsys-lp-awake-pre.log"
	local post="$RUN_OUT_DIR/dmesg-k9-connsys-lp-awake-post.log"
	local delta="$RUN_OUT_DIR/dmesg-k9-connsys-lp-awake.log"
	[ -e "$p" ] || die "missing $p (needs kernel -9+ / patch 0292)"
	maybe_release_display
	capture_dmesg "$pre"
	log "k9-connsys-lp: enabling mtk_connsys.lp_mode=1 (awake check first)"
	sys_write "$p" "1"
	[ "$DRY_RUN" -eq 1 ] || sleep 3
	capture_dmesg "$post"
	diff_dmesg "$pre" "$post" "$delta"
	rm -f "$pre" "$post"
	check_dmesg_faults "k9-connsys-lp-awake" "$delta"
	check_wifi_back
	do_sleep_cycle "k9-connsys-lp" "$SHORT_SECS" 0 1
}

run_step() {
	case "$1" in
		baseline)          step_baseline ;;
		spmlog-extra)      step_spmlog_extra ;;
		k8-mmdvfs)         step_k8_mmdvfs ;;
		k8-gce-idle)       step_k8_gce_idle ;;
		k8-mm-infra)       step_k8_mm_infra ;;
		k8-univpll)        step_k8_univpll ;;
		k9-vufs)           step_k9_vufs ;;
		k9-audio-0290)     step_k9_audio_0290 ;;
		k9-stage1)         step_k9_stage1 ;;
		k9-stage2)         step_k9_stage2 ;;
		k9-stage3-noradio) step_k9_stage3_noradio ;;
		k9-bt-awake)       step_k9_bt_awake ;;
		k9-bt-sleep)       step_k9_bt_sleep ;;
		k9-bt-sleep-blank) step_k9_bt_sleep_blank ;;
		k9-wifi-sleep)     step_k9_wifi_sleep ;;
		k9-radios-stage3)  step_k9_radios_stage3 ;;
		k9-connsys-lp)     step_k9_connsys_lp ;;
		*)                 die "unknown step '$1' (run '$0 list')" ;;
	esac
}

cmd_status() {
	echo "Kernel:      $(uname -r 2>/dev/null || echo unknown)"
	echo "Battery:     $(sys_read "$SYS/class/power_supply/mm8013/capacity")% (charger online=$(sys_read "$SYS/class/power_supply/mt6375-charger/online"))"
	echo "hwv 0xf90:   $(read_hwv_0f90)"
	echo "Switches:"
	local p
	for p in \
		"$SYS/module/mtk_wdt/parameters/sleep_timeout" \
		"$SYS/module/mtk_scanout/parameters/required" \
		"$SYS/module/mediatek_drm/parameters/keep_power" \
		"$SYS/module/clk_mt6897_apmixedsys/parameters/keep_univpll" \
		"$SYS/module/mt6897_vcp/parameters/mmdvfs_init" \
		"$SYS/module/mtk_smi/parameters/gce_idle" \
		"$SYS/module/mt6897_sleep/parameters/stage" \
		"$SYS/module/stocksleep/parameters/stage" \
		"$SYS/module/mt7921soc/parameters/sleep_fw_own" \
		"$SYS/module/btmtkbeif/parameters/sleep_fw_own" \
		"$SYS/module/mtk_connsys/parameters/lp_mode" \
		"$SYS/module/spmlog/parameters/extra"; do
		if [ -r "$p" ]; then
			printf '  %-58s = %s\n' "${p#"$SYSROOT"}" "$(tr -d '\n' < "$p")"
		fi
	done
	if [ -r "$SYS/kernel/debug/mtk-power-test/always_on" ]; then
		echo "always_on:"
		sed 's/^/  /' "$SYS/kernel/debug/mtk-power-test/always_on"
	fi
	if command -v "$INHIBIT_CMD" >/dev/null 2>&1; then
		local b
		b=$(blocking_sleep_inhibitors)
		echo "Blocking sleep inhibitors: ${b:-none}"
	fi
	if [ -r "$SLEEP_LOG_DIR/auto-latest/state" ]; then
		echo "Latest auto-test state ($SLEEP_LOG_DIR/auto-latest/state):"
		sed 's/^/  /' "$SLEEP_LOG_DIR/auto-latest/state"
	fi
}

# --- Argument parsing ---

ORIG_ARGS=()
while [ $# -gt 0 ]; do
	case "$1" in
		--secs)                 SHORT_SECS=${2:?missing value for --secs}; ORIG_ARGS+=("$1" "$2"); shift 2 ;;
		--wdt)                  WDT_TIMEOUT=${2:?missing value for --wdt}; ORIG_ARGS+=("$1" "$2"); shift 2 ;;
		--no-wdt)               WDT_TIMEOUT=0; ORIG_ARGS+=("$1"); shift ;;
		--no-console-suspend)   CONSOLE_SUSPEND_MODE="force-no"; ORIG_ARGS+=("$1"); shift ;;
		--keep-console-suspend) CONSOLE_SUSPEND_MODE="keep"; ORIG_ARGS+=("$1"); shift ;;
		--wait-inhibit)         WAIT_INHIBIT=${2:?missing value for --wait-inhibit}; ORIG_ARGS+=("$1" "$2"); shift 2 ;;
		--settle)               POST_SETTLE=${2:?missing value for --settle}; ORIG_ARGS+=("$1" "$2"); shift 2 ;;
		--wifi-wait)            WIFI_WAIT=${2:?missing value for --wifi-wait}; ORIG_ARGS+=("$1" "$2"); shift 2 ;;
		--allow-usb)            ALLOW_USB=1; ORIG_ARGS+=("$1"); shift ;;
		--min-battery)          MIN_BATTERY=${2:?missing value for --min-battery}; ORIG_ARGS+=("$1" "$2"); shift 2 ;;
		--spm-reg-h)            SPM_REG_H=${2:?missing value for --spm-reg-h}; ORIG_ARGS+=("$1" "$2"); shift 2 ;;
		--release-display)      RELEASE_DISPLAY=1; ORIG_ARGS+=("$1"); shift ;;
		--detach)               DETACH=1; shift ;;
		--dry-run)              DRY_RUN=1; ORIG_ARGS+=("$1"); shift ;;
		-h|--help)              usage; exit 0 ;;
		--)                     shift; break ;;
		-*)                     echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
		*)                      break ;;
	esac
done

[ $# -ge 1 ] || { usage >&2; exit 2; }
CMD=$1
shift
CMD_ARGS=("$@")

if [ "$DETACH" -eq 1 ]; then
	UNIT="sleep-auto-test-$(date '+%Y%m%d-%H%M%S')"
	echo "Launching detached systemd unit: $UNIT"
	"$SYSTEMD_RUN_CMD" --unit="$UNIT" --collect \
		--property=StandardOutput=journal --property=StandardError=journal \
		-- "$SELF" "${ORIG_ARGS[@]}" "$CMD" "${CMD_ARGS[@]}"
	echo "Monitor after wake with:"
	echo "  journalctl -u $UNIT"
	echo "  cat $SLEEP_LOG_DIR/auto-latest/report.log"
	echo "  cat $SLEEP_LOG_DIR/auto-latest/state"
	exit 0
fi

case "$CMD" in
	list)
		list_steps
		exit 0
		;;
	status)
		cmd_status
		exit 0
		;;
	last)
		if [ -r "$SLEEP_LOG_DIR/auto-latest/report.log" ]; then
			cat "$SLEEP_LOG_DIR/auto-latest/report.log"
		else
			echo "No auto-test report found at $SLEEP_LOG_DIR/auto-latest/report.log" >&2
			exit 1
		fi
		exit 0
		;;
	soak)
		require_root
		SOAK_SECS=${CMD_ARGS[0]:-1800}
		init_run_dir "soak-${SOAK_SECS}s"
		maybe_release_display
		do_sleep_cycle "soak-${SOAK_SECS}s" "$SOAK_SECS" 0 1
		log "ALL DONE (soak ${SOAK_SECS}s)"
		;;
	step)
		[ ${#CMD_ARGS[@]} -ge 1 ] || { echo "Missing step name" >&2; list_steps >&2; exit 2; }
		require_root
		init_run_dir "step-${CMD_ARGS[0]}"
		run_step "${CMD_ARGS[0]}"
		log "ALL DONE (step ${CMD_ARGS[0]})"
		;;
	k8)
		require_root
		init_run_dir "k8"
		for s in k8-mmdvfs k8-gce-idle k8-mm-infra k8-univpll; do
			run_step "$s"
		done
		log "ALL DONE (k8 ladder passed)"
		;;
	k9)
		require_root
		init_run_dir "k9"
		for s in k9-vufs k9-stage1 k9-stage2 k9-stage3-noradio k9-bt-awake k9-bt-sleep k9-wifi-sleep k9-radios-stage3 k9-connsys-lp; do
			run_step "$s"
		done
		log "ALL DONE (k9 ladder passed)"
		;;
	*)
		echo "Unknown command: $CMD" >&2
		usage >&2
		exit 2
		;;
esac
