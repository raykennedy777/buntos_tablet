# The recorder of run.sh: reads the pen from the kernel, serves the page on this tablet only, and changes the mode between two rounds.
# For a test without the tablet: --event <file or FIFO>, --dev <folder with pen_mode, pen_probe, pen_log>, --param <file>, --out <folder>
import argparse, glob, http.server, json, os, socketserver, struct, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import analyse, scan

TASKS = [['slow', 'Draw one SLOW line, with the same light pressure', 4], ['press', 'Draw a slow line: start very light, end with STRONG pressure', 4],
         ['fast', 'Draw FAST circles', 4], ['hover', 'Hold the pen 5 mm ABOVE the glass and move it. Do not touch', 3]]
SCAN = [['draw', 'Draw slow circles WITHOUT A STOP until the bar is empty. Change between light and strong pressure', 72]]
VALUE = [['force', 'Draw slow circles WITHOUT A STOP. Change between light and STRONG pressure', 5, 5], ['hover', 'Hold the pen 5 mm ABOVE the glass and move it. Do not touch', 3]]
RAMP = [['ramp%d' % i, 'Number %d of 6. Touch VERY LIGHTLY, move slowly, and press harder and harder, evenly, until FULL force when the bar is empty' % i, 10, 30] for i in range(1, 7)]

def stylus():
    for block in open('/proc/bus/input/devices').read().split('\n\n'):
        if 'NT36532 Stylus' in block:
            return '/dev/input/' + next(w for w in block.split() if w.startswith('event') or w.startswith('Handlers=event')).split('=')[-1]
    sys.exit('No pen: "NT36532 Stylus" is not in /proc/bus/input/devices')

a = argparse.ArgumentParser()
a.add_argument('rounds', nargs='*'); a.add_argument('--event'); a.add_argument('--dev'); a.add_argument('--param'); a.add_argument('--out')
a.add_argument('--ramp', action='store_true'); a.add_argument('--images'); a.add_argument('--active'); a.add_argument('--port', type=int, default=8765); a.add_argument('--open', action='store_true')
a = a.parse_args()
DECODE = '/sys/module/novatek_nvt_spi/parameters/pen_decode'
event = a.event or stylus()
dev = a.dev or (glob.glob('/sys/bus/spi/drivers/novatek-nvt-spi/spi*') or [''])[0]
param = a.param or '/sys/module/novatek_nvt_spi/parameters/pen_fixed_pressure'
decoded = os.path.exists(DECODE) and open(DECODE).read().strip() == 'Y'  # the driver decodes the pressure (patch 0421)
patched = os.path.exists(dev + '/pen_mode')
rounds = (a.rounds or ['scan']) if patched else ['as-it-is']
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

def set_round(name):
    if not patched: return
    if a.images:  # fw-values.sh: each round has its own firmware image, and the write to pen_mode loads it
        with open('%s/%s.bin' % (a.images, name), 'rb') as f, open(a.active + '.new', 'wb') as o: o.write(f.read())
        os.replace(a.active + '.new', a.active); put(dev + '/pen_mode', 'default'); return
    if name == 'fixed':
        put(param, '2048'); put(dev + '/pen_mode', 'default')
    else:
        put(param, '0'); put(dev + '/pen_mode', 'default' if name == 'scan' else name)

def reset():
    if patched: put(param, '0'); put(dev + '/pen_mode', 'default'); put(dev + '/pen_probe', 'off')

class H(http.server.BaseHTTPRequestHandler):
    def reply(self, body, kind='application/json', code=200):
        self.send_response(code); self.send_header('Content-Type', kind); self.send_header('Content-Length', str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        if self.path == '/': self.reply(open(HERE + '/index.html', 'rb').read(), 'text/html; charset=utf-8')
        elif self.path == '/plan': self.reply(json.dumps({'run': out, 'plan': [[r, RAMP if a.ramp else VALUE if a.images else SCAN if r == 'scan' else TASKS] for r in rounds]}).encode())
        else: self.reply(b'', code=404)
    def do_POST(self):
        if self.headers.get('X-Pen-Test') != '1': return self.reply(b'', code=403)  # another web page cannot send this header
        m = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        if m.pop('run', None) != out: return self.reply(json.dumps({'error': 'This page is from an earlier run. Close it.', 'old': True}).encode())
        answer = {}
        try:
            if m['what'] == 'round': set_round(m['round'])
            if m['what'] == 'done':
                stop.set(); ram.join(2) if patched else time.sleep(0.3); reset(); mark(**m); answer['summary'] = finish()
            else: mark(**m)
            if m.get('round') == 'scan': {'start': ram.go, 'end': ram.end}.get(m['what'], threading.Event()).set()
        except (OSError, ValueError) as e:
            answer['error'] = str(e); mark(what='error', error=str(e))
        self.reply(json.dumps(answer).encode())
        if m['what'] == 'done': threading.Thread(target=server.shutdown).start()
    def log_message(self, *_): pass

def finish():
    text = analyse.report(out); put(out + '/summary.txt', text); return text

put(out + '/info.json', json.dumps({'kernel': os.uname().release, 'patched': patched, 'rounds': rounds, 'values': bool(a.images), 'decoded': decoded}))
if patched: ram = scan.Scan(dev, out, stop, mark, 'scan' in rounds); ram.start()
threading.Thread(target=events, daemon=True).start()
class Server(socketserver.ThreadingTCPServer):  # not HTTPServer: that one looks up the host name first, which can take seconds
    allow_reuse_address = daemon_threads = True
server = Server(('127.0.0.1', a.port), H)
print('Open http://127.0.0.1:%d/ in the browser. Results: %s' % (a.port, out), flush=True)
if a.open: subprocess.Popen(['xdg-open', 'http://127.0.0.1:%d/' % a.port], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try: server.serve_forever()
except KeyboardInterrupt: stop.set(); reset(); print(finish()); sys.exit(1)
print(open(out + '/summary.txt').read())
