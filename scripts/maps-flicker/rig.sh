#!/bin/bash
# rig.sh <css folder> <port> <url> [options]: Helium with an empty profile, called by run.sh
P=$OUT/prof-$2; rm -rf "${P:?}"; mkdir -p $P/Default $P/config
cp -r ~/.config/dconf $P/config/; cp -r $1 $P/config/gtk-4.0
echo '{"extensions":{"theme":{"system_theme":'${THEME:-1}'}},"helium":{"completed_onboarding":true,"services":{"schema_version":3,"user_consented":true}}}' > $P/Default/Preferences
port=$2 url=$3; shift 3
export XDG_CONFIG_HOME=$P/config XDG_CURRENT_DESKTOP=buntOS:GNOME XDG_SESSION_TYPE=wayland DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent
unset DISPLAY WAYLAND_SOCKET
exec dbus-run-session /opt/helium/helium --render-node-override=/dev/dri/renderD128 --user-data-dir=$P --remote-debugging-port=$port --no-first-run --password-store=basic "$@" "$url"
