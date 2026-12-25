# The recorder of run.sh: reads the pen from the kernel, serves the page on this tablet only, and changes the mode between two rounds.
# For a test without the tablet: --event <file or FIFO>, --dev <folder with pen_mode, pen_probe, pen_log>, --param <file>, --out <folder>
import argparse, glob, hashlib, http.server, json, os, socketserver, struct, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import analyse

TASKS = [['slow', 'Draw one SLOW line, with the same light pressure', 4], ['press', 'Draw a slow line: start very light, end with STRONG pressure', 4],
         ['fast', 'Draw FAST circles', 4], ['hover', 'Hold the pen 5 mm ABOVE the glass and move it. Do not touch', 3]]
# Radio words, then pressure, hover flags and error counter, in the RAM of the controller. Only right for this build of the firmware.
FIRMWARE = ('/lib/firmware/lenovo/tb375fc/novatek_ts_fw_tm.bin', 'ab461f3b5a07e172aebff863c5b4a3a4697b90196e57f1b8d954ddec9691bd58')
PROBE = '0x120200:8 0x11640a:14'

def stylus():
    for block in open('/proc/bus/input/devices').read().split('\n\n'):
        if 'NT36532 Stylus' in block:
            return '/dev/input/' + next(w for w in block.split() if w.startswith('event') or w.startswith('Handlers=event')).split('=')[-1]
    sys.exit('No pen: "NT36532 Stylus" is not in /proc/bus/input/devices')

a = argparse.ArgumentParser()
a.add_argument('rounds', nargs='*'); a.add_argument('--event'); a.add_argument('--dev'); a.add_argument('--param'); a.add_argument('--out')
a.add_argument('--port', type=int, default=8765); a.add_argument('--open', action='store_true')
a = a.parse_args()
event = a.event or stylus()
dev = a.dev or (glob.glob('/sys/bus/spi/drivers/novatek-nvt-spi/spi*') or [''])[0]
param = a.param or '/sys/module/novatek_nvt_spi/parameters/pen_fixed_pressure'
patched = os.path.exists(dev + '/pen_mode')
rounds = (a.rounds or ['default', 'none', 'on-1', 'fixed']) if patched else ['as-it-is']
out = a.out or os.path.expanduser('~/pen-test/results/' + time.strftime('%Y-%m-%d_%H%M%S'))
os.makedirs(out); os.chmod(out, 0o700)
marks = open(out + '/marks.jsonl', 'w', buffering=1)
stop = threading.Event()

def put(path, text):
    with open(path, 'w') as f: f.write(text)

def mark(**kw): marks.write(json.dumps({'t': time.time(), **kw}) + '\n')

def events():
    names = {0: 0, 1: 1, 24: 2, 25: 3, 26: 4, 27: 5}  # ABS_X, Y, PRESSURE, DISTANCE, TILT_X, TILT_Y
    v = [0] * 8  # and BTN_TOUCH, BTN_TOOL_PEN
    with open(event, 'rb', buffering=0) as f, open(out + '/events.txt', 'w', buffering=1) as o:
        o.write('# time x y pressure distance tilt_x tilt_y touch tool syn_code\n')
        rest = b''
        while not stop.is_set():
            b = f.read(24 * 64)
            if not b: break
            b = rest + b; n = len(b) // 24 * 24; rest = b[n:]
            for s, u, ty, c, x in struct.iter_unpack('qqHHi', b[:n]):
                if ty == 3 and c in names: v[names[c]] = x
                elif ty == 1 and c == 330: v[6] = x
                elif ty == 1 and c == 320: v[7] = x
                elif ty == 0: o.write('%.6f %s %d\n' % (s + u / 1e6, ' '.join(map(str, v)), c))

def log():
    with open(out + '/pen_log.bin', 'wb', buffering=0) as o:
        while not stop.is_set():
            while True:
                with open(dev + '/pen_log', 'rb', buffering=0) as f: b = f.read(4096)
                if not b: break
                o.write(b)
            time.sleep(0.1)

def set_round(name):
    if not patched: return
    if name == 'fixed':
        put(param, '2048'); put(dev + '/pen_mode', 'default')
    else:
        put(param, '0'); put(dev + '/pen_mode', name)

def reset():
    if patched: put(param, '0'); put(dev + '/pen_mode', 'default'); put(dev + '/pen_probe', 'off')

class H(http.server.BaseHTTPRequestHandler):
    def reply(self, body, kind='application/json', code=200):
        self.send_response(code); self.send_header('Content-Type', kind); self.send_header('Content-Length', str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        if self.path == '/': self.reply(open(HERE + '/index.html', 'rb').read(), 'text/html; charset=utf-8')
        elif self.path == '/plan': self.reply(json.dumps({'rounds': rounds, 'tasks': TASKS}).encode())
        else: self.reply(b'', code=404)
    def do_POST(self):
        if self.headers.get('X-Pen-Test') != '1': return self.reply(b'', code=403)  # another web page cannot send this header
        m = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        answer = {}
        try:
            if m['what'] == 'round': set_round(m['round'])
            if m['what'] == 'done':
                reset(); time.sleep(0.3); mark(**m); answer['summary'] = finish()
            else: mark(**m)
        except (OSError, ValueError) as e:
            answer['error'] = str(e); mark(what='error', error=str(e))
        self.reply(json.dumps(answer).encode())
        if m['what'] == 'done': threading.Thread(target=server.shutdown).start()
    def log_message(self, *_): pass

def finish():
    stop.set(); text = analyse.report(out); put(out + '/summary.txt', text); return text

info = {'kernel': os.uname().release, 'patched': patched, 'rounds': rounds, 'probe': None}
if patched:
    try: same = hashlib.sha256(open(FIRMWARE[0], 'rb').read()).hexdigest() == FIRMWARE[1]
    except OSError: same = False
    if same or a.dev: info['probe'] = PROBE
    put(dev + '/pen_probe', info['probe'] or 'on')
    threading.Thread(target=log, daemon=True).start()
put(out + '/info.json', json.dumps(info))
threading.Thread(target=events, daemon=True).start()
class Server(socketserver.ThreadingTCPServer):  # not HTTPServer: that one looks up the host name first, which can take seconds
    allow_reuse_address = daemon_threads = True
server = Server(('127.0.0.1', a.port), H)
print('Open http://127.0.0.1:%d/ in the browser. Results: %s' % (a.port, out), flush=True)
if a.open: subprocess.Popen(['xdg-open', 'http://127.0.0.1:%d/' % a.port], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try: server.serve_forever()
except KeyboardInterrupt: reset(); print(finish()); sys.exit(1)
print(open(out + '/summary.txt').read())
