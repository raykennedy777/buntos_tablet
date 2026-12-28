# speed.py <port> <seconds of load>: frames that the map draws in each of 4 drags of 4 s, with GPU load and clock. No screen capture.
import sys,time,os,glob,re
from cdp import CDP
p=int(sys.argv[1]); c=CDP(p); c("Page.enable"); time.sleep(float(sys.argv[2])); c("Page.bringToFront")
c.hook="(()=>{const P=self.WebGL2RenderingContext&&WebGL2RenderingContext.prototype;if(P&&!self.__f){self.__f=[];const o=P.invalidateFramebuffer;P.invalidateFramebuffer=function(...a){self.__f.push(performance.timeOrigin+performance.now());return o.apply(this,a)}}})()"
c.sess=[]; c("Target.setAutoAttach",autoAttach=True,waitForDebuggerOnStart=False,flatten=True); c.js("1"); time.sleep(.5); c.js("1")
c.js("self.__r=[];(function r(){__r.push(performance.now());requestAnimationFrame(r)})()")
gp=[q for q in os.listdir("/proc") if q.isdigit() and b"type=gpu-process" in open(f"/proc/{q}/cmdline","rb").read() and f"prof-{p}" .encode() in open(f"/proc/{q}/cmdline","rb").read()][0]
def gpu():
    r={}
    for f in glob.glob(f"/proc/{gp}/fdinfo/*"):
        try: t=open(f).read()
        except OSError: continue
        i=re.search(r"drm-client-id:\s*(\d+)",t); e=re.search(r"drm-engine-\w+:\s*(\d+) ns",t)
        if i and e: r[i[1]]=int(e[1])
    return sum(r.values())/1e9
def cpu(): a=open(f"/proc/{gp}/stat").read().rsplit(")",1)[1].split(); return (int(a[11])+int(a[12]))/100
def fr(): return [t for q in c.sess for t in (c("Runtime.evaluate",sid=q[0],expression="(()=>{const x=self.__f||[];self.__f=[];return x})()",returnByValue=True).get("result",{}).get("value") or [])]
print(c.js("[...document.querySelectorAll('canvas')].map(x=>x.width+'x'+x.height).join()"),[l.split()[-1] for l in open(f"/proc/{gp}/maps") if "libgallium" in l][:1])
x,y=700,400
for d in range(4):
    fr(); c.js("__r=[]"); g,u,t=gpu(),cpu(),time.time(); clk=[]
    c("Input.dispatchMouseEvent",type="mousePressed",x=x,y=y,button="left",clickCount=1,buttons=1); k=0
    while time.time()-t<4:
        k+=1; s=time.time()-t; X=x+(300*abs((s%2)-1)-300 if d%2 else 300-300*abs((s%2)-1)); Y=y+50*abs((s%1)-.5)
        c.send("Input.dispatchMouseEvent",type="mouseMoved",x=X,y=Y,button="left",buttons=1); time.sleep(.008)
        if k%25==0: clk.append(int(open("/sys/class/devfreq/13000000.gpu/cur_freq").read())//10**6)
    w=time.time()-t; g,u=(gpu()-g)/w,(cpu()-u)/w; f=fr(); r=c.js("__r.length")
    c("Input.dispatchMouseEvent",type="mouseReleased",x=X,y=Y,button="left",buttons=0)
    q=sorted(b-a for a,b in zip(f,f[1:])) or [0]
    print(f"drag {d+1}: map {len(f)/w:.0f} fps, page {r/w:.0f} fps, frame gap median {q[len(q)//2]:.0f} p95 {q[int(len(q)*.95)]:.0f} max {q[-1]:.0f} ms, GPU {g*100:.0f} %, clock {sum(clk)//len(clk)} MHz, GPU process {u*100:.0f} % CPU"); time.sleep(1)
