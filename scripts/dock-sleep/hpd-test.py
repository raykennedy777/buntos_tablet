#!/usr/bin/python3 -I
"""hpd-test.py [read]: as root on the tablet, kernel without patch 0400. Is the lost hot-plug level the reason that the monitor stays dark
after a sleep? Start it with the dock and a monitor connected, then sleep and wake the tablet. It waits up to 5 minutes for the fault
("Can't parse capabilities"), prints the registers, sets the 2 bits of the level (0x11e13414, HPD_OVR_EN and HPD_SET) as mtk_dp does at a
plug, and prints the kernel messages of the next 4 s. With "read" it only prints the registers, now.

An access with the power domain off resets the tablet. So each access is inside hold(): "on" in power/control of the transmitter makes the
kernel keep the domain on. Only a system sleep still switches it off, and then this script is frozen: the kernel freezes it before
it suspends the first device, and thaws it after the last one is back. The sleep itself runs without the hold, as always."""
import contextlib, glob, mmap, os, struct, subprocess, sys, time
BASE, SYS = 0x11e10000, '/sys'
REGS = {0x1040: 'aux rx', 0x2000: 'power state', 0x2020: 'reset', 0x2038: 'mem pd', 0x3410: 'hpd thresholds', 0x3414: 'hpd level', 0x3418: 'hpd irq',
        0x35c4: 'sw irq mask', 0x360c: 'aux timeout, swap', 0x3628: 'aux phy state', 0x3640: 'aux irq', 0x3680: 'aux swap'}
def read(p):
    with open(p) as f: return f.read().strip()
def power(): return SYS + '/bus/platform/devices/11e10000.dp-tx/power/'
@contextlib.contextmanager
def hold():
    old = read(power() + 'control')
    try:
        with open(power() + 'control', 'w') as f: f.write('on')
        state = read(power() + 'runtime_status'), read(SYS + '/kernel/debug/pm_genpd/dp-tx/current_state')
        if state != ('active', 'on'): sys.exit('stop, no register touched: transmitter %s, power domain %s' % state)
        yield
    finally:
        with open(power() + 'control', 'w') as f: f.write(old)
def dock():	# a new plug makes a new directory, so the inode tells if this is still the same connection
    d = glob.glob(SYS + '/class/typec/port*-partner/port*-partner.*/displayport')
    try: return os.stat(d[0]).st_ino if d else None
    except FileNotFoundError: return None
def same(first):
    if dock() != first: sys.exit('stop, no register written: the dock was pulled out')
def registers(): return mmap.mmap(os.open('/dev/mem', os.O_RDWR | os.O_SYNC), 0x5000, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=BASE)
def rd(m, r): return struct.unpack('<I', m[r:r + 4])[0]
def show(m, t):
    with hold(): v = [(r, n, rd(m, r)) for r, n in REGS.items()]
    print(t, *('  %04x %-18s %08x' % x for x in v), sep='\n', flush=True)
def log(since): return [l for l in subprocess.run(['dmesg'], capture_output=True, text=True, errors='replace').stdout.splitlines()
                        if l.startswith('[') and float(l[1:].split(']')[0]) > since and ('dp-tx' in l or 'capabilities' in l or 'Training' in l)]
def main(args):
    m = registers()
    if args == ['read']: return show(m, 'now')
    first = dock()
    if first is None: sys.exit('stop: no dock with DisplayPort is connected')
    start = time.monotonic(); show(m, 'before the sleep')
    while not any("Can't parse capabilities" in l for l in log(start)):
        same(first)
        if time.monotonic() - start > 300: sys.exit('no fault in 5 minutes')
        time.sleep(0.5)
    same(first); show(m, 'broken'); t = time.monotonic(); time.sleep(2)
    print('failures in 2 s without a change: %d' % len([l for l in log(t) if 'AUX' in l]), flush=True)
    with hold():
        same(first); t = time.monotonic(); m[0x3414:0x3418] = struct.pack('<I', rd(m, 0x3414) | 3)
    print('level set at %.3f' % t, flush=True); time.sleep(4)
    l = log(t); print('\n'.join(l[:5] + ['... %d lines' % len(l)] + l[-5:])); same(first); show(m, 'after')
if __name__ == '__main__': main(sys.argv[1:])
