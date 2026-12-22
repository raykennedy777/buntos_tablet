#!/usr/bin/env python3
"""spm-requests.py SPM_REG_H STATE...: who asks the power controller for what, in the state-*
files of the recorder. SPM_REG_H is spm_reg.h of the MT6897 from the stock LPM sources."""
import re,sys
reg=open(sys.argv[1]).read()
bits={};cur=None
for l in reg.splitlines():
    m=re.match(r'/\* (\w+) \(0x1C001000\+(0x\w+)\) \*/',l)
    if m: cur=int(m[2],16); bits[cur]=[]; continue
    m=re.match(r'#define (\w+)_LSB\s+\(1U << (\d+)\)\s+/\* (\d+)b \*/',l)
    if m and cur is not None: bits[cur].append((int(m[2]),int(m[3]),m[1]))
for f in sys.argv[2:]:
  for want in ('asleep','awake'):
    sec=None;R={}
    for l in open(f):
        m=re.match(r'\[(\w+)\]',l)
        if m: sec=m[1]
        m=re.match(r'spm (\w+) (\w+)',l)
        if m and sec==want: R[int(m[1],16)]=int(m[2],16)
    mask={}
    for o in range(0x81c,0x84c,4):
        for b,w,n in bits[o]: mask[re.sub(r'^REG_|_MASK_B$','',n)]=(R[o]>>b)&((1<<w)-1)
    out={'SRCCLKENA':[], 'INFRA':[], 'PMIC':[],'VCORE':[],'VRF18':[],'APSRC':[],'EMI':[],'DDREN':[]};unk=[];mk=[]
    for o in range(0x84c,0x87c,4):
        for b,w,n in bits[o]:
            v=(R[o]>>b)&((1<<w)-1)
            if not v: continue
            m=mask.get(n)
            if m is None: unk.append(n);continue
            if not (m&v): mk.append(n);continue
            for k in out:
                if k in n: out[k].append(re.sub('_(REQ|%s).*'%k,'',n)); break
    print(f[-10:],want)
    for k,v in out.items(): print('  %-10s %s'%(k,' '.join(v)))
    print('  asked but masked:',' '.join(mk)); print('  no mask name:',' '.join(unk))
    N=['dram','vrf18','infra','pmic','26m','vcore'];sec=None
    b=lambda v:','.join(str(k) for k in range(32) if v>>k&1)
    for l in open(f):
        m=re.match(r'\[(\w+)\]',l)
        if m: sec=m[1]
        m=re.match(r'hw (\d) (\d) hwcg (\w+)/(\w+) peri (\w+)/(\w+)',l)
        if m and sec==want and int(m[1])<6:
            a,p=int(m[3],16)&int(m[4],16),int(m[5],16)&int(m[6],16)
            if a or p: print('  clocks that block %-5s group %s: hwcg [%s] peri [%s]'%(N[int(m[1])],m[2],b(a),b(p)))
