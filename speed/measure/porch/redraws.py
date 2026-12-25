#!/usr/bin/env python3
"""Root: redraws.py [seconds]. How often does the picture on the built-in screen change, and who uses the processor? For the GPU: gpu-users.py.
Reads the picture number of the primary plane every 4 ms. The desktop goes on as it is."""
import os, re, sys, time
T = float(sys.argv[1]) if len(sys.argv) > 1 else 15
f = open("/sys/kernel/debug/dri/1/state", "rb", 0)
def fb():
    f.seek(0); m = re.search(rb"plane\[\d+\]: plane-0.*?fb=(\d+)", f.read(4096), re.S)
    return m and m[1]
def procs():
    r = {}
    for p in filter(str.isdigit, os.listdir("/proc")):
        try:
            s = open(f"/proc/{p}/stat").read(); t = s[s.rindex(")") + 2:].split()
            r[int(p)] = (s[s.index("(") + 1:s.rindex(")")], int(t[11]) + int(t[12]))
        except (OSError, ValueError): pass
    return r
a, t0, last, at, gaps, n = procs(), time.monotonic(), fb(), None, [], 0
while (t := time.monotonic()) - t0 < T:
    v = fb()
    if v != last:
        n += 1; last = v
        if at: gaps.append(t - at)
        at = t
    time.sleep(0.004)
b = procs(); el = time.monotonic() - t0
print(f"picture changes: {n} in {el:.0f} s = {n / el:.1f} per second; pauses over 25 ms: {sum(g > .025 for g in gaps)}")
print("intervals ms:", " ".join(f"{g * 1e3:.0f}" for g in gaps[:60]))
for c, nm, p in sorted(((c1 - a[p][1], nm, p) for p, (nm, c1) in b.items() if p in a), reverse=True)[:8]: print(f"{nm:16} {p:6} processor {c / el:5.1f} %")
