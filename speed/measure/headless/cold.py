#!/usr/bin/env python3
# Root. Start of an app from a cold and a warm file cache, on a hidden sway screen, with the clocks that input-boost gives.
# cold.py <runs> <app>[,<app>...] <condition>...      conditions: words joined with +
#   warm  nothing        cold  drop the clean file cache first (libraries that a running program maps stay in memory)
#   raN   read the list of files of the app first (made by a "learn" run), with N at the same time
# BUNT_SHELL=<file> tests another build of the shell.
#   ownbus  a new session bus for this run, so that the portal starts again, as at login
#   noboost  leave the clocks alone       X=Y  environment variable
# cold.py 1 <app> learn writes /run/cold-<app>.list. Prints the median time to the first picture (of the shell: its first surface), and MB read from the disk.
import os,pwd,re,shutil,signal,statistics as st,subprocess,sys,threading,time
U=pwd.getpwnam("ray"); RIG="/home/ray/buntos-build/speed"; RT="/run/user/%d"%U.pw_uid; T="/run/cold"
G="/sys/class/devfreq/13000000.gpu/min_freq"; C="/sys/devices/system/cpu/cpufreq/policy%d/scaling_min_freq"
BOOST={C%0:1800000,C%4:2800000,C%7:2800000,G:800000000}
APPS={"files":["nautilus","--new-window"],"editor":["gnome-text-editor","-s"],"foot":["foot"],"calc":["gnome-calculator"],"shell":[os.environ.get("BUNT_SHELL","bunt-shell")],"settings":["bunt-settings"],
 "firefox":["firefox-esr","--no-remote","--profile",T+"/ff","about:blank"],
 "chromium":["chromium","--user-data-dir="+T+"/cr","--no-first-run","--ozone-platform=wayland","about:blank"],
 "t3code":["/opt/T3 Code (Nightly)/t3code","--ozone-platform=wayland","--password-store=basic"]}
BUS={}
def demote(): os.setsid(); os.initgroups("ray",U.pw_gid); os.setgid(U.pw_gid); os.setuid(U.pw_uid)
def put(f,v):
    try: open(f,"w").write(str(v))
    except OSError as e: print(f,e)
def disk(): return int(open("/sys/block/sdc/stat").read().split()[2])*512/1e6
def base():
    return dict(HOME=T+"/home",USER="ray",PATH="/usr/local/bin:/usr/bin:/bin",XDG_RUNTIME_DIR=RT,LANG="en_US.UTF-8",GSK_RENDERER="gl",XDG_CURRENT_DESKTOP="buntOS:GNOME",XDG_SESSION_TYPE="wayland",
     XCURSOR_THEME="Adwaita",XCURSOR_SIZE="24",MOZ_ENABLE_WAYLAND="1",DBUS_SYSTEM_BUS_ADDRESS="unix:path=/nonexistent",
     T3CODE_HOME=T+"/home/.t3",T3CODE_PORT="3999",T3CODE_TELEMETRY_ENABLED="false",T3CODE_DISABLE_AUTO_UPDATE="1")
def ra(lst,n):
    def w(fs):
        for f in fs:
            try:
                d=os.open(f,os.O_RDONLY); os.posix_fadvise(d,0,0,os.POSIX_FADV_WILLNEED); os.close(d)
            except OSError: pass
    ts=[threading.Thread(target=w,args=(lst[i::n],)) for i in range(n)]
    for t in ts: t.start()
