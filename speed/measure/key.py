# Root. A virtual keyboard and mouse. Commands, one on a line, through the fifo of the first argument:
#   k            a press that input-boost sees and libinput ignores (code 0x2ff); a real
#                key counts as typing, and then the compositor opens new windows behind
#   m <ms>       move the pointer in small circles, 125 times a second (as a hand does before a click)
#   d <x> <y> <ms> [<kHz>]  hold the left button, move by about x,y and back; from 1.7 s on, CPU minimum
#                clocks of <kHz> (big cores) and 1800 MHz (small cores)
#   r <x> <y>    move by x,y        c   click        q   quit
import fcntl,struct,os,sys,time,math
def dev(name,evs):
    f=os.open("/dev/uinput",os.O_WRONLY)
    for r,v in evs: fcntl.ioctl(f,r,v)
    fcntl.ioctl(f,0x405c5503,struct.pack("HHHH80sI",6,1,1,1,name,0)); fcntl.ioctl(f,0x5501,0); return f
EV,KEY,REL=0x40045564,0x40045565,0x40045566
kb=dev(b"boost-test",[(EV,1),(KEY,0x2ff)]); ms=dev(b"boost-test-mouse",[(EV,1),(KEY,0x110),(EV,2),(REL,0),(REL,1)])
def e(f,*a):
    for t,c,v in a+((0,0,0),): os.write(f,struct.pack("llHHi",0,0,t,c,v))
def rel(x,y): e(ms,(2,0,int(x)),(2,1,int(y)))
def floor(big):
    for n,v in (0,1800000),(4,big),(7,big):
        P=f"/sys/devices/system/cpu/cpufreq/policy{n}/"; open(P+"scaling_min_freq","w").write(str(v) if big else open(P+"cpuinfo_min_freq").read().strip())
p=sys.argv[1]
if not os.path.exists(p): os.mkfifo(p); os.chmod(p,0o666)
while True:
    with open(p) as h:
        for l in h:
            w=l.split(); a=[int(x) for x in w[1:]]
            if w[0]=="q": os.unlink(p); sys.exit()
            if w[0]=="k": e(kb,(1,0x2ff,1)); e(kb,(1,0x2ff,0))
            if w[0]=="m":
                for i in range(a[0]//8): rel(4*math.cos(i/5),4*math.sin(i/5)); time.sleep(.008)
            if w[0]=="r": rel(*a)
            if w[0]=="c": e(ms,(1,0x110,1)); time.sleep(.03); e(ms,(1,0x110,0))
            if w[0]=="d":
                n=a[2]//8; e(ms,(1,0x110,1)); time.sleep(.05); at=[0,0]; t0=time.monotonic()
                for i in range(n):
                    k=math.sin(math.pi*(i+1)/n); p2=[round(a[0]*k),round(a[1]*k)]; rel(p2[0]-at[0],p2[1]-at[1]); at=p2
                    if len(a)>3 and i==210: floor(a[3])
                    time.sleep(max(0,t0+(i+1)*.008-time.monotonic()))
                if len(a)>3: floor(0)
                e(ms,(1,0x110,0))
