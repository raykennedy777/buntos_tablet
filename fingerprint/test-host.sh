#!/bin/bash
# test-host.sh: the real fppass, password.pam and account-hook, with the real fpd and a simulated sensor.
# It adds and deletes accounts, so it runs itself in a container that is thrown away. Needs docker.
set -e
cd "$(dirname "$(readlink -f "$0")")"
if [ ! -e /etc/fp-throwaway ]; then
	docker image inspect fp-test2 >/dev/null 2>&1 || docker build -q -t fp-test2 - >/dev/null <<-'D'
		FROM debian:forky
		RUN apt-get -qq update && apt-get -qq install -y --no-install-recommends gcc libc6-dev libpam0g-dev python3 sudo passwd adduser procps && touch /etc/fp-throwaway
	D
	exec docker run --rm --init -v "$PWD:/src:ro" fp-test2 /src/test-host.sh
fi
P=/var/lib/tb375fc-fp L=/usr/local/libexec/tb375fc-fp n=0
trap 'r=$?; [ $r = 0 ] || echo "FAIL ended after $n checks, code $r"' EXIT	# "set -e" says nothing
is() { n=$((n + 1)); [ "$2" = "$3" ] && echo "ok   $1" || { echo "FAIL $1: '$2', not '$3'"; bad=1; }; }
mkdir -p $L /run/tb375fc-fp $P /etc/shadow-maint/user{del,add}-post.d
gcc -O2 -Wall -Wextra -Werror -o $L/fppass host/fppass.c -lpam
install -m644 host/password.pam /etc/pam.d/tb375fc-fp
install -m755 host/account-hook /etc/shadow-maint/userdel-post.d/tb375fc-fp
install -m755 host/account-hook /etc/shadow-maint/useradd-post.d/tb375fc-fp
install -m755 host/tb375fc-fp /usr/local/bin/
useradd -r tb375fc-fp; useradd -r _greetd
for u in ann bob; do useradd -m $u; echo "$u:pw-$u" | chpasswd; done
usermod -aG sudo ann
mkfifo -m666 /ev
cat > /sensor <<'S'
#!/bin/sh
echo ready
(while :; do cat /ev; done) &
while read -r l; do echo "$l" >> /cmd; echo ok; done
S
chmod 755 /sensor
sed 's|^            \["/usr/sbin/chroot".*|            ["/sensor"],|' host/fpd > /fpd; chmod 755 /fpd
mkdir -p /run/systemd/seats; screen() { echo "ACTIVE_UID=$(id -u $1)" > /run/systemd/seats/seat0; }
start() { pkill sensor || :; pkill -x cat || :; rm -f /run/tb375fc-fp/socket; /fpd 2>> /log & fpd=$!; for i in $(seq 50); do [ -S /run/tb375fc-fp/socket ] && break; sleep .1; done; }
cat > /ask <<'A'
import socket, sys, time
# ask 'request' [password [event...]]: all answers in one line
s = socket.socket(socket.AF_UNIX); s.connect("/run/tb375fc-fp/socket"); s.sendall(sys.argv[1].encode() + b"\n"); f = s.makefile()
out = []; more = sys.argv[2:]
def lines():
    try: yield from f
    except ConnectionResetError: out.append("reset")
for l in lines():
    l = l.strip(); out.append(l)
    if l == "password" and more: s.sendall(more.pop(0).encode() + b"\n")
    if l == "scan": time.sleep(.3); [open("/ev", "w").write(x + "\n") or time.sleep(.1) for x in more]
