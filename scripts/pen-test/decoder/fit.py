import sys; sys.path[:0]=['.','np']
import numpy as np, seg
OFF=int(sys.argv[1]); HOLD=sys.argv[2] if len(sys.argv)>2 else None; ITER=12
CH='''101000/00 010100/00 101001/00 000101/10 010111/10 111000/10 001000/01 101000/01 010000/01 111101/01 001001/11 101101/11 011010/11 110100/11 010100/01 000000/01 110100/01 101011/01 010101/00 000000/00 111111/00 101000/00 011100/11 100101/11 011101/10 000101/10 111110/10 100000/10 111000/10 100000/10 011111/10 110000/11 100111/11 011000/11 101000/00 111110/00 100000/00 010101/00 101011/01 111101/01 101010/01 010100/01 110100/11 010000/11 100100/11 001011/11 110101/01 010100/01 101111/01 000000/01 111100/10 011110/10 101000/10 000101/10 111101/00 010101/00 101010/00'''.split()
h=np.arange(64); f=lambda j:format(j,'06b')
S=[]
for nme,a,b,q,z in seg.segments():
    B={x[3]:x[1] for x in b}; cur=[]
    for x in a:
        if cur and x[3]-cur[-1][3]>4: S.append((nme,cur)); cur=[]
        cur.append((x[0],x[1],B.get(x[3]+1,B.get(x[3]-1,-1)),x[3]))
    S.append((nme,cur))
S=[s for s in S if len(s[1])>=8]
def T(ds,w):
    x=(h[None,:]-h[:,None])*64+ds
    return 64*(.85*np.exp(-np.abs(x)/w)/2/w+.13*np.exp(-np.abs(x)/90)/180+.02/4096)
Ts={d:T(d,16) for d in range(-63,64)}
E=np.full((64,64),.3/64); F=np.full((64,64),.3/64)
for i,c in enumerate(CH):
    w,n=c.split('/')
    if 0<=i+OFF<63:
        for v in range(64): 
            if bin(v^int(w,2)).count('1')==1: E[i+OFF,v]+=.03
        E[i+OFF,int(w,2)]+=.55
        nib=int(n[0]*2+n[1]*2,2)
        for hi in range(4): F[i+OFF,hi*16+nib]+=.17
E[63,0]+=.7
E/=E.sum(1,keepdims=True); F/=F.sum(1,keepdims=True); pi=np.full(64,1/64)
def fb(s,E,F):
    n=len(s); al=np.zeros((n,64)); c=np.zeros(n); O=[E[:,x[1]]*(F[:,x[2]]**.7 if x[2]>=0 else 1) for x in s]
    al[0]=pi*O[0]; c[0]=al[0].sum(); al[0]/=c[0]; g=np.zeros((n,64))
    for i in range(1,n): al[i]=(al[i-1]@Ts[s[i][0]-s[i-1][0]])*O[i]; c[i]=al[i].sum(); al[i]/=c[i]
    be=np.ones(64); g[-1]=al[-1]
    for i in range(n-2,-1,-1): be=Ts[s[i+1][0]-s[i][0]]@(O[i+1]*be)/c[i+1]; g[i]=al[i]*be
    return g,np.log(c).sum(),al
tr=[s for n,s in S if not(HOLD and HOLD in '_'.join(n))]; te=[s for n,s in S if HOLD and HOLD in '_'.join(n)]
for it in range(ITER):
    C=np.full((64,64),.02); G=np.full((64,64),.05); ll=0
    for s in tr:
        g,l,_=fb(s,E,F); ll+=l
        for x,gg in zip(s,g):
            C[:,x[1]]+=gg
            if x[2]>=0: G[:,x[2]]+=gg
    E=C/C.sum(1,keepdims=True); F=G/G.sum(1,keepdims=True)
if __name__=='__main__':
    print('off',OFF,'train ll %.3f words %d'%(ll/sum(map(len,tr)),sum(map(len,tr))),'test %.3f'%(sum(fb(s,E,F)[1] for s in te)/max(1,sum(map(len,te)))) if te else '')
    np.savez('fit%d.npz'%OFF,E=E,F=F)
    if not HOLD:
      with open('fit%d.txt'%OFF,'w') as o:
        for k in range(64): print('%2d n=%4d '%(k,C[k].sum()),' '.join('%s:%d'%(f(j),100*E[k,j]) for j in np.argsort(-E[k])[:4] if E[k,j]>.03),' | ',' '.join('%s:%d'%(f(j),100*F[k,j]) for j in np.argsort(-F[k])[:4] if F[k,j]>.05),file=o)
