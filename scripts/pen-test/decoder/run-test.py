import os,sys,subprocess,collections
sys.argv=['x','none']; H=os.getcwd(); os.chdir(os.environ['SP']); sys.path.insert(0,os.environ['SP'])
exec(open('online.py').read().split(chr(10)+"if __name__=='__main__'")[0]); os.chdir(H)
CC=list(contacts()); inp=''.join('%d %d %d\n'%(i,t*1e6,p) for i,(n,c) in enumerate(CC) for t,p in c)
out=subprocess.run(['./t'],input=inp,capture_output=True,text=True,check=True).stdout.split('\n')[:-1]
R=collections.defaultdict(list)
for l in out: i,t,p=map(int,l.split()); R[i].append(p)
for g in ('fast','other'):
    n=j=m=0; r=0;N=0
    for i,(k,c) in enumerate(CC):
        if (k[2]=='fast')!=(g=='fast'): continue
        v=R[i]; n+=len(v)-1; j+=sum(abs(a-b)>300 for a,b in zip(v,v[1:])); w=[p for t,p in c]; r+=sum(abs(a-b)>300 for a,b in zip(w,w[1:]))
    print(g,'reports',n,'jumps >300: raw %.1f%%, decoded %.2f%%'%(100*r/n,100*j/n))
import json; json.dump([[list(k),[t for t,p in c],[p for t,p in c],R[i]] for i,(k,c) in enumerate(CC)],open('decoded.json','w'))
