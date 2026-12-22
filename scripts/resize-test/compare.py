import subprocess,sys,time,re,os
O="-i k -o BatchMode=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR".split()
def ssh(p,c): return subprocess.run(["ssh",*O,"-p",str(p),"root@127.0.0.1",c],stdin=subprocess.DEVNULL,capture_output=True,text=True).stdout
def shot(n):
    f=os.path.abspath(n+".ppm"); subprocess.run(["python3","-I","drag.py",n+".sock","shot",f],capture_output=True); time.sleep(.3)
    b=open(f,"rb").read(); m=re.match(rb"P6\s(\d+) (\d+)\s255\s",b); w,h=int(m[1]),int(m[2]); d=b[m.end():]
    xs=[];ys=[]
    for y in range(0,h,4):
        r=d[y*w*3:(y+1)*w*3]; i=[x for x in range(0,w,4) if r[x*3]>240 and r[x*3+1]<15 and r[x*3+2]>240]
        if i: xs+=[i[0],i[-1]]; ys.append(y)
    return (min(xs),min(ys),max(xs)+3,max(ys)+3) if xs else None
n,p,delay=sys.argv[1],int(sys.argv[2]),sys.argv[3]
ssh(p,f"systemctl stop rz 2>/dev/null; rm -f /tmp/c.log; systemd-run -q --collect --unit=rz --uid=tester --setenv=XDG_RUNTIME_DIR=/run/user/1000 --setenv=WAYLAND_DISPLAY=wayland-1 python3 /usr/local/bin/client.py {delay} /tmp/c.log")
time.sleep(3); bb=shot(n)
if not bb: print(n,"no window"); sys.exit(1)
off=float(ssh(p,"date +%s.%N"))-time.time()
out=subprocess.run(["python3","-I","drag.py",n+".sock",str(bb[2]+2),str(bb[3]+2)],capture_output=True,text=True).stdout
rel=float(out.split("release ")[1]); a=shot(n); time.sleep(4); b=shot(n)
L=[l.split() for l in ssh(p,"cat /tmp/c.log").splitlines()]; L=[(float(x[0])-off,int(x[2]),int(x[3])) for x in L]
dur=[x for x in L if rel-3.2<x[0]<=rel]; aft=[x for x in L if x[0]>rel]
gaps=sorted(y[0]-x[0] for x,y in zip(dur,dur[1:]))
print(f"{n} delay={delay} window={bb} {out.strip()} draws_during={len(dur)} draws_after={len(aft)} last_draw_after_release={(aft[-1][0]-rel if aft else 0):.2f}s max_gap={gaps[-1] if gaps else 0:.2f}s final_size={L[-1][1:]} box_now={a} box_settled={b}")
