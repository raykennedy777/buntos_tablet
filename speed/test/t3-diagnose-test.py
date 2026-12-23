# Test of measure/t3-diagnose.py without a tablet: a false bunt-comp with threads that come and go, a false T3 Code with
# a small DevTools server, a false sysfs. Checks that each thread gets its CPUs back. Needs 2 CPUs, takes about a minute.
import sys,os,time,json,struct,signal,socket,threading,subprocess,tempfile
ME=os.path.abspath(__file__); TOOL=os.path.dirname(ME)+"/../measure/t3-diagnose.py"
def churn(name=None):
    if name: open("/proc/self/comm","w").write(name)
    while True: threading.Thread(target=time.sleep,args=(.5,)).start(); subprocess.Popen(["sleep","1"]); time.sleep(.05)
def one(s,crash,count):
    b=b""; port=s.getsockname()[1]
    while b"\r\n\r\n" not in b: b+=s.recv(4096)
    u=f"ws://127.0.0.1:{port}/x"
    if b"Upgrade" not in b:
        d=json.dumps([{"type":"page","webSocketDebuggerUrl":u}] if b"/json/list" in b else {"webSocketDebuggerUrl":u}).encode()
        s.sendall(b"HTTP/1.0 200 OK\r\nContent-Length: %d\r\n\r\n"%len(d)+d); s.close(); return
    s.sendall(b"HTTP/1.1 101 x\r\n\r\n"); f=s.makefile("rb")
    while h:=f.read(2):
        n=h[1]&127; n=struct.unpack(">H",f.read(2))[0] if n==126 else n; k=f.read(4); m=json.loads(bytes(x^k[i%4] for i,x in enumerate(f.read(n))))
        e=m["params"].get("expression",""); v=None
        if "s.stop=1" in e:
            count[0]+=1
            if count[0]==crash: s.shutdown(2); return
            v=json.dumps({"m":[5,20],"r":[0,8,16,24,32],"ev":[[90,9]],"long":[],"n":1,"u":""})
        elif "getBoundingClientRect" in e: v=[9,9]
        elif "visibilityState" in e: v="visible"
        elif "scrollTop" in e: v=[100,9.5]
        elif "requestAnimationFrame(()" in e: v=1
        r={"result":{"value":v}}
        if m["method"]=="SystemInfo.getInfo": r={"gpu":{"featureStatus":{"gpu_compositing":"enabled","rasterization":"disabled_software"},"auxAttributes":{"glRenderer":"Mock"}}}
        if m["method"]=="Browser.getVersion": r={"product":"Mock/1"}
        d=json.dumps({"id":m["id"],"result":r}).encode(); s.sendall(b"\x81"+(bytes([len(d)]) if len(d)<126 else b"\xfe"+struct.pack(">H",len(d)))+d)
def server(port,crash):
    subprocess.Popen([sys.executable,ME,"churn","--type=renderer"]); q=socket.create_server(("127.0.0.1",port)); count=[0]
    while True: threading.Thread(target=one,args=(q.accept()[0],crash,count),daemon=True).start()
