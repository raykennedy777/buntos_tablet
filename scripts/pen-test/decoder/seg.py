import json,os,glob
def circ(a,b): return abs((a-b+32)%64-32)
def segments():  # one per contact: words of 8.36 ms in two streams, word 1 is the one with the smooth low bits
    out=[]
    for d in sorted(glob.glob(os.path.expanduser('~/pen-test/results/*'))):
        if d.endswith('083526') or not os.path.exists(d+'/events.txt') or '"decoded": true' in open(d+'/info.json').read(): continue
        ev=[l.split() for l in open(d+'/events.txt') if l[0]!='#']; ev=[(float(e[0]),int(e[3])) for e in ev if len(e)==10]; st={}
        for l in open(d+'/marks.jsonl'):
            m=json.loads(l)
            if m['what']=='start': st[m['round'],m['task']]=m['t']
            if m['what']!='end' or m['task']=='hover' or m['round']=='fixed' or (m['round'],m['task']) not in st: continue
            c=[]; 
            def flush():
                nonlocal c
                if len(c)>40:
                    # runs of equal values, cut at jumps in time
                    r=[]
                    for t,p in c:
                        if not r or r[-1][1]!=p or t-r[-1][0]>.0079*1.0 and False: r.append((t,p))
                    k=0; W=[]; last=r[0][0]
                    for t,p in r:
                        k+=max(1,round((t-last)/.00836)); last=t; W.append((p&63,p>>6,t,k))
                    dd=[(x[1]&15) in (0,5,10,15) for x in W]; n=len(W); par=[]
                    for i in range(n):   # which parity is word 2 near here
                        sc=[0,0]; ct=[1,1]
                        for j in range(max(0,i-14),min(n,i+15)): sc[W[j][3]&1]+=dd[j]; ct[W[j][3]&1]+=1
                        par.append(sc[1]/ct[1]-sc[0]/ct[0])
                    S=[[],[]]
                    for i in range(n):
                        if abs(par[i])<.2: continue
                        two=1 if par[i]>0 else 0
                        S[1 if (W[i][3]&1)==two else 0].append(W[i])
                    q=[sum(circ(a[0],b[0]) for a,b in zip(x,x[1:]))/max(1,len(x)-1) for x in S]
                    out.append(((os.path.basename(d)[11:],m['round'],m['task']),S[0],S[1],q[0],q[1]))
                c=[]
            for t,p in ev:
                if st[m['round'],m['task']]<=t<=m['t']:
                    if p: c.append((t,p))
                    else: flush()
            flush()
    return out
if __name__=='__main__':
    for n,a,b,q,z in segments(): print(n,len(a),len(b),'%.1f %.1f'%(q,z))
