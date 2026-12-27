# icons.py <share folder>: make the icon theme buntOS-buttons
import zlib,struct,os,sys
D=os.path.join(sys.argv[1],'icons/buntOS-buttons');os.makedirs(D,exist_ok=True)
C={'close':(255,95,87),'minimize':(254,188,46),'maximize':(40,200,64),'restore':(40,200,64)}
def png(path,n,c):
    k=8;r=n*7/16;m=n/2;rows=b''
    for y in range(n):
        rows+=b'\0'
        for x in range(n):
            a=e=0
            for j in range(k):
                for i in range(k):
                    d=((x+(i+.5)/k-m)**2+(y+(j+.5)/k-m)**2)**.5
                    if d<=r: a+=1; e+=d>r-n/32
            f=1-.12*(e/a if a else 0)
            rows+=bytes([round(v*f) for v in c]+[round(255*a/k/k)])
    ch=lambda t,d:struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',n,n,8,6,0,0,0))+ch(b'IDAT',zlib.compress(rows))+ch(b'IEND',b''))
ds=[('16x16' if s==1 else f'16x16@{s}',s) for s in(1,2,3,4)]
for d,s in ds:
    os.makedirs(f'{D}/{d}/ui',exist_ok=True)
    for n,c in C.items(): png(f'{D}/{d}/ui/window-{n}-symbolic.png',16*s,c)
open(D+'/index.theme','w').write('[Icon Theme]\nName=buntOS buttons\nInherits=Adwaita\nHidden=true\nDirectories='+','.join(d+'/ui' for d,s in ds)+'\n'+''.join(f'\n[{d}/ui]\nSize=16\nScale={s}\nType=Fixed\nContext=Actions\n' for d,s in ds))
