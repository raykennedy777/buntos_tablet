# Frame rate and cost of the second T3 Code (t3-second.sh) in three states: idle, a small spinner, a scroll of the settings page.
# t3-frames.py <runs> <pid of bunt-comp>    CPU: ms per second, compositor and the second T3 Code together
import sys,os,time,glob,statistics as st
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from cdp import CDP
import importlib; T=importlib.import_module("t3-settings")
c=CDP(T.P); comp=sys.argv[2]
def tree():
    r=[comp]
    for p in glob.glob("/proc/[0-9]*"):
        try:
            if b"T3CODE_PORT=3999" in open(p+"/environ","rb").read() and b"t3code" in open(p+"/cmdline","rb").read(): r.append(p[6:])
        except OSError: pass
    return r
def cpu(P):
    t=0
    for p in P:
        for f in glob.glob(f"/proc/{p}/task/*/schedstat"):
            try: t+=int(open(f).read().split()[0])
            except OSError: pass
    return t/1e6
P=tree()
def span(s):
    a=cpu(P); t=time.monotonic(); time.sleep(s); return (cpu(P)-a)/(time.monotonic()-t)
c.js("location.hash='#/settings/general'"); time.sleep(2.5)
SCROLL="""new Promise(done=>{const e=[...document.querySelectorAll('*')].filter(x=>x.scrollHeight>x.clientHeight+200&&/auto|scroll/.test(getComputedStyle(x).overflowY)).sort((a,b)=>b.clientHeight-a.clientHeight)[0];
 if(!e)return done([0,0]);const r=[];const t0=performance.now();const f=()=>{const n=performance.now()-t0;r.push(n);e.scrollTop=(1-Math.cos(n/300))*(e.scrollHeight-e.clientHeight)/2;if(n<2000)requestAnimationFrame(f);else{e.scrollTop=0;const g=r.slice(1).map((x,i)=>x-r[i]).sort((a,b)=>a-b);done([(r.length-1)/2,g[Math.floor(g.length*.95)]])}};requestAnimationFrame(f)})"""
R=[]
for i in range(int(sys.argv[1])):
    idle=span(2)
    c.js("(()=>{const d=document.createElement('div');d.id='zz';d.style.cssText='position:fixed;right:40px;bottom:40px;width:16px;height:16px;border:2px solid #888;border-top-color:#fff;border-radius:50%;z-index:99999';document.body.append(d);d.animate([{transform:'rotate(0)'},{transform:'rotate(360deg)'}],{duration:1000,iterations:1e9})})()"); time.sleep(.4)
    spin=span(2); c.js("document.getElementById('zz').remove()"); time.sleep(.6)
    a=cpu(P); r=c.call("Runtime.evaluate",expression=SCROLL,awaitPromise=True,returnByValue=True); r=r.get("result",r).get("value") or r; s=(cpu(P)-a)/2
    R.append((idle,spin,r[0],r[1],s)); time.sleep(.6)
q=[st.median(x[i] for x in R) for i in range(5)]
print(f"idle {q[0]:.0f} ms/s   spinner {q[1]:.0f} ms/s   scroll {q[2]:.0f} frames/s, 95% {q[3]:.1f} ms, {q[4]:.0f} ms/s  ",[tuple(round(v) for v in x) for x in R])
