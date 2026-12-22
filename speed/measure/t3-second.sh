#!/bin/sh
# Start a second T3 Code with its own home, port and session bus. The user's own T3 Code stays as it is.
# t3-second.sh <folder> <debug port> [switches]
H=$1; P=$2; shift 2
mkdir -p "$H/.t3/userdata"
[ -f "$H/.t3/userdata/client-settings.json" ] || cp ~/.t3/userdata/client-settings.json "$H/.t3/userdata/"
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME ELECTRON_RUN_AS_NODE
for v in $(env | grep -oE '^(T3|T3CODE|CLAUDE|ANTHROPIC)[A-Z_0-9]*'); do unset "$v"; done
export HOME="$H" T3CODE_HOME="$H/.t3" T3CODE_PORT=3999 T3CODE_TELEMETRY_ENABLED=false T3CODE_DISABLE_AUTO_UPDATE=1
exec dbus-run-session "/opt/T3 Code (Nightly)/t3code" --ozone-platform=wayland --password-store=basic --remote-debugging-port="$P" "$@"
