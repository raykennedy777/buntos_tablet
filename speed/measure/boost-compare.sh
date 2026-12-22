# Root. WD=<wayland display> boost-compare.sh: app start times with and without the boost, interleaved.
# Stop input-boost.service first and start it again after.
H=$(dirname "$(readlink -f "$0")"); F=/run/boost-key.fifo; rm -f $F
python3 $H/key.py $F & K=$!; sleep 1
trap 'echo q > $F; pkill -x input-boost; sleep .3; cat /sys/devices/system/cpu/cpufreq/policy*/scaling_min_freq | tr "\n" " "' EXIT
for r in 1 2 3; do for c in none 2200000 2800000; do
  P=
  [ $c = none ] || { /usr/local/sbin/input-boost -t 1500 0=1800000 4=$c 7=$c & P=$!; sleep .3; }
  for a in nautilus text-editor; do
    echo "$c $(runuser -u ray -- env XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=$WD BOOST_FIFO=$F python3 $H/launch.py 2 $a)"
  done
  [ -z "$P" ] || { kill $P; wait $P 2>/dev/null; }
done; done
