#!/usr/bin/env python3
"""nmea-summary.py <log of test-mnl.sh>: reception, time to the first fix and spread, without a position.

--position prints the median position too. Only for the user, in their own terminal: an agent never uses it.
"""
import math
import re
import statistics
import sys

TALKER = {"GP": "GPS", "GL": "GLONASS", "GA": "Galileo", "GB": "BeiDou", "BD": "BeiDou", "GQ": "QZSS"}


def degrees(value, side):
    d, m = divmod(float(value), 100)
    return (d + m / 60) * (-1 if side in "SW" else 1)


def parts(path):
    """The log, cut at the lines "=== Part <name>" of the outdoor run"""
    name, lines = "run", []
    for line in open(path, errors="replace"):
        if line.startswith("=== Part "):
            yield name, lines
            name, lines = line.split()[2].rstrip(":"), []
        lines.append(line)
    yield name, lines


def sentences(lines):
    for line in lines:
        m = re.match(r"\[NMEA t=(\d+)\] \$([^*]*)\*([0-9A-Fa-f]{2})", line)
        if m:
            x = 0
            for c in m[2]:
                x ^= ord(c)
            if x == int(m[3], 16):
                yield int(m[1]), m[2].split(",")


def main():
    found = [(n, x) for n, x in parts(sys.argv[-1]) if any(True for _ in sentences(x))]
    if not found:
        print("no NMEA in this log")
    for name, lines in found:
        print(f"== {name}")
        report(lines)


def report(lines):
    cn0, seen_at, fixes, last = {}, None, [], 0
    for t, f in sentences(lines):
        last = max(last, t)
        kind = f[0][2:]
        if kind == "GSV":
            # 4 fields for each satellite; NMEA 4.1 adds one field with the signal at the end
            for i in range(4, len(f) - 3, 4):
                if f[i] and f[i + 3] and int(f[i + 3]) > 0:
                    cn0.setdefault((TALKER.get(f[0][:2], f[0][:2]), f[i]), []).append(int(f[i + 3]))
                    seen_at = t if seen_at is None else seen_at
        elif kind == "GGA" and f[6] not in ("", "0") and f[2]:
            fixes.append((t, degrees(f[2], f[3]), degrees(f[4], f[5]), int(f[7]), float(f[8] or 99)))
    print(f"run: {last} s")
    if not cn0:
        print("satellites with a signal: 0")
        return
    best = sorted((max(v) for v in cn0.values()), reverse=True)
    print(f"satellites with a signal: {len(cn0)}, the first after {seen_at} s")
    for name in sorted({k[0] for k in cn0}):
        v = [max(c) for k, c in cn0.items() if k[0] == name]
        print(f"  {name}: {len(v)}, best C/N0 {max(v)} dB-Hz")
    print(f"C/N0 of the best four: {best[:4]} dB-Hz")
    if not fixes:
        print("fix: none")
        return
    lat, lon = (statistics.median(x[i] for x in fixes) for i in (1, 2))
    if "--position" in sys.argv:
        print(f"position (private): {lat:.5f}, {lon:.5f}")
    r = sorted(math.hypot((a - lat) * 111320, (o - lon) * 111320 * math.cos(math.radians(lat))) for _, a, o, _, _ in fixes)
    print(f"first fix after {fixes[0][0]} s, {len(fixes)} positions")
    print(f"satellites in use: median {statistics.median(x[3] for x in fixes):g}, HDOP median {statistics.median(x[4] for x in fixes):g}")
    print(f"distance from the median position: 50 % within {r[len(r) // 2]:.1f} m, 95 % within {r[int(len(r) * 0.95)]:.1f} m, most {r[-1]:.1f} m")


main()
