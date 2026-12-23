#!/bin/sh
# cpu-features.sh: run on the tablet, no root needed. Shows which CPU instructions programs may use, so that
# the build flags for Mesa and bunt-comp (Job 11, docs/remote-jobs.md) are chosen from facts.
# It changes nothing. With python3 it also runs one instruction of each kind on every core.
# Exit: 0 = the safe set (armv9-a without SVE) is there, 1 = something is missing, 2 = not an arm64 machine.
R=${CPU_FEATURES_ROOT:-}   # for tests: a folder with proc/ and sys/
arch=${CPU_FEATURES_ARCH:-$(uname -m)}
[ "$arch" = aarch64 ] || { echo "cpu-features.sh: this machine is $arch, not aarch64" >&2; exit 2; }

# What compilers may use for armv9-a+nosve (GCC 15/16, Clang 21), as names in /proc/cpuinfo
safe="fp asimd atomics crc32 fphp asimdhp asimdrdm lrcpc ilrcpc asimddp asimdfhm fcma jscvt dit uscat flagm flagm2 frint sb paca pacg bti"
sve="sve sve2"

echo "== Kernel"
uname -r
echo "Overrides on the command line (arm64.* and id_aa64*):"
tr ' ' '\n' <"$R/proc/cmdline" | grep -E '^(arm64\.|id_aa64)' || echo "none"
if [ -r "$R/proc/config.gz" ]; then c="zcat $R/proc/config.gz"; else c="cat $R/boot/config-$(uname -r)"; fi
$c 2>/dev/null | grep -E '^(# )?CONFIG_ARM64_(SVE|PTR_AUTH|BTI|ERRATUM_2658417)[ =]' || echo "(no kernel config to read)"

echo
echo "== Cores"
for d in "$R"/sys/devices/system/cpu/cpu[0-9]*; do
	midr=$(cat "$d/regs/identification/midr_el1" 2>/dev/null) || midr=
	case $midr in
	*d46?) name=Cortex-A510 ;;
	*d4d?) name=Cortex-A715 ;;
	*) name="unknown core" ;;
	esac
	echo "${d##*/}: ${midr:-no MIDR (offline?)} $name, highest $(cat "$d/cpufreq/cpuinfo_max_freq" 2>/dev/null || echo '?') kHz"
done

echo
echo "== Features that the kernel offers to programs"
awk -F ': *' '/^processor/ { p = $2 } /^Features/ { if (!($2 in c)) { l[++n] = $2 } c[$2] = c[$2] " " p }
	END { for (i = 1; i <= n; i++) print "CPU" c[l[i]] ": " l[i] }' "$R/proc/cpuinfo"
# Only what every core has counts: a thread can move at any time
common=$(awk -F ': *' '/^Features/ { n++; k = split($2, f, " "); for (i = 1; i <= k; i++) c[f[i]]++ }
	END { for (x in c) if (c[x] == n) printf "%s ", x }' "$R/proc/cpuinfo")
vl=$(cat "$R/proc/sys/abi/sve_default_vector_length" 2>/dev/null)
echo "SVE vector length: ${vl:+$vl bytes ($((vl * 8)) bits)}${vl:-no SVE}" | sed 's/)[0-9]*$/)/'
echo "Kernel log (empty without permission to read it):"
{ dmesg 2>/dev/null || journalctl -k -b -o cat 2>/dev/null; } |
	grep -E 'SVE:|SME:|SANITY CHECK|CPU features: (detected|SYS_ID|kernel)|BF16|erratum' | sort -u | head -n 40

echo
echo "== One instruction of each kind, run on each core"
bad=
if command -v python3 >/dev/null; then
	python3 -I - <<'PY' || bad=1
import ctypes, mmap, os, struct, sys
# name, instruction, part of the safe set
P = [("lse ldadd", 0xb8210002, 1), ("crc32b", 0x1ac14021, 1), ("fp16 fadd", 0x1ee02800, 1), ("rdm sqrdmlah", 0x6e808400, 1),
     ("rcpc ldapr", 0xb8bfc001, 1), ("rcpc2 ldapur", 0x99400001, 1), ("dotprod udot", 0x6e809400, 1),
     ("fhm fmlal", 0x4e20ec00, 1), ("fcma fcadd", 0x6e80e400, 1), ("jscvt fjcvtzs", 0x1e7e0001, 1),
     ("flagm rmif", 0xba00042f, 1), ("flagm2 axflag", 0xd500405f, 1), ("frint32z", 0x1e284000, 1), ("sb", 0xd50330ff, 1),
     ("pac pacga", 0x9ac13021, 1), ("bti", 0xd503245f, 1), ("sve rdvl", 0x04bf5020, 0), ("sve2 sqrdmlah", 0x44807000, 0),
     ("sve2 bext", 0x4580b000, 0), ("i8mm ummla", 0x6e80a400, 0), ("bf16 bfdot", 0x6e40fc00, 0)]
libc = ctypes.CDLL(None)

def run(cpu, insn):
    pid = os.fork()
    if pid == 0:
        try:
            libc.prctl(4, 0, 0, 0, 0)  # PR_SET_DUMPABLE: no core dump for the expected SIGILL
            os.sched_setaffinity(0, {cpu})
            fd = os.memfd_create("probe")
            os.write(fd, struct.pack("<II", insn, 0xd65f03c0).ljust(4096, b"\0"))  # the instruction, ret
            code = mmap.mmap(fd, 4096, mmap.MAP_PRIVATE, mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
            f = ctypes.CFUNCTYPE(ctypes.c_long, ctypes.c_void_p)(ctypes.addressof(ctypes.c_char.from_buffer(code)))
            f(ctypes.addressof(ctypes.create_string_buffer(64)))
            os._exit(0)
        except BaseException:
            os._exit(9)
    s = os.waitpid(pid, 0)[1]
    return "ok" if s == 0 else "SIGILL" if os.WIFSIGNALED(s) and os.WTERMSIG(s) == 4 else "?"

cpus = sorted(os.sched_getaffinity(0))
print("%-15s" % "CPU", *("%-6d" % c for c in cpus))
bad = 0
for name, insn, need in P:
    r = [run(c, insn) for c in cpus]
    bad |= need and any(x != "ok" for x in r)
    print("%-15s" % name, *("%-6s" % x for x in r))
sys.exit(bad)
PY
	[ -z "$bad" ] || echo "An instruction of the safe set failed (SIGILL) or could not be tested (?)."
else
	echo "skipped: no python3"
fi

echo
echo "== Result"
missing() { for f; do case " $common " in *" $f "*) ;; *) printf ' %s' "$f" ;; esac; done; }
# shellcheck disable=SC2086 # lists of words
m=$(missing $safe) s=$(missing $sve)
if [ -z "$m$bad" ]; then
	echo "Safe set (armv9-a without SVE, BUNTOS_CPU=mt6897): every core has it."
else
	echo "Safe set (armv9-a without SVE): DO NOT USE.${m:+ Missing:$m.}"
fi
if [ -z "$s" ]; then
	echo "SVE and SVE2: offered. Plain -march=armv9-a can run here, but not in the build VM on the Mac."
else
	echo "SVE and SVE2: not offered. Missing:$s. A program built with plain -march=armv9-a stops with SIGILL."
fi
case " $common " in *" bf16 "*) ;; *) echo "BF16: not offered. Do not use -mcpu=cortex-a715 or -mcpu=cortex-a510: they include it." ;; esac
[ -z "$m$bad" ]
