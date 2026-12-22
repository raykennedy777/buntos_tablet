# window time from an application that is already resident (private session bus)
import subprocess,os,sys,time,threading
svc,act=sys.argv[1].split(),sys.argv[2].split()
e=dict(os.environ); 
p=subprocess.Popen(svc,env={**e,"WAYLAND_DEBUG":"client"},stderr=subprocess.PIPE,stdout=subprocess.DEVNULL)
ev=[]
def rd():
    att=False
    for l in p.stderr:
        if b"get_toplevel" in l: att=False; ev.append(("top",time.monotonic()))
        if b".attach(wl_buffer" in l and b"nil" not in l: att=True
        if att and b".commit()" in l: ev.append(("commit",time.monotonic())); att=False
threading.Thread(target=rd,daemon=True).start()
time.sleep(4); r=[]
for i in range(6):
    n=len(ev); t0=time.monotonic(); subprocess.run(act); time.sleep(1.2)
    c=[t for k,t in ev[n:] if k=="commit"]; r.append(round((c[0]-t0)*1000) if c else None)
print(r, "rss MB", int(open(f"/proc/{p.pid}/statm").read().split()[1])*4//1024)
p.kill()
