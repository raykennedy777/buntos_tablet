#!/bin/bash
# run.sh ARGUMENTS OF npu: runs it in the Android folder. As root it can open /dev/apusys; without root only what needs no NPU (compile, cpu).
# For "dla": SET=2 sets the output before each run (needed), ALT=1 inverts the input of each second run, REF=hash is the right result, SHOW, FILL, WAIT=us, CORES.
# LOG=3 shows all messages of the libraries. PROP="name=value,..." gives system properties.
R=${APU_ROOT:-$HOME/buntos-build/apu/root}
[ "$(id -u)" = 0 ] && U=() || U=(--user --map-root-user)
export LD_LIBRARY_PATH=/system/lib64:/vendor/lib64
exec 2> >(grep -v 'linkerconfig/ld.config.txt' >&2)
exec unshare "${U[@]}" --mount bash -c 'R=$1; shift
mount --rbind /proc $R/proc; mount --rbind /dev $R/dev; mount --rbind /sys $R/sys || exit 1
exec /usr/sbin/chroot $R /system/bin/npu "$@"' _ "$R" "$@"
