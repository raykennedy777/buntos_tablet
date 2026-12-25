#!/bin/bash
# tablet-lock.sh take <name> <minutes> | free <name> | show: one thread at a time uses the tablet. Runs on the Mac.
# "take" waits up to 9 minutes (exit 1: try again; the place in the queue is kept for 3 minutes). A lock ends by itself after its minutes: take it again for more.
# Everything that loads the tablet, measures, installs or restarts it needs the lock. A short look with cat or grep does not.
L=${TABLET_LOCK:-$HOME/.cache/buntos-tablet.lock}
mkdir -p "$(dirname "$L")"
now() { date +%s; }
owner() { cat "$L/owner" 2>/dev/null; }
left() { e=$(cat "$L/end" 2>/dev/null || echo 0); echo $(((e - $(now)) / 60)); }
over() { e=$(cat "$L/end" 2>/dev/null) || { sleep 1; e=$(cat "$L/end" 2>/dev/null || echo 0); }; [ "$(now)" -ge "$e" ]; }
# Who asked first is first. A file for each: name, with the time of the request inside; its own time says that the thread still waits
Q=$L.queue
first() {
	find "$Q" -type f -mmin +3 -delete 2>/dev/null
	(cd "$Q" 2>/dev/null && for f in *; do [ -f "$f" ] && echo "$(cat "$f") $f"; done) | sort -n | head -1 | cut -d" " -f2-
}
case $1 in
take)
	n=${2:?name} m=${3:?minutes} until=$(($(now) + ${WAIT:-540}))
	[ "$m" -le 45 ] || { echo "at most 45 minutes at a time"; exit 2; }
	mkdir -p "$Q"; [ -f "$Q/$n" ] || now > "$Q/$n"
	while :; do
		touch "$Q/$n"
		if [ "$(owner)" != "$n" ] && [ "$(first)" != "$n" ]; then
			[ "$(now)" -lt "$until" ] || { echo "used by $(owner), next is $(first)"; exit 1; }
			sleep 5; continue
		fi
		if mkdir "$L" 2>/dev/null || [ "$(owner)" = "$n" ]; then
			echo "$(($(now) + m * 60))" > "$L/end"; echo "$n" > "$L/owner"; rm -f "$Q/$n"
			echo "the tablet is yours for $m minutes: $n"; exit 0
		fi
		if [ -d "$L" ] && over; then
			# Only one of the waiting threads can move it away
			mv "$L" "$L.old.$$" 2>/dev/null && { echo "the lock of $(cat "$L.old.$$/owner") was over"; rm -rf "$L.old.$$"; }
			continue
		fi
		[ "$(now)" -lt "$until" ] || { echo "still used by $(owner), $(left) minutes left"; exit 1; }
		sleep 5
	done ;;
free) if [ "$(owner)" = "${2:?name}" ]; then rm -rf "$L"; echo free; else echo "not yours: $(owner)"; exit 1; fi ;;
show) if [ -d "$L" ]; then echo "used by $(owner), $(left) minutes left"; else echo free; fi
	[ -z "$(first)" ] || echo "next: $(first)" ;;
*) sed -n 2,4p "$0"; exit 2 ;;
esac
