import sys,os,struct,shutil
R=sys.argv[1]; src=[sys.argv[2],sys.argv[3]]; starts=sys.argv[4:]
def needed(p):
    d=open(p,'rb').read(); off=struct.unpack_from('<Q',d,0x28)[0]; es,n=struct.unpack_from('<HH',d,0x3a)
    S=[struct.unpack_from('<IIQQQQIIQQ',d,off+i*es) for i in range(n)]
    for s in S:
        if s[1]==6:
            st=S[s[6]][4]
            for j in range(0,s[5],16):
                t,v=struct.unpack_from('<qQ',d,s[4]+j)
                if t==0:break
                if t==1: yield d[st+v:d.index(b'\0',st+v)].decode()
seen={};q=list(starts);miss={}
while q:
    f=q.pop()
    for n in needed(f):
        if n in seen: continue
        for s,dst in ((src[0],'system/lib64'),(src[1],'vendor/lib64')):
            p=os.path.join(s,n)
            if os.path.exists(p):
                seen[n]=p; q.append(p); shutil.copy2(os.path.realpath(p),os.path.join(R,dst,n)); break
        else: seen[n]=None; miss.setdefault(n,[]).append(os.path.basename(f))
print('copied',sum(1 for v in seen.values() if v),'missing',miss)
