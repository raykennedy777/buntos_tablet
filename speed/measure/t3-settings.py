# Time of the Settings page in the second T3 Code (t3-second.sh): from the click to the first
# painted frame, to the last DOM change, and frames that came late.
# t3-settings.py <runs>, CDP_PORT=<port>   BOOST_FIFO=<fifo of key.py> moves the pointer first, and presses a key with each click.
import sys,os,json,time,statistics as st
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from cdp import CDP
P=int(os.environ.get("CDP_PORT",9333))
F=os.environ.get("BOOST_FIFO"); BACK=os.environ.get("BACK","[aria-label='Go back']")
ARM="""(()=>{const s=window.__s={t0:0,mut:[],raf:[],ev:[],long:[]};
 addEventListener('click',e=>{if(!s.t0)s.t0=e.timeStamp},{capture:true,once:true});
 s.mo=new MutationObserver(m=>s.mut.push(performance.now()));s.mo.observe(document,{subtree:true,childList:true,attributes:true,characterData:true});
 s.po=new PerformanceObserver(l=>{for(const e of l.getEntries())(e.entryType=='event'?s.ev:s.long).push([e.name,e.startTime,e.duration,e.processingEnd-e.startTime])});
 s.po.observe({type:'event',durationThreshold:16});s.po2=new PerformanceObserver(l=>{for(const e of l.getEntries())s.long.push([e.startTime,e.duration])});s.po2.observe({type:'long-animation-frame'});
 const f=t=>{s.raf.push(performance.now());if(!s.stop)requestAnimationFrame(f)};requestAnimationFrame(f)})()"""
OUT="""(()=>{const s=window.__s;s.stop=1;s.mo.disconnect();s.po.disconnect();s.po2.disconnect();const z=s.t0;
 const m=s.mut.filter(t=>t>=z).map(t=>t-z),r=s.raf.filter(t=>t>=z-50).map(t=>t-z);
 return JSON.stringify({m,r,ev:s.ev.filter(e=>e[0]=='click').map(e=>[e[2],e[3]]),long:s.long.filter(e=>e[0]>=z-20).map(e=>[e[0]-z,e[1]]),n:document.querySelectorAll('*').length,u:location.href})})()"""
def pos(c,sel):
    return c.js("(()=>{const b=%s;if(!b)return null;const r=b.getBoundingClientRect();return [r.x+r.width/2,r.y+r.height/2]})()"%sel)
SET="[...document.querySelectorAll('button,a')].find(b=>(b.getAttribute('aria-label')||b.innerText||'').trim()=='Settings')"
def click(c,p,boost=False):
    if boost and F: open(F,"w").write("m 500\nk\n"); time.sleep(.53)
    c.call("Input.dispatchMouseEvent",type="mouseMoved",x=p[0],y=p[1]); time.sleep(.05 if not boost else 0)
    for t in("mousePressed","mouseReleased"): c.call("Input.dispatchMouseEvent",type=t,x=p[0],y=p[1],button="left",clickCount=1)
def one(c,sel=SET,settle=1.3):
    p=pos(c,sel); c.js(ARM); time.sleep(.3); click(c,p,True); time.sleep(settle)
    d=json.loads(c.js(OUT)); g=[(b-a,a) for a,b in zip(d["r"],d["r"][1:])]; d["gap"]=max(g)
    end=[x for x in d["m"]]; k=0
    # finished = last DOM change before 400 ms of quiet
    for x in end:
        if x-k>400: break
        k=x
    d["end"]=k; per=st.median([x for x,_ in g]); d["per"]=per
    d["drop"]=sum(round(x/per)-1 for x,a in g if a<k+50); return d
def home(c): c.js("history.back()"); time.sleep(.7)
def reload(c):
    c.call("Page.reload"); time.sleep(3)
if __name__=="__main__":
    c=CDP(P); R={"cold":[],"warm":[]}
    for i in range(int(sys.argv[1])):
        reload(c)
        for k in("cold","warm"):
            d=one(c); R[k].append(d); u=d["u"]
            print(k,f"click→paint {max([e[0] for e in d['ev']] or [0]):.0f}  handler {max([e[1] for e in d['ev']] or [0]):.0f}  finished {d['end']:.0f}  longest gap {d['gap'][0]:.0f} at {d['gap'][1]:.0f}  dropped {d['drop']}  period {d['per']:.1f}  nodes {d['n']} {u}",[(round(a),round(b)) for a,b in d["long"]],flush=True)
            home(c)
    for k,v in R.items():
        print(k,"median paint",round(st.median(max([e[0] for e in d['ev']] or [0]) for d in v)),"finished",round(st.median(d["end"] for d in v)),"dropped",st.median(d["drop"] for d in v))
