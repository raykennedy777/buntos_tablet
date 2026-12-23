# wheel.py <speed/measure> <pid of bunt-comp> <seconds> <kind>...: root. A second T3 Code (t3-second.sh, port 9334) scrolls up and down.
# kind: js (the page scrolls itself), mouse (a wheel step every 25 ms, other direction every 0.4 s) or touch (a finger, the same way),
# plus +cpu (the CPU clocks that input-boost holds under a finger) and +gpu (its GPU clock). CDP events do not reach input-boost.
import sys,time,threading,os,glob
sys.path.insert(0,sys.argv[1]); from cdp import CDP
P=sys.argv[2]; n=float(sys.argv[3]); c=CDP(9334)
REC="""new Promise(d=>{let r=[],s=performance.now();const q=[...document.querySelectorAll('*')].filter(e=>e.scrollHeight>e.clientHeight+200&&/auto|scroll/.test(getComputedStyle(e).overflowY)).sort((a,b)=>b.clientHeight-a.clientHeight);const el=q[0]||document.scrollingElement;let y=0,p=el.scrollTop,ch=0;
 const f=t=>{r.push(t);if(el.scrollTop!=p){ch++;p=el.scrollTop}y=Math.max(y,p);if(t-s<%d)requestAnimationFrame(f);else{let g=r.slice(1).map((x,i)=>x-r[i]).sort((a,b)=>a-b);d([(r.length-1)/((r.at(-1)-r[0])/1000),g[Math.floor(g.length*.95)],g.at(-1),g.filter(x=>x>12.5).length,y,ch])}};requestAnimationFrame(f)})"""
def cpu():
    t=0
    for f in glob.glob(f"/proc/{P}/task/*/schedstat"): t+=int(open(f).read().split()[0])/1e6
    return t
c.js("location.hash='#/settings/general'"); time.sleep(1.5)
w,h=c.js("innerWidth"),c.js("innerHeight"); X,Y=w*.6,h*.6
CF="/sys/devices/system/cpu/cpufreq/policy%d/scaling_min_freq"; GF="/sys/class/devfreq/13000000.gpu/min_freq"
def floor(o):	# cpu: the clocks that input-boost holds under a finger. gpu: its GPU clock
    for q,lo,hi in (0,480000,1800000),(4,400000,2200000),(7,400000,2200000): open(CF%q,"w").write(str(hi if "cpu" in o else lo))
    open(GF,"w").write("800000000" if "gpu" in o else "265000000")
import atexit; atexit.register(floor,"")
bb=c.js("(()=>{const e=[...document.querySelectorAll('*')].filter(e=>e.scrollHeight>e.clientHeight+200&&/auto|scroll/.test(getComputedStyle(e).overflowY)).sort((a,b)=>b.clientHeight-a.clientHeight)[0];e.scrollTop=400;const r=e.getBoundingClientRect();return [r.x+r.width/2,r.y+r.height/2,e.scrollHeight-e.clientHeight]})()"); X,Y=bb[:2]; print("room to scroll",bb[2])
for kk in sys.argv[4:]:
    k,*o=kk.split("+"); floor(o); time.sleep(.3)
    c.js("window.__r="+REC%int(n*1000)+";0") ; a=cpu(); t0=time.monotonic(); i=0
    if k=="js": c.js("(()=>{const e=[...document.querySelectorAll('*')].filter(e=>e.scrollHeight>e.clientHeight+200&&/auto|scroll/.test(getComputedStyle(e).overflowY))[0];const s=performance.now();const f=t=>{e.scrollTop=300+300*Math.sin((t-s)/130);if(t-s<%d)requestAnimationFrame(f)};requestAnimationFrame(f)})();0"%int(n*1000))
    if k=="touch": c.call("Input.dispatchTouchEvent",type="touchStart",touchPoints=[{"x":X,"y":Y}])
    y=0
    while k!="js" and time.monotonic()-t0<n:
        d=1 if int((time.monotonic()-t0)/.4)%2==0 else -1
        if k=="mouse": c.call("Input.dispatchMouseEvent",type="mouseWheel",x=X,y=Y,deltaX=0,deltaY=d*100); time.sleep(.022)
        if k=="touch": y-=d*14; c.call("Input.dispatchTouchEvent",type="touchMove",touchPoints=[{"x":X,"y":Y+y*.9}]); time.sleep(.006)
    if k=="touch": c.call("Input.dispatchTouchEvent",type="touchEnd",touchPoints=[])
    r=c.call("Runtime.evaluate",expression="window.__r",awaitPromise=True,returnByValue=True); v=r.get("result",r)["value"]; b=cpu()
    print(f"{kk}: {v[0]:.0f} frames/s, 95% {v[1]:.1f} ms, longest {v[2]:.0f} ms, {v[3]} late, moved to {v[4]:.0f}, {v[5]} positions, bunt-comp {(b-a)/n/max(v[0],1):.2f} ms per frame",flush=True); time.sleep(.6)
