#!/usr/bin/env python3
"""fwlog.py <file>: show the log of the APU firmware. The numbered records are texts in the encrypted image: only their id and data show."""
import struct, sys
d = open(sys.argv[1], 'rb').read()
run = None
for i in range(0, len(d), 128):
    x = d[i:i + 128]
    if not any(x): continue
    if x[:2] != b'\xa5\xa5':
        key, line = None, x.rstrip(b'\0\n').decode('ascii', 'replace')
    else:
        ts, ident = struct.unpack('<I', x[12:16])[0], int.from_bytes(x[16:19], 'little')
        key, line = (ident, x[19:44]), f'{ts / 1e6:.6f} #{ident:#x} {x[19:44].hex(" ")}'
    if key and run and run[0] == key: run[1] += 1; run[2] = line; continue
    if run and run[1]: print(f'   ... {run[1]} more, last {run[2]}')
    print(f'{i // 128:5} {line}'); run = [key, 0, '']
if run and run[1]: print(f'   ... {run[1]} more, last {run[2]}')
