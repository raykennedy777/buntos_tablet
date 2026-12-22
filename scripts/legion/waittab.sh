#!/bin/bash
# Wait for the start-up shell and hold it. usage: waittab.sh <seconds>
end=$((SECONDS+$1)); last=
while [ $SECONDS -lt $end ]; do
  if timeout 2 bash -c '</dev/tcp/172.16.42.1/23' 2>/dev/null; then python3 -I /home/ray/tb375fc/tabsh.py -t 8 'mkdir -p /run/buntos; touch /run/buntos/no-autoreboot; uname -r; cut -d" " -f1 /proc/uptime' && { echo "HELD after ${SECONDS}s"; exit 0; }; fi
  now=$(for d in /sys/bus/usb/devices/*/product; do [ -e "$d" ] && n=$(cat ${d%product}idVendor):$(cat ${d%product}idProduct) && case $n in 0e8d:*|17ef:7ec7|1d6b:0104|18d1:*|17ef:*) echo -n "$n($(cat $d)) ";; esac; done 2>/dev/null)
  [ "$now" != "$last" ] && echo "$(date +%T) usb: ${now:-none}" && last=$now
  sleep 0.5
done; echo "TIMEOUT"; exit 1
