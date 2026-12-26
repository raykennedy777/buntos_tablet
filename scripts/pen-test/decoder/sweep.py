import sys; W=int(sys.argv[1]); sys.argv=['x','none']
exec(open('sparse.py').read().split(chr(10)+"if __name__=='__main__'")[0])
TR=collections.defaultdict(dict)
for nme,a,b,q_,z in seg.segments():
    B={x[3]:x[1] for x in b}; cur=[]
    def go(cur):
        if len(cur)<8: return
        s=[(x[0],x[1],B.get(x[3]+1,B.get(x[3]-1,-1)),x[3]) for x in cur]; g,_,_=fb(s,E,F); m=g.argmax(1); c=g.max(1)
        for x,mm,cc in zip(cur,m,c):
            if cc>.9: TR[round(x[2],5)]=mm*64+x[0]
    for x in a:
        if cur and x[3]-cur[-1][3]>4: go(cur); cur=[]
        cur.append(x)
    go(cur)
def gate2(o,G,slew,mx,G2):
    v=[];hold=0
    for t,p,g in o:
        d=p-v[-1] if v else 0
        th=G2 if abs(d)>400 else G
        if v and g<th and abs(d)>200 and hold<mx: v.append(v[-1]+max(-slew,min(slew,d))); hold+=1
        else: v.append(p); hold=0
    return v
i=0
for st in ((16,.13,90),(16,.05,70),(12,.1,60),(24,.2,80)):
  for fl in (0,16):
    i+=1
    if i!=W: continue
    D=step(*st); D=np.where(dd>300,D+fl,D); O=[(n,vit(c,D)) for n,c in CC]
    for G,sl,mx,G2 in ((0,120,0,0),(24,120,6,24),(24,120,6,40),(24,120,12,48),(32,60,12,32),(40,60,20,40),(40,30,20,60),(24,200,6,24)):
        r=collections.defaultdict(lambda:[0,0,0])
        for n,o in O:
            v=gate2(o,G,sl,mx,G2); g=r['fast' if n[2]=='fast' else 'slow']
            for (t,_,_),x in zip(o,v):
                y=TR.get(round(t,5))
                if y is not None: g[0]+=1; g[1]+=abs(x-y)>250; g[2]+=min(abs(x-y),1000)
        print(st,fl,(G,sl,mx,G2),{k:'wrong %.2f%% mean error %.0f'%(100*x[1]/x[0],x[2]/x[0]) for k,x in r.items()})
