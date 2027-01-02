. $T/env.sh
V=/sys/class/video4linux; st() { echo "$1: camera power $(cat $V/video1/device/power/runtime_status 2>/dev/null), sensors $(for d in /sys/bus/i2c/devices/9-0036 /sys/bus/i2c/devices/4-0036; do cat $d/power/runtime_status; done | tr '\n' ' ')"; }
N=$(pw-dump | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    p=(o.get('info') or {}).get('props') or {}
    if p.get('media.class')=='Video/Source' and '11cc1000' in p['node.name']: print(p['object.serial'])")
LD_LIBRARY_PATH=$A timeout 20 gst-launch-1.0 pipewiresrc target-object=$N ! video/x-raw,width=1280,height=720 ! fakesink >$T/g.log 2>&1 & sleep 4
st "an app uses the front camera"
echo "face unlock's library at the same time:"; timeout 6 /opt/libcamera/bin/cam -c 1 --capture=10 2>&1 | grep -v "WARN\|INFO" | tail -3
st "still"
pw-dump >$T/graph.json
pkill -f "gst-launch-1.0 pipewiresrc"; sleep 1; st "1 s after the app"; timeout 10 /opt/libcamera/bin/cam -c 1 --capture=30 2>&1 | grep -E "fps|ERROR|busy" | tail -1
sleep 5; st "later"; kill $(jobs -p) 2>/dev/null
