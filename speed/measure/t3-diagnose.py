# One command for the open T3 Code and display questions in docs/issues/desktop.md. No root. 1.5 to 2 minutes.
# t3-diagnose.py [system] [display] [gpu] [visit] [frames]    no name = all; the summary goes to stdout, the progress to stderr
#   system   CPU clusters, clock limits, load, mount options of /
#   display  DMA and IOMMU of the overlays, "swiotlb buffer is full" in the kernel log (without the right to read it: skipped)
#   gpu      what Chromium draws with the GPU (SystemInfo.getInfo)
#   visit    time of the Settings page (t3-settings.py), all CPUs and big cores only in turn, RUNS=8 of each
#   frames   idle, spinner and scroll in both conditions, CPU time of each kind of process, FRAME_RUNS=2 of each
# Uses the second T3 Code of t3-second.sh on CDP_PORT=9333, or starts one with an empty home and ends it. The user's own
# T3 Code is not touched. Its window must stay visible, and nobody should use the tablet meanwhile. The clicks come
# through DevTools, so input-boost does not see them (BOOST_FIFO as in t3-settings.py changes that).
# "Big cores only" moves the threads of bunt-comp and of the second T3 Code, as taskset -ap does. They go back after each run
# and also after Ctrl-C, an error or SIGTERM. Only kill -9 prevents that; then: taskset -apc 0-7 $(pgrep -x bunt-comp)
# BIG=4-7 sets the big cores by hand, COMP=<pid> the compositor. SYS=<folder> and T3_SECOND=<script> are for the test.
import sys,os,re,glob,time,signal,atexit,socket,shutil,subprocess,tempfile,importlib,itertools,statistics as st
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
E=os.environ; SYS=E.get("SYS","/sys"); PORT=int(E.get("CDP_PORT",9333)); HERE=os.path.dirname(os.path.abspath(__file__))
OUT=[]
def say(*a): OUT.append(" ".join(str(x) for x in a))
def log(*a): print(*a,file=sys.stderr,flush=True)
def rd(p,d=None):
    try: return open(p).read().strip()
    except (OSError,UnicodeDecodeError): return d
def cpus(s): return {c for r in s.replace(","," ").split() for c in range(int(r.split("-")[0]),int(r.split("-")[-1])+1)}
def fmt(c):
    c=sorted(c); r=[]
    for x in c:
        if r and x==r[-1][1]+1: r[-1][1]=x
        else: r.append([x,x])
    return ",".join(str(a) if a==b else f"{a}-{b}" for a,b in r)
def med(v): v=[x for x in v if x is not None]; return st.median(v) if v else None
def num(v,f=".0f"): return "?" if v is None else format(v,f)

# --- processes and threads
def stat(p):
    # (parent, start time); the name in brackets can hold spaces
    s=rd(f"/proc/{p}/stat")
    if not s: return None
    f=s.rsplit(")",1)[1].split(); return int(f[1]),int(f[19])
def pids(): return [int(p[6:]) for p in glob.glob("/proc/[0-9]*")]
def mine(p):
    try: return os.stat(f"/proc/{p}").st_uid==os.getuid()
    except OSError: return False
def threads(p): return [int(t.rsplit("/",1)[1]) for t in glob.glob(f"/proc/{p}/task/[0-9]*")]
def cmd(p):
    try: return open(f"/proc/{p}/cmdline","rb").read().replace(b"\0",b" ").decode(errors="replace")
    except OSError: return ""
def comp():
    if E.get("COMP"): return int(E["COMP"])
    r=[p for p in pids() if rd(f"/proc/{p}/comm")=="bunt-comp"]; own=[p for p in r if mine(p)]
    if len(own)>1: log(f"{len(own)} bunt-comp run; using the oldest. COMP=<pid> selects another")
    return min(own or r,key=lambda p:(stat(p) or (0,0))[1],default=None)
def tree():
    # The process with our debug port and all below it. Sandboxed ones hide their environment, so go by the parent.
    par={p:s[0] for p in pids() if (s:=stat(p))}; me=os.getpid()
    r={p for p in par if p!=me and "t3code" in (c:=cmd(p)) and re.search(rf"--remote-debugging-port={PORT}\b",c)}
    while new:={p for p,q in par.items() if q in r and p not in r}: r|=new
    return r
