#!/bin/bash
# cargo-gentle.sh <cargo arguments>: run Cargo in the build chroot on the tablet, without root and
# without a slow desktop. Start it in the folder of the source tree (below ~/buntos-build).
# - The build gets only CPU time that no other program wants, on 4 jobs (JOBS=n changes it).
# - Above 3 GB it gives memory back first (MEM=4G changes it).
# - One build at a time: a second one waits for the first.
# - All source trees share the compiled libraries in ~/buntos-build/cargo-build. The finished
#   programs stay apart, in target/ of each source tree.
# - FAST=1 compiles only what changed in our own crates (incremental): for tries and tests. Install a build without it.
W=$HOME/buntos-build; SRC=$PWD
case $SRC/ in "$W"/*) ;; *) echo "start this in a source tree below $W" >&2; exit 1 ;; esac
[ -f Cargo.toml ] || { echo "no Cargo.toml in $SRC" >&2; exit 1; }
[ $# -gt 0 ] || { echo "usage: cargo-gentle.sh <cargo arguments>" >&2; exit 1; }

# Git must not see target/: upstream does not ignore it
X=$(git rev-parse --path-format=absolute --git-path info/exclude 2>/dev/null) &&
	{ mkdir -p "${X%/*}"; grep -qx /target/ "$X" 2>/dev/null || echo /target/ >>"$X"; }

mkdir -p "$W/cargo-build"
exec 9>"$W/cargo-build.lock"
flock -n 9 || { echo "another build runs: waiting" >&2; flock 9; }

# Cargo names the crates of all source trees the same and compares only dates. After a build in another tree it would take
# the programs of that tree as finished. A new date on the first file of each crate makes it compile them again.
L=$W/cargo-build/last-tree; V=$(find third_party -type f -print0 2>/dev/null | sort -z | xargs -0r cat | sha256sum)
if [ "$(sed -n 1p "$L" 2>/dev/null)" != "$SRC" ]; then
	git ls-files -z '*src/main.rs' '*src/lib.rs' '*src/bin/*.rs' ':!third_party' | xargs -0r touch -c
fi
[ "$(sed -n 2p "$L" 2>/dev/null)" = "$V" ] || find third_party -path '*/src/lib.rs' -exec touch {} +
printf '%s\n' "$SRC" "$V" >"$L"

# The lock stays with this shell (9>&-), so a process that Cargo leaves behind cannot hold it
systemd-run --user --scope -q -p CPUWeight=idle -p IOWeight=10 -p MemoryHigh="${MEM:-3G}" \
	bwrap --unshare-pid --die-with-parent --bind "$W/root" / --bind "$W" "$W" --dev /dev --proc /proc \
	--tmpfs /tmp --ro-bind /etc/resolv.conf /etc/resolv.conf --clearenv \
	--setenv HOME "$W" --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin --setenv LANG C.UTF-8 \
	--setenv XDG_RUNTIME_DIR /tmp --setenv CARGO_HOME "$W/cargo-home" \
	--setenv CARGO_BUILD_BUILD_DIR "$W/cargo-build" --setenv CARGO_TARGET_DIR "$SRC/target" \
	--setenv CARGO_BUILD_JOBS "${JOBS:-4}" --setenv CARGO_PROFILE_DEV_DEBUG line-tables-only \
	${FAST:+--setenv CARGO_PROFILE_RELEASE_INCREMENTAL true} \
	--chdir "$SRC" -- cargo "$@" 9>&-
