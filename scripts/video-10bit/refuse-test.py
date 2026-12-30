#!/usr/bin/env python3
"""refuse-test.py <not possible.h265> <8-bit.h264>: does the decoder refuse a stream that it cannot do at once, and does it work after that?
Annex B files. Only with the built-in screen on. Step 1: the first stream (4:2:2, or 10-bit without kernel patch 0443), poll() must say POLLERR and QBUF must give EIO.
Step 2: the same handle after STREAMOFF, now H.264: the headers must arrive. Exit 0: both good."""
import array, errno, fcntl, glob, mmap, os, select, struct, sys, time

OUT, CAP = 10, 9
def ioc(d, n, size): return d << 30 | size << 16 | ord('V') << 8 | n
S_FMT, REQBUFS, QUERYBUF, QBUF, DQBUF = ioc(3, 5, 208), ioc(3, 8, 20), ioc(3, 9, 88), ioc(3, 15, 88), ioc(3, 17, 88)
STREAMON, STREAMOFF, SUBSCRIBE, DQEVENT = ioc(1, 18, 4), ioc(1, 19, 4), ioc(1, 90, 32), ioc(2, 89, 136)

def call(fd, req, buf):
    try: fcntl.ioctl(fd, req, buf); return 0
    except OSError as e: return e.errno

def start(fd, fourcc):
    f = bytearray(208); struct.pack_into('I', f, 0, OUT)
    struct.pack_into('II4sI', f, 8, 1920, 1088, fourcc, 1); struct.pack_into('I', f, 8 + 20, 1 << 20); f[8 + 180] = 1
    r = call(fd, S_FMT, f)
    if r: return r, []
    q = bytearray(struct.pack('IIIII', 4, OUT, 1, 0, 0)); r = call(fd, REQBUFS, q)
    maps = []
    for i in range(struct.unpack_from('I', q)[0]):
        pl = array.array('B', bytes(64)); b = vbuf(i, pl)
        r = r or call(fd, QUERYBUF, b)
        n, off = struct.unpack_from('I', pl, 4)[0], struct.unpack_from('I', pl, 8)[0]
        maps.append(mmap.mmap(fd, n, offset=off))
    return r or call(fd, STREAMON, struct.pack('I', OUT)), maps

def vbuf(i, pl):
    b = bytearray(88); struct.pack_into('II', b, 0, i, OUT)
    struct.pack_into('I', b, 60, 1); struct.pack_into('Q', b, 64, pl.buffer_info()[0]); struct.pack_into('I', b, 72, 1)
    return b

def feed(fd, maps, data, seconds):
    """Sends 256 KiB pieces of whole NAL units until the driver says something. -> what it said, after how long"""
    p, t, pos, free = select.poll(), time.monotonic(), 0, list(range(len(maps)))
    p.register(fd, select.POLLIN | select.POLLOUT | select.POLLPRI)
    while time.monotonic() - t < seconds:
        if free and pos < len(data):
            end = data.rfind(b'\0\0\1', pos + 4, pos + (1 << 18)); end = end if end > 0 else len(data)
            i = free.pop(0); maps[i][:end - pos] = data[pos:end]
            pl = array.array('B', bytes(64)); struct.pack_into('I', pl, 0, end - pos)
            r = call(fd, QBUF, vbuf(i, pl)); pos = end
            if r: return 'QBUF ' + errno.errorcode[r], time.monotonic() - t
        ev = dict(p.poll(200)).get(fd, 0)
        if ev & select.POLLPRI:
            e = bytearray(136)
            if not call(fd, DQEVENT, e) and struct.unpack_from('I', e)[0] == 5: return 'headers', time.monotonic() - t
        if ev & select.POLLERR: return 'POLLERR', time.monotonic() - t
        if ev & select.POLLOUT:
            pl = array.array('B', bytes(64)); b = vbuf(0, pl)
            if not call(fd, DQBUF, b): free.append(struct.unpack_from('I', b)[0])
    return 'nothing', time.monotonic() - t

def main():
    if not any(open(f).read().strip() == 'On' for f in glob.glob('/sys/class/drm/card*-DSI-*/dpms')): sys.exit('the built-in screen is off: not now')
    ten, eight = (open(f, 'rb').read(4 << 20) for f in sys.argv[1:3])
    fd = os.open('/dev/video0', os.O_RDWR | os.O_NONBLOCK); ok = True
    ev = bytearray(32); struct.pack_into('I', ev, 0, 5); call(fd, SUBSCRIBE, ev)
    r, maps = start(fd, b'HEVC'); print('refused stream, start:', r)
    what, s = feed(fd, maps, ten, 6); print(f'refused stream: {what} after {s:.2f} s'); ok &= what in ('POLLERR', 'QBUF EIO') and s < 1
    pl = array.array('B', bytes(64)); struct.pack_into('I', pl, 0, 100)
    r = call(fd, QBUF, vbuf(3, pl)); print('refused stream, next QBUF:', errno.errorcode.get(r, r)); ok &= r == errno.EIO
    for t in OUT, CAP: call(fd, STREAMOFF, struct.pack('I', t))
    for m in maps: m.close()
    call(fd, REQBUFS, bytearray(struct.pack('IIIII', 0, OUT, 1, 0, 0)))
    r, maps = start(fd, b'H264'); print('same handle, H.264 start:', errno.errorcode.get(r, r)); ok &= not r
    if not r:
        what, s = feed(fd, maps, eight, 6); print(f'same handle, H.264: {what} after {s:.2f} s'); ok &= what == 'headers'
    print('GOOD' if ok else 'NOT GOOD'); sys.exit(not ok)
main()
