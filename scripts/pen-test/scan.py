# Finds where the pressure of the report is in the RAM of the touch controller, while the user draws: pen_probe reads 32 bytes with each report,
# so each report gets another window. rec.py runs Scan, analyse.py calls report().
import collections, hashlib, json, os, struct, threading, time

FIRMWARE = ('/lib/firmware/lenovo/tb375fc/novatek_ts_fw_boe.bin', '42c29a9c82735ad6559faeffc06d2bc17c8b656df94fc225573588bd29399305')
RECORD = struct.Struct('<qBB14s32s')  # time, mode, length of the probe, report of the pen, probe
PRESSURE = 0x117ba4  # BOE firmware (Tianma: each of these RAM addresses + 0x48). In the pen structure at 0x117b4c: +0x58 is taken always, +0x5a and +0x9e only after a good checksum
REPORT = {0x125846: 'report to the driver', 0x117a32: 'report structure', 0x115d2a: 'report buffer', 0x115d7a: 'report buffer', 0x11fd3e: 'message between the two chips', 0x11fe3e: 'message between the two chips'}
FIRST = [0x125840, 0x117be0, 0x117c20, 0x117a60, 0x117a80, 0x11fd20, 0x11fe20, 0x11fda0, 0x116400, 0x1151e0, 0x120200, 0x114180, 0x117b80, 0x117ba0, 0x117bc0]
# 0x123000 to 0x1257ff are not read: hardware registers, a read could change them. The constants of the image are last.
AREAS = (0x116000, 0x123000), (0x125800, 0x130000), (0x114000, 0x116000), (0x100000, 0x114000)
SWEEP, CONFIRM = 42, 56  # seconds after the first touch; the rest follows the fields of the pen structure

VERSION = '0x1132d0:2'  # version of the firmware and its complement, in the RAM

def follow(a): return '%#x:16 %#x:16' % (a - 12, a + 60)  # +0x58 is at byte 12, +0x5a at 14, +0x9e at 26

def image():  # the data memory in the firmware file: 0x100000 to 0x114177
    try: b = open(FIRMWARE[0], 'rb').read()
    except OSError: return None
    return b[0x22000:0x22000 + 0x14178] if hashlib.sha256(b).hexdigest() == FIRMWARE[1] else None

