#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Kernel -16 with its desktop packages, on the tablet as root. Runs from the next restart. Needs the user's yes.
# install-16.sh install <folder with the kernel package, debs-16/ and modules-16/> | undo-desktop <folder with the r1030 packages>
# Kernel back: recovery menu, previous kernel. Afterwards: a restart with the user there to log in.
set -euo pipefail
R=7.2.12-tb375fc-16 SES=/usr/libexec/buntos/greeter-session LINE='[ -e /dev/dri/renderD128 ] && export GSK_RENDERER=gl'
put_line() { # the packages replace this file; without the line the login screen draws with the wrong renderer
	grep -qxF "$LINE" $SES || { sed "s|^export XDG_SESSION_TYPE=wayland\$|&\n$(sed 's/[&|]/\\&/g' <<<"$LINE")|" $SES >$SES.new; chmod 755 $SES.new; mv $SES.new $SES; }
	grep -qxF "$LINE" $SES && sh -n $SES && echo "ok: greeter-session"
}
case ${1:-} in
install)
	d=$(readlink -f "$2"); cd "$d"
	for f in buntos-tb375fc-kernel-16_7.2.12-16_arm64.deb debs-16/buntos-{agent,desktop,face,foot}_*.deb modules-16/{ffa-core,ffa-module,gf_tee,isee-ffa,tb375fc_fp_hw,lpmset,restartlog}.ko; do [ -s "$f" ] || { echo "missing: $f"; exit 1; }; done
	(cd modules-16; sha256sum -c --quiet SHA256SUMS)
	for k in modules-16/*.ko; do modinfo -F vermagic "$k" | grep -q "^$R " || { echo "$k is for another kernel"; exit 1; }; done
	mkdir -p /var/lib/comp-old; [ -e /var/lib/comp-old/bunt-comp-before16 ] || cp -a /usr/bin/bunt-comp /var/lib/comp-old/bunt-comp-before16
	install -d -m700 /var/lib/tb375fc-fp/modules/$R; install -d /var/lib/sleep-log/$R
	install -m644 modules-16/{ffa-core,ffa-module,gf_tee,isee-ffa,tb375fc_fp_hw}.ko /var/lib/tb375fc-fp/modules/$R/
	install -m644 modules-16/{lpmset,restartlog}.ko /var/lib/sleep-log/$R/
	DEBIAN_FRONTEND=noninteractive apt-get install -y --allow-downgrades --no-remove ./buntos-tb375fc-kernel-16_*.deb ./debs-16/*.deb </dev/null
	put_line
	cp -a /usr/bin/bunt-comp /var/lib/bunt-comp-patch/stock; cp -a $SES /var/lib/bunt-comp-patch/
	buntos-bootimg status </dev/null; sync; echo "ready: restart with the user there";;
undo-desktop)
	cd "$2"; apt-get install -y --allow-downgrades --no-remove ./buntos-{agent,desktop,face,foot}_0.1.0+r1030.*.deb </dev/null
	install -m755 /var/lib/comp-old/bunt-comp-before16 /usr/bin/bunt-comp.new; mv /usr/bin/bunt-comp.new /usr/bin/bunt-comp
	put_line; echo "ready: restart";;
*) sed -n 3,5p "$0"; exit 1;;
esac
