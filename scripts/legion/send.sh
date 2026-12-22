#!/bin/bash
# Send a file to the tablet's start-up shell. usage: send.sh <local> <remote path in tmpfs>
set -e; cd /home/ray/tb375fc; want=$(sha256sum "$1" | cut -d' ' -f1)
python3 -I tabsh.py "(nc -l -p 9000 > '$2'; :) >/dev/null 2>&1 & sleep 0.3"
python3 -I - "$1" <<'P'
import socket,sys,time
for _ in range(20):
    try: s=socket.create_connection(('172.16.42.1',9000),3); break
    except OSError: time.sleep(.2)
s.sendall(open(sys.argv[1],'rb').read()); s.shutdown(1)
try: s.recv(1)
except OSError: pass
P
got=$(python3 -I tabsh.py "sync; sha256sum '$2' | cut -d' ' -f1"); [ "$got" = "$want" ] && echo "sent $2 ok" || { echo "STOP: $2 hash"; exit 1; }
