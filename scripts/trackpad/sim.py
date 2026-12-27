# The compositor on the gestures of libinput: python3 sim.py <gestures.log> <first> <lift>
import re,sys
f,first,lift=sys.argv[1],float(sys.argv[2]),float(sys.argv[3]); n=ok=0; sw=None
for l in open(f):
    m=re.search(r'GESTURE_SWIPE_(\w+)\s+\d*\s*\+([\d.]+)s\s+3(?:\s+(-?[\d.]+)/\s*(-?[\d.]+))?',l)
    if not m: continue
    k,t=m[1],float(m[2])
    if k=='BEGIN': sw=dict(t=t,y=0,trail=[],at=0,on=False)
    elif k=='UPDATE' and sw:
        sw['y']-=float(m[4])
        if sw['y']>=first:
            if not sw['on']: sw['on']=True; sw['trail']=[(t,0)]
            sw['at']=(sw['y']-first)/lift; sw['trail'].append((t,sw['at']))
    elif k=='END' and sw:
        n+=1; tr=[p for p in sw['trail'] if t-p[0]<=.08]; v=(tr[-1][1]-tr[0][1])/max(t-tr[0][0],.001) if tr else 0
        o=sw['at']+.15*v>.35; ok+=o; print(f"{sw["t"]:6.2f} sum={sw["at"]+.15*v:.2f} way={sw['y']:4.0f} at={sw['at']:.2f} speed={v:.1f} {'opens' if o else 'FAILS'+('' if sw['on'] else ' (does not count)')}")
print(ok,"of",n)