print(", ".join(out))
A
ask() { local u=$1; shift; screen $u; setpriv --reuid=$u --regid=$u --init-groups python3 -I /ask "$@"; }
start
is "right password" "$(ask bob 'add bob Thumb' pw-bob 'enrolled 11')" "password, scan, enrolled 11"
is "wrong password" "$(ask bob 'add bob' pw-ann)" "password, wrong"
is "no password" "$(ask bob 'add bob' '')" "password, wrong"
is "administrator for another user" "$(ask ann 'add bob' pw-ann 'enrolled 12')" "password, scan, enrolled 12"
is "not an administrator" "$(ask bob 'add ann' pw-bob)" "denied"
is "too long password" "$(ask bob 'add bob' "$(printf %0600d 0)" | sed "s/error/reset/; s/reset, reset/reset/")" "password, reset"
is "delete" "$(ask bob 'delete bob 12' pw-bob)" "password, ok"
is "list" "$(ask ann 'fingers bob')" "max 5, keyring none, finger 1 11 Thumb, ok"
usermod -L bob
is "locked account" "$(ask bob 'add bob' pw-bob)" "password, wrong"
usermod -U bob; chage -E 0 bob
is "expired account" "$(ask bob 'add bob' pw-bob)" "password, error"
chage -E -1 bob
# a finger or face module in common-auth must not count
cp /etc/pam.d/common-auth /ca; echo 'auth sufficient pam_permit.so' > /etc/pam.d/common-auth
is "common-auth is not used" "$(ask bob 'add bob' nonsense)" "password, wrong"
mv /etc/pam.d/tb375fc-fp /pam; is "and not without our own file" "$(ask bob 'add bob' nonsense)" "password, error, reset"; mv /pam /etc/pam.d/tb375fc-fp
cp /ca /etc/pam.d/common-auth
rm -f /seen; (sleep .5; for p in $(pgrep fppass); do tr '\0' ' ' < /proc/$p/cmdline; grep -E 'VmLck' /proc/$p/status | tr -s '\t ' ' '; done > /seen) & w=$!
python3 -I - <<'A' &
import os, pwd, socket, time
u = pwd.getpwnam("ann"); os.setgid(u.pw_gid); os.setuid(u.pw_uid)
s = socket.socket(socket.AF_UNIX); s.connect("/run/tb375fc-fp/socket"); s.sendall(b"add ann\n"); s.recv(99); s.sendall(b"pw-an"); time.sleep(1.5)
A
screen ann; wait $w; wait $! || :
is "command line" "$(sed 's/ VmLck.*//' /seen)" "/usr/local/libexec/tb375fc-fp/fppass ann 10"
is "the password does not go to the swap" "$(grep -c 'VmLck: [1-9]' /seen)" "1"
# numbers without an account: one user can have thousands of them (newuidmap)
is "strange numbers do not use up the files" "$(python3 -I - <<'A'
import os, socket
def crowd(uid):
    r, w = os.pipe()
    if not os.fork():
        os.setgid(uid); os.setuid(uid)
        keep = [socket.socket(socket.AF_UNIX) for _ in range(16)]
        for s in keep: s.connect("/run/tb375fc-fp/socket")
        os.write(w, b"."); import time; time.sleep(1); os._exit(0)
    return r
[os.read(r, 1) for r in [crowd(100000 + i) for i in range(80)]]
import time; time.sleep(.3)
pid = os.popen("pgrep -o -f /fpd").read().split()[0]
print(len(os.listdir(f"/proc/{pid}/fd")) < 30)
A
)" "True"
id=$(id -u bob)
userdel -r bob 2>/dev/null
is "userdel: the finger goes" "$(tail -1 /cmd)" "remove 11"; is "file" "$(cat $P/fingers.json)" "{}"
useradd -m -u $id bob; echo bob:pw-bob | chpasswd
is "a new account gets none" "$(ask bob 'verify bob')" "none"
ask bob 'add bob' pw-bob 'enrolled 13' >/dev/null
kill $fpd; wait $fpd 2>/dev/null || :
deluser --quiet bob >/dev/null 2>&1; useradd -u $id bob 2>/dev/null; echo bob:pw-bob | chpasswd
is "marks while the service is off" "$(ls $P/forget)" "bob"
start
is "deluser and the same account again, without the service" "$(ask bob 'verify bob')" "none"
sleep .3; is "from the sensor too" "$(tail -1 /cmd)" "remove 13"
is "marks are gone" "$(ls $P/forget)" ""
is "folder" "$(stat -c %a $P/forget $P/fingers.json | xargs)" "700 600"
is "no password in the log" "$(grep -cE 'pw-|nonsense|Traceback' /log)" "0"
ask bob 'password bob' >/dev/null; ask bob 'add bob' pw-bob 'enrolled 14' >/dev/null; is "a finger before the uninstall" "$(cat $P/fingers.json | tr -d ' ' | cut -c1-20)" '{"14":{"user":"bob",'
kill $fpd; wait $fpd 2>/dev/null || :
# the part of uninstall that takes the fingers from their users
sed -n '/^\[ ! -e .P.fingers.json/,/^E$/p' host/uninstall > /un; P=$P bash /un; is "uninstall" "$(cat $P/fingers.json)" '{"14": null}'
start; is "a later install" "$(ask bob 'verify bob')" "none"; sleep .3; is "deletes the finger from the sensor" "$(tail -1 /cmd)" "remove 14"
kill $fpd
[ -z "$bad" ] && echo "$n checks passed" || { cat /log; exit 1; }
