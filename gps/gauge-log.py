#!/usr/bin/env python3
"""gauge-log.py <file>: record the battery gauge while awake, for the sleep measurement in docs/issues/gps.md. Needs no root.

One line each 2 s, and each 0.2 s in the first 10 s after a sleep: there the voltage is still that of a rested battery.
"slept" is the time in system sleep since the last line. The current is integrated later, because charge_now stops at
charge_full and jumps in a sleep. The voltage in the first line after a long sleep is the measure that worked.
"""
import sys
import time

BAT, USB = "/sys/class/power_supply/mm8013/", "/sys/class/power_supply/mt6375-charger/"


def read(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return "-"


def asleep():
    return time.clock_gettime(time.CLOCK_BOOTTIME) - time.clock_gettime(time.CLOCK_MONOTONIC)


def main():
    with open(sys.argv[1], "a", buffering=1) as out:
        if out.tell() == 0:
            out.write("time\tslept_s\tpercent\tcharge_uAh\tvoltage_uV\tcurrent_uA\tcharger\tstatus\n")
        before, fast_until = asleep(), 0
        while True:
            now = asleep()
            slept, before = now - before, now
            if slept > 1:
                fast_until = time.monotonic() + 10
            row = [f"{time.time():.1f}", f"{slept if slept > 1 else 0:.0f}"]
            row += [read(BAT + n) for n in ("capacity", "charge_now", "voltage_now", "current_now")]
            row += [read(USB + "online"), read(BAT + "status")]
            out.write("\t".join(row) + "\n")
            time.sleep(0.2 if time.monotonic() < fast_until else 2)


main()
