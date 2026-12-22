# Inside in-rig.sh. files.py <runs> <mode>...   mode: warm | cold, plus +NAME=value for the environment
# cold: drop the files that Files uses from the page cache (pages that other programs map stay, as in real use)
import subprocess,sys,time,os,re,threading,resource
APP=os.environ.get("APP","nautilus --new-window").split()
def start(env,trace=None):
    if os.path.exists("/run/boost-key.fifo") and os.environ.get("KEY"): open("/run/boost-key.fifo","w").write("k\n")
    t=time.monotonic(); p=subprocess.Popen((trace or [])+APP,env=dict(os.environ,WAYLAND_DEBUG="client",**env),stderr=subprocess.PIPE,stdout=subprocess.DEVNULL)
    ev=[]
    def rd():
        for l in p.stderr: ev.append(((time.monotonic()-t)*1000,l.decode(errors="replace").rstrip()))
    threading.Thread(target=rd,daemon=True).start()
    return t,p,ev
def files(pid):
    s=set()
    for l in open(f"/proc/{pid}/maps"):
        f=l.split(maxsplit=5)
        if len(f)>5 and f[5].startswith("/"): s.add(f[5].strip())
    return s
used=set()
def evict():
    n=0
    for f in used|EXTRA:
        try:
            d=os.open(f,os.O_RDONLY); os.posix_fadvise(d,0,0,os.POSIX_FADV_DONTNEED); os.close(d); n+=1
        except OSError: pass
    return n
EXTRA={os.path.join(r,f) for d in ("/usr/share/icons/Adwaita","/usr/share/nautilus","/usr/lib/aarch64-linux-gnu/nautilus") for r,_,fs in os.walk(d) for f in fs}
def io():
    return {k:int(v) for k,v in (l.split() for l in open("/proc/vmstat")) if k in("pgpgin","pgmajfault")}
def one(mode,quiet=False):
    parts=mode.split("+"); env=dict(x.split("=",1) for x in parts[1:])
    if parts[0]=="cold": evict()
    a=io(); t,p,ev=start(env); time.sleep(2.2)
    used.update(files(p.pid)); c=open(f"/proc/{p.pid}/stat").read().rsplit(")",1)[1].split(); cpu=(int(c[11])+int(c[12]))*10; b=io()
    att=[x for x,l in ev if ".attach(wl_buffer" in l]; con=next((x for x,l in ev if "wl_" in l),0); top=next((x for x,l in ev if "get_toplevel(" in l),0)
    subprocess.run(["nautilus","-q"],stderr=subprocess.DEVNULL); 
    try: p.wait(3)
    except Exception: p.kill()
    if not quiet: print(f"{mode}: wayland {con:.0f}, window {top:.0f}, first picture {att[0]:.0f}, last {att[-1]:.0f} ms, frames {len(att)}, cpu {cpu} ms, read {(b['pgpgin']-a['pgpgin'])//1024} MB, major faults {b['pgmajfault']-a['pgmajfault']}",flush=True)
    return ev
if __name__=="__main__":
    ev=one("warm",True)
    open("/tmp/files-warm.log","w").write("\n".join(f"{x:8.1f} {l}" for x,l in one("warm",True)))
    for i in range(int(sys.argv[1])):
        for m in sys.argv[2:]: one(m)
