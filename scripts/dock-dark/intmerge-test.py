#!/usr/bin/python3 -I
"""intmerge-test.py [read]: as root on the tablet, kernel without patch 0444. Is INTMERGE the reason that a monitor stays black when it comes
on while the tablet's own screen is off? It waits up to 40 minutes for the fault: DP-1 on, DSI-1 off, and no interrupt of its overlay for 1 s.
Then it prints the registers and writes 0 to INTMERGE, as the driver does for the panel: first in ovlsys0, then in dispsys0. After each write
it counts the interrupts for 1 s. With "read" it only prints the registers, now.

An access with the power domain or the clock off resets the tablet. So it touches a register only while DP-1 is on and both domains are on.
With the fault the kernel needs 30 s to turn the output off, so the state cannot change in the few ms of an access."""
import mmap, os, re, struct, sys, time
OVLSYS, DISPSYS, OVL, INTF = 0x14400000, 0x14000000, 0x14404000, 0x1400b000
MMSYS = [0x4, 0x8, 0x34, 0xf0, 0xf4, 0xf8, 0x100, 0x110, 0x1a0, 0x308, 0xc30, *range(0xe50, 0xe70, 4), *range(0xe90, 0xfb0, 4)]
REGS = [(OVLSYS, MMSYS), (DISPSYS, MMSYS), (OVL, [0x4, 0x8, 0xc, 0x20, 0x24, 0x2c, 0x240]), (INTF, [0x0, 0x8, 0xc, 0x10, 0x18, 0x40])]
def read(p):
    with open(p) as f: return f.read().strip()
def drm(c): return read('/sys/class/drm/card1-%s/enabled' % c) == 'enabled'
def powered():
    return drm('DP-1') and all(read('/sys/kernel/debug/pm_genpd/%s/current_state' % d) == 'on' for d in ('dis0-shutdown', 'ovl0-shutdown')) \
        and all(read('/sys/bus/platform/devices/%s/power/runtime_status' % d) == 'active' for d in ('14404000.ovl', '1400b000.dp-intf'))
def irqs(): return sum(map(int, re.search(r'^ *\d+:((?: +\d+)+) .*14404000\.ovl$', read('/proc/interrupts'), re.M).group(1).split()))
fd = os.open('/dev/mem', os.O_RDWR | os.O_SYNC); maps = {b: mmap.mmap(fd, 0x1000, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=b) for b, _ in REGS}
def rd(b, r):
    if not powered(): sys.exit('stop: the output went off')
    return struct.unpack('<I', maps[b][r:r + 4])[0]
def show(t):
    print('== %s %s' % (time.strftime('%T'), t))
    for b, l in REGS: print('%08x' % b, *('%03x=%x' % (r, v) for r in l if (v := rd(b, r)) or r == 8))
    sys.stdout.flush()
def rate():
    n = irqs(); time.sleep(1); return irqs() - n
def main(args):
    if not powered(): state = 'off'
    else: state = 'panel %s, %d interrupts in 1 s' % ('on' if drm('DSI-1') else 'off', rate())
    print('now: monitor', state, flush=True)
    if args == ['read']: return show('now') if state != 'off' else None
    end = time.monotonic() + 2400
    # a still picture gives no interrupt either: the driver turns it off (INTEN, 0x4) when nobody waits for a frame
    while not (powered() and not drm('DSI-1') and rd(OVL, 4) and rate() == 0 and powered() and not drm('DSI-1') and rd(OVL, 4)):
        if time.monotonic() > end: sys.exit('no fault in 40 minutes')
        time.sleep(0.3)
    show('fault: no interrupt in 1 s')
    for name, b in ('ovlsys0', OVLSYS), ('dispsys0', DISPSYS):
        old = rd(b, 8); maps[b][8:12] = struct.pack('<I', 0); n = rate()
        print('INTMERGE of %s %x -> %x: %d interrupts in 1 s' % (name, old, rd(b, 8), n), flush=True)
        if n: break
    show('after')
if __name__ == '__main__': main(sys.argv[1:])
