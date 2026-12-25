#!/bin/bash
# run.sh [patch 0375]: run the scaling code of the patch, unchanged, against a model of the DVFSRC registers with faults
# (test.c). It needs clang or gcc, and no tablet. The model shows errors in the steps, not how the hardware behaves.
set -e -o pipefail
cd "$(dirname "$0")"
patch=${1:-$(ls ../../../source/kernel/tb375fc/patches/0375-*.patch)}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 - "$patch" >"$T/scale.inc" <<'P'
import sys
t = open(sys.argv[1]).read()
t = t[t.index('+++ b/drivers/soc/mediatek/mtk-dvfsrc.c') + 1:]
s = '\n'.join(l[1:] for l in t.split('\n') if l.startswith('+') and not l.startswith('+++'))
i, j = s.index('#define DVFSRC_SCALE_PERIOD'), s.index('static void mtk_dvfsrc_remove')
print(s[i:s.index('\n}\n', j) + 3])
P
cp shim.h test.c "$T"
"${CC:-cc}" -std=gnu11 -g -fsanitize=address,undefined -Wno-deprecated-declarations -o "$T/t" "$T/test.c"
"$T/t"
