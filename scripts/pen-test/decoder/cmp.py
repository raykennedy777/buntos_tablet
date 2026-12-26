import sys,os,subprocess,collections,json,glob
H=os.getcwd(); sys.argv=['x','none']; sys.path.insert(0,os.environ['SP']); os.chdir(os.environ['SP'])
exec(open('fit.py').read().replace("OFF=int(sys.argv[1]); HOLD=sys.argv[2] if len(sys.argv)>2 else None","OFF=6; HOLD=None").split("if __name__")[0]); os.chdir(H)
TR={}
for nme,a,b,q_,z in seg.segments():
    B={x[3]:x[1] for x in b}; cur=[]
    def go(cur):
        if len(cur)<8: return
        s=[(x[0],x[1],B.get(x[3]+1,B.get(x[3]-1,-1)),x[3]) for x in cur]; g,_,_=fb(s,E,F); m=g.argmax(1); c=g.max(1)
        for x,mm,cc in zip(cur,m,c):
            if cc>.9: TR[round(x[2]*1e6)]=(mm*64+x[0],nme[2]=='fast')
    for x in a:
        if cur and x[3]-cur[-1][3]>4: go(cur); cur=[]
        cur.append(x)
    go(cur)
inp='';I=[]
for n,d in enumerate(sorted(glob.glob(os.path.expanduser('~/pen-test/results/2026*')))):
    if not os.path.exists(d+'/events.txt') or '"decoded": true' in open(d+'/info.json').read() or d.endswith('083526'): continue
    for l in open(d+'/events.txt'):
        e=l.split()
        if l[0]!='#' and len(e)==10: I.append((n,round(float(e[0])*1e6),int(e[3])))
inp=''.join('%d %d %d\n'%x for x in I)
for prog in ('old','newlogic','new'):
    O=[tuple(map(int,l.split())) for l in subprocess.run(['./'+prog],input=inp,capture_output=True,text=True,check=True).stdout.split('\n')[:-1]]
    r=collections.defaultdict(lambda:[0,0,0])
    for n,t,p in O:
        if t in TR: y,f=TR[t]; g=r['fast' if f else 'slow']; g[0]+=1; g[1]+=abs(p-y)>250; g[2]+=min(1000,abs(p-y))
    ends=sum(1 for a,b in zip(O,O[1:]) if a[2] and not b[2]); 
    drop=0;up=None
    for a,b in zip(O,O[1:]):
        if a[2] and not b[2]: up=b[1]
        if up and not a[2] and b[2] and b[1]-up<50000: drop+=1
    print(prog,{k:'wrong %.2f%%, mean error %.0f, of %d'%(100*v[1]/v[0],v[2]/v[0],v[0]) for k,v in r.items()},'strokes',ends,'breaks under 50 ms',drop)
