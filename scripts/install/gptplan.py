#!/usr/bin/env python3
"""Make the new TB375FC partition table from a dump of the current one. Never touches a device.
usage: gptplan.py <head.bin: first 64 blocks> <tail.bin: last 64 blocks> <total blocks> <outdir>"""
import sys, struct, zlib, uuid, os
B=4096
head=open(sys.argv[1],'rb').read(); tail=open(sys.argv[2],'rb').read(); total=int(sys.argv[3]); out=sys.argv[4]
assert len(head)==64*B and len(tail)==64*B, "dump size"
def die(m): sys.exit("STOP: "+m)
def hdr(b):
    f=struct.unpack('<8sIIIIQQQQ16sQIII',b[:92])
    k=['sig','rev','size','crc','res','my','alt','first','last','guid','ent','n','esz','ecrc']
    return dict(zip(k,f))
def check(h,raw,ents,name):
    if h['sig']!=b'EFI PART' or h['size']!=92: die(name+" header")
    z=bytearray(raw[:92]); z[16:20]=b'\0'*4
    if zlib.crc32(z)!=h['crc']: die(name+" header crc")
    if zlib.crc32(ents[:h['n']*h['esz']])!=h['ecrc']: die(name+" entries crc")
ph=hdr(head[B:]); 
if ph['ent']!=2 or ph['esz']!=128 or ph['my']!=1: die("primary layout")
pe=head[2*B:2*B+ph['n']*128]; check(ph,head[B:],pe,"primary")
t0=total-64
bh=hdr(tail[63*B:]); 
if ph['alt']!=total-1 or bh['my']!=total-1: die("backup header place")
bo=(bh['ent']-t0)*B; be=tail[bo:bo+bh['n']*128]; check(bh,tail[63*B:],be,"backup")
if pe!=be or ph['guid']!=bh['guid']: die("primary and backup differ")
P=[]
for i in range(ph['n']):
    e=pe[i*128:i*128+128]; s,l,a=struct.unpack('<QQQ',e[32:56]); P.append([i,e[:16],e[16:32],s,l,a,e[56:].decode('utf-16le').rstrip('\0')])
print("entries",ph['n'],"usable",ph['first'],ph['last'],"first header lba",ph['first'],"total",total)
used=[p for p in P if p[1]!=b'\0'*16]
s=sorted(used,key=lambda p:p[3])
for a,b in zip(s,s[1:]):
    if a[4]>=b[3]: die("overlap %s %s"%(a[6],b[6]))
u=[p for p in P if p[6]=='userdata']
if len(u)!=1: die("userdata count")
if any(p[6]=='buntos' for p in P): die("buntos already there")
u=u[0]; print("userdata now",u[3],u[4],"GiB",round((u[4]-u[3]+1)*B/2**30,2))
print("after userdata:",[(p[6],p[3],p[4]) for p in s if p[3]>u[4]])
want=80*2**30//B
nstart=(u[4]+1-want)//256*256
if nstart<=u[3]+20*2**30//B: die("userdata too small")
nend=nstart+want-1
if nend>u[4]: die("end")
n=ph['n']
free=[i for i,p in enumerate(P) if p[1]==b'\0'*16]
slot=free[0] if free else n
newn=max(n,slot+1)
if newn>=193 or newn*128>16384: die("entry count")
# room for the table: primary in blocks 2..first-1, backup in ent..total-2
if 2+(-(-newn*128//B))>ph['first']: die("no room primary")
if bh['ent']+(-(-newn*128//B))>total-1: die("no room backup")
ne=bytearray(pe)+bytearray((newn-n)*128)
struct.pack_into('<Q',ne,u[0]*128+40,nstart-1)
typ=uuid.UUID('b921b045-1df0-41c3-af44-4c6f280d3fae').bytes_le
nm='buntos'.encode('utf-16le').ljust(72,b'\0')
ne[slot*128:slot*128+128]=typ+uuid.uuid4().bytes_le+struct.pack('<QQQ',nstart,nend,0)+nm
def mk(raw,ents):
    h=bytearray(raw[:B]); struct.pack_into('<I',h,80,newn); struct.pack_into('<I',h,88,zlib.crc32(bytes(ents)))
    h[16:20]=b'\0'*4; struct.pack_into('<I',h,16,zlib.crc32(bytes(h[:92]))); return bytes(h)
nhead=bytearray(head); ntail=bytearray(tail)
nhead[2*B:2*B+len(ne)]=ne; nhead[B:2*B]=mk(head[B:],ne)
ntail[bo:bo+len(ne)]=ne; ntail[63*B:]=mk(tail[63*B:],ne)
# self-check: only the expected entries changed
for i in range(n):
    a=pe[i*128:i*128+128]; b=bytes(ne[i*128:i*128+128])
    if a!=b and i not in (u[0],slot): die("entry %d changed"%i)
a=bytearray(pe[u[0]*128:u[0]*128+128]); a[40:48]=struct.pack('<Q',nstart-1)
if a!=ne[u[0]*128:u[0]*128+128]: die("userdata entry")
for b0,b1,r in ((head,nhead,'head'),(tail,ntail,'tail')):
    print(r,"changed blocks",[i for i in range(64) if b0[i*B:i*B+B]!=b1[i*B:i*B+B]])
os.makedirs(out,exist_ok=True)
w=lambda nme,d:open(os.path.join(out,nme),'wb').write(d)
eb=-(-len(ne)//B)
w('primary_header.bin',nhead[B:2*B]); w('primary_entries.bin',nhead[2*B:(2+eb)*B])
w('backup_entries.bin',ntail[bo:bo+eb*B]); w('backup_header.bin',ntail[63*B:])
w('head_new.bin',nhead); w('tail_new.bin',ntail)
open(os.path.join(out,'plan.env'),'w').write(f"TOTAL={total}\nENTRY_BLOCKS={eb}\nBACKUP_ENT={bh['ent']}\nUD_START={u[3]}\nUD_END={nstart-1}\nBT_START={nstart}\nBT_END={nend}\nSLOT={slot+1}\n")
print("userdata new",u[3],nstart-1,"GiB",round((nstart-u[3])*B/2**30,2)); print("buntos",nstart,nend,"GiB",(nend-nstart+1)*B/2**30,"entry",slot+1)
