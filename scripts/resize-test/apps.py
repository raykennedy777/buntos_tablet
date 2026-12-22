"""Drag-resize a real app in a VM and log its Wayland messages.
usage: apps.py <old|new> <ssh port> <command> [<x> <y>: from the shadow's corner in to the window's corner] ; run it in ~/rt in the build VM."""
import subprocess,sys,time,re,os
O="-i k -o BatchMode=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR".split()
n,p,cmd=sys.argv[1],sys.argv[2],sys.argv[3]; tag=os.path.basename(cmd.split()[0])
def ssh(c): return subprocess.run(["ssh",*O,"-p",p,"root@127.0.0.1",c],stdin=subprocess.DEVNULL,capture_output=True,text=True,errors="replace").stdout
def qmp(*a): return subprocess.run(["python3","-I","drag.py",n+".sock",*a],capture_output=True,text=True).stdout
def frame():
    f=os.path.abspath(n+"-a.ppm"); qmp("shot",f); time.sleep(.3); b=open(f,"rb").read(); m=re.match(rb"P6\s(\d+) (\d+)\s255\s",b); return int(m[1]),int(m[2]),b[m.end():]
ssh("systemctl stop rz app 2>/dev/null; sleep 1; sed -i -E '/\"size\"/,/]/{s/[0-9]+\\.0,/800.0,/; s/[0-9]+\\.0$/480.0/}' /home/tester/.config/wordcraft/window.json"); w,h,a=frame()
ssh(f"systemd-run -q --collect --unit=app --uid=tester --setenv=HOME=/home/tester --setenv=XDG_RUNTIME_DIR=/run/user/1000 --setenv=DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus --setenv=WAYLAND_DISPLAY=wayland-1 --setenv=WAYLAND_DEBUG=1 bash -c '{cmd} 2>&1 | python3 -uc \"import sys,time\nfor l in sys.stdin.buffer: sys.stdout.write(str(time.time())+\\\" \\\"+l.decode(errors=\\\"replace\\\"))\" > /tmp/app.log'")
time.sleep(9); w,h,b=frame()
ys=[y for y in range(40,h-120,2) if sum(a[(y*w+x)*3:(y*w+x)*3+3]!=b[(y*w+x)*3:(y*w+x)*3+3] for x in range(0,w,8))>w/8*.15]
if not ys: print(n,tag,"no window",ssh("tail -5 /tmp/app.log")[-600:]); sys.exit(1)
ym=(ys[0]+ys[-1])//2; xs=[x for x in range(0,w,2) if a[(ym*w+x)*3:(ym*w+x)*3+3]!=b[(ym*w+x)*3:(ym*w+x)*3+3]]
box=(xs[0],ys[0],xs[-1],ys[-1]); off=float(ssh("date +%s.%N"))-time.time()
t0=time.time()+off; dx,dy=(int(sys.argv[4]),int(sys.argv[5])) if len(sys.argv)>4 else (42,44); out=qmp(str(box[2]-dx),str(box[3]-dy)); rel=float(out.split("release ")[1])+off; time.sleep(6)
ev=[]
for l in ssh("cat /tmp/app.log").splitlines():
    m=re.match(r"([\d.]+) (.*)",l)
    if not m or float(m[1])<t0: continue
    t,s=float(m[1]),m[2]
    k=re.search(r"xdg_surface[#@]\d+\.(ack_configure|configure)\D*(\d+)?",s)
    if k: ev.append((t,k[1],k[2]))
    elif re.search(r"wl_surface[#@]\d+\.commit",s): ev.append((t,"commit",None))
cfg={s:t for t,k,s in ev if k=="configure"}; ack=[(t,s) for t,k,s in ev if k=="ack_configure"]; lag=[t-cfg[s] for t,s in ack if s in cfg]
com=[t for t,k,_ in ev if k=="commit"]; d=[t for t in com if t<=rel]; g=[y-x for x,y in zip(d,d[1:])]
last=[t for t,s in ack]
# frames that show a new size: the first commit after one or more acks. Skipped sizes were never drawn.
drawn=[]; pend=None; stale=[]
for t,k,s in ev:
    if k=="ack_configure" and s in cfg: pend=cfg[s]
    elif k=="commit" and pend is not None: drawn.append(t); stale.append(t-pend); pend=None
dg=[y-x for x,y in zip(drawn,drawn[1:]) if y<=rel]
stale.sort()
print(f"{n} {tag} box={box} {out.split(' release')[0]} sizes_sent={len(cfg)} acked={len(ack)} new_sizes_drawn={len(drawn)} median_gap={(sorted(dg)[len(dg)//2] if dg else 0)*1000:.0f}ms longest_gap={max(dg or [0])*1000:.0f}ms size_age_median={(stale[len(stale)//2] if stale else 0)*1000:.0f}ms last_size_after_release={(last[-1]-rel)*1000 if last else 0:.0f}ms")
ssh("systemctl stop app")
