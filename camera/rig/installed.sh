# After an install: only the installed files, no path to the work folder. Cameras, GNOME Camera with a photo and a video, Firefox, Helium.
# The photo and the video go to the private folder of the rig, which run.sh deletes
rm -f $XDG_DATA_HOME/flatpak; mkdir -p $XDG_DATA_HOME/flatpak $XDG_RUNTIME_DIR/out
printf 'XDG_PICTURES_DIR="%s"\nXDG_VIDEOS_DIR="%s"\n' $XDG_RUNTIME_DIR/out $XDG_RUNTIME_DIR/out >$XDG_CONFIG_HOME/user-dirs.dirs
export PIPEWIRE_RUNTIME_DIR=$XDG_RUNTIME_DIR GST_REGISTRY=$XDG_RUNTIME_DIR/gst.reg
mkdir -p $XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d
printf 'wireplumber.profiles = { main = { hardware.audio = disabled, hardware.bluetooth = disabled } }\n' >$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d/x.conf
export GSETTINGS_BACKEND=keyfile; gsettings set org.gnome.Snapshot enable-audio-recording false # no microphone here
pipewire >$T/pw.log 2>&1 & sleep .7; wireplumber >$T/wp.log 2>&1 & sleep 3
AX=$HOME/buntos-build/night-light/rig/ax.py
pw-dump | python3 -c "
import json,sys
for o in json.load(sys.stdin):
    p=(o.get('info') or {}).get('props') or {}
    if str(p.get('media.class','')).startswith('Video'): print(p.get('media.class'),'|',p.get('node.description'),'|',p.get('api.libcamera.location'),p.get('device.api'))"
grep -ho '/opt/libcamera[^ ]*libcamera.so[^ ]*' /proc/$(pgrep -n -x wireplumber)/maps | sort -u
dbus-update-activation-environment --all 2>/dev/null
/usr/libexec/xdg-desktop-portal-gtk >$T/gtk.log 2>&1 & sleep 1; /usr/libexec/xdg-desktop-portal >$T/portal.log 2>&1 & sleep 2
$K/py/usr/bin/wtype -s 90000 -k Shift_L & sleep .3
echo "== GNOME Camera"; snapshot >$T/snapshot.log 2>&1 & S=$!; sleep 4; python3 $AX press "Grant Access"; sleep 5
python3 $AX list | head -30
state() { ls -l $(find $XDG_RUNTIME_DIR/out -type f) 2>/dev/null | awk '{print $5, $NF}' | sed 's|/tmp.*/||'; }
python3 $AX press "Take Picture"; sleep 3; state
python3 $AX press "Switch Camera"; sleep 4; python3 $AX press "Take Picture"; sleep 3; state
python3 $AX press "Recording Mode" || python3 $AX press "Video Mode"; sleep 1; python3 $AX press "Start Recording"; sleep 5; python3 $AX press "Stop Recording"; sleep 3; state
for f in $(find $XDG_RUNTIME_DIR/out -type f | tr ' ' '?'); do ffprobe -v error -show_entries stream=codec_name,width,height,nb_frames,avg_frame_rate -of csv=p=0 "$f"; done
grep -iE 'error|warn|fail' $T/snapshot.log | cut -c1-200 | tail -6; kill $S; wait $S 2>/dev/null
(cd $T; exec python3 -m http.server 8765 --bind 127.0.0.1 >/dev/null 2>&1) &
go() { n=$1; shift; echo "== $n"; "$@" >$T/browser.log 2>&1 & B=$!; for i in $(seq 16); do sleep 1; python3 $AX press "Grant Access" 2>/dev/null; python3 $T/tree.py | grep -q "OK \|ERROR" && break; done; python3 $T/tree.py | cut -c1-200; kill $B; wait $B 2>/dev/null; }
U=http://127.0.0.1:8765/page.html
FL=$(sed -n 's/^Exec=helium \(.*\) %U/\1/p' ~/.local/share/applications/helium.desktop); echo "flags: $FL"
go Helium /usr/bin/helium $FL --user-data-dir=$XDG_RUNTIME_DIR/h1 --no-first-run --password-store=basic --ozone-platform=wayland --use-fake-ui-for-media-stream $U
# Only the question of the page is off here. The camera setting comes from /etc/firefox-esr
mkdir $XDG_RUNTIME_DIR/ff; printf 'user_pref("media.navigator.permission.disabled", true);user_pref("browser.aboutwelcome.enabled", false);user_pref("datareporting.policy.dataSubmissionEnabled", false);\n' >$XDG_RUNTIME_DIR/ff/user.js
go Firefox firefox-esr --no-remote --profile $XDG_RUNTIME_DIR/ff $U
kill $(jobs -p) 2>/dev/null; sleep .3; fusermount3 -u $XDG_RUNTIME_DIR/doc
