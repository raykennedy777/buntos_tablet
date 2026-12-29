# Steps of desktop.sh. The places of the buttons are for its screen, 1308 x 817
ONCE="653 397" ON="653 433" LATER="653 469" ICON="1029 14" STOP="940 100" CONTROLS="1137 14" AWAY="200 500"
QUESTION="400,200 508x320" CORNER="858,0 450x420"
state "start" off false; shot start "$CORNER"
app; state "an app asks" asking false; shot question
gone; state "the app has gone, the question too" off false; shot gone "$QUESTION"
app; state "asks again" asking false
click $ONCE; state "Only This Time" fix false
click $ICON; shot once
grep -q "^position" "$T/app" && echo "ok   the app has a position" || { echo "BAD  no position"; cat "$T/app"; bad=1; }
click $AWAY; gone; state "the app has gone" off false; shot after-once "$CORNER"
app; state "asks" asking false; click $ONCE; state "Only This Time" fix false
click $ICON; shot stop-menu "$CORNER"; click $STOP; state "Stop Now" off false; shot stopped "$CORNER"; gone
until get State 2>/dev/null | grep -q off; do sleep .2; done
kill $GEO; wait $GEO 2>/dev/null; geoclue
app; state "GeoClue is new, an app asks" asking false
click $LATER; state "Not Now" refused false; click $ICON; shot later "$CORNER"; click $AWAY
click $CONTROLS; shot controls-off "$CORNER"; click $AWAY
gone; state "the app has gone, the answer stays" off false
get State >/dev/null
echo touch >"$T/mode"; gsettings set org.gnome.desktop.interface color-scheme prefer-dark; sleep .5
busctl --address="$DBUS_SYSTEM_BUS_ADDRESS" call org.buntos.Location1 /org/buntos/Location1 org.buntos.Location1 SetEnabled b true; state "turned on" idle true
busctl --address="$DBUS_SYSTEM_BUS_ADDRESS" call org.buntos.Location1 /org/buntos/Location1 org.buntos.Location1 SetEnabled b false; state "turned off" off false
app; state "an app asks, dark and touch mode" asking false; shot question-dark-touch
gone; echo pointer >"$T/mode"; sleep .4
app; state "asks" asking false; click $ON; state "Turn On Location" fix true
click $CONTROLS; shot controls-on "$CORNER"
