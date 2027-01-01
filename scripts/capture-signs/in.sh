cd $T; export GSETTINGS_SCHEMA_DIR=$HOME/buntos-build/night-light/rig/schemas PIPEWIRE_RUNTIME_DIR=$XDG_RUNTIME_DIR PULSE_RUNTIME_PATH=$XDG_RUNTIME_DIR/pulse
A=$HOME/buntos-build/night-light/rig/ax.py; rm -f *.png
mkdir -p $XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d $XDG_DATA_HOME/applications
printf 'wireplumber.profiles = { main = { hardware.audio = disabled, hardware.bluetooth = disabled, hardware.video-capture = disabled } }\n' >$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d/x.conf
rm -f $XDG_DATA_HOME/applications; mkdir -p $XDG_DATA_HOME/applications
printf '[Desktop Entry]\nType=Application\nName=Test Call\nExec=gst-launch-1.0\nIcon=org.gnome.Calculator\n' >$XDG_DATA_HOME/applications/test-call.desktop
python3 $HOME/buntos-build/stay-awake/rig/fake.py >calls 2>&1 &
pipewire 2>pw.log & P=$!; sleep .7; wireplumber 2>wp.log & pipewire-pulse 2>pp.log & sleep 1.5
pw-cli create-node adapter '{ factory.name=support.null-audio-sink node.name=fake-mic media.class=Audio/Source/Virtual object.linger=true audio.position=[FL FR] }' >/dev/null
${PROGRAMS:-$HOME/buntos-build/capture-signs/src/target/release}/bunt-shell >shell.log 2>&1 & S=$!; sleep 4
shot() { $HOME/buntos-build/gestures/headless/grim/usr/bin/grim $1.png; }
sign() { echo "$1: $(python3 $A list | grep -iE 'microphone in use|camera in use' | tr '\n' ';')"; }
sign "1 nobody records"
pw-record -P '{ stream.capture.sink=true }' --raw - >/dev/null & M=$!; sleep 1.5; sign "2 records what the speaker plays"; kill $M; sleep .5
PULSE_SERVER=unix:$PULSE_RUNTIME_PATH/native gst-launch-1.0 -q pulsesrc ! fakesink & C=$!; sleep 1.5; sign "3 an app records"; shot bar
pw-record --raw - >/dev/null & N=$!; sleep 1
python3 $A press "microphone in use"; sleep 1; shot menu; python3 $A list | grep -iE 'test call|pw-|unknown|orange|sound settings'
kill $C $N; sleep .7; sign "4 just stopped"; sleep 2.5; sign "5 later"
timeout .4 pw-record --raw - >/dev/null; sleep .3; sign "6 a very short use"; sleep 2.5
exec 8</dev/video1; sleep 1.8; sign "7 a program only opens the camera"; exec 8<&-
pw-record --raw - >/dev/null & sleep 1; kill $P; sleep 3; sign "8 PipeWire stopped"
ps -o time=,rss= -p $S; kill $S; grep -v 'dbus\|system bus' shell.log | tail -8; kill $(jobs -p) 2>/dev/null