def kind(p,c):
    if p==c: return "bunt-comp"
    m=re.search(r"--type=([\w-]+)",cmd(p)); return "t3 "+(m[1] if m else "main+server")
def usage(P):
    r={}
    for p,k in P.items():
        for t in threads(p):
            s=rd(f"/proc/{p}/task/{t}/schedstat")
            if s: r[k,t]=int(s.split()[0])/1e6
    return r
def used(a,b):
    r={}
    for (k,t),v in b.items(): r[k]=r.get(k,0)+v-a.get((k,t),0)
    return r

class Pin:
    """Keeps all threads of some processes on the big cores, and puts every thread back."""
    def __init__(s,big): s.big=frozenset(big); s.old={}; s.t0=None; s.bad={}
    def on(s,P):
        boot=float(rd("/proc/uptime").split()[0]); s.t0=int(boot*os.sysconf("SC_CLK_TCK"))-2; s.P=set(P); s.bad={}
        for _ in range(20):
            new=0
            for p in s.P:
                for t in threads(p):
                    k=(t,(stat(t) or (0,0))[1])
                    if k in s.old or k in s.bad: continue
                    try:
                        # remember first, then change
                        s.old[k]=os.sched_getaffinity(t); os.sched_setaffinity(t,s.big); new+=1
                    except ProcessLookupError: s.old.pop(k,None)
                    except OSError as e: s.old.pop(k,None); s.bad[k]=(p,e.strerror)
            if not new: break
        return len(s.old)
    def off(s):
        if not s.old: return
        # a signal waits until all threads are back
        got=[]; h={g:signal.signal(g,lambda g,_:got.append(g)) for g in (signal.SIGINT,signal.SIGTERM,signal.SIGHUP)}
        try:
            first=max(s.old.values(),key=len)
            for _ in range(50):
                n=0
                for (t,b),m in s.old.items():
                    x=stat(t)
                    if x and x[1]==b: n+=s.put(t,m)
                # threads and programs that started meanwhile got the big cores from their parent
                known={t for t,_ in s.old}
                for p in pids():
                    if not mine(p): continue
                    for t in threads(p):
                        x=stat(t)
                        if t not in known and x and x[1]>=s.t0: n+=s.put(t,first,True)
                if not n: break
            else: log("WARNING: some threads may still be on the big cores only; see the top of this file")
            s.old={}
        finally:
            for g,f in h.items(): signal.signal(g,f)
        if got: raise SystemExit(128+got[0])
    def put(s,t,m,new=False):
        try:
            c=os.sched_getaffinity(t)
            if c==m or (new and c!=s.big): return 0
            os.sched_setaffinity(t,m); return 1
        except OSError: return 0
PIN=None

# --- the second T3 Code
class Skip(Exception): pass
CHILD=None; HOMEDIR=None
def up():
    try: socket.create_connection(("127.0.0.1",PORT),1).close(); return True
    except OSError: return False
def client(browser=False):
    from cdp import CDP
    c=CDP(PORT,browser=browser); c.s.settimeout(20); return c
def start():
    global CHILD,HOMEDIR
    if up() or CHILD: return
    e=dict(E); run=e.setdefault("XDG_RUNTIME_DIR",f"/run/user/{os.getuid()}")
    if not e.get("WAYLAND_DISPLAY"):
        w=sorted(x for x in glob.glob(run+"/wayland-*") if not x.endswith(".lock"))
        if not w: raise Skip("no T3 Code on port %d and no desktop to start one in"%PORT)
        e["WAYLAND_DISPLAY"]=os.path.basename(w[0])
    log("starting a second T3 Code; its window closes by itself"); HOMEDIR=tempfile.mkdtemp(prefix="t3-diagnose-")
    CHILD=subprocess.Popen(["sh",E.get("T3_SECOND",HERE+"/t3-second.sh"),HOMEDIR,str(PORT)],env=e,stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,start_new_session=True)
