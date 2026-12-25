#!/bin/bash
# run.sh [mtk-dvfsrc.c]: run the scaling code of patches 0375 and 0410, unchanged, against a model of the DVFSRC registers
# with faults (test.c). Without a file it takes the text of the two patches. It needs clang or gcc, and no tablet. The model shows errors in the steps, not how the hardware behaves.
set -e -o pipefail
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
src=$1
if [ -z "$src" ]; then
	# The part of the file that 0375 adds, with 0410 on top. The hunks move, so patch finds their place by the text
	P=../../../source/kernel/tb375fc/patches; src=$T/mtk-dvfsrc.c
	ls $P/0410-*.patch >/dev/null 2>&1 || { echo "needs patch 0410 in source/ (branch job/memory-sleep-2)" >&2; exit 1; }
	python3 - $P/0375-*.patch >"$src" <<'Q'
import sys
t = open(sys.argv[1]).read()
t = t[t.index('+++ b/drivers/soc/mediatek/mtk-dvfsrc.c') + 1:]
print('\n'.join(l[1:] for l in t.split('\n') if l[:1] in ('+', ' ') and not l.startswith('+++')))
Q
	patch -s -F3 "$src" < <(sed -n '/^diff .*mtk-dvfsrc.c$/,/^diff .*mt6897-sleep.h$/p' $P/0410-*.patch | sed '$d')
fi
python3 - "$src" >"$T/scale.inc" <<'P'
import sys
s = open(sys.argv[1]).read()
i, j = s.index('#define DVFSRC_SCALE_PERIOD'), s.index('static void mtk_dvfsrc_remove')
print(s[i:s.index('\n}\n', j) + 3])
P
cp shim.h test.c "$T"
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined -Wno-deprecated-declarations -o "$T/t" "$T/test.c"
"$T/t"
