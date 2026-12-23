#!/usr/bin/env python3
"""spm-requests.py SPM_REG_H STATE...: who asks the power controller for what, in the state-*
files of the recorder. SPM_REG_H is spm_reg.h of the MT6897 from the stock LPM sources
(pass '-' to skip SPM_REQ_STA decoding and still inspect milestones, HWV, stats, RC, DVFSRC)."""
import re, sys

SPARE0_BITS = {
    1: '26M_SLEEP', 3: 'INFRA_SLEEP', 5: 'APSRC_SLEEP', 9: 'VCORE_OFF',
    11: 'DDREN_SLEEP', 14: 'VCORE_LP', 17: 'SSPM_WFI', 23: 'SPM_DVFS_NO_REQ',
    28: 'NORMAL_WAKEUP', 30: 'EMI_SLEEP',
}
SPARE1_BITS = {
    0: 'CURRENT_IS_LP', 1: 'VCORE_DVFS_START', 2: 'SYSPLL_OFF',
    5: 'INFRA_MTCMOS_OFF', 7: 'VTCXO_ABORT_0', 8: 'VTCXO_ABORT_1',
    9: 'VCORE_ABORT_0', 10: 'VCORE_ABORT_1', 11: 'PWRAP_TO_ULPOSC',
    13: 'SCP_CLK_TO_32K', 15: 'BUS_CLK_OFF',
    21: 'PMIC_ABORT_0', 22: 'PMIC_ABORT_1', 23: 'PWRAP_ABORT_0', 24: 'PWRAP_ABORT_1',
    26: 'SCP_SLP_ACK_0_ABORT', 27: 'SCP_SLP_ACK_1_ABORT', 31: 'DISABLE_DVFSRC',
}
R13_BITS = {
    6: 'SSPM_SRCCLKENA', 7: 'SSPM_APSRC', 9: 'RC_SRCCLKENO_0_ACK',
    10: 'MM_STATE', 11: 'SSPM_STATE', 12: 'MCUPM_STATE', 13: 'CONN_STATE',
    14: 'CONN_VCORE', 15: 'CONN_CLKA', 16: 'CONN_CLKB', 17: 'CONN_AP',
    18: 'SCP_STATE', 19: 'CSYSPWRUPREQ', 20: 'PWRAP_SLP_ACK',
    22: 'ADSP_STATE', 27: 'DVFS_STATE', 31: 'DDREN',
}
HWV_PLLS = {0: 'mainpll', 1: 'univpll', 2: 'mmpll', 3: 'tvdpll', 4: 'imgpll'}
HWV_DOMS = {0: 'MM_INFRA', 3: 'DIS0', 4: 'DIS1', 5: 'OVL0', 6: 'OVL1'}
RC_IDS = {0x114: 'suspend(0)', 0x12c: 'GPS(6)', 0x130: 'BT(7)', 0x134: 'WiFi(8)', 0x138: 'CONN(9)', 0x148: 'UFS(13)'}

def flag_names(val, table):
    return ' '.join(name for bit, name in sorted(table.items()) if val & (1 << bit))

def fmt_rc(val):
    parts = []
    if val & 1: parts.append('FPM_REQ')
    if val & 2: parts.append('FPM_ACK')
    if val & 4: parts.append('BBLPM_REQ')
    if val & 8: parts.append('BBLPM_ACK')
    return f'{val:#x}({",".join(parts)})' if parts else f'{val:#x}'

reg = '' if sys.argv[1] == '-' else open(sys.argv[1]).read()
bits = {}
cur = None
for l in reg.splitlines():
    m = re.match(r'/\* (\w+) \(0x1C001000\+(0x\w+)\) \*/', l)
    if m:
        cur = int(m[2], 16)
        bits[cur] = []
        continue
    m = re.match(r'#define (\w+)_LSB\s+\(1U << (\d+)\)\s+/\* (\d+)b \*/', l)
    if m and cur is not None:
        bits[cur].append((int(m[2]), int(m[3]), m[1]))

# Power domains: bit = (SPM offset of xxx_PWR_CON - 0xE00) / 4. Group 2 is PLLs
D = {(int(m[2], 16) - 0xe00) // 4: m[1]
     for m in re.finditer(r'#define (\w+)_PWR_CON +\(SPM_BASE \+ 0x([EF]\w+)\)', reg)
     if m[1] != 'MCUSYS'}
b = lambda v, o=0: ' '.join(D.get(o + k, str(o + k)) if o < 64 else 'bit%d' % k for k in range(32) if v >> k & 1)

