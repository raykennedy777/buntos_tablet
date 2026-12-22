# Root. GPU busy time per process over some seconds, from the panthor fdinfo. gpu-users.py [seconds]
import glob,re,sys,time,os
def snap():
    r={}
    for f in glob.glob("/proc/[0-9]*/fdinfo/*"):
        try: s=open(f).read()
        except OSError: continue
        if "drm-engine" not in s: continue
        c=re.search(r"drm-client-id:\s*(\d+)",s)[1]; pid=f.split("/")[2]
        r[c]=(pid,sum(int(x) for x in re.findall(r"drm-engine-\w+:\s*(\d+) ns",s)),sum(int(x) for x in re.findall(r"drm-cycles-\w+:\s*(\d+)",s)))
    return r
en=glob.glob("/sys/bus/platform/drivers/panthor/*.gpu/profiling")[0]; old=open(en).read().strip()
open(en,"w").write("3")
try:
    n=float(sys.argv[1]) if len(sys.argv)>1 else 3; a=snap(); t=time.monotonic(); fr=[]
    while time.monotonic()-t<n: fr.append(int(open(glob.glob("/sys/class/devfreq/*.gpu/cur_freq")[0]).read())//10**6); time.sleep(.05)
    b=snap(); t=time.monotonic()-t
finally: open(en,"w").write(old)
print("GPU MHz: mean",sum(fr)//len(fr),"min",min(fr),"max",max(fr))
for c,(p,ns,cy) in sorted(b.items(),key=lambda x:-(x[1][1]-a.get(x[0],(0,0,0))[1])):
    d=ns-a.get(c,(0,0,0))[1]; e=cy-a.get(c,(0,0,0))[2]
    if d>0:
        cmd=open(f"/proc/{p}/cmdline").read().replace("\0"," ").split("--user-data-dir")[0][:70]
        print(f"{d/t/1e7:5.1f} %  {e/t/1e6:7.1f} Mcycles/s  {p} {cmd}")
