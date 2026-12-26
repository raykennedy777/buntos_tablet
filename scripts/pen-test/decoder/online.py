import sys; HOLD=sys.argv[1]; sys.argv=['x','6']+([HOLD] if HOLD!='none' else [])
exec(open('fit.py').read().split("if __name__")[0])
import json,os,glob
E[63]=.02/64; E[63,0]+=.74; E[63,16]+=.12; E[63,21]+=.12; F[63]=.04/64; F[63,[0,16,32,48]]+=.24
E=.98*E+.02/64; F=.96*F+.04/64
def contacts():
    for d in sorted(glob.glob(os.path.expanduser('~/pen-test/results/*'))):
        if d.endswith('083526') or not os.path.exists(d+'/events.txt') or '"decoded": true' in open(d+'/info.json').read(): continue
        ev=[l.split() for l in open(d+'/events.txt') if l[0]!='#']; ev=[(float(e[0]),int(e[3])) for e in ev if len(e)==10]; st={}
        for l in open(d+'/marks.jsonl'):
            m=json.loads(l)
            if 'task' not in m: continue
            key=(m.get('round') or '',m['task'])
            if m['what']=='start': st[key]=m['t']
            if m['what']!='end' or m['task']=='hover' or key[0]=='fixed' or key not in st: continue
            c=[]
            for t,p in ev+[(9e99,0)]:
                if t<st[key]: continue
                if p and t<=m['t']: c.append((t,p))
                else:
                    if len(c)>40: yield (os.path.basename(d)[11:],)+key,c
                    c=[]
                    if t>m['t']: break
pi0=np.exp(-np.maximum(h-6,0)/8.); pi0[:4]*=.3; pi0/=pi0.sum()
def online(c):
    al=[pi0.copy(),pi0.copy()]; w=np.array([.5,.5]); low=[None,None]; k=0; last=None; pt=None; out=[]
    for t,p in c:
        if p==last: continue
        if last is not None: k+=max(1,round((t-pt)/.00836))
        last=p; pt=t; s1,s2=p&63,p>>6
        for f_ in (0,1):
            if (k&1)==f_:
                a=al[f_]@Ts[s1-low[f_]] if low[f_] is not None else al[f_]
                a=a*E[:,s2]; low[f_]=s1
                if al[f_] is not None and len(out)==0: a=a
            else: a=al[f_]*F[:,s2]**.8/64
            z=a.sum(); al[f_]=a/z; w[f_]*=z
        w/=w.sum(); w=.998*w+.002*w[::-1]
        for f_ in (0,1): al[f_]=.99*al[f_]+.01*al[1-f_]
        b=int(w.argmax())
        if (k&1)==b: q=int(al[b].argmax()); out.append((t,q*64+s1,w[b],al[b][q]))
    return out
if __name__=='__main__':
    ref={}
    for n,s in S: pass
    tot=bad=0; import collections; J=collections.defaultdict(list)
    for n,c in contacts():
        if HOLD and HOLD!='none' and HOLD not in '_'.join(map(str,n)): continue
        o=online(c); v=[x[1] for x in o]
        if len(v)<10: continue
        d=[abs(a-b) for a,b in zip(v,v[1:])]
        J[n]+=d
        print(n,len(v),'median step %d  >300: %.1f%%  conf<.8: %.1f%%  start %d max %d'%(np.median(d),100*np.mean(np.array(d)>300),100*np.mean([x[3]*x[2]<.8 for x in o]),v[0],max(v)))
    a=np.concatenate([np.array(x) for x in J.values()]); print('ALL',len(a),'median',np.median(a),'>300: %.2f%%'%(100*np.mean(a>300)))