def run(app,cond,disp):
    c=cond.split("+"); e=base(); e.update(BUS); e.update(WAYLAND_DISPLAY=disp,WAYLAND_DEBUG="client"); e.update(x.split("=",1) for x in c if "=" in x)
    if "cold" in c: os.sync(); put("/proc/sys/vm/drop_caches",3); time.sleep(.3)
    own=bus(disp) if "ownbus" in c else None
    if own: e["DBUS_SESSION_BUS_ADDRESS"]=own[1]
    old={f:open(f).read().strip() for f in BOOST}
    if "noboost" not in c: [put(f,v) for f,v in BOOST.items()]
    d0=disk(); t0=time.monotonic()
    for x in c:
        if re.fullmatch(r"ra\d+",x): ra(open(f"/run/cold-{app}.list").read().split("\n")[:-1],int(x[2:]))
    p=subprocess.Popen(APPS[app],env=e,stderr=subprocess.PIPE,stdout=subprocess.DEVNULL,preexec_fn=demote)
    att=False; ms=None; killer=threading.Timer(20,lambda:os.killpg(p.pid,9)); killer.start()
    for l in p.stderr:
        if b".attach(wl_buffer" in l and b"nil" not in l: att=True
        if att and b"wl_surface" in l and b".commit()" in l: ms=(time.monotonic()-t0)*1000; break
    d1=disk()
    if "learn" in c: time.sleep(2); learn(app,p.pid)
    threading.Thread(target=lambda:[0 for _ in p.stderr],daemon=True).start()
    time.sleep(.2); [put(f,v) for f,v in old.items()]
    os.killpg(p.pid,15); killer.cancel()
    try: p.wait(4)
    except subprocess.TimeoutExpired: os.killpg(p.pid,9); p.wait()
    if own: own[0].terminate(); own[0].wait()
    time.sleep(.5); return ms or 0,d1-d0
def bus(disp):
    b=subprocess.Popen(["dbus-daemon","--session","--nofork","--print-address"],env=dict(base(),WAYLAND_DISPLAY=disp),stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,preexec_fn=demote)
    return b,b.stdout.readline().decode().strip()
def learn(app,pid):
    kids=[pid]; fs=set()
    for q in kids:
        for t in os.listdir(f"/proc/{q}/task"):
            try: kids+=map(int,open(f"/proc/{q}/task/{t}/children").read().split())
            except OSError: pass
        try: fs|={l.split(None,5)[5].strip() for l in open(f"/proc/{q}/maps") if " /" in l}
        except OSError: pass
    fs=sorted(f for f in fs if f.startswith(("/usr","/opt","/home")) and os.path.isfile(f)); open(f"/run/cold-{app}.list","w").write("".join(f+"\n" for f in fs)); print(app,len(fs),"files",round(sum(map(os.path.getsize,fs))/1e6),"MB")
if __name__=="__main__":
    n,apps,conds=int(sys.argv[1]),sys.argv[2].split(","),sys.argv[3:]
    shutil.rmtree(T,ignore_errors=True); os.makedirs(T+"/home/.config"); os.makedirs(T+"/home/.cache")
    for d in ("mesa_shader_cache","fontconfig"): subprocess.run(["cp","-r",f"/home/ray/.cache/{d}",T+"/home/.cache/"])
    for d in ("dconf","gtk-4.0","buntos"): subprocess.run(["cp","-r",f"/home/ray/.config/{d}",T+"/home/.config/"],stderr=subprocess.DEVNULL)
    subprocess.run(["chown","-R","ray:",T]); had=set(os.listdir(RT))
    sway=subprocess.Popen([RIG+"/sway.sh"],env=dict(base(),HOME="/home/ray"),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,preexec_fn=demote)
    main=None
    try:
        for _ in range(100):
            time.sleep(.1); new=[x for x in set(os.listdir(RT))-had if re.fullmatch(r"wayland-\d+",x)]
            if new: break
        if not new: sys.exit("the hidden sway did not start")
        disp=new[0]
        # one session bus for all runs, as in a real session: the portal and accessibility services start once
        main,BUS["DBUS_SESSION_BUS_ADDRESS"]=bus(disp)
        for app in apps:
            for c in {"+".join(x for x in c.split("+") if "=" in x) or "warm" for c in conds}: run(app,c,disp)	# fills the shader cache
            R={c:[] for c in conds}
            for i in range(n):
                for c in conds[i%len(conds):]+conds[:i%len(conds)]: R[c].append(run(app,c,disp))
            for c in conds: print(f"{app:9}{c:14} {st.median(x[0] for x in R[c]):5.0f} ms  {st.median(x[1] for x in R[c]):4.0f} MB |",*[round(x[0]) for x in R[c]],flush=True)
    finally:
        main and main.terminate(); os.killpg(sway.pid,15); sway.wait(); shutil.rmtree(T,ignore_errors=True)
