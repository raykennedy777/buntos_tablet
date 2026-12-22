# Root. Cost of a moving pointer: CPU time of the compositor, its GPU time and frames, per second, moving and still.
# pointer-cost.py <runs> [pid of bunt-comp]   Needs key.py on /run/boost-key.fifo.
import sys,time,re,glob,subprocess,statistics as st
pid=sys.argv[2] if len(sys.argv)>2 else subprocess.run(["pgrep","-xo","bunt-comp"],capture_output=True,text=True).stdout.strip()
def cpu(): return int(open(f"/proc/{pid}/schedstat").read().split()[0])/1e6
def gpu():
    t={}
    for f in glob.glob(f"/proc/{pid}/fdinfo/*"):
        try: s=open(f).read()
        except OSError: continue
        for n in re.findall(r"drm-cycles-\w+:\s*(\d+)",s): t[re.search(r"drm-client-id:\s*(\d+)",s)[1]]=int(n)
    return sum(t.values())/1e6
def ctx(): return int(re.search(r"\nvoluntary_ctxt_switches:\s*(\d+)",open(f"/proc/{pid}/status").read())[1])
en=glob.glob("/sys/bus/platform/drivers/panthor/*.gpu/profiling")[0]; old=open(en).read().strip(); open(en,"w").write("3")
R={"still":[],"moving":[]}
try:
    for i in range(int(sys.argv[1])):
        for k in R:
            if k=="moving": open("/run/boost-key.fifo","w").write("m 2300\n"); time.sleep(.15)
            a=cpu(),gpu(),ctx(); t=time.monotonic(); time.sleep(2); d=time.monotonic()-t
            R[k].append([(y-x)/d for x,y in zip(a,(cpu(),gpu(),ctx()))]); time.sleep(.5)
finally: open(en,"w").write(old)
for k,v in R.items(): print(f"{k:7} CPU {st.median(x[0] for x in v):6.1f} ms/s {[round(x[0]) for x in v]}   GPU {st.median(x[1] for x in v):6.1f} Mcycles/s   wake-ups {st.median(x[2] for x in v):4.0f}/s")