def stop():
    global CHILD,HOMEDIR
    if CHILD:
        # the start time makes sure that a number was not given to another process
        P={p:s[1] for p in tree()|{CHILD.pid} if (s:=stat(p))}
        def left(): CHILD.poll(); return [p for p,b in P.items() if (stat(p) or (0,0))[1]==b]
        for g,wait in ((signal.SIGTERM,5),(signal.SIGKILL,2)):
            for p in left():
                try: os.kill(p,g)
                except OSError: pass
            t=time.monotonic()+wait
            while left() and time.monotonic()<t: time.sleep(.1)
        CHILD=None
    if HOMEDIR: shutil.rmtree(HOMEDIR,ignore_errors=True); HOMEDIR=None
def page():
    """A connection to the page, when it is ready for a test."""
    start(); T=importlib.import_module("t3-settings"); t=time.monotonic()+40; why="nothing answers on port %d"%PORT
    while time.monotonic()<t:
        if CHILD and CHILD.poll() is not None: raise Skip(f"the second T3 Code ended at once (status {CHILD.returncode})")
        if up():
            try:
                c=client(); why="the page has no Settings button (is it on another page?)"
                if T.pos(c,T.SET):
                    if c.js("document.visibilityState")!="visible": raise Skip("the window is hidden; it must be visible")
                    f=c.js("new Promise(d=>{setTimeout(()=>d(0),3000);requestAnimationFrame(()=>requestAnimationFrame(()=>d(1)))})")
                    if not f: raise Skip("the window draws no frames: is it covered, or the screen off?")
                    return T,c
                c.s.close()
            except (OSError,IndexError,EOFError,KeyError,ValueError) as e: why=f"DevTools: {type(e).__name__}"
        time.sleep(1)
    raise Skip(why)

