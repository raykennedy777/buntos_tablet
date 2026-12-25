#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# install-kernel.sh <N> <folder with the kernel package and modules-N/>: on the tablet as root, only a kernel, no desktop packages.
# Runs from the next restart. Needs the user's yes. Back: recovery menu, previous kernel.
set -euo pipefail
N=${1:?number}; d=$(readlink -f "${2:?folder}"); R=7.2.12-tb375fc-$N; cd "$d"
deb=buntos-tb375fc-kernel-${N}_7.2.12-${N}_arm64.deb; [ -s "$deb" ] || { echo "missing: $deb"; exit 1; }
(cd "modules-$N"; sha256sum -c --quiet SHA256SUMS)
for k in {ffa-core,ffa-module,gf_tee,isee-ffa,tb375fc_fp_hw,lpmset,restartlog}; do
	modinfo -F vermagic "modules-$N/$k.ko" | grep -q "^$R " || { echo "$k is missing or for another kernel"; exit 1; }
done
install -d -m700 "/var/lib/tb375fc-fp/modules/$R"; install -d "/var/lib/sleep-log/$R"
install -m644 "modules-$N"/{ffa-core,ffa-module,gf_tee,isee-ffa,tb375fc_fp_hw}.ko "/var/lib/tb375fc-fp/modules/$R/"
install -m644 "modules-$N"/{lpmset,restartlog}.ko "/var/lib/sleep-log/$R/"
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-remove "./$deb" </dev/null
buntos-bootimg status </dev/null; sync; echo "ready: restart with the user there"
