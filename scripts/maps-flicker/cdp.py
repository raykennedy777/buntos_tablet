import socket,os,json,base64,struct,urllib.request,time
class CDP:
    def __init__(s,port,browser=False):
        for i in range(60):
            try:
                if browser: u=json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json/version"))["webSocketDebuggerUrl"]
                else: u=[t for t in json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json")) if t["type"]=="page"][0]["webSocketDebuggerUrl"]
                break
            except Exception: time.sleep(.25)
        path=u.split(str(port),1)[1]; s.k=socket.create_connection(("127.0.0.1",port))
        s.k.sendall(f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {base64.b64encode(os.urandom(16)).decode()}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        s.f=s.k.makefile("rb")
        while s.f.readline().strip(): pass
        s.n=0; s.ev=[]
    def send(s,m,sid=None,**p):
        s.n+=1; q=dict(id=s.n,method=m,params=p)
        if sid: q['sessionId']=sid
        d=json.dumps(q).encode(); L=len(d); mk=os.urandom(4)
        h=b"\x81"+(bytes([0x80|L]) if L<126 else b"\xfe"+struct.pack(">H",L) if L<65536 else b"\xff"+struct.pack(">Q",L))
        s.k.sendall(h+mk+bytes(c^mk[i%4] for i,c in enumerate(d))); return s.n
    def recv(s):
        r=b""
        while 1:
            a,b=s.f.read(2); L=b&127
            if L==126: L=struct.unpack(">H",s.f.read(2))[0]
            elif L==127: L=struct.unpack(">Q",s.f.read(8))[0]
            r+=s.f.read(L)
            if a&128: return json.loads(r)
    sess=[]
    def __call__(s,m,sid=None,**p):
        i=s.send(m,sid=sid,**p)
        while 1:
            x=s.recv()
            if x.get("id")==i: return x.get("result",x)
            if x.get("method")=="Target.attachedToTarget" and getattr(s,"hook",None):
                q=x["params"]["sessionId"]; s.sess.append((q,x["params"]["targetInfo"]["type"]+" "+x["params"]["targetInfo"]["url"][-60:]+" "+x["params"]["targetInfo"].get("title","")[-30:])); s.send("Runtime.evaluate",sid=q,expression=s.hook); continue
            s.ev.append(x)
    def js(s,e): return s("Runtime.evaluate",expression=e,returnByValue=True,awaitPromise=True).get("result",{}).get("value")
    def shot(s,f): open(f,"wb").write(base64.b64decode(s("Page.captureScreenshot",format="png")["data"]))
