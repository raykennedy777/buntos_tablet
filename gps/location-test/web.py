#!/usr/bin/env python3
"""Test page on 127.0.0.1:8765 that reports to stdout, and proxies on 8771 to 8776 that note each address and refuse it. Ends after 10 minutes, or the seconds given. / is the page for a test outdoors."""
import http.server, sys, threading, time, socketserver, urllib.parse as u
PAGE=b"""<!doctype html><title>t</title><script>
const q=new URLSearchParams(location.search), t0=performance.now();
const say=m=>fetch('/r?n='+q.get('n')+'&m='+encodeURIComponent(((performance.now()-t0)/1000).toFixed(1)+' s: '+m));
say('page open');
navigator.permissions.query({name:'geolocation'}).then(p=>say('permission '+p.state));
navigator.geolocation.getCurrentPosition(p=>say('POSITION '+p.coords.latitude.toFixed(3)+' '+p.coords.longitude.toFixed(3)+' accuracy '+p.coords.accuracy.toFixed(1)),e=>say('ERROR '+e.code+' '+e.message),{enableHighAccuracy:q.get('h')=='1',timeout:+q.get('t')||20000,maximumAge:0});
</script>"""
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(s):
        p=u.urlparse(s.path); q=u.parse_qs(p.query)
        if p.path=='/r': print(q['n'][0],'|',q['m'][0],flush=True)
        s.send_response(200); s.send_header('Content-Type','text/html'); s.end_headers()
        if p.path=='/p': s.wfile.write(PAGE)
        if p.path=='/': s.wfile.write(open(__file__.replace('web.py','outdoor.html'),'rb').read())
    def log_message(s,*a): pass
class P(http.server.BaseHTTPRequestHandler):
    def do_CONNECT(s): print('proxy',s.server.server_port,'| refused',s.path,flush=True); s.send_error(502)
    def do_GET(s): print('proxy',s.server.server_port,'| refused',s.path.split('?')[0][:90],flush=True); s.send_error(502)
    do_POST=do_GET
    def log_message(s,*a): pass
for port,h in [(8765,H)]+[(8771+i,P) for i in range(6)]:
    threading.Thread(target=http.server.ThreadingHTTPServer(('127.0.0.1',port),h).serve_forever,daemon=True).start()
time.sleep(int(sys.argv[1]) if len(sys.argv)>1 else 600)
