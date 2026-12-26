# fine.py <recording to hold out or none> <parts of a level>: like fit.py 6, but the codes depend on the low bits too
import sys; HO=sys.argv[1]; Q=int(sys.argv[2]); sys.argv=['x','6']+([HO] if HO!='none' else [])
exec(open('fit.py').read().split("if __name__")[0])
W2=lambda j:{0:0,5:1,10:2,15:3}.get(j&15,4)
F5=np.zeros((64,5))
for j in range(64): F5[:,W2(j)]+=F[:,j]
def lab(s): # code words, block of word 2 and the part of the level for both
    return [(x[0],x[1],W2(x[2]) if x[2]>=0 else -1,x[0]*Q//64) for x in s]
E2=np.repeat(E[:,None,:],Q,1); G2=np.repeat(F5[:,None,:],Q,1)
sat=np.arange(64)
def Tm(l1,l0,c={}):
    if (l1,l0) not in c:
        x=(h[None,:]-h[:,None])*64+l1-l0
        c[l1,l0]=64*(.85*np.exp(-np.abs(x)/16)/32+.13*np.exp(-np.abs(x)/90)/180+.02/4096)
    return c[l1,l0]
def fb2(s,E2,G2,b=1.):
    n=len(s); O=[E2[:,x[3],x[1]]*(G2[:,x[3],x[2]]**.8 if x[2]>=0 else 1) for x in s]; al=np.zeros((n,64)); c=np.zeros(n)
    al[0]=O[0]/64; c[0]=al[0].sum(); al[0]/=c[0]; g=np.zeros((n,64))
    for i in range(1,n): al[i]=(al[i-1]@Tm(s[i][0],s[i-1][0]))*O[i]; c[i]=al[i].sum(); al[i]/=c[i]
    be=np.ones(64); g[-1]=al[-1]
    for i in range(n-2,-1,-1): be=Tm(s[i+1][0],s[i][0])@(O[i+1]*be)/c[i+1]; g[i]=al[i]*be
    return g,np.log(c).sum(),al
trl=[lab(s) for s in tr]; tel=[lab(s) for s in te]
for it in range(14):
    C=np.zeros((64,Q,64)); G=np.zeros((64,Q,5)); ll=0
    for s in trl:
        g,l,_=fb2(s,E2,G2); ll+=l
        for x,gg in zip(s,g):
            C[:,x[3],x[1]]+=gg
            if x[2]>=0: G[:,x[3],x[2]]+=gg
    c1=C.sum(1)+.02; c1/=c1.sum(1,keepdims=True); g1=G.sum(1)+.1; g1/=g1.sum(1,keepdims=True)
    E2=C+3*c1[:,None,:]; E2/=E2.sum(2,keepdims=True); G2=G+3*g1[:,None,:]; G2/=G2.sum(2,keepdims=True)
if __name__=='__main__':
    def score(S):
        n=w=r=0;t=0
        for s in S:
            g,l,al=fb2(s,E2,G2); t+=l; n+=len(s); a=al.argmax(1); b=g.argmax(1); w+=(np.abs(a-b)>=3).sum(); r+=(g.max(1)<.8).sum()
        return 'll %.3f, online wrong by 3 levels %.2f%%, unsure offline %.1f%%'%(t/max(n,1),100*w/max(n,1),100*r/max(n,1))
    print(HO,'parts',Q,'fit',score(trl),'| kept out',score(tel) if tel else '')
    np.savez('fine_%s_%d.npz'%(HO,Q),E2=E2,G2=G2,C=C)
