# time from spawn to first wl_surface.commit after a buffer attach on an xdg toplevel (client view), and first frame-done
import subprocess,os,sys,time,re,signal,statistics
def run(cmd,env=None,timeout=15):
    e=dict(os.environ); e["WAYLAND_DEBUG"]="client"; e.update(env or {})
    F=os.environ.get("BOOST_FIFO")
    if F: open(F,"w").write("k\n")
    t0=time.monotonic(); p=subprocess.Popen(cmd,env=e,stderr=subprocess.PIPE,stdout=subprocess.DEVNULL,start_new_session=True)
    att=False; conn=first=pres=None
    try:
        for l in p.stderr:
            now=time.monotonic()-t0
            if conn is None and b"wl_" in l: conn=now
            if b"xdg_toplevel" in l: top=True
            if b".attach(wl_buffer" in l and b"nil" not in l: att=True
            if att and b".commit()" in l and first is None and b"wl_surface" in l: first=now
            if first and (b"wl_buffer" in l and b".release" in l or b"wl_callback" in l and b".done" in l): pres=now; break
            if now>timeout: break
    finally:
        try: os.killpg(p.pid,signal.SIGTERM)
        except ProcessLookupError: pass
        p.wait()
    return conn,first,pres
apps={"foot":["foot"],"nautilus":["dbus-run-session","nautilus","--new-window"],"text-editor":["dbus-run-session","gnome-text-editor","-s"]}
n=int(sys.argv[1]); which=sys.argv[2:] or list(apps)
for a in which:
    r=[]
    for i in range(n+1):
        time.sleep(0.8); x=run(apps[a])
        if i: r.append(x)
    f=lambda k:" ".join(f"{(x[k] or 0)*1000:.0f}" for x in r)
    print(f"{a:12} connect[{f(0)}] first-commit[{f(1)}] presented[{f(2)}] median={statistics.median([(x[2] or 9)*1000 for x in r]):.0f} ms",flush=True)
