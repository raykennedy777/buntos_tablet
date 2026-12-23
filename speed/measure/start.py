# App start in interleaved conditions, on the user's own session bus. Files has its own bus, because the
# Files service of the session would open the window itself (and keep it).
# start.py <runs> <app> <condition>...   conditions: words joined with +
#   base   nothing        key    a press through the fifo of key.py (input-boost sees it)
#   move   move the pointer for 0.5 s first: this keeps the GPU awake at a low clock, as in real use
#   uN     uclamp minimum N of 1024 for the app (kernel -5 and later)
#   gpuN   GPU minimum clock N MHz        big   start on the big cores (4-7)
# Prints the time from spawn to: first Wayland message / first commit of a window / first frame shown.
import subprocess,os,sys,time,signal,statistics as st
G="/sys/class/devfreq/13000000.gpu/"; FIFO=os.environ.get("BOOST_FIFO","/run/boost-key.fifo")
LOW=open(G+"available_frequencies").read().split()[0]
APPS={"files":["dbus-run-session","nautilus","--new-window"],"editor":["gnome-text-editor","-s"],"foot":["foot"],"demo":["gtk4-demo"]}
def run(cmd,cond):
    pre=None; c=cond.split("+"); e=dict(os.environ,WAYLAND_DEBUG="client")
    if "big" in c: pre=lambda:os.sched_setaffinity(0,{4,5,6,7})
    for x in c:
        if "=" in x: k,v=x.split("=",1); e[k]=v
        if x[0]=="u" and x[1:].isdigit(): cmd=["uclampset","-m",x[1:],*cmd]
        if x.startswith("gpu"): open(G+"min_freq","w").write(str(int(x[3:])*10**6))
    if "move" in c: open(FIFO,"w").write("m 500\n"); time.sleep(.52)
    if "key" in c: open(FIFO,"w").write("k\n")
    t0=time.monotonic(); p=subprocess.Popen(cmd,env=e,stderr=subprocess.PIPE,stdout=subprocess.DEVNULL,start_new_session=True,preexec_fn=pre)
    conn=first=pres=None; att=False
    try:
        for l in p.stderr:
            n=(time.monotonic()-t0)*1000
            if conn is None and b"wl_" in l: conn=n
            if b".attach(wl_buffer" in l and b"nil" not in l: att=True
            if att and first is None and b"wl_surface" in l and b".commit()" in l: first=n
            if first and (b"wl_buffer" in l and b".release" in l or b"wl_callback" in l and b".done" in l): pres=n; break
            if n>9000: break
    finally:
        time.sleep(.15)
        try: os.killpg(p.pid,signal.SIGTERM)
        except ProcessLookupError: pass
        p.stderr.close(); p.wait(); open(G+"min_freq","w").write(LOW)
    return conn or 0,first or 0,pres or 0
if __name__=="__main__":
    n,app,cs=int(sys.argv[1]),sys.argv[2],sys.argv[3:]; R={c:[] for c in cs}
    if subprocess.run(["pgrep","-f","(^|/)"+APPS[app][0]+"( |$)"],stdout=subprocess.DEVNULL).returncode==0: sys.exit(app+" runs already")
    run(APPS[app],"base")
    for i in range(n):
        for c in cs[i%len(cs):]+cs[:i%len(cs)]: time.sleep(float(os.environ.get("GAP",1.7))); R[c].append(run(APPS[app],c))
    for c in cs: print(f"{app:7}{c:24}"," ".join(f"{k} {st.median(x[i] for x in R[c]):4.0f}" for i,k in enumerate(("connect","commit","shown"))),"| shown",[round(x[2]) for x in R[c]])