def main():
    allow=os.sched_getaffinity(0); big={max(allow)}; T=tempfile.mkdtemp(prefix="t3dtest-"); port=19333; mock=None; os.mkdir(T+"/tmp")
    for n,c,k in ((0,min(allow),300),(1,max(allow),1000)):
        d=f"{T}/sys/devices/system/cpu"; os.makedirs(f"{d}/cpufreq/policy{n}"); os.makedirs(f"{d}/cpu{c}",exist_ok=True)
        open(f"{d}/cpufreq/policy{n}/related_cpus","w").write(str(c)); open(f"{d}/cpu{c}/cpu_capacity","w").write(str(k))
    open(T+"/second","w").write(f"exec '{sys.executable}' '{ME}' server $2 0 t3code --remote-debugging-port=$2\n")
    comp=subprocess.Popen([sys.executable,ME,"churn"]+["bunt-comp"]); time.sleep(.5)
    # one thread that had its own CPU before
    odd=[int(t) for t in os.listdir(f"/proc/{comp.pid}/task")][0]
    def env(**k): return {**os.environ,"SYS":T+"/sys","COMP":str(comp.pid),"CDP_PORT":str(port),"RUNS":"2","FRAME_RUNS":"1","TMPDIR":T+"/tmp","T3_SECOND":T+"/second","WAYLAND_DISPLAY":"x",**k}
    def run(*a,**k): return subprocess.Popen([sys.executable,TOOL,*a],env=env(**k),stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
    def masks():
        r={}
        for p in filter(str.isdigit,os.listdir("/proc")):
            try:
                if os.stat("/proc/"+p).st_uid==os.getuid():
                    for t in os.listdir(f"/proc/{p}/task"): r[int(t)]=os.sched_getaffinity(int(t))
            except OSError: pass
        return r
    def check(name,ok,out=""):
        print("ok  " if ok else "FAIL",name,flush=True)
        if not ok: print(out); raise SystemExit(1)
    old={t for t,m in masks().items() if m==big}
    def back(name,out=""): check(name+": all threads back",not [t for t,m in masks().items() if m==big and t not in old],out)
    def fake(crash=0):
        nonlocal mock
        if mock: end(mock)
        mock=subprocess.Popen([sys.executable,ME,"server",str(port),str(crash),"t3code",f"--remote-debugging-port={port}"]); time.sleep(.7)
    def end(p):
        for c in subprocess.run(["pgrep","-P",str(p.pid),"-f","churn"],capture_output=True,text=True).stdout.split(): os.kill(int(c),9)
        p.kill(); p.wait()
    try:
        p=run(); o,e=p.communicate(timeout=120)
        check("full run",p.returncode==0 and all(x in o for x in ("rasterization: disabled_software","click to picture, ms","bunt-comp  ","t3 renderer","none refused")) and "skipped: " not in o.split("Chromium GPU")[1],o+e)
        back("full run"); check("the second T3 Code and its folder are gone",not os.listdir(T+"/tmp") and subprocess.run(["pgrep","-f",f"debugging-port={port}"],stdout=subprocess.DEVNULL).returncode)
        fake(3); p=run("visit","frames"); o,e=p.communicate(timeout=120)
        check("lost connection: next section runs","skipped: EOFError" in o and "t3 renderer" in o,o+e); back("lost connection")
        os.sched_setaffinity(odd,{min(allow)}); fake()
        for g in (signal.SIGINT,signal.SIGTERM,signal.SIGHUP):
            p=run("visit"); t=time.monotonic()+20
            while os.sched_getaffinity(odd)!=big and time.monotonic()<t: time.sleep(.002)
            check(f"{g.name}: was on the big core",os.sched_getaffinity(odd)==big); p.send_signal(g); o,e=p.communicate(timeout=20)
            check(f"{g.name}: ends with a summary",p.returncode==128+g and "stopped before the end" in o,o+e); back(g.name)
            check(f"{g.name}: its own CPU for the thread that had one",os.sched_getaffinity(odd)=={min(allow)}); check(f"{g.name}: a T3 Code that ran before stays",mock.poll() is None)
        end(mock); mock=None; os.mkdir(T+"/empty"); p=run(SYS=T+"/empty",BIG=str(max(allow)),COMP="",WAYLAND_DISPLAY="",XDG_RUNTIME_DIR=T+"/empty",PATH=T+"/empty"); o,e=p.communicate(timeout=60)
        check("nothing there: each part says why",p.returncode==0 and o.count("skipped")>=7 and "Traceback" not in o+e,o+e); print("all passed")
    finally:
        if mock: end(mock)
        comp.kill(); comp.wait(); subprocess.run(["rm","-r",T])
if __name__=="__main__":
    a=sys.argv[1:]
    if not a: main()
    elif a[0]=="churn": churn(a[1] if a[1:] and a[1][0]!="-" else None)
    else: server(int(a[1]),int(a[2]))
