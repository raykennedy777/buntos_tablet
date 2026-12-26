exec(open('online.py').read().split("if __name__=='__main__'")[0])
import collections
CC=list(contacts())
def mkT(w,tail,tw,sat):
    def t(l1,l0):
        x=(h[None,:]-h[:,None])*64+l1-l0
        M=64*((1-tail-.02)*np.exp(-np.abs(x)/w)/2/w+tail*np.exp(-np.abs(x)/tw)/2/tw+.02/4096)
        if l1==63 and sat:
            y=4095-(h*64+l0); M[:,63]+=64*np.where(y<150,.3,.01)   # saturation
            if l0==63: M[63,63]+=64*.8
        return M
    cache={}
    def g(l1,l0):
        k=(l1,l0)
        if k not in cache: cache[k]=t(l1,l0)
        return cache[k]
    return g
def run(c,T2,fpow=1.0,slip=.002,lvl=E,lf=F):
    al=[pi0.copy(),pi0.copy()]; w=np.array([.5,.5]); low=[None,None]; k=0; last=None; pt=None; out=[]; ll=0
    for t,p in c:
        if p==last: continue
        if last is not None: k+=max(1,round((t-pt)/.00836))
        last=p; pt=t; s1,s2=p&63,p>>6
        for f_ in (0,1):
            if (k&1)==f_:
                a=al[f_]@T2(s1,low[f_]) if low[f_] is not None else al[f_]
                a=a*lvl[:,s2]; low[f_]=s1
            else: a=al[f_]*lf[:,s2]**fpow
            z=a.sum(); al[f_]=a/z; w[f_]*=z
        ll+=np.log(w.sum()); w/=w.sum(); w=(1-slip)*w+slip*w[::-1]
        b=int(w.argmax())
        if (k&1)==b: q=int(al[b].argmax()); out.append((t,q*64+s1,w[b],al[b][q]))
    return out,ll
if __name__=='__main__':
    for w in (16,30):
      for tail,tw in ((.13,90),(.35,90),(.35,150),(.6,120)):
        for sat in (0,1):
            T2=mkT(w,tail,tw,sat); r=collections.defaultdict(list)
            for n,c in CC[::2]:
                o,ll=run(c,T2); v=[x[1] for x in o]; g='fast' if n[2]=='fast' else 'other'
                r[g+'ll'].append(ll); r[g+'n'].append(len(o)*2); r[g+'j'].append(sum(abs(a-b)>300 for a,b in zip(v,v[1:])))
            print(w,tail,tw,sat,' '.join('%s: ll %.3f jumps %.1f%%'%(g,sum(r[g+'ll'])/sum(r[g+'n']),200*sum(r[g+'j'])/sum(r[g+'n'])) for g in ('fast','other')),flush=True)
