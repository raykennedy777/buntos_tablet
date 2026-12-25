#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# test.sh: tests saver-rate with simulated bus tools (Linux, python3, about 10 s)
cd "$(dirname "$0")" || exit 1; T=$(mktemp -d); trap 'kill $p 2>/dev/null; rm -rf $T' EXIT; bad=0; mkdir $T/bin
cat >$T/bin/busctl <<'X'
#!/bin/bash
case "$*" in
*ActiveProfile*) echo "s \"$(<$T/mode)\"" ;;
*GetOutputs*) echo "{\"type\":\"aa{sv}\",\"data\":[[{\"name\":{\"type\":\"s\",\"data\":\"DP-1\"},\"active\":{\"type\":\"b\",\"data\":true},\"width\":{\"type\":\"i\",\"data\":1},\"height\":{\"type\":\"i\",\"data\":1},\"refresh\":{\"type\":\"i\",\"data\":75000}},{\"name\":{\"type\":\"s\",\"data\":\"DSI-1\"},\"active\":{\"type\":\"b\",\"data\":true},\"width\":{\"type\":\"i\",\"data\":2944},\"height\":{\"type\":\"i\",\"data\":1840},\"refresh\":{\"type\":\"i\",\"data\":$(<$T/rate)}}]]}" ;;
*"SetOutputMode siii DSI-1 2944 1840 "*) echo "${@: -1}" >$T/rate; echo x >>$T/sets ;;
*) exit 1 ;;
esac
X
printf '#!/bin/bash\ncase $1 in wait) ;; monitor) tail -n +1 -f $T/events & trap "kill $!" TERM EXIT; wait ;; esac\n' >$T/bin/gdbus
chmod +x $T/bin/*; export T PATH=$T/bin:$PATH XDG_STATE_HOME=$T/state
mode() { echo "$1" >$T/mode; echo "/net/hadess/PowerProfiles: org.freedesktop.DBus.Properties.PropertiesChanged ('net.hadess.PowerProfiles', {'ActiveProfile': <'$1'>}, @as [])" >>$T/events; sleep .7; }
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1 (rate $(<$T/rate))"; bad=1; fi; }
echo balanced >$T/mode; echo 120000 >$T/rate; : >$T/events; : >$T/sets
setsid ./saver-rate & p=$!; sleep .7
ok "balanced: nothing changes" '[ ! -s $T/sets ]'
mode power-saver; ok "saver: 60 Hz" '[ $(<$T/rate) = 60000 ]'
mode power-saver; ok "saver again: still one change" '[ $(wc -l <$T/sets) = 1 ]'
mode balanced; ok "after it: 120 Hz" '[ $(<$T/rate) = 120000 ] && [ ! -e $T/state/saver-rate ]'
mode power-saver; echo 144000 >$T/rate; mode balanced; ok "the user picked 144 Hz meanwhile: it stays" '[ $(<$T/rate) = 144000 ]'
echo 30000 >$T/rate; mode power-saver; ok "30 Hz picked by the user: not made faster" '[ $(<$T/rate) = 30000 ]'; mode balanced
ok "30 Hz stays after it" '[ $(<$T/rate) = 30000 ]'
echo 120000 >$T/rate; mode power-saver; kill -- -$p; wait $p 2>/dev/null; echo balanced >$T/mode
setsid ./saver-rate & p=$!; sleep 1; ok "logout in saver, login in balanced: 120 Hz again" '[ $(<$T/rate) = 120000 ]'
kill -- -$p; wait $p 2>/dev/null; exit $bad
