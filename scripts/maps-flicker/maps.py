import sys,time,json,base64,os
from cdp import CDP
p,tag=int(sys.argv[1]),sys.argv[2]; os.makedirs(tag,exist_ok=True)
c=CDP(p); c("Page.enable"); time.sleep(12); c("Page.bringToFront")
print(c.js("(()=>{let g=document.createElement('canvas').getContext('webgl2');let e=g&&g.getExtension('WEBGL_debug_renderer_info');return location.href+' | '+document.title+' | '+(g?g.getParameter(e.UNMASKED_RENDERER_WEBGL):'no webgl')+' | canvases '+[...document.querySelectorAll('canvas')].map(x=>x.width+'x'+x.height)+' '+innerWidth+'x'+innerHeight+'x'+devicePixelRatio})()"))
c.shot(tag+"/start.png")
c("Page.startScreencast",format="jpeg",quality=60,maxWidth=900,maxHeight=600,everyNthFrame=1)
x,y=900,400; c("Input.dispatchMouseEvent",type="mousePressed",x=x,y=y,button="left",clickCount=1,buttons=1)
n=0;t0=time.time()
def drain():
    global n
    for e in c.ev:
        if e.get("method")=="Page.screencastFrame":
            open(f"{tag}/f{n:04}.jpg","wb").write(base64.b64decode(e["params"]["data"])); n+=1; c.send("Page.screencastFrameAck",sessionId=e["params"]["sessionId"])
    c.ev.clear()
for k in range(250):
    x+=(-4 if (k//60)%2==0 else 4); c("Input.dispatchMouseEvent",type="mouseMoved",x=x,y=y+(k%60),button="left",buttons=1); drain(); time.sleep(.01)
c("Input.dispatchMouseEvent",type="mouseReleased",x=x,y=y,button="left",buttons=0)
c("Runtime.evaluate",expression="1"); drain(); print(n,"frames",round(time.time()-t0,1),"s")
