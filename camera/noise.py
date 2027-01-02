# noise.py <camera> <w> <h>: captures, prints exposure, gain and noise as numbers, deletes the frames
import sys,subprocess,tempfile,glob,re
import numpy as np,os
os.environ.pop('LD_LIBRARY_PATH',0)
c,w,h=sys.argv[1],int(sys.argv[2]),int(sys.argv[3])
with tempfile.TemporaryDirectory(dir='/dev/shm') as d:
    n=40
    r=subprocess.run([os.environ.get('CAM','/opt/libcamera/bin/cam'),'-c',c,f'--capture={n}','-s',f'width={w},height={h}','--metadata'],capture_output=True,text=True,timeout=30)
    o=r.stdout+r.stderr
    last=o[o.rfind('seq:'):]
    print(f'{w}x{h}:',re.findall(r'Input \S+',o)[-1:],re.findall(r'\(([\d.]+) fps',o)[-1:],{k:v for k,v in re.findall(r'(ExposureTime|AnalogueGain|DigitalGain|FrameDuration|Lux|ColourTemperature|SensorBlackLevels) = ([^\n]+)',last)})
    p=subprocess.Popen([os.environ.get('CAM','/opt/libcamera/bin/cam'),'-c',c,'--capture=34','-s',f'width={w},height={h}',f'--file={d}/x'],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL) if w*h<2e6 else None
    if p: p.wait(30); a=np.memmap(f'{d}/x',np.uint8,'r').reshape(-1,h,w,4); f0,f1=[np.array(a[i,:,:,1],np.float32) for i in(-2,-1)]
    else:
        subprocess.run(['bash','-c',f'mkfifo {d}/p; exec 9<>{d}/p; {os.environ.get("CAM","/opt/libcamera/bin/cam")} -c {c} --capture=30 -s width={w},height={h} --file={d}/p >/dev/null 2>&1 & head -c {w*h*4*26} {d}/p | tail -c {w*h*8} >{d}/x; kill %1; wait'],timeout=60)
        a=np.fromfile(f'{d}/x',np.uint8).reshape(-1,h,w,4); f0,f1=[np.array(a[i,:,:,1],np.float32) for i in(0,1)]
    def rep(t,a,b): 
        m=(a+b)/2; s=float(np.median(np.abs(a-b)))*1.4826/2**.5
        print(f'   {t}: mean {m.mean():.0f}, noise (std) {(a-b).std()/2**.5:.1f} (robust {s:.1f}), ratio {m.mean()/max((a-b).std()/2**.5,.01):.1f}')
    rep('as is',f0,f1)
    k=w//640
    if k>1:
        q=lambda x:x[:h//k*k,:w//k*k].reshape(h//k,k,w//k,k).mean((1,3))
        rep('reduced to 640 wide',q(f0),q(f1))
