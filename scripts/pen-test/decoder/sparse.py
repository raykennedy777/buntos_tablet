import sys
src=open('vit.py').read().split(chr(10)+"if __name__=='__main__'")[0]; exec(src)
NIB=[0,5,10,15]
def sparse():
    S=[];Q=[]
    for k in range(64):
        e=E[k]; o=[j for j in np.argsort(-e) if e[j]>.025][:6]
        if e.max()<.25: o=[]
        S.append([(int(j),int(q(np.array([e[j]]))[0])) for j in o])
        f4=F4[k]/F4[k].sum() if o else np.full(4,.02)
        Q.append([int(min(x,28)) for x in q(np.maximum(f4,.02))])
    return S,Q
Sx,Q=sparse(); MISS=42
EC=np.full((64,64),MISS); 
for k in range(64):
    for j,c in Sx[k]: EC[k,j]=c
FC=np.array(Q); FB=28
if __name__=='__main__':
    D=step(16,.13,90)
    for G in (0,24):
        r=collections.defaultdict(lambda:[0,0,0,0])
        for n,c in CC:
            if HOLD and HOLD!='none' and HOLD!=n[0]: continue
            o=vit(c,D); v=gate(o,G); g=r['fast' if n[2]=='fast' else 'other']; g[0]+=len(v)
            g[1]+=sum(abs(x-y)>300 for x,y in zip(v,v[1:])); g[2]+=sum(abs(v[i]-sorted(v[i-1:i+2])[1])>200 for i in range(1,len(v)-1)); g[3]+=sum(x[2]<24 for x in o)
        print(HOLD,'gate',G,{k:'n %d jumps %.1f%% spikes %.1f%% unsure %.0f%%'%(x[0],100*x[1]/x[0],100*x[2]/x[0],100*x[3]/x[0]) for k,x in r.items()})
    raw=collections.defaultdict(lambda:[0,0])
    for n,c in CC:
        if HOLD and HOLD!='none' and HOLD!=n[0]: continue
        v=[p for i,(t,p) in enumerate(c) if i==0 or p!=c[i-1][1]]; g=raw['fast' if n[2]=='fast' else 'other']; g[0]+=len(v); g[1]+=sum(abs(x-y)>300 for x,y in zip(v,v[1:]))
    print('raw jumps',{k:'%.0f%%'%(100*x[1]/x[0]) for k,x in raw.items()})
    if HOLD=='none': print([ (k,len(s)) for k,s in enumerate(Sx) if len(s)==0], sum(map(len,Sx)))
