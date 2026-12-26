#!/bin/bash
# Which panel does this tablet have, BOE or Tianma? Reads only, about 10 s. Run as the normal user in a terminal: it asks for the sudo password.
# Prints the panel ID pin (GPIO184: 0 = BOE, 1 = Tianma) and the panel names in the log of the bootloader (expdb). No serial numbers: only names of panels.
# Result: ~/pen-test/panel-check.txt
set -uo pipefail
[ "$(id -u)" != 0 ] || { echo "Run this as the normal user." >&2; exit 1; }
mkdir -p ~/pen-test
sudo bash -s <<'R' | tee ~/pen-test/panel-check.txt
echo "== GPIO184"
chip=
for c in /dev/gpiochip*; do
	n=$(gpioinfo -c "$c" 2>/dev/null | grep -c 'line')
	[ "$n" -gt 184 ] && chip=$c && break
done
echo "chip ${chip:-not found}"
[ -z "$chip" ] || timeout 5 gpioget --numeric -c "$chip" 184 2>&1
echo "== panel names in the bootloader log"
timeout 60 grep -aoiE 'nt36532[a-z0-9_]*(boe|tianma)[a-z0-9_]*|we will use lcm: *[a-z0-9_]*' /dev/disk/by-partlabel/expdb | sort | uniq -c
echo "== end"
R
