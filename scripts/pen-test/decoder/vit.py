exec(open('tune.py').read().split(chr(10)+"if __name__=='__main__'")[0])
SC=8   # cost unit: 1/8 nat
def q(p): return np.minimum(255,np.round(-SC*np.log(p))).astype(np.int64)
F4=np.zeros((64,4))
for j in range(64): 
    n=j&15
    if n in(0,5,10,15): F4[:,{0:0,5:1,10:2,15:3}[n]]+=F[:,j]
F4b=1-F4.sum(1)
EC=q(E); FC=q(F4/4)       # /4: the two free bits
FB=int(q(np.array([.04/48]))[0])
dd=np.arange(0,4096)
def step(w,tail,tw):
    p=64*((1-tail-.02)*np.exp(-dd/w)/2/w+tail*np.exp(-dd/tw)/2/tw+.02/4096); return q(p)
def vit(c,D,SLIP=45,GATE=0,W2=1):
    I=np.minimum(np.maximum(0,(h-6))*1+(h<4)*8,60); C=[I.copy(),I.copy()]; low=[None,None]; k=0; last=None; out=[]
    for t,p in c:
        if p==last: continue
        if last is not None: k+=max(1,round((t-pt)/.00836))
        last=p; pt=t; s1,s2=p&63,p>>6
        for f_ in (0,1):
            if (k&1)==f_:
                a=C[f_]
                if low[f_] is not None:
                    d=np.abs((h[None,:]-h[:,None])*64+s1-low[f_]); a=(a[:,None]+D[d])
                    if s1==63: 
                        a[:,63]=np.minimum(a[:,63],C[f_]+np.where((63-h)*64+63-low[f_]<150,-23,4))
                        if low[f_]==63: a[63,63]=C[f_][63]-31
                    a=a.min(0)
                C[f_]=a+EC[:,s2]; low[f_]=s1
            else:
                n={0:0,5:1,10:2,15:3}.get(s2&15); C[f_]=C[f_]+(FC[:,n] if n is not None else FB)*W2
        m=min(C[0].min(),C[1].min()); C=[C[0]-m,C[1]-m]
        C=[np.minimum(C[0],C[1]+SLIP),np.minimum(C[1],C[0]+SLIP)]
        b=0 if C[0].min()<=C[1].min() else 1
        if (k&1)==b:
            x=C[b]; j=int(x.argmin()); y=x.copy(); y[max(0,j-1):j+2]=9999; gap=int(min(y.min(),C[1-b].min()))
            out.append((t,j*64+s1,gap))
    return out
def gate(o,G,mx=6):
    v=[];hold=0
    for t,p,g in o:
        if v and g<G and abs(p-v[-1])>200 and hold<mx: v.append(v[-1]+max(-120,min(120,p-v[-1]))); hold+=1
        else: v.append(p); hold=0
    return v
if __name__=='__main__':
    for a in ((16,.13,90),(30,.35,90)):
        D=step(*a); O=[(n,vit(c,D)) for n,c in CC[::2]]
        for G in (0,8,16,24,40):
            r=collections.defaultdict(lambda:[0,0,0])
            for n,o in O:
                v=gate(o,G); g=r['fast' if n[2]=='fast' else 'other']; g[0]+=len(v)
                g[1]+=sum(abs(x-y)>300 for x,y in zip(v,v[1:])); g[2]+=sum(abs(v[i]-sorted(v[i-1:i+2])[1])>200 for i in range(1,len(v)-1))
            print(a,'gate',G,{k:'jumps %.1f%% spikes %.1f%%'%(100*x[1]/x[0],100*x[2]/x[0]) for k,x in r.items()},flush=True)
