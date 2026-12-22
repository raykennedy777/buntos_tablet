"""Runs host/fpd with a simulated sensor and checks the rules."""
import importlib.machinery, importlib.util, os, pwd, socket, subprocess, sys, tempfile, threading, time, json
d=tempfile.mkdtemp(); me=pwd.getpwuid(os.getuid()).pw_name
src=open(os.path.dirname(os.path.abspath(__file__))+'/host/fpd').read()
fake=d+'/fake'; open(fake,'w').write(f'''#!/usr/bin/python3
import sys,os,threading
print("ready",flush=True)
os.path.exists("{d}/ev") or os.mkfifo("{d}/ev")
def ev():
    while True:
        for l in open("{d}/ev"): print(l,end="",flush=True)
threading.Thread(target=ev,daemon=True).start()
for l in sys.stdin:
    open("{d}/cmd","a").write(l); print("ok",flush=True)
'''); os.chmod(fake,0o755)
json.dump({"7":me},open(d+'/fingers.json','w'))
src=src.replace('BASE = "/var/lib/tb375fc-fp"',f'BASE = "{d}"').replace('"/run/tb375fc-fp/socket"',f'"{d}/s"')
i=src.index('            ["/usr/sbin/chroot"'); j=src.index('\n',i); src=src[:i]+f'            ["{fake}"],'+src[j:]
src=src.replace('pwd.getpwnam("tb375fc-fp")','pwd.getpwuid(os.getuid())')
if len(sys.argv)>1: src=src.replace('GREETER = "_greetd"',f'GREETER = "{me}"').replace('allowed = {0}',f'allowed = {{0, {os.getuid()}}}')
open(d+'/fpd','w').write(src)
p=subprocess.Popen([sys.executable,d+'/fpd'],stderr=open(d+'/log','w'))
for _ in range(50):
    if os.path.exists(d+'/s') and os.path.exists(d+'/ev'): break
    time.sleep(.05)
time.sleep(.2)
class C:
    def __init__(s,q): s.s=socket.socket(socket.AF_UNIX); s.s.settimeout(3); s.s.connect(d+'/s'); s.s.sendall(q.encode()+b'\n'); s.f=s.s.makefile()
    def r(s): return s.f.readline().strip()
    def close(s): s.f.close(); s.s.close()
def touch(e): open(d+'/ev','w').write(e+'\n'); time.sleep(.05)
def cmds(): return open(d+'/cmd').read().split('\n')[:-1]
n=0
def eq(a,b,w):
    global n; n+=1; print('ok  ' if a==b else 'FAIL',w,'' if a==b else f'{a!r} != {b!r}'); bad.append(a!=b)
bad=[]
c=C('verify '+me); eq(c.r(),'scan','verify starts'); time.sleep(.2); eq(cmds()[-1],'auth','sensor armed')
touch('match 7'); eq(c.r(),'match','own finger matches'); eq(c.r(),'','connection ends')
c=C('verify '+me); c.r(); time.sleep(.2); touch('match 9'); eq(c.r(),'nomatch','a finger of nobody does not match'); c.close(); time.sleep(.2); eq(cmds()[-1],'cancel','close cancels')
a=C('verify '+me); a.r(); b=C('verify '+me); eq(a.r(),'busy','newest request wins'); eq(b.r(),'scan','new one scans'); time.sleep(.3)
touch('hal-error 5'); touch('match 7'); eq(b.r(),'match','error of the old cancel is ignored')
import signal
c=C('verify '+me); c.r(); time.sleep(.2); p.send_signal(signal.SIGUSR1); time.sleep(.2); eq(cmds()[-1],'cancel','sleep stops the scan')
k=len(cmds()); touch('hal-error 5'); time.sleep(.2); eq(len(cmds()),k,'no scan while asleep'); p.send_signal(signal.SIGUSR2); time.sleep(.3); eq(cmds()[-1],'auth','scan again after sleep'); touch('match 7'); eq(c.r(),'match','match after sleep')
c=C('verify '+me); c.r(); time.sleep(.2)
for i in range(4): touch('nomatch'); eq(c.r(),'nomatch',f'failure {i+1}')
touch('nomatch'); eq(c.r(),'blocked','fifth failure blocks'); eq(C('verify '+me).r(),'blocked','stays blocked')
eq(C('password '+me).r(),'ok','password clears'); c=C('verify '+me); eq(c.r(),'scan','scan again'); c.close()
eq(C('verify root').r(),'denied' if len(sys.argv)==1 else 'none','another user'); eq(C('verify no-such').r(),'denied','unknown user')
if len(sys.argv)==1:
    for q in ('claim '+me,'enroll '+me,'remove '+me+' 1'): eq(C(q).r(),'denied',q.split()[0]+' needs root')
else:
    C('claim '+me).r(); eq(C('claim '+me).r(),'no','no grant without a match')
    c=C('verify '+me); c.r(); time.sleep(.2); touch('match 7'); c.r()
    eq(C('claim '+me).r(),'yes','grant after a match'); eq(C('claim '+me).r(),'no','grant works once')
    c=C('enroll '+me); c.r(); time.sleep(.2); eq(C('verify '+me).r(),'busy','enrolment keeps the sensor'); touch('progress 11 3'); eq(c.r(),'progress 3','progress'); touch('enrolled 11'); eq(c.r(),'enrolled','enrolled')
    eq(json.load(open(d+'/fingers.json')),{"7":me,"11":me},'stored'); eq(cmds()[-1],'enroll-done','enrolment closed')
    c=C('list '+me); eq([c.r() for _ in range(3)],['finger 1','finger 2','ok'],'list'); eq(C(f'remove {me} 1').r(),'ok','remove'); eq(json.load(open(d+'/fingers.json')),{"11":me},'removed')
eq(p.poll(),None,'service still runs'); p.kill(); print(open(d+'/log').read() if any(bad) else f'{n} checks passed'); sys.exit(any(bad))