# --- sections
def clusters():
    r=[]
    for p in sorted(glob.glob(SYS+"/devices/system/cpu/cpufreq/policy*"),key=lambda x:int(re.search(r"\d+$",x)[0])):
        c=cpus(rd(p+"/related_cpus","") or rd(p+"/affected_cpus",""))
        if c: r.append((os.path.basename(p),c,*(int(rd(f"{p}/{f}",0) or 0)//1000 for f in ("cpuinfo_max_freq","scaling_max_freq","scaling_min_freq")),int(rd(f"{SYS}/devices/system/cpu/cpu{min(c)}/cpu_capacity",0) or 0)))
    return r
def big():
    """The big cores, and where that comes from: all clusters except the one with the lowest capacity (then clock)."""
    if E.get("BIG"): b,why=cpus(E["BIG"]),"set by BIG"
    else:
        r=clusters(); key=lambda x:(x[5],x[2])
        if len(r)>1 and key(min(r,key=key))<key(max(r,key=key)):
            low=key(min(r,key=key)); b=set().union(*(x[1] for x in r if key(x)>low)); why="from cpufreq"
        else: b,why=cpus("4-7"),"default, cpufreq does not tell"
    on=os.sched_getaffinity(0)|cpus(rd(SYS+"/devices/system/cpu/online","") or "")
    if not b&on: raise Skip(f"CPUs {fmt(b)} are not there")
    return b&on,why
def s_system():
    r=clusters()
    for n,c,mx,cap,mn,k in r: say(f"  {n}: CPUs {fmt(c)}, {mx} MHz"+(f", capped at {cap}" if cap<mx else "")+f", minimum {mn}, capacity {k or '?'}")
    if not r: say("  clusters: skipped, no cpufreq in sysfs")
    try: b,why=big(); say(f"  big cores: {fmt(b)} ({why})")
    except Skip as e: say("  big cores:",e)
    busy=sorted({n for p in pids() if (n:=rd(f"/proc/{p}/comm")) in ("cc1","cc1plus","rustc","cargo","clang","ld","lld","make","ninja","perf")})
    say("  load:"," ".join((rd("/proc/loadavg") or "?").split()[:3]),"  WARNING: "+", ".join(busy)+" run, so the times are not reliable" if busy else "")
    root=[l.split() for l in (rd("/proc/self/mounts") or "").splitlines() if l.split()[1]=="/"]
    say("  root file system:",f"{root[-1][2]} {root[-1][3]}" if root else "skipped, not in the mount table")

def swiotlb():
    """({device: (count, largest KB)}, dropped lines, source) from the kernel log, or None."""
    # the journal first: it goes back to the start, dmesg loses old lines
    for c in (["journalctl","-k","-b","-o","cat","--no-pager","-q"],["dmesg"]):
        try: r=subprocess.run(c,capture_output=True,text=True,errors="replace",timeout=20)
        except (OSError,subprocess.TimeoutExpired): continue
        if r.returncode or not r.stdout.strip(): continue
        d={}
        for n,z in re.findall(r"(\S+ \S+): swiotlb buffer is full \(sz: (\d+) bytes\)",r.stdout): a=d.get(n,(0,0)); d[n]=(a[0]+1,max(a[1],int(z)//1024))
        return d,sum(int(x) for x in re.findall(r"swiotlb\w*: (\d+) callbacks suppressed",r.stdout)),c[0]
def s_display():
    D=sorted({os.path.realpath(p) for g in ("devices/*ovl*","drivers/mediatek-disp-ovl/*ovl*") for p in glob.glob(f"{SYS}/bus/platform/{g}") if not re.search("ovlsys|mutex",p)})
    for p in D:
        g=os.path.join(p,"iommu_group"); m=rd(p+"/dma_mask") or rd(p+"/dma_mask_bits")
        s=f"group {os.path.basename(os.path.realpath(g))} ({rd(g+'/type','type ?')})" if os.path.exists(g) else "none"
        dt="yes" if os.path.exists(p+"/of_node/iommus") else "no" if os.path.exists(p+"/of_node") else "?"
        drv=os.path.basename(os.path.realpath(p+"/driver")) if os.path.exists(p+"/driver") else "none"
        say(f"  {os.path.basename(p)}: driver {drv}, IOMMU {s}, iommus in the device tree {dt}, dma_mask {m or 'not shown'}")
    if not D: say("  overlays: skipped, no *ovl* platform device in sysfs")
    elif not any(rd(p+"/dma_mask") or rd(p+"/dma_mask_bits") for p in D): say("  (the kernel shows no dma_mask for platform devices; the default is 32 bits)")
    r=swiotlb()
    if r is None: say("  swiotlb: skipped, no right to read the kernel log. By hand: sudo dmesg | grep -c 'swiotlb buffer is full'")
    else:
        d,drop,src=r; h=float(rd("/proc/uptime").split()[0])/3600
        for n,(c,z) in sorted(d.items(),key=lambda x:-x[1][0]): say(f"  swiotlb full: {n} {c} times ({c/h:.0f} per hour since the start), up to {z} KB")
        say(f"  swiotlb: {sum(c for c,_ in d.values())} lines in {src}, {drop} more dropped by the rate limit")
    u=[rd(f"{SYS}/kernel/debug/swiotlb/{f}") for f in ("io_tlb_used","io_tlb_used_hiwater","io_tlb_nslabs")]
    say("  swiotlb slots of 2 KB: "+(f"{u[0]} in use, {u[1] or '?'} at most, {u[2]} in total" if u[0] else "skipped, only root can read debugfs"))

def s_gpu():
    start(); t=time.monotonic()+40
    while not up():
        if CHILD and CHILD.poll() is not None: raise Skip(f"the second T3 Code ended at once (status {CHILD.returncode})")
        if time.monotonic()>t: raise Skip("nothing answers on port %d"%PORT)
        time.sleep(1)
    c=client(True); g=c.call("SystemInfo.getInfo")["gpu"]; v=c.call("Browser.getVersion").get("product","?"); a=g.get("auxAttributes",{}); f=g.get("featureStatus",{})
    say(f"  {v}, renderer: {a.get('glRenderer') or '?'} | {a.get('glVersion') or '?'}")
    first=[k for k in ("gpu_compositing","rasterization","video_decode") if k in f]
    for k in first: say(f"  {k}: {f[k]}")
    for v in sorted({f[k] for k in f if k not in first}): say(f"  {v}:",", ".join(sorted(k for k in f if f[k]==v and k not in first)))
    say("  (unavailable = blocklist or no driver, disabled = switch or setting, software = drawn by the CPU)")
    say("  decoders:",", ".join(sorted({x.get("profile","?") for x in g.get("videoDecoding",[])})) or "none")
    say("  driver workarounds:",", ".join(g.get("driverBugWorkarounds",[])) or "none")

def conditions():
    """The two conditions, with the compositor and the second T3 Code to pin."""
    b,_=big(); c=comp()
    if c is None: say("  bunt-comp: not found, so only T3 Code is measured and moved")
    elif not mine(c): say("  bunt-comp: belongs to another user, so it may stay on all CPUs")
    return b,c
def pinned(c): return tree()|({c} if c else set())
def report_pin(n,bad,c):
    say(f"  moved {n} threads"+(f"; refused for {len(bad)}: "+", ".join(sorted({kind(p,c)+' ('+e+')' for p,e in bad.values()})) if bad else ", none refused"))
def order(i): return (0,1) if i%2==0 else (1,0)
def cpubusy():
    # ms of work of the whole tablet on each CPU
    k=1000/os.sysconf("SC_CLK_TCK"); r={}
    for l in (rd("/proc/stat") or "").splitlines():
        if re.match(r"cpu\d",l): f=l.split(); r[int(f[0][3:])]=sum(int(f[i]) for i in (1,2,3,6,7))*k
    return r
def s_visit():
    global PIN
    b,comp_=conditions(); T,c=page(); n=int(E.get("RUNS",8)); R=[[],[]]; info=None; PIN=Pin(b)
    log(f"settings page, {2*n} visits"); T.one(c,settle=.7); T.home(c)
    for i in range(n):
        for k in order(i):
            try:
                if k: m=PIN.on(pinned(comp_)); info=(m,PIN.bad)
                time.sleep(.3); a=cpubusy(); d=T.one(c,settle=.7); z=cpubusy()
                w=[sum(z[x]-a.get(x,0) for x in z if (x in b)==q) for q in (False,True)]
                R[k].append((max([e[0] for e in d["ev"]],default=None),d["end"],d["drop"],*w)); T.home(c)
            finally: PIN.off()
    report_pin(*info,comp_)
    say(f"  {'median of '+str(n):26}{'all CPUs':>10}{'CPUs '+fmt(b):>10}  better with big cores")
    for j,(t,u) in enumerate((("click to picture","ms"),("click to last change","ms"),("dropped frames",""))):
        v=[[x[j] for x in r] for r in R]; q=[(x,y) for x,y in zip(*v) if None not in (x,y)]
        say(f"  {t+(', '+u if u else ''):26}{num(med(v[0])):>10}{num(med(v[1])):>10}  {sum(y<x for x,y in q)} of {len(q)}")
    for j,t in ((3,"work on small cores, ms"),(4,"work on big cores, ms")): say(f"  {t:26}{num(med([x[j] for x in R[0]])):>10}{num(med([x[j] for x in R[1]])):>10}  (whole tablet, one visit)")

SPIN="""(()=>{const d=document.createElement('div');d.id='zz';d.style.cssText='position:fixed;right:40px;bottom:40px;width:16px;height:16px;border:2px solid #888;border-top-color:#fff;border-radius:50%;z-index:99999';
 document.body.append(d);d.animate([{transform:'rotate(0)'},{transform:'rotate(360deg)'}],{duration:1000,iterations:1e9})})()"""
SCROLL="""new Promise(done=>{const e=[...document.querySelectorAll('*')].filter(x=>x.scrollHeight>x.clientHeight+200&&/auto|scroll/.test(getComputedStyle(x).overflowY)).sort((a,b)=>b.clientHeight-a.clientHeight)[0];
 if(!e)return done(null);const r=[],t0=performance.now();const f=()=>{const n=performance.now()-t0;r.push(n);e.scrollTop=(1-Math.cos(n/300))*(e.scrollHeight-e.clientHeight)/2;if(n<2000)requestAnimationFrame(f);else{e.scrollTop=0;
 const g=r.slice(1).map((x,i)=>x-r[i]).sort((a,b)=>a-b);done([(r.length-1)/2,g[Math.floor(g.length*.95)]])}};requestAnimationFrame(f)})"""
def s_frames():
    # the same three states as t3-frames.py, but each kind of process on its own
    global PIN
    b,comp_=conditions(); T,c=page(); n=int(E.get("FRAME_RUNS",2)); R=[[],[]]; info=None; PIN=Pin(b); before=swiotlb()
    log(f"frames, {2*n} runs"); c.js("location.hash='#/settings/general'"); time.sleep(2.5)
    def cost(f):
        P={p:kind(p,comp_) for p in pinned(comp_)}; a=usage(P); t=time.monotonic(); x=f(); t=time.monotonic()-t
        return {k:v/t for k,v in used(a,usage(P)).items()},x
    try:
        for i in range(n):
            for k in order(i):
                try:
                    if k: m=PIN.on(pinned(comp_)); info=(m,PIN.bad)
                    time.sleep(.3); idle,_=cost(lambda:time.sleep(2))
                    c.js(SPIN); time.sleep(.4); spin,_=cost(lambda:time.sleep(2)); c.js("document.getElementById('zz').remove()"); time.sleep(.5)
                    scroll,x=cost(lambda:c.js(SCROLL)); R[k].append((idle,spin,scroll,x)); time.sleep(.3)
                finally: PIN.off()
    finally:
        try: c.js("(()=>{const e=document.getElementById('zz');if(e)e.remove();history.back()})()")
        except Exception: pass
    report_pin(*info,comp_)
    say("  CPU time, ms per second, median of",n); say(f"  {'':22}"+"".join(f"{s:>18}" for s in ("idle","spinner","scroll"))); say(f"  {'':22}"+f"{'all / big':>18}"*3)
    K=sorted({k for r in R for x in r for y in x[:3] for k in y}); K=[k for k in K if max(y.get(k,0) for r in R for x in r for y in x[:3])>=.5]
    for t,f in [(k,lambda y,k=k:y.get(k,0)) for k in K]+[("total",lambda y:sum(y.values()))]:
        say(f"  {t:22}"+"".join(f"{num(med([f(x[j]) for x in R[0]]))+' / '+num(med([f(x[j]) for x in R[1]])):>18}" for j in range(3)))
    if all(x[3] for r in R for x in r):
        q=[[med([x[3][j] for x in r]) for j in (0,1)] for r in R]
        say(f"  scroll: all CPUs {q[0][0]:.0f} frames/s, 95% of the gaps below {q[0][1]:.1f} ms; big cores {q[1][0]:.0f} frames/s, {q[1][1]:.1f} ms")
    else: say("  scroll: skipped, the settings page has nothing to scroll")
    after=swiotlb()
    if before and after: say("  new 'swiotlb buffer is full' lines during this test:",sum(x for x,_ in after[0].values())+after[1]-sum(x for x,_ in before[0].values())-before[1])

ALL={"system":("System",s_system),"display":("Display",s_display),"gpu":("Chromium GPU status",s_gpu),"visit":("Settings page, all CPUs / big cores",s_visit),"frames":("CPU time by process",s_frames)}
def clean():
    try:
        if PIN: PIN.off()
    except SystemExit: pass
    finally: stop()
def main():
    want=sys.argv[1:] or list(ALL)
    if set(want)-set(ALL):
        print(*itertools.takewhile(lambda l:l[0]=="#",open(__file__)),sep="",end="")
        return 1
    def end(g,_): raise SystemExit(128+g)
    for g in (signal.SIGTERM,signal.SIGHUP): signal.signal(g,end)
    atexit.register(clean); t=time.monotonic(); say("t3-diagnose",time.strftime("%Y-%m-%d %H:%M"),"kernel",os.uname().release); r=0
    try:
        for k in ALL:
            if k not in want: continue
            log(f"[{time.monotonic()-t:3.0f} s] {k}"); say(""); say(ALL[k][0])
            try: ALL[k][1]()
            except Skip as e: say("  skipped:",e)
            except TimeoutError: say("  skipped: the page did not answer in 20 s (window covered or screen off?)")
            except Exception as e: say(f"  skipped: {type(e).__name__}: {e}")
    except (KeyboardInterrupt,SystemExit) as e: say("  stopped before the end"); r=130 if isinstance(e,KeyboardInterrupt) else e.code
    finally: clean()
    say(""); say(f"took {time.monotonic()-t:.0f} s"); print("\n".join(OUT),flush=True); return r
if __name__=="__main__": sys.exit(main())
