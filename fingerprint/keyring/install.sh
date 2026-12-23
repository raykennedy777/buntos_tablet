#!/bin/bash
# install.sh --owner-agreed: let a finger at the login screen also open the login keyring.
# Not a part of ../install.sh. README.md: the owner must agree, and both checks must have passed.
# Needs "make all login", prepare.sh and an installed reader. Nothing is sealed until the owner
# runs "tb375fc-fp keyring enable". Undo: /usr/local/libexec/tb375fc-fp/keyring-uninstall
set -e
[ "$1" = --owner-agreed ] || { sed -n '2,5s/^# //p' "$0" >&2; exit 2; }
[ "$(id -u)" = 0 ] || { echo "This needs root." >&2; exit 1; }
cd "$(dirname "$(readlink -f "$0")")"
O=${BUILD:-$(getent passwd "${SUDO_USER:-root}" | cut -d: -f6)/buntos-build}/out/keyring
P=/var/lib/tb375fc-fp R=$P/root L=/usr/local/libexec/tb375fc-fp X=$O/extra
[ -x $L/fpd ] && [ -d $R ] || { echo "Install the reader first (../install.sh)." >&2; exit 1; }
python3 -I check.py result || { echo "Run the two checks first (README.md)." >&2; exit 1; }
for f in fpkeyd fpkey pam_tb375fc_keyring.so libkmd.so fphal; do
	[ -s "$O/login/$f" ] || { echo "$O/login/$f is not built." >&2; exit 1; }
	! grep -qa FPKEY_TEST "$O/login/$f" || { echo "$f is a test program: it would trust a pretend KeyMint." >&2; exit 1; }
done
[ -s "$X/system/lib64/libkmshim.so" ] || { echo "Run prepare.sh first." >&2; exit 1; }

# The stock KeyMint and its libraries, next to the files of the reader. Never replace one of those.
new=() M=$P/keyring-files; touch $M; chmod 600 $M
while read -r f; do
	case $f in */libkmd.so|*/fp-probe) continue ;; esac
	if [ -e "$R/$f" ] && ! grep -qxF "$f" $M && ! cmp -s "$X/$f" "$R/$f"; then
		echo "$f exists and is different." >&2; exit 1
	fi
	[ -e "$R/$f" ] && ! grep -qxF "$f" $M || new+=("$f")
done < <(cd "$X"; find . -type f -printf '%P\n')
new+=(system/lib64/libkmd.so)
printf '%s\n' "${new[@]}" > $M
for f in "${new[@]}"; do
	s=$X/$f m=644; [ "$f" != system/lib64/libkmd.so ] || s=$O/login/libkmd.so
	case $f in vendor/bin/*|*/libkm*) m=755 ;; esac
	install -D -m$m "$s" "$R/$f"
done
[ -e $P/original/fphal ] || cp -a $R/vendor/bin/fphal $P/original/fphal
install -m755 "$O/login/fphal" $R/vendor/bin/fphal
install -d -m700 $P/keyring
install -m755 "$O"/login/{fpkeyd,fpkey} ../host/fpd $L/
install -m644 "$O/login/pam_tb375fc_keyring.so" $L/
install -m755 uninstall.sh $L/keyring-uninstall
install -m755 ../host/tb375fc-fp /usr/local/bin/
install -m644 tb375fc-keyring.service /etc/systemd/system/

# Newer Debian packages of pam_gnome_keyring do not add it to common-auth and common-session
grep -q pam_tb375fc_keyring /etc/pam.d/greetd || cp -a /etc/pam.d/greetd $P/original/greetd-finger.pam
cp greetd.pam /etc/pam.d/greetd.new
grep -q '^[^#]*pam_gnome_keyring' /etc/pam.d/common-auth ||
	sed -i '/^@include common-auth/a -auth optional pam_gnome_keyring.so' /etc/pam.d/greetd.new
grep -q '^[^#]*pam_gnome_keyring' /etc/pam.d/common-session ||
	echo '-session optional pam_gnome_keyring.so auto_start' >> /etc/pam.d/greetd.new
chmod 644 /etc/pam.d/greetd.new; mv /etc/pam.d/greetd.new /etc/pam.d/greetd

systemctl daemon-reload; systemctl enable tb375fc-keyring.service
echo "Installed. Now: sudo systemctl restart tb375fc-fp; sudo tb375fc-fp keyring enable"
