#!/bin/sh
# Test of zram-setup.sh in a temporary folder, no root. GEN=<zram-generator> also feeds the result to the real
# generator (from the package systemd-zram-generator) in its test mode.
set -e
Z=$(dirname "$(readlink -f "$0")")/../zram-setup.sh; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export ROOT="$T/r"
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; exit 1; fi; }
list() { (cd "$ROOT" && find . \( -type f -o -type l \) -printf '%p %m %l\n' | sort; find . -type f | sort | xargs cat | cksum); }
config() { mkdir -p "$ROOT/proc"; printf '%s\n' "$@" | gzip > "$ROOT/proc/config.gz"; }
mkdir -p "$ROOT/usr/lib/systemd/system-generators"
if "$Z" install > "$T/out" 2>&1; then exit 1; fi; ok "refuses without the package, with the hint" "grep -q 'apt-get -s install systemd-zram-generator' $T/out"
ok "and changes nothing" "[ ! -e $ROOT/etc ] && [ ! -e $ROOT/var ]"
if "$Z" undo > "$T/out" 2>&1; then exit 1; fi; ok "undo without an install fails" "grep -q 'nothing to undo' $T/out"
touch "$ROOT/usr/lib/systemd/system-generators/zram-generator"; chmod +x "$ROOT/usr/lib/systemd/system-generators/zram-generator"

config CONFIG_SWAP=y; "$Z" install > "$T/out"; ok "warns without zram" "grep -q 'WARNING: this kernel has no zram' $T/out"
config CONFIG_ZRAM=m; "$Z" install > "$T/out"; ok "warns without zstd" "grep -q 'WARNING.*no zstd' $T/out"
config CONFIG_ZRAM=m CONFIG_ZRAM_BACKEND_ZSTD=y; "$Z" install > "$T/out"; ok "no warning with both" "! grep -q WARNING $T/out"
"$Z" undo > /dev/null; ok "undo removes the files" "[ -z \"\$(find $ROOT/etc $ROOT/var -type f)\" ]"

mkdir -p "$ROOT/etc/systemd" "$ROOT/etc/sysctl.d"
echo '[zram0]' > "$ROOT/etc/systemd/zram-generator.conf"; chmod 600 "$ROOT/etc/systemd/zram-generator.conf"
ln -s /dev/null "$ROOT/etc/sysctl.d/90-buntos-zram.conf"; list > "$T/before"
"$Z" install > /dev/null; "$Z" install > /dev/null
ok "two installs write both files" "grep -q 'compression-algorithm = zstd' $ROOT/etc/systemd/zram-generator.conf && grep -q 'swappiness = 100' $ROOT/etc/sysctl.d/90-buntos-zram.conf"
ok "status runs" "$Z status | grep -q '^installed by this script'"
if [ -n "$GEN" ]; then
	echo 'MemTotal: 8000000 kB' > "$ROOT/proc/meminfo"; mkdir "$T/bin"
	for has in true false; do
		printf '#!/bin/sh\n%s\n' $has > "$T/bin/modprobe"; chmod +x "$T/bin/modprobe"; mkdir "$T/$has"
		PATH="$T/bin:$PATH" ZRAM_GENERATOR_ROOT="$ROOT" "$GEN" "$T/$has" "$T/$has" "$T/$has"
	done
	ok "generator: swap unit with priority 100" "grep -q '^Priority=100' $T/true/dev-zram0.swap"
	ok "generator: no unit on a kernel without zram" "[ -z \"\$(ls $T/false)\" ]"
	rm "$ROOT/proc/meminfo"
fi
"$Z" undo > /dev/null; list > "$T/after"
ok "undo puts back the old files, modes and links" "cmp $T/before $T/after"
echo "all passed"
