import struct,sys,os
d=open(sys.argv[1],'rb').read(); o=sys.argv[2]
assert d[:8]==b'VNDRBOOT'
ver,page=struct.unpack('<II',d[8:16]); rsz,=struct.unpack('<I',d[24:28]); hs,dsz=struct.unpack('<II',d[2096:2104])
tn,te,ts,bs=0,0,0,0
if ver>=4: tsz,tn,te,bs=struct.unpack('<IIII',d[2112:2128])
al=lambda x:(x+page-1)//page*page
print('ver',ver,'page',page,'ramdisk',rsz,'dtb',dsz,'entries',tn)
r=al(hs); dt=r+al(rsz); open(o+'/ramdisk','wb').write(d[r:r+rsz]); b=d[dt:dt+dsz]; print(b[:4].hex())
i=n=0
while (i:=b.find(b'\xd0\x0d\xfe\xed',i))>=0:
    s,=struct.unpack('>I',b[i+4:i+8]); open(f'{o}/dtb{n}','wb').write(b[i:i+s]); print(n,s); n+=1; i+=s
t=dt+al(dsz)
for k in range(tn):
    e=d[t+k*te:t+k*te+te]; s,f,ty=struct.unpack('<III',e[:12]); nm=e[12:44].rstrip(b'\0').decode(); print(k,s,f,ty,nm); open(f'{o}/rd{k}','wb').write(d[r+f:r+f+s])
