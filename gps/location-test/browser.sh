#!/bin/bash
# One browser, hidden, with an empty profile, on the test page of web.py. Its network goes to a proxy of web.py that refuses all.
#   browser.sh <name> <helium|firefox> <high accuracy 0|1> <proxy port 8771-8776> <seconds> [flag for Helium | line for user.js of Firefox]...
# Before: geoclue.conf in /etc/geoclue/conf.d/, fake-nmea.py /run/gps-fake/nmea.sock as root, GeoClue's demo agent as the user, web.py.
# For the portal (Helium) also: gsettings set org.gnome.system.location enabled true, and reset it after.
set -u
n=$1 b=$2 h=$3 port=$4 s=$5; shift 5
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
U="http://127.0.0.1:8765/p?n=$n&h=$h&t=$(((s - 6) * 1000))"
if [ "$b" = helium ]; then
	mkdir -p "$D/Default"
	echo '{"profile":{"default_content_setting_values":{"geolocation":1}}}' >"$D/Default/Preferences"
	XDG_CONFIG_HOME=$D/cfg timeout "$s" /opt/helium/helium --headless=new --user-data-dir="$D" --no-first-run --disable-gpu \
		--proxy-server=http://127.0.0.1:"$port" --proxy-bypass-list=127.0.0.1 "$@" "$U" 2>&1
else
	{
		printf 'user_pref("%s",%s);\n' geo.prompt.testing true geo.prompt.testing.allow true network.proxy.type 1 \
			network.proxy.http '"127.0.0.1"' network.proxy.ssl '"127.0.0.1"' network.proxy.http_port "$port" network.proxy.ssl_port "$port"
		printf '%s\n' "$@"
	} >"$D/user.js"
	timeout "$s" firefox-esr --headless --no-remote --profile "$D" "$U" 2>&1
fi
