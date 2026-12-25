#!/bin/bash
# install.sh [RUNTIME]: install the fingerprint reader. Run build.sh first. Needs root.
# RUNTIME is the output of runtime/make.sh; it is only needed the first time.
# A new kernel needs new modules: build them for that kernel, then run this again.
set -e
[ $(id -u) = 0 ] || { echo "This needs root." >&2; exit 1; }
cd "$(dirname "$(readlink -f "$0")")"
U=${SUDO_USER:-root}; B=${BUILD:-$(getent passwd $U | cut -d: -f6)/buntos-build}; O=$B/out/fingerprint
P=/var/lib/tb375fc-fp R=/var/lib/tb375fc-fp/root L=/usr/local/libexec/tb375fc-fp
KV=$(modinfo -F vermagic $O/kernel/gf/gf_tee.ko | cut -d' ' -f1)

mkdir -p /etc/sysusers.d; echo 'u tb375fc-fp - "Fingerprint reader" /nonexistent' > /etc/sysusers.d/tb375fc-fp.conf
systemd-sysusers /etc/sysusers.d/tb375fc-fp.conf
install -d -m700 $P $P/original $P/patched; install -d $P/modules/$KV $L
if [ ! -d $R ]; then
	[ -d "$1/vendor" ] || { echo "First install: give the folder that runtime/make.sh made." >&2; exit 1; }
	cp -r --no-preserve=ownership "$1" $R; chmod 755 $R
	mkdir -p $R/data/vendor/thh/{system,tee_0{0..9},tee_0{A..F},tee/tas,ta,tee_log} $R/data/vendor/key_provisioning $R/data/vendor_de/0/fpdata $R/data/gf_data
fi
install -m644 $O/kernel/{hw/tb375fc_fp_hw,ffa/ffa-core,ffa/ffa-module,isee/isee-ffa,gf/gf_tee}.ko $P/modules/$KV/
install -m755 $O/user/*.so $R/system/lib64/; install -m755 $O/user/fphal $R/vendor/bin/fphal
install -m755 host/{setup,teei,fpd,uninstall} $O/user/fppass $L/
install -m644 host/password.pam /etc/pam.d/tb375fc-fp
for h in userdel useradd; do install -D -m755 host/account-hook /etc/shadow-maint/$h-post.d/tb375fc-fp; done
install -m755 host/sleep /usr/lib/systemd/system-sleep/tb375fc-fp
install -m755 host/tb375fc-fp /usr/local/bin/; ln -sf /usr/local/bin/tb375fc-fp /usr/bin/tb375fc-fp
install -m644 host/*.service /etc/systemd/system/
# the lock and login screens (patches/, "greeter: sign in and unlock with a fingerprint")
for b in bunt-lock bunt-greeter; do
	[ -x $B/target/release/$b ] || { echo "$b is not built: the screens stay as they are"; continue; }
	[ -e $P/original/$b ] || cp -a /usr/bin/$b $P/original/$b
	install -m755 $B/target/release/$b $P/patched/$b
	install -m755 $B/target/release/$b /usr/bin/$b.new; mv /usr/bin/$b.new /usr/bin/$b
done
[ -e $P/original/greetd.pam ] || cp -a /etc/pam.d/greetd $P/original/greetd.pam
install -m644 host/greetd.pam /etc/pam.d/greetd
rm -f $P/starting
systemctl daemon-reload; systemctl enable tb375fc-fp.service
echo "Installed for kernel $KV. Restart the tablet, then: sudo tb375fc-fp enroll"
