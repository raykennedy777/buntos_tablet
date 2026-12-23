#!/bin/sh
# Test of install-user.sh in a temporary home, no root. LIVE=1 also runs the real Files for a minute on its own bus and
# its own screen, not as root. It needs the packages nautilus, xvfb, xauth, dbus-daemon and libglib2.0-bin.
set -e
H=$(dirname "$(readlink -f "$0")")/..; T=$(mktemp -d); I=$H/install-user.sh
clean() { fusermount3 -uq "$T/run/doc" 2> /dev/null || true; rm -rf "$T" 2> /dev/null || { sleep 2; rm -rf "$T"; } || true; }
trap clean EXIT
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; exit 1; fi; }
list() { (cd "$HOME" && find . \( -type f -o -type l \) -printf '%p %m %l\n' | sort; find . -type f | sort | xargs cat | cksum); }
U=.config/systemd/user; D=.local/share/dbus-1/services/org.gnome.Nautilus.service
export HOME="$T/h"; unset XDG_CONFIG_HOME XDG_DATA_HOME
mkdir -p "$HOME/.config/gtk-4.0" "$HOME/$U"; echo '@import url("own.css");' > "$HOME/.config/gtk-4.0/gtk.css"; chmod 600 "$HOME/.config/gtk-4.0/gtk.css"
echo '[Unit]' > "$HOME/$U/dropbox.service"; list > "$T/before"

"$I" install; list > "$T/one"; "$I" install; list > "$T/two"
ok "a second install changes nothing" "cmp $T/one $T/two"
ok "all files are there, the link too" "[ -e $HOME/$U/files-ready.service ] && [ -e $HOME/$U/timers.target.wants/files-ready.timer ] && [ -e $HOME/$D ]"
ok "no file to run Files as a systemd unit" "[ ! -e $HOME/$U/files-stay.service ]"
ok "one css line, own css kept" "[ \$(grep -c 'app drawer' $HOME/.config/gtk-4.0/gtk.css) = 1 ] && grep -q own.css $HOME/.config/gtk-4.0/gtk.css"
ok "D-Bus file: name and command" "grep -qx 'Name=org.gnome.Nautilus' $HOME/$D && grep -qx 'Exec=/usr/bin/env NAUTILUS_PERSIST=1 /usr/bin/nautilus --gapplication-service' $HOME/$D"
"$I" undo; list > "$T/after"; ok "undo puts back the state before" "cmp $T/before $T/after"
"$I" undo; list > "$T/after"; ok "a second undo is safe" "cmp $T/before $T/after"

# The state on the tablet since 2026-12-23: the timer and a service without the helpers, no D-Bus file.
old() {
	mkdir -p "$HOME/$U/timers.target.wants"; cp "$H/files-ready.timer" "$HOME/$U/"; ln -s ../files-ready.timer "$HOME/$U/timers.target.wants/"
	printf '[Service]\nType=oneshot\nExecStart=/usr/bin/true\n' > "$HOME/$U/files-ready.service"
	echo '/* app drawer: fade only */ window.bunt-launcher .launcher-panel { transform: none; transition: opacity 140ms ease-out; }' >> "$HOME/.config/gtk-4.0/gtk.css"
}
old; "$I" install; list > "$T/new"; ok "install over the old version gives the new one" "cmp $T/one $T/new"
"$I" undo; old; "$I" undo; list > "$T/after"; ok "undo from the old version" "cmp $T/before $T/after"

mkdir -p "$HOME/${D%/*}"; echo 'Exec=/own' > "$HOME/$D"; list > "$T/own"
if "$I" install > "$T/out"; then exit 1; fi; list > "$T/after"; ok "a D-Bus file from someone else stops the install" "cmp $T/own $T/after"
"$I" undo; list > "$T/after"; ok "and undo leaves it" "cmp $T/own $T/after"; rm "$HOME/$D"

"$I" install
if command -v systemd-analyze > /dev/null && [ -x /usr/bin/gdbus ]; then
	ok "systemd accepts the units" "systemd-analyze verify --user --man=no $HOME/$U/files-ready.service $HOME/$U/files-ready.timer 2> $T/out; ! grep files-ready $T/out"
else echo "skip systemd-analyze"; fi
[ -n "$LIVE" ] || { echo "all passed, without LIVE"; exit 0; }

[ "$(id -u)" != 0 ] || { echo "LIVE does not work as root"; exit 1; }
mkdir -p -m 700 "$T/run" "$HOME/.config/gtk-3.0"
cat > "$T/live.sh" <<'E2'
N="--session --timeout 60 --dest org.gnome.Nautilus --object-path /org/gnome/Nautilus --method"
owned() { gdbus call --session -d org.freedesktop.DBus -o / -m org.freedesktop.DBus.NameHasOwner org.gnome.Nautilus | grep -q true; }
windows() { gdbus introspect --session -d org.gnome.Nautilus -o /org/gnome/Nautilus/window -r 2>/dev/null | grep -c 'node /org/gnome/Nautilus/window/[0-9]'; }
pid() { gdbus call --session -d org.freedesktop.DBus -o / -m org.freedesktop.DBus.GetConnectionUnixProcessID org.gnome.Nautilus | tr -dc '0-9 ' | awk '{print $NF}'; }
until_n() { i=0; while [ "$(windows)" != "$1" ] && [ $i -lt 100 ]; do sleep 0.2; i=$((i + 1)); done; [ "$(windows)" = "$1" ]; }
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; exit 1; fi; }
gdbus call $N org.freedesktop.DBus.Peer.Ping > /dev/null; p=$(pid); sleep 20
ok "Files stays 20 s without a window" "owned && [ \$(pid) = $p ]"
gdbus call $N org.freedesktop.Application.Activate '{}' > /dev/null; ok "a window opens in it" "until_n 1 && [ \$(pid) = $p ]"
gdbus call --session -d org.gnome.Nautilus -o "$(gdbus introspect --session -d org.gnome.Nautilus -o /org/gnome/Nautilus/window -r | grep -o '/org/gnome/Nautilus/window/[0-9]*' | head -1)" -m org.gtk.Actions.Activate close-current-view '[]' '{}' > /dev/null
ok "it closes" "until_n 0"; sleep 20; ok "Files stays 20 s after the last window" "owned && [ \$(pid) = $p ]"
timeout 20 nautilus --new-window 2> /dev/null; ok "the command returns, and its window opens in the same Files" "until_n 1 && [ \$(pid) = $p ]"
timeout 20 nautilus -q 2> /dev/null; sleep 1; ok "nautilus -q ends it" "! owned"
gdbus call $N org.freedesktop.DBus.Peer.Ping > /dev/null; kill -SEGV "$(pid)"; sleep 1; ok "after a crash nothing starts it again by itself" "! owned"
gdbus call $N org.freedesktop.DBus.Peer.Ping > /dev/null; ok "the next use does" "owned && tr '\0' '\n' < /proc/$(pid)/environ | grep -qx NAUTILUS_PERSIST=1"
E2
# dbus-daemon takes the home from the user database, not from $HOME.
cd "$HOME"; XDG_DATA_HOME="$HOME/.local/share" XDG_RUNTIME_DIR="$T/run" GDK_BACKEND=x11 GSK_RENDERER=cairo GTK_USE_PORTAL=0 XDG_CURRENT_DESKTOP= xvfb-run -a dbus-run-session -- sh "$T/live.sh" 2> "$T/live.err" || { tail -20 "$T/live.err"; exit 1; }
echo "all passed"
