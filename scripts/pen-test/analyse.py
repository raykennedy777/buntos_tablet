# analyse.py <results folder>: says for each round and task if the pressure is real, how often libinput breaks the line, and if the radio words are good
import json, os, statistics, struct, sys

def tips(ps, hi, lo):  # detect_tool_contact() of libinput 1.33.1
    n, tip = 0, False
    for p in ps:
        if tip and p <= lo: tip = False
        elif not tip and p >= hi: n, tip = n + 1, True
    return n

def word_ok(w, second):  # the check of the firmware (0x133e8 in the code of the Tianma image)
    x = (w >> 12 ^ w >> 6 ^ w ^ (w >> 18 & 7)) & 0x3f
    return (x & 7) ^ (x >> 3) ^ (7 if second else 0) == w >> 21 & 7

def pressure(ps):  # one value per change; steps of 7/8 are the fade of the firmware
    v = [p for i, p in enumerate(ps) if p and (not i or p != ps[i - 1]) and not (i and p == max(ps[i - 1] * 7 // 8, 1))]
    if len(set(filter(None, ps))) == 1: return '%d: constant' % v[0]
    if len(v) < 12: return 'too few values'
    step, spread = statistics.median(abs(b - a) for a, b in zip(v, v[1:])), statistics.pstdev(v)
    text = '%d to %d, median step %d' % (min(v), max(v), step)
    if step < 100: return text + ': REAL'
    m = statistics.fmean(v); memory = sum((x - m) * (y - m) for x, y in zip(v, v[1:])) / sum((x - m) ** 2 for x in v)
    return text + ', memory %.2f: ' % memory + ('REAL' if memory > 0.8 else 'RANDOM' if memory < 0.4 else 'not clear')

def report(out):
    ev = [[float(x) for x in l.split()] for l in open(out + '/events.txt') if l[0] != '#' and len(l.split()) == 10]
    logs = []
    if os.path.exists(out + '/pen_log.bin'):
        b = open(out + '/pen_log.bin', 'rb').read()
        logs = [(t / 1e9, mode, n, pen, probe) for t, mode, n, pen, probe in struct.iter_unpack('<qBB14s32s', b[:len(b) // 56 * 56])]
    info = json.load(open(out + '/info.json')); start, lines = {}, ['kernel %s, probe %s' % (info['kernel'], info['probe'])]
    for l in open(out + '/marks.jsonl'):
        m = json.loads(l)
        if m['what'] == 'error': lines.append('ERROR: ' + m['error'])
        if m['what'] == 'start': start[m['round'], m['task']] = m['t']
        if m['what'] != 'end' or (m['round'], m['task']) not in start: continue
        t0, t1 = start[m['round'], m['task']], m['t']
        w = [e for e in ev if t0 - 0.1 <= e[0] <= t1]; ps = [int(e[3]) for e in w]
        strokes = sum(1 for i, e in enumerate(w) if e[7] and not (i and w[i - 1][7]))
        lines.append('\n%s / %s: %d reports, %d strokes (BTN_TOUCH), page %s' % (m['round'], m['task'], len(w), strokes, m.get('contacts')))
        lines.append('  contacts in libinput: %d with the default limits, %d with AttrPressureRange=1:0' % (tips(ps, 204, 40), tips(ps, 1, 0)))
        if m['task'] == 'hover': lines.append('  reports with pressure in hover: %d (0 is right)' % sum(1 for p in ps if p))
        else: lines.append('  pressure %s' % pressure(ps))
        g = [r for r in logs if t0 - 0.1 <= r[0] <= t1]
        if not g: continue
        data = [r for r in g if r[3][0] == 1]
        lines.append('  pen log: %d records, %d with a good checksum of the report' % (len(g), sum(1 for r in data if sum(r[3]) & 255 == 0)))
        if not info['probe']: continue
        touch = [r for r in data if r[2] == 22 and r[3][5] | r[3][6]]
        for i, name in enumerate(('first', 'second')):
            seen, last = [], None
            for r in touch:
                x = struct.unpack_from('<I', r[4], 4 * i)[0] & 0xffffff
                if x != last: seen.append(x)
                last = x
            if len(seen) > 7: lines.append('  %s radio word while the pen touches: %d different in a row, checksum good in %d %% (random bits give 12 %%)' % (name, len(seen), 100 * sum(word_ok(x, i) for x in seen) // len(seen)))
        if touch:
            same = sum(1 for r in touch if struct.unpack_from('<H', r[4], 8)[0] == r[3][5] << 8 | r[3][6])
            lines.append('  pressure of the report equals the one in the RAM in %d of %d; error counter up to %d' % (same, len(touch), max(struct.unpack_from('<H', r[4], 20)[0] for r in touch)))
    return '\n'.join(lines) + '\n'

if __name__ == '__main__': print(report(sys.argv[1]), end='')
