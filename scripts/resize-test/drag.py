import socket,json,sys,time
s=socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); f=s.makefile("rw"); f.readline()
def c(x,**a):
    f.write(json.dumps({"execute":x,"arguments":a})+"\n"); f.flush()
    while True:
        d=json.loads(f.readline())
        if "event" not in d: return d
c("qmp_capabilities")
W,H=1472,920
def mv(x,y): c("input-send-event",events=[{"type":"abs","data":{"axis":"x","value":int(x*32767/(W-1))}},{"type":"abs","data":{"axis":"y","value":int(y*32767/(H-1))}}])
def bt(d): c("input-send-event",events=[{"type":"btn","data":{"button":"left","down":d}}])
if sys.argv[2]=="shot": print(c("screendump",filename=sys.argv[3],format="ppm")); sys.exit()
x,y=int(sys.argv[2]),int(sys.argv[3]); mv(x-40,y-40); time.sleep(.3); mv(x,y); time.sleep(.5); bt(True); time.sleep(.1)
t0=time.time(); n=0
while time.time()-t0<3:
    k=(time.time()-t0)/3; import math
    mv(x+150*math.sin(k*9.42),y+80*math.sin(k*9.42)); n+=1; time.sleep(0.002)
mv(x+120,y+60); time.sleep(.01); bt(False); print("moves",n,"release %.4f"%time.time())
