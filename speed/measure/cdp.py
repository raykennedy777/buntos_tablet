# Minimal DevTools client (no packages): c=CDP(port); c.call("Runtime.evaluate",expression="1")
import socket,os,base64,json,struct,urllib.request,time
class CDP:
    def __init__(s,port,match=lambda t:t["type"]=="page",browser=False):
        g=lambda p:json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}{p}",timeout=5))
        u=g("/json/version")["webSocketDebuggerUrl"] if browser else [t for t in g("/json/list") if match(t)][0]["webSocketDebuggerUrl"]
        path="/"+u.split("/",3)[3]
        s.s=socket.create_connection(("127.0.0.1",port)); s.b=b""; s.n=0; s.ev=[]
        k=base64.b64encode(os.urandom(16)).decode()
        s.s.sendall(f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {k}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        while b"\r\n\r\n" not in s.b: s.b+=s.s.recv(65536)
        s.b=s.b.split(b"\r\n\r\n",1)[1]
    def _need(s,n):
        while len(s.b)<n:
            d=s.s.recv(1<<20)
            if not d: raise EOFError
            s.b+=d
        r,s.b=s.b[:n],s.b[n:]; return r
    def recv(s):
        m=b""
        while True:
            h=s._need(2); n=h[1]&127
            if n==126: n=struct.unpack(">H",s._need(2))[0]
            elif n==127: n=struct.unpack(">Q",s._need(8))[0]
            p=s._need(n)
            if h[0]&15==9: continue
            m+=p
            if h[0]&128: return json.loads(m)
    def send(s,meth,sid=None,**kw):
        s.n+=1; d={"id":s.n,"method":meth,"params":kw}
        if sid: d["sessionId"]=sid
        p=json.dumps(d).encode(); k=os.urandom(4); n=len(p)
        h=b"\x81"+(bytes([128|n]) if n<126 else b"\xfe"+struct.pack(">H",n) if n<65536 else b"\xff"+struct.pack(">Q",n))
        # int xor is much faster than a loop on each byte
        pad=(k*(n//4+1))[:n]; s.s.sendall(h+k+(int.from_bytes(p)^int.from_bytes(pad)).to_bytes(n)); return s.n
    def call(s,meth,sid=None,**kw):
        i=s.send(meth,sid,**kw)
        while True:
            m=s.recv()
            if m.get("id")==i:
                if "error" in m: raise RuntimeError(m["error"])
                return m["result"]
            s.ev.append(m)
    def wait(s,meth,timeout=30):
        t=time.monotonic()+timeout
        while True:
            for i,m in enumerate(s.ev):
                if m.get("method")==meth: return s.ev.pop(i)["params"]
            if time.monotonic()>t: raise TimeoutError(meth)
            s.s.settimeout(max(.1,t-time.monotonic())); s.ev.append(s.recv()); s.s.settimeout(None)
    def js(s,e,sid=None):
        r=s.call("Runtime.evaluate",sid,expression=e,awaitPromise=True,returnByValue=True)
        if "exceptionDetails" in r: raise RuntimeError(r["exceptionDetails"])
        return r["result"].get("value")
