#!/bin/sh
# ch.sh '<command>': the build chroot without root, in a user namespace
exec unshare -rm sh -c 'mount --rbind $HOME/buntos-build $HOME/buntos-build/root$HOME/buntos-build; exec /usr/sbin/chroot $HOME/buntos-build/root /usr/bin/env -i HOME=$HOME/buntos-build PATH=/usr/sbin:/usr/bin:/sbin:/bin LANG=C.UTF-8 bash -c "$1"' _ "$1"
