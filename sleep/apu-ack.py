#!/usr/bin/python3 -I
"""apu-ack.py: as root, awake: does the APU answer the SPM? The SPM clears bit 4 (APU_ARE_REQ) of SPM2APU_CON before INFRA goes off
and waits, without a limit, for bit 8 (APU_ARE_ACK) to go to 0. This does the same for 50 ms and puts the bit back."""
import mmap, os, struct, time
m = mmap.mmap(os.open('/dev/mem', os.O_RDWR | os.O_SYNC), 4096, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=0x1c001000)
rd = lambda: struct.unpack('<I', m[0x414:0x418])[0]
def wr(v): m[0x414:0x418] = struct.pack('<I', v)
def wait(want):
    t = time.monotonic()
    while time.monotonic() - t < 0.05:
        if (rd() >> 8 & 1) == want: return '%.0f us' % ((time.monotonic() - t) * 1e6)
    return 'NO ANSWER in 50 ms'
a = rd(); print('SPM2APU_CON %#x' % a)
if a & 0x10:
    wr(a & ~0x10); print('request 0: %s, %#x' % (wait(0), rd()))
    wr(a); print('request 1: %s, %#x' % (wait(1), rd()))
