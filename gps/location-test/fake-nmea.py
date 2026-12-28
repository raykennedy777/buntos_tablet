#!/usr/bin/env python3
"""Invented NMEA for GeoClue: 10 N 20 E. First argument: socket. /run/gps-fake/delay: seconds before the first position."""
import os, socket, sys, threading, time
p = sys.argv[1]
def line(b):
    c = 0
    for ch in b: c ^= ord(ch)
    return f"${b}*{c:02X}\r\n".encode()
def client(c, n):
    t0 = time.time(); print(f"{time.strftime('%T')} client {n} connected", flush=True)
    try: delay = float(open("/run/gps-fake/delay").read())
    except OSError: delay = 0
    try:
        while True:
            if time.time() - t0 >= delay:
                t = time.strftime("%H%M%S.00", time.gmtime()); d = time.strftime("%d%m%y", time.gmtime())
                c.sendall(line(f"GPGGA,{t},1000.0000,N,02000.0000,E,1,12,0.8,100.0,M,0.0,M,,") + line(f"GPRMC,{t},A,1000.0000,N,02000.0000,E,0.0,0.0,{d},,,A"))
            else: c.sendall(line("GPTXT,01,01,02,searching"))
            time.sleep(1)
    except OSError: print(f"{time.strftime('%T')} client {n} gone after {time.time()-t0:.1f} s", flush=True)
try: os.unlink(p)
except OSError: pass
s = socket.socket(socket.AF_UNIX); s.bind(p); os.chmod(p, 0o666); s.listen(4); n = 0
while True:
    c, _ = s.accept(); n += 1; threading.Thread(target=client, args=(c, n), daemon=True).start()
