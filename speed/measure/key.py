# root: virtual keyboard; press KEY_UNKNOWN(240) once for each line read from the fifo
import fcntl,struct,os,sys,time
f=os.open("/dev/uinput",os.O_WRONLY); I=lambda r,v: fcntl.ioctl(f,r,v)
I(0x40045564,1); I(0x40045565,240)
fcntl.ioctl(f,0x405c5503,struct.pack("HHHH80sI",6,1,1,1,b"boost-test",0)); I(0x5501,0)
def e(t,c,v): os.write(f,struct.pack("llHHi",0,0,t,c,v))
p=sys.argv[1]
if not os.path.exists(p): os.mkfifo(p); os.chmod(p,0o666)
while True:
    with open(p) as h:
        for l in h:
            if l.startswith("q"): os.unlink(p); sys.exit()
            e(1,240,1);e(0,0,0);e(1,240,0);e(0,0,0)