def plan(img):
    rich = [a for a in range(0x100000, 0x112000, 32) if img and len(set(img[a - 0x100000:a - 0x100000 + 32])) > 20]
    return list(dict.fromkeys(FIRST + rich[::max(1, len(rich) // 10)] + [a for lo, hi in AREAS for a in range(lo, hi, 32)]))

def pen(r): return struct.unpack('>HHH', r[3][1:7]) if r[3][0] == 1 else (0, 0, 0)

def near(records):  # the pressures of the report around each record: the RAM can be some reports earlier or later
    p = [pen(r)[2] for r in records]
    return [{v for v in p[max(0, i - 2):i + 3] if v >= 64} for i in range(len(p))]

def hits(data, values):
    for i in range(0, len(data) - 1, 2):
        for order in 'little', 'big':
            v = int.from_bytes(data[i:i + 2], order)
            if v in values or v & 0xfff in values: yield i, order, v & 0xfff

def assign(records, writes):  # [(window, record, near)] for each touching record that surely has the window of the last write
    out, n, k = [], near(records), -1
    for r, v in zip(records, n):
        while k + 1 < len(writes) and writes[k + 1][0] <= r[0]: k += 1  # the first record after the start of a write can still be the old window
        if k >= 0 and r[0] > writes[k][1] and r[2] == 32 and pen(r)[2]: out.append((writes[k][2], r, v))
    return out

def window(text): return int(text.split(':')[0], 16)

def candidates(samples):  # windows with a match, in the order of the plan
    return list(dict.fromkeys(w for w, r, v in samples if ' ' not in w and any(hits(r[4], v))))

def confirmed(samples):  # [(address, order, matches, records)]: 3 of 4 records or more hold the pressure at the same place, with 3 values or more
    seen, count = collections.defaultdict(list), collections.Counter()
    for w, r, v in samples:
        if ' ' in w or not v: continue
        count[window(w)] += 1
        for i, order, x in hits(r[4], v): seen[window(w), i, order].append(x)
    return [(w + i, o, len(x), count[w]) for (w, i, o), x in sorted(seen.items()) if count[w] >= 6 and len(x) >= 0.75 * count[w] and len(set(x)) > 2]

def best(found):  # the pressure of the pen structure, at its address or moved to another one
    a = [f[0] for f in found if f[0] not in REPORT and f[1] == 'little' and not 0x125000 <= f[0] < 0x126000]
    return PRESSURE if PRESSURE in a or not a else a[0]

class Scan(threading.Thread):
    def __init__(self, dev, out, stop, mark, scan=True):
        super().__init__(daemon=True); self.scan = scan
        self.dev, self.stop, self.mark, self.go, self.end = dev, stop, mark, threading.Event(), threading.Event()
        self.file, self.notes = open(out + '/pen_log.bin', 'wb', buffering=0), open(out + '/windows.jsonl', 'w', buffering=1)
        self.records, self.writes, self.rest = [], [], b''

    def read(self):  # each record of the driver goes to the file
        n = len(self.records)
        while True:
            fd = os.open(self.dev + '/pen_log', os.O_RDONLY | os.O_NONBLOCK)
            try: b = os.read(fd, 56 * 64)
            except BlockingIOError: b = b''
            finally: os.close(fd)
            if not b: return self.records[n:]
            self.file.write(b); b = self.rest + b; k = len(b) // 56 * 56; self.rest = b[k:]
            self.records += RECORD.iter_unpack(b[:k])

    def probe(self, text):
        t = time.time_ns()
        with open(self.dev + '/pen_probe', 'w') as f: f.write(text)
        self.writes.append((t, time.time_ns(), text)); self.notes.write(json.dumps(self.writes[-1]) + '\n')

    def sample(self, text, count):  # waits for this number of records of the window; only records while the pen touches count
        self.probe(text)
        while count > 0 and not self.stop.is_set() and not self.end.is_set():
            count -= sum(1 for r in self.read() if r[0] > self.writes[-1][1] and pen(r)[2])
            time.sleep(0.0005)

    def sweep(self):
        start, left = time.monotonic(), lambda t: time.monotonic() - start < t and not self.end.is_set() and not self.stop.is_set()
        for a in plan(image()):
            if left(SWEEP): self.sample('%#x:32' % a, 1)
        for w in candidates(assign(self.records, self.writes)):
            if left(CONFIRM): self.sample(w, 8)
        self.sample(follow(best(confirmed(assign(self.records, self.writes)))), 10 ** 6)

    def run(self):
        try:
            self.probe(follow(PRESSURE) if self.scan else VERSION)
            while not self.stop.is_set():
                if self.go.is_set() and not self.end.is_set(): self.sweep()
                self.read(); time.sleep(0.02)
        except OSError as e: self.mark(what='error', error='scan: %s' % e)

def load(out):
    b = open(out + '/pen_log.bin', 'rb').read()
    return [r for r in RECORD.iter_unpack(b[:len(b) // 56 * 56])], [json.loads(l) for l in open(out + '/windows.jsonl')]

def checksum(samples):  # the values taken always against the values taken only after a good checksum
    text = next((w for w, r, v in reversed(samples) if ' ' in w), None)
    g = [struct.unpack_from('<HHxxxxxxxxxxH', r[4], 12) + (v,) for w, r, v in samples if w == text]
    if len(g) < 100: return ['checksum: only %d records, too few' % len(g)], None
    live = sum(1 for a, b, c, v in g if a in v or a & 0xfff in v or not v)
    lines = ['checksum: %d records at %s; the value "always" equals the report in %d %%' % (len(g), text, 100 * live // len(g))]
    if live < 0.75 * len(g): return lines + ['  this is not the pen structure: no result'], None
    words = rule = 0; new = [0, 0]
    for x, y in zip(g, g[1:]):
        if x[0] == y[0]: continue
        words += 1
        for i in 1, 2:
            if x[i] != y[i]: new[i - 1] += 1; rule += any(y[i] == (0xfff if w == 0xfff else (w + 3 * x[i]) >> 2) for w in (x[0], y[0]))
    if not words: return lines + ['  the pressure did not change: no result'], None
    if not sum(new) and window(text) + 12 != PRESSURE:  # another structure can hold the pressure too, without the fields of the checksum
        return lines + ['  the pressure is at %#x, not in the pen structure at %#x, and the fields of the checksum never change there: another structure, no result' % (window(text) + 12, PRESSURE)], None
    good = 100 * max(new) // words
    return lines + ['  %d new values, %d and %d of them also taken "after a good checksum" (%d %%); %d of these %d follow the rule of the firmware' % (words, *new, good, rule, sum(new))], good if not sum(new) or rule >= 0.7 * sum(new) else None

def report(out):
    records, writes = load(out); samples = assign(records, writes); lines = []; img = image()
    ram = {window(w): r[4] for w, r, v in samples if ' ' not in w}
    if ram:
        found = confirmed(samples); single = [w for w in candidates(samples) if window(w) not in {f[0] & ~31 for f in found}]
        lines.append('RAM scan: %d of %d windows read while the pen touched' % (len(ram), len(plan(img))))
        for a, order, n, of in found: lines.append('  pressure at %#x (%s endian), %d of %d records%s' % (a, order, n, of, ': ' + REPORT[a] if a in REPORT else ': pen structure' if a == PRESSURE else ''))
        lines.append('  control, the report to the driver at 0x125846: %s' % ('found, the scan works' if any(f[0] == 0x125846 for f in found) else 'NOT found, do not trust this scan'))
        lines.append('  windows with one match that did not come back: %d' % len(single))
        if img:
            same = [(ram[a][i] == img[a - 0x100000 + i]) for a in ram if a < 0x112000 for i in range(32) if any(img[a - 0x100000:a - 0x100000 + 32])]
            if same: lines.append('  constants below 0x112000 equal to the firmware file: %d %% of %d bytes' % (100 * sum(same) // len(same), len(same)))
            at = collections.Counter(img[i:i + 8] for i in range(0, len(img) - 7, 4)); where = {img[i:i + 8]: i + 0x100000 for i in range(0, len(img) - 7, 4) if at[img[i:i + 8]] == 1 and len(set(img[i:i + 8])) > 5}
            shift = collections.Counter(a + i - where[d[i:i + 8]] for a, d in ram.items() for i in range(0, 25, 4) if d[i:i + 8] in where)
            lines.append('  parts of the firmware file in the RAM, by offset: %s' % (', '.join('%+#x: %d' % s for s in shift.most_common(3)) or 'none'))
        if 0x1163c0 in ram: lines.append('  start values at 0x1163d0 (a5 ff in the memory of the processor): %s' % ram[0x1163c0][16:18].hex(' '))
    text, good = checksum(samples); lines += text
    lines.append('RESULT: ' + ('no answer about the checksum. If the control is found, the pen structure is not in the RAM that the driver can read' if good is None else
        'the checksum is good: the pen sends these values. Pair the pen over Bluetooth and run the test again' if good >= 75 else
        'the checksum is bad: the words arrive wrong, or the pen sends a format that this firmware does not know. The values are not a pressure' if good <= 30 else 'part of the words is good: a filter for bad words can repair the pressure'))
    return lines
