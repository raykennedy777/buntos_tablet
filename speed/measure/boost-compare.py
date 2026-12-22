# Compare settings of input-boost, interleaved, on an app start or on T3 Code's Settings page.
# Needs: key.py running as root on /run/boost-key.fifo, SUDO_FILE with the password, input-boost.service stopped.
# boost-compare.py <runs> <editor|files|foot|t3> <name>=<input-boost arguments>...   an empty argument list is "no boost"
import sys,os,subprocess,time,statistics as st,importlib
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import start
n,what=int(sys.argv[1]),sys.argv[2]; V=[a.split("=",1) for a in sys.argv[3:]]; R={k:[] for k,_ in V}
BIN=os.environ.get("BOOST_BIN","/usr/local/sbin/input-boost")
def sudo(*a): return subprocess.run(["sudo","-S","-p","",*a],stdin=open(os.environ["SUDO_FILE"]),stderr=subprocess.DEVNULL)
def daemon(args):
    sudo("pkill","-x","input-boost"); time.sleep(.15)
    if args: subprocess.Popen(["sudo","-S","-p","",BIN,*args.split()],stdin=open(os.environ["SUDO_FILE"]),stdout=subprocess.DEVNULL); time.sleep(.3)
if what=="t3": t=importlib.import_module("t3-settings"); c=t.CDP(t.P); t.F=start.FIFO; t.one(c,settle=.6); t.home(c)
else: start.run(start.APPS[what],"base")
for i in range(n):
    for k,a in V[i%len(V):]+V[:i%len(V)]:
        daemon(a); time.sleep(.6)
        if what=="t3": d=t.one(c,settle=.7); t.home(c); R[k].append((max([e[0] for e in d["ev"]] or [0]),d["drop"]))
        else: x=start.run(start.APPS[what],"move+key"); R[k].append((x[2],x[1]))
sudo("pkill","-x","input-boost")
for k,_ in V: print(f"{what:7}{k:10}","paint" if what=="t3" else "shown",f"{st.median(x[0] for x in R[k]):4.0f} ms",[round(x[0]) for x in R[k]],"dropped" if what=="t3" else "commit",st.median(x[1] for x in R[k]))
