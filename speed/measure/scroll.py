#!/usr/bin/env python3
# scroll.py <seconds> <pid of bunt-comp> [port]: scroll the settings page of a T3 Code with a debugging port. Prints frames per
# second, the gap that 95% stay below, and the CPU time of the compositor per frame.
import sys,re,time,glob,os
M=os.path.dirname(os.path.realpath(__file__)); sys.path.insert(0,M); from cdp import CDP
n=int(sys.argv[1]); P=sys.argv[2]
S=re.search(r'SCROLL="""(.*?)"""',open(M+"/t3-frames.py").read(),re.S)[1].replace("n<2000",f"n<{n*1000}").replace("(r.length-1)/2",f"(r.length-1)/{n}")
def cpu():
    r={}
    for f in glob.glob(f"/proc/{P}/task/*/schedstat"):
        t=f.split("/")[4]; r[t]=int(open(f).read().split()[0])/1e6
    return r
c=CDP(int(sys.argv[3]) if len(sys.argv)>3 else 9334); c.js("location.hash='#/settings/general'"); time.sleep(1.2)
a=cpu(); r=c.call("Runtime.evaluate",expression=S,awaitPromise=True,returnByValue=True); b=cpu()
v=r.get("result",r)["value"]; d=sum(b[t]-a.get(t,0) for t in b)
print(f"{v[0]:.0f} frames/s, 95% {v[1]:.1f} ms, bunt-comp {d/n:.0f} ms/s = {d/n/max(v[0],1):.2f} ms per frame",flush=True)
