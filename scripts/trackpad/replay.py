# Root: plays raw.log on a virtual trackpad that belongs to the seat "seat-replay", never to the desktop
import ctypes,fcntl,os,re,struct,subprocess,sys,time
ev=[]
for l in open(sys.argv[1]):
    m=re.match(r'Event: time ([\d.]+), type (\d+) \(\w+\), code (\d+) \(\w+\), value (-?\d+)',l)
    if m: ev.append((float(m[1]),int(m[2]),int(m[3]),int(m[4])))
    elif 'SYN_REPORT' in l: ev.append((float(re.search(r'time ([\d.]+)',l)[1]),0,0,0))
f=os.open('/dev/uinput',os.O_WRONLY|os.O_NONBLOCK); I=lambda n,v: fcntl.ioctl(f,n,v)
W=lambda nr,sz=4: 0x40000000|sz<<16|0x55<<8|nr
for t in (1,3): I(W(100),t)
for k in (272,325,330,333,334,335): I(W(101),k)
for p in (0,2): I(W(110),p)
for c,mx in ((0,2944),(1,1840),(47,3),(53,2944),(54,1840),(57,65535)):
    I(W(103),c); I(W(4,28),struct.pack('H2x6i',c,0,0,mx,0,0,0))
I(W(3,92),struct.pack('HHHH80sI',0x19,0x17ef,0x6175,0x10,b'swipe-replay',0)); fcntl.ioctl(f,0x5501); time.sleep(1.5)
n=[d for d in os.listdir('/sys/class/input') if d.startswith('event') and open(f'/sys/class/input/{d}/device/name').read().strip()=='swipe-replay'][0]
p=subprocess.run(['udevadm','info','--query=property',f'/dev/input/{n}'],capture_output=True,text=True).stdout
if 'ID_SEAT=seat-replay' not in p: print('NOT on its own seat, stopped'); sys.exit(1)
print(n,'on seat-replay'); a=time.monotonic(); z=ev[0][0]
for t,ty,c,v in ev:
    d=a+t-z-time.monotonic()
    if d>0: time.sleep(d)
    os.write(f,struct.pack('qqHHi',0,0,ty,c,v))
time.sleep(1); fcntl.ioctl(f,0x5502)