for f in sys.argv[2:]:
    lines = open(f).read().splitlines()
    stats_by_sec = {}
    for want in ('asleep', 'last', 'awake'):
        sec = None
        R, H, RC, DVF = {}, {}, {}, {}
        S = {}
        for l in lines:
            m = re.match(r'\[(\w+)\]', l)
            if m:
                sec = m[1]
                continue
            if sec != want:
                continue
            if m := re.match(r'spm (\w+) (\w+)', l):
                R[int(m[1], 16)] = int(m[2], 16)
            elif m := re.match(r'hwv (\w+) (\w+)', l):
                H[int(m[1], 16)] = int(m[2], 16)
            elif m := re.match(r'rc (\w+) (\w+)', l):
                RC[int(m[1], 16)] = int(m[2], 16)
            elif m := re.match(r'dvfsrc (\w+) (\w+)', l):
                DVF[int(m[1], 16)] = int(m[2], 16)
            elif m := re.match(r'stat (idle|suspend) (ap|26m|vcore) (-?\d+) (-?\d+)', l):
                S[(m[1], m[2])] = (int(m[3]), int(m[4]))
        if not R:
            continue
        stats_by_sec[want] = S
        print(f[-10:], want)
        if bits:
            mask = {}
            for o in range(0x81c, 0x84c, 4):
                if o not in bits or o not in R:
                    continue
                for bit, w, n in bits[o]:
                    mask[re.sub(r'^REG_|_MASK_B$', '', n)] = (R[o] >> bit) & ((1 << w) - 1)
            out = {'SRCCLKENA': [], 'INFRA': [], 'PMIC': [], 'VCORE': [], 'VRF18': [], 'APSRC': [], 'EMI': [], 'DDREN': []}
            unk, mk = [], []
            for o in range(0x84c, 0x87c, 4):
                if o not in bits or o not in R:
                    continue
                for bit, w, n in bits[o]:
                    v = (R[o] >> bit) & ((1 << w) - 1)
                    if not v:
                        continue
                    mv = mask.get(n)
                    if mv is None:
                        unk.append(n)
                        continue
                    if not (mv & v):
                        mk.append(n)
                        continue
                    for k in out:
                        if k in n:
                            out[k].append(re.sub('_(REQ|%s).*' % k, '', n))
                            break
            for k, v in out.items():
                print('  %-10s %s' % (k, ' '.join(v)))
            print('  asked but masked:', ' '.join(mk))
            print('  no mask name:', ' '.join(unk))

        N = ['dram', 'vrf18', 'infra', 'pmic', '26m', 'vcore']
        P = ['26m/pmic', 'infra', 'syspll', 'apsrc/emi', 'ddren']
        sec = None
        for l in lines:
            m = re.match(r'\[(\w+)\]', l)
            if m:
                sec = m[1]
                continue
            if sec != want:
                continue
            m = re.match(r'(?:hw|hwcg) (\d) ([012]) (?:hwcg )?(\w+)/(\w+)', l)
            if m and int(m[1]) < 6 and (v := int(m[3], 16) & int(m[4], 16)):
                print('  on, blocks %-9s group %s: %s' % (N[int(m[1])], m[2], b(v, 32 * int(m[2]))))
            m = re.match(r'hw (\d) 0 .*peri (\w+)/(\w+)', l) or re.match(r'peri (\d) (\w+)/(\w+)', l)
            if m and int(m[1]) < 5 and (v := int(m[2], 16) & int(m[3], 16)):
                print('  peripherals block %-9s %s' % (P[int(m[1])], b(v, 64)))

        if H:
            ap_pll = flag_names(H.get(0x190, 0), HWV_PLLS)
            mm_pll = flag_names(H.get(0xf90, 0), HWV_PLLS)
            en_pll = flag_names(H.get(0x1400, 0), HWV_PLLS)
            en_dom = flag_names(H.get(0x1410, 0), HWV_DOMS)
            print('  hwv        ap_pll=%#x(%s) mmup_pll=%#x(%s) pll_en=%#x(%s) dom_en=%#x(%s)' % (
                H.get(0x190, 0), ap_pll or '-', H.get(0xf90, 0), mm_pll or '-',
                H.get(0x1400, 0), en_pll or '-', H.get(0x1410, 0), en_dom or '-'))
        if 0x110 in R:
            print('  r13        %#x %s' % (R[0x110], flag_names(R[0x110], R13_BITS)))
        if 0x634 in R or 0x800 in R:
            print('  wake       bk_evt=%#x sta=%#x' % (R.get(0x634, 0), R.get(0x800, 0)))
        if 0x978 in R or 0x97c in R:
            s0, s1 = R.get(0x978, 0), R.get(0x97c, 0)
            print('  milestones 978=%#x [%s]' % (s0, flag_names(s0, SPARE0_BITS) or '-'))
            print('  aborts/lp  97c=%#x [%s]' % (s1, flag_names(s1, SPARE1_BITS) or '-'))
        if want == 'awake' and 0x640 in R and R[0x640]:
            pcm = R[0x640]
            p26 = 100.0 * R.get(0x638, 0) / pcm
            pvc = 100.0 * R.get(0x620, 0) / pcm
            print('  pcm_timer  %.2fs (26m_off=%.1f%% vcore_rsv4=%.1f%%)' % (pcm / 32768.0, p26, pvc))
        if RC:
            rc_str = ' '.join(f'{RC_IDS.get(o, hex(o))}={fmt_rc(v)}' for o, v in sorted(RC.items()))
            print('  srclken_rc %s' % rc_str)
        if DVF:
            lvl = DVF.get(0x5f0, 0) & 0x3f
            print('  dvfsrc     sw_req=%#x vcore=%#x level=%#x(cur=%d)' % (
                DVF.get(0x018, 0), DVF.get(0x080, 0), DVF.get(0x5f0, 0), lvl))

    if 'asleep' in stats_by_sec and 'awake' in stats_by_sec:
        s_in, s_out = stats_by_sec['asleep'], stats_by_sec['awake']
        deltas = []
        for kind in ('ap', '26m', 'vcore'):
            c0, t0 = s_in.get(('suspend', kind), (0, 0))
            c1, t1 = s_out.get(('suspend', kind), (0, 0))
            deltas.append('%s=+%d(+%.2fs)' % (kind, c1 - c0, (t1 - t0) / 32768.0))
        print(f[-10:], 'suspend_delta:', ' '.join(deltas))
