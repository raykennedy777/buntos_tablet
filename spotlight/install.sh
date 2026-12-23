#!/bin/sh
# Root. Install or remove bunt-spotlight (Fuzzel for Cmd+Space, following Light/Dark theme).
# install.sh install | undo
# ROOT=<folder> works in a copy, for testing.
set -e

H=$(dirname "$(readlink -f "$0")")
R=${ROOT:-}
BIN=$R/usr/local/bin/bunt-spotlight
SHARE=$R/usr/local/share/bunt-spotlight
STATE=$R/var/lib/bunt-spotlight
COMP_TOML=$R/etc/buntos/comp.toml
LINE='launcher = ["/usr/local/bin/bunt-spotlight"]'

set_comp_launcher() {
	[ -f "$COMP_TOML" ] || {
		echo "note: $COMP_TOML does not exist; copy comp/data/comp.toml there and add:"
		echo "  $LINE"
		echo "under [session]."
		return 0
	}
	mkdir -p "$STATE"
	[ -e "$STATE/comp.toml.orig" ] || cp -a "$COMP_TOML" "$STATE/comp.toml.orig"
	python3 - "$COMP_TOML" "$LINE" <<'PY'
import re, sys
path, line = sys.argv[1], sys.argv[2]
text = open(path, encoding="utf-8").read()
if re.search(r'(?m)^launcher\s*=', text):
    new = re.sub(r'(?m)^launcher\s*=.*$', line, text, count=1)
else:
    m = re.search(r'(?m)^\[session\]\s*$', text)
    if not m:
        sys.exit(f"no [session] section in {path}")
    insert_at = m.end()
    new = text[:insert_at] + "\n" + line + text[insert_at:]
open(path, "w", encoding="utf-8").write(new)
PY
}

unset_comp_launcher() {
	[ -f "$COMP_TOML" ] || return 0
	python3 - "$COMP_TOML" <<'PY'
import re, sys
path = sys.argv[1]
text = open(path, encoding="utf-8").read()
new = re.sub(r'(?m)^launcher\s*=\s*\["/usr/local/bin/bunt-spotlight"\]\n?', "", text)
open(path, "w", encoding="utf-8").write(new)
PY
}

case ${1:-} in
install)
	if [ -z "$R" ] && ! command -v fuzzel >/dev/null 2>&1; then
		echo "fuzzel is not installed. Simulate first: sudo apt-get -s install fuzzel" >&2
		exit 1
	fi
	mkdir -p "$(dirname "$BIN")" "$SHARE"
	install -m 755 "$H/bunt-spotlight" "$BIN"
	install -m 644 "$H/base.ini" "$H/light.ini" "$H/dark.ini" "$SHARE/"
	if [ -z "$R" ]; then
		fuzzel --check-config --config "$SHARE/light.ini"
		fuzzel --check-config --config "$SHARE/dark.ini"
	fi
	set_comp_launcher
	echo "installed; build and install bunt-comp with patch 0009, then log out/in"
	;;
undo)
	unset_comp_launcher
	rm -f "$BIN"
	rm -rf "$SHARE"
	echo "removed bunt-spotlight; log out/in for bunt-comp to reload comp.toml"
	;;
*)
	sed -n '2,4p' "$0"
	exit 1
	;;
esac
