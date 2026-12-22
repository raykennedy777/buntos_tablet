# Drag the corner of a window with the virtual mouse (key.py) and report how smoothly the app follows.
# resize.py <runs> <app of start.py> <condition>...    conditions as in start.py (base, key, gpuN, VAR=x)
#   late   drag for 3.4 s and count only what comes 1.8 s after the press, when input-boost has ended
#   cpuN, gpuN   with late: from then on a GPU minimum clock, or a CPU minimum clock of N MHz (big cores) and 1800 MHz (small cores)
import os,re,subprocess,sys,time,signal,threading,statistics as st
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import start
def cmd(s): open(start.FIFO,"w").write(s+"\n")
class App:
    def __init__(s,argv,env):
        s.L=[]; s.p=subprocess.Popen(argv,env=dict(os.environ,WAYLAND_DEBUG="client",**env),stderr=subprocess.PIPE,stdout=subprocess.DEVNULL,start_new_session=True)
        threading.Thread(target=s.read,daemon=True).start()
    def read(s):
        for l in s.p.stderr:
            m=re.match(rb"\[(\d+):(\d+):([\d.]+)\] (.*)",l)
            if m: s.L.append(((int(m[1])*3600+int(m[2])*60+float(m[3]))*1000,re.sub(r"^\{.*?\} +","",m[4].decode(errors="replace").strip())))
    def last(s,pat):
        for t,l in reversed(s.L):
            m=re.search(pat,l)
            if m: return m
    def surface(s): return s.last(r"get_xdg_surface\(new id xdg_surface#\d+, wl_surface#(\d+)\)")
    def inside(s):
        for t,l in reversed(s.L):
            if re.search(r"wl_pointer#\d+\.leave",l): return None
            m=re.search(r"wl_pointer#\d+\.(?:enter\(\d+, wl_surface#\d+, |motion\(\d+, )(-?[\d.]+), (-?[\d.]+)\)",l)
            if m: return float(m[1]),float(m[2])
    def geo(s): return [int(x) for x in s.last(r"set_window_geometry\((-?\d+), (-?\d+), (\d+), (\d+)\)").groups()]
    def close(s):
        try: os.killpg(s.p.pid,signal.SIGTERM)
        except ProcessLookupError: pass
        s.p.wait()
def find(a):
    for i in range(12): cmd("r -300 -300"); time.sleep(.01)
    time.sleep(.1)
    for i in range(400):
        cmd("r 9 6"); time.sleep(.012)
        if a.inside(): break
    else: raise SystemExit("the pointer did not find the window")
def steer(a,off=2):
    for i in range(500):
        p=a.inside()
        if not p: raise SystemExit("the pointer left the window")
        x,y,w,h=a.geo(); d=(x+w+off-p[0],y+h+off-p[1])
        if max(map(abs,d))<1.5: return
        c=lambda v:int(max(-12,min(12,v))) or (1 if v>.7 else -1 if v<-.7 else 0)
        cmd(f"r {c(d[0])} {c(d[1])}"); time.sleep(.02)
    raise SystemExit("steering failed")
def drag(app,cond):
    c=cond.split("+"); env={k:v for k,v in (x.split("=",1) for x in c if "=" in x)}
    a=App(start.APPS[app],env)
    try:
        time.sleep(1.2); find(a); steer(a); time.sleep(1.7)
        ms=3400 if "late" in c else 1400
        cpu=next((" "+x[3:]+"000" for x in c if x.startswith("cpu")),""); gpu=next((int(x[3:])*10**6 for x in c if x.startswith("gpu")),0)
        if gpu: threading.Timer(1.75,lambda:open(start.G+"min_freq","w").write(str(gpu))).start()
        n0=len(a.L); cmd(f"d -300 -200 {ms}{cpu}"); time.sleep(ms/1000+.45)
        L=a.L[n0:]; press=next(t for t,l in L if ".button(" in l or "resize(" in l); cut=press+(1800 if "late" in c else 100)
        conf={}; F=[]; now=None; geo=None; att=False; done=[]
        for t,l in L:
            m=re.search(r"xdg_toplevel#\d+\.configure\((\d+), (\d+)",l)
            if m and int(m[1]): now=(int(m[1]),int(m[2])); conf[now]=t
            m=re.search(r"set_window_geometry\(-?\d+, -?\d+, (\d+), (\d+)\)",l)
            if m: geo=(int(m[1]),int(m[2]))
            if "-> wl_surface#" in l and ".attach(wl_buffer" in l: att=True
            if att and "-> wl_surface#" in l and ".commit()" in l:
                att=False; F.append((t,geo,now))
        G=[f for f in F if f[0]>=cut]; iv=[b[0]-a_[0] for a_,b in zip(G,G[1:]) if b[1]!=a_[1]]
        lag=[abs(f[1][0]-f[2][0]) for f in G if f[1] and f[2]]; age=[f[0]-conf[f[1]] for f in G if f[1] in conf]
        return len(set(f[1] for f in G))/((G[-1][0]-G[0][0])/1000),st.median(iv),sorted(iv)[int(len(iv)*.95)],max(iv),st.median(age),st.median(lag)
    finally:
        open(start.G+"min_freq","w").write(start.LOW); a.close()
if __name__=="__main__":
    n,app,cs=int(sys.argv[1]),sys.argv[2],sys.argv[3:]; R={c:[] for c in cs}
    for i in range(n):
        for c in cs[i%len(cs):]+cs[:i%len(cs)]: R[c].append(drag(app,c)); time.sleep(.3)
    for c in cs:
        q=[st.median(x[i] for x in R[c]) for i in range(6)]
        print(f"{app:7}{c:18} new sizes/s {q[0]:4.0f}  interval ms: median {q[1]:4.1f}  95% {q[2]:4.1f}  worst {q[3]:4.0f}   size→commit {q[4]:4.1f} ms  behind {q[5]:3.0f} px  ",[round(x[2]) for x in R[c]])
