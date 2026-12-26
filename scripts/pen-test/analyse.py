# analyse.py <results folder>: says for each round and task if the pressure is real, how often libinput breaks the line and where the pressure is in the RAM of the controller
import json, os, statistics, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scan

def tips(ps, hi, lo):  # detect_tool_contact() of libinput 1.33.1
    n, tip = 0, False
    for p in ps:
        if tip and p <= lo: tip = False
        elif not tip and p >= hi: n, tip = n + 1, True
    return n

def pressure(ps):  # one value per change; steps of 7/8 are the fade of the firmware
    v = [p for i, p in enumerate(ps) if p and (not i or p != ps[i - 1]) and not (i and p == max(ps[i - 1] * 7 // 8, 1))]
    if len(set(filter(None, ps))) == 1: return '%d: constant' % v[0]
    if len(v) < 12: return 'too few values'
    step, spread = statistics.median(abs(b - a) for a, b in zip(v, v[1:])), statistics.pstdev(v)
    text = '%d to %d, median step %d' % (min(v), max(v), step)
    if step < 100: return text + ': REAL'
    m = statistics.fmean(v); memory = sum((x - m) * (y - m) for x, y in zip(v, v[1:])) / sum((x - m) ** 2 for x in v)
    return text + ', memory %.2f: ' % memory + ('REAL' if memory > 0.8 else 'RANDOM' if memory < 0.4 else 'not clear')

def values(name, task, records):  # the value in the pressure field of the report, for the images of fw-patch.py
    v = [struct.unpack('>H', r[3][5:7])[0] for r in records if r[3][0] == 1]
    if len(v) < 20: return ['  only %d reports' % len(v)]
    lines = ['  %d reports, value %d to %d, median %d, 0 in %d %%' % (len(v), min(v), max(v), statistics.median(v), 100 * v.count(0) // len(v))]
    if name == 'const': lines.append('  0x123 in %d %%' % (100 * v.count(0x123) // len(v)))
    if name == 'count': lines.append('  times back to 0: %d, longest row of rejected words: %d' % (sum(1 for x, y in zip(v, v[1:]) if x and not y), max(v)))
    if name == 'good': lines.append('  pressure %s' % pressure(v))
    if name[0] == 'w':
        low = 16 if name.endswith('hi') else 0; w = v[::2]  # a new word comes with every second report
        for b in range(8 if low else 16)[::-1]:
            lines.append('  bit %2d: 1 in %3d %%, changes in %3d %%' % (b + low, 100 * sum(x >> b & 1 for x in w) // len(w), 100 * sum((x ^ y) >> b & 1 for x, y in zip(w, w[1:])) // (len(w) - 1)))
    return lines

def report(out):
    ev = [[float(x) for x in l.split()] for l in open(out + '/events.txt') if l[0] != '#' and len(l.split()) == 10]
    logs = []
    if os.path.exists(out + '/pen_log.bin'):
        b = open(out + '/pen_log.bin', 'rb').read()
        logs = [(t / 1e9, mode, n, pen, probe) for t, mode, n, pen, probe in struct.iter_unpack('<qBB14s32s', b[:len(b) // 56 * 56])]
    info = json.load(open(out + '/info.json')); start, lines = {}, ['kernel ' + info['kernel']]
    for l in open(out + '/marks.jsonl'):
        m = json.loads(l)
        if m['what'] == 'error': lines.append('ERROR: ' + m['error'])
        if m['what'] == 'start': start[m['round'], m['task']] = m['t']
        if m['what'] != 'end' or (m['round'], m['task']) not in start: continue
        t0, t1 = start[m['round'], m['task']], m['t']
        if info.get('values'):
            lines += ['\n%s / %s' % (m['round'], m['task'])] + values(m['round'], m['task'], [r for r in logs if t0 <= r[0] <= t1]); continue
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
    if 'scan' in info['rounds']: lines += [''] + scan.report(out)
    else:
        seen = {r[4][:2].hex(' ') for r in logs if r[2] == 2}
        lines.append('\nfirmware version in the RAM of the controller (version, complement): %s' % (', '.join(sorted(seen)) or 'not read'))
    return '\n'.join(lines) + '\n'

if __name__ == '__main__': print(report(sys.argv[1]), end='')
