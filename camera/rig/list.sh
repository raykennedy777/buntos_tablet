. $T/env.sh
pw-dump | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    p=(o.get('info') or {}).get('props') or {}
    if str(p.get('media.class','')).startswith('Video'): print(o['id'],p.get('media.class'),'|',p.get('node.name'),'|',p.get('node.description'),'|',p.get('api.libcamera.location'),p.get('device.api'))"
for n in $(pw-dump | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    p=(o.get('info') or {}).get('props') or {}
    if p.get('media.class')=='Video/Source': print(p['object.serial'])"); do
 echo "== $n"; LD_LIBRARY_PATH=$A timeout 8 gst-launch-1.0 pipewiresrc target-object=$n num-buffers=40 ! videoconvert ! video/x-raw,width=1280,height=720 ! fpsdisplaysink text-overlay=false video-sink=fakesink signal-fps-measurements=true -v 2>&1 | grep -E "ERROR|src: caps|last-message" | sed -n '1p;$p' | cut -c1-260; done
tail -5 $T/pw.log $T/wp.log | cut -c1-240; kill $(jobs -p) 2>/dev/null
