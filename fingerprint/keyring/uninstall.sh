#!/bin/sh
# Removes the keyring link and forgets the sealed password. The finger login stays.
P=/var/lib/tb375fc-fp R=/var/lib/tb375fc-fp/root L=/usr/local/libexec/tb375fc-fp
systemctl disable --now tb375fc-keyring.service
rm -rf $P/keyring
[ ! -e $P/original/greetd-finger.pam ] || ! grep -q pam_tb375fc_keyring /etc/pam.d/greetd ||
	cp -a $P/original/greetd-finger.pam /etc/pam.d/greetd
[ ! -e $P/original/fphal ] || { install -m755 $P/original/fphal $R/vendor/bin/fphal; rm $P/original/fphal; }
[ ! -e $P/keyring-files ] || while read -r f; do rm -f "$R/$f"; done < $P/keyring-files
rm -f $P/keyring-files $P/original/greetd-finger.pam $L/fpkeyd $L/fpkey $L/pam_tb375fc_keyring.so $L/keyring-uninstall /etc/systemd/system/tb375fc-keyring.service
systemctl daemon-reload
echo "Removed. For the sensor program of before: systemctl restart tb375fc-fp"
