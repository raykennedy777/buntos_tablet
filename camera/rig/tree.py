import socket,struct,os,json
s=socket.socket(socket.AF_UNIX); s.connect(os.environ['SWAYSOCK']); s.sendall(b'i3-ipc'+struct.pack('<II',0,4))
h=s.recv(14); n=struct.unpack('<II',h[6:])[0]; b=b''
while len(b)<n: b+=s.recv(65536)
def w(x):
    if x.get('pid'): print('  sway window:',x.get('app_id'),'|',x.get('name'),x['rect']['width'],x['rect']['height'],'visible',x.get('visible'))
    for c in x.get('nodes',[])+x.get('floating_nodes',[]): w(c)
w(json.loads(b))
