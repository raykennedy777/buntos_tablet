#!/bin/bash
# The order and the undo of install-approve.sh, with pretended services: scripts/throwaway.sh fingerprint/test-install.sh
[ -e /etc/fp-throwaway ] || { sed -n 2p "$0"; exit 1; }
B=/b L=/usr/local/libexec/tb375fc-fp P=/var/lib/tb375fc-fp I="$(dirname "$(readlink -f "$0")")/install-approve.sh"; bad=0; export BUILD=$B
ok() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: $2 != $3"; bad=1; fi; }
mkdir -p $B/out/fingerprint/user $B/out/keyring/login $L $P/root/vendor/bin
for f in fpd fppass fpkeyd fpkey; do echo old > $L/$f; done; echo old > $P/root/vendor/bin/fphal
for f in fingerprint/user/{fppass,pam_tb375fc_fp.so} keyring/login/{fpkeyd,fpkey,fphal}; do echo new > $B/out/$f; done
printf 'auth [success=done default=ignore] pam_buntos_face.so purpose=admin\n@include common-auth\n' > /etc/pam.d/polkit-1
cat > /usr/bin/systemctl <<'X'
#!/usr/bin/python3
import os, socket, sys
open("/calls", "a").write(" ".join(sys.argv[1:]) + "\n")
if sys.argv[1:] == ["restart", "tb375fc-fp"]:
    os.makedirs("/run/tb375fc-fp", exist_ok=True)
    if os.path.exists("/run/tb375fc-fp/socket"): os.unlink("/run/tb375fc-fp/socket")
    if not (os.path.exists("/broken") and "first line" not in open("/usr/local/libexec/tb375fc-fp/fpd").read() and open("/usr/local/libexec/tb375fc-fp/fpd").read() != "old\n"):
        socket.socket(socket.AF_UNIX).bind("/run/tb375fc-fp/socket")
X
chmod +x /usr/bin/systemctl; U=/etc/systemd/system/tb375fc-fp-pam-undo; mkdir -p ${U%/*}
ln -sf /bin/true /usr/local/bin/sleep; export PATH=/usr/local/bin:$PATH
state() { cat /etc/pam.d/{sudo,sudo-i,su,su-l,polkit-1} $L/{fpd,fppass,fpkeyd,fpkey} $P/root/vendor/bin/fphal; ls $L /etc/pam.d; }
before=$(state)
touch /broken; bash $I apply >/dev/null 2>&1; ok "a reader that does not start: an error" $? 1; rm /broken
ok "and no PAM file changed" "$(grep -l pam_tb375fc_fp /etc/pam.d/* | wc -l)" 0; ok "the old files are back" "$(cat $L/{fpd,fpkeyd,fppass} | sort -u)" old
rm -f /calls; bash $I apply >/dev/null; ok "apply" $? 0; ok "five PAM files" "$(grep -l pam_tb375fc_fp.so /etc/pam.d/{sudo,sudo-i,su,su-l,polkit-1} | wc -l)" 5
ok "the timer starts, and at a restart it happens at once" "$(tail -2 /calls | tr '\n' ' ')" "enable tb375fc-fp-pam-undo.service start tb375fc-fp-pam-undo.timer "; ok "before the login screen" "$(grep -c 'Before=greetd\|WantedBy=multi-user' $U.service)$(grep -c 15min $U.timer)" 21
ok "the face service gets its file" "$(cmp /etc/pam.d/buntos-face-finger ${I%/*}/host/face.pam && ls /etc/pam.d | grep -c 'new$')" 0
ok "the module is there" "$(cat $L/pam_tb375fc_fp.so)" new; bash $I apply >/dev/null; ok "a second time keeps the first state" "$(cat $P/before-approve/fppass)" old
sh -c "$(sed -n 's/^ExecStart=//p' $U.service)"; ok "what the timer does" "$(grep -l pam_tb375fc_fp.so /etc/pam.d/{sudo,sudo-i,su,su-l,polkit-1} | wc -l)" 0
bash $I keep >/dev/null 2>&1; ok "keep after it: an error, and the timer stays" "$? $(ls $U.* | wc -l)" "1 2"
bash $I apply >/dev/null; bash $I keep >/dev/null; ok "keep: no timer, and the lines stay" "$(ls $U.* 2>/dev/null | wc -l) $(grep -l pam_tb375fc_fp.so /etc/pam.d/{sudo,sudo-i,su,su-l,polkit-1} | wc -l)" "0 5"
bash $I apply >/dev/null; bash $I undo >/dev/null; ok "undo" "$(state)" "$before"; ok "and no timer" "$(ls $U.* 2>/dev/null | wc -l)" 0
exit $bad
