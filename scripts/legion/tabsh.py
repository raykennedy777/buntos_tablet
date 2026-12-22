#!/usr/bin/env python3
"""Run a command on the tablet's start-up shell (busybox telnetd). usage: tabsh.py [-t secs] 'command'"""
import socket,sys,time,random
a=sys.argv[1:]; T=60
if a[0]=='-t': T=float(a[1]); a=a[2:]
m='Z%08x'%random.getrandbits(32)
s=socket.create_connection(('172.16.42.1',23),5); s.settimeout(1)
s.sendall(("stty -echo cols 9999 2>/dev/null; PS1=; echo %s''S; { %s\n} 2>&1; echo %s''E$?\n"%(m,a[0],m)).encode())
buf=b''; end=time.time()+T
def clean(b):
    o=bytearray(); i=0
    while i<len(b):
        if b[i]==255 and i+1<len(b):
            if b[i+1] in (251,252,253,254): i+=3; continue
            if b[i+1]==255: o.append(255); i+=2; continue
            i+=2; continue
        o.append(b[i]); i+=1
    return bytes(o).replace(b'\r',b'')
while time.time()<end:
    try: d=s.recv(65536)
    except socket.timeout: continue
    if not d: break
    buf+=d
    c=clean(buf); k=c.rfind((m+'E').encode())
    if k>=0 and c.find(b'\n',k)>=0:
        b0=c.find((m+'S\n').encode())+len(m)+2
        sys.stdout.write(c[b0:k].decode('utf-8','replace')); sys.exit(int(c[k+len(m)+1:c.find(b'\n',k)]))
sys.stderr.write("tabsh: no end marker\n"+clean(buf).decode('utf-8','replace')[-2000:]); sys.exit(99)
