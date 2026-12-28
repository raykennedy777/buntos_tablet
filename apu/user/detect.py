#!/usr/bin/env python3
"""The stock detector yxs_w320h320_rgb_sm.dla (YOLOX, 80 classes) with a known picture.
detect.py prepare PICTURE.jpg FILE    320x320 RGB, 8 bits, picture at the top left, the rest gray
detect.py show OUTPUT LABELS          what the model has found: class, score, box in the 320x320 picture"""
import math, struct, subprocess, sys

def prepare(picture, out):
    w, h = jpeg_size(picture)
    s = 320 / max(w, h)
    nw, nh = round(w * s) // 4 * 4, round(h * s) // 4 * 4   # GStreamer lines are multiples of 4 bytes
    raw = subprocess.run(['gst-launch-1.0', '-q', 'filesrc', 'location=' + picture, '!', 'jpegdec', '!', 'videoconvert', '!', 'videoscale', '!',
        f'video/x-raw,format=RGB,width={nw},height={nh},pixel-aspect-ratio=1/1', '!', 'filesink', 'location=/dev/stdout'], stdout=subprocess.PIPE, check=True).stdout
    assert len(raw) == nw * nh * 3, (len(raw), nw, nh)
    rows = [raw[y * nw * 3:(y + 1) * nw * 3] + b'\x72' * ((320 - nw) * 3) for y in range(nh)]
    open(out, 'wb').write(b''.join(rows) + b'\x72' * ((320 - nh) * 960))
    print(f'{w}x{h} -> {nw}x{nh} in 320x320')

def jpeg_size(p):
    d = open(p, 'rb').read(); i = 2
    while d[i] == 0xff:
        if d[i + 1] in (0xc0, 0xc1, 0xc2):
            return struct.unpack('>HH', d[i + 5:i + 9])[::-1]
        i += 2 + struct.unpack('>H', d[i + 2:i + 4])[0]
    sys.exit('no size in the picture')

def show(out, labels, scale=0.03386146202683449, zero=115):
    d = open(out, 'rb').read(); names = open(labels).read().split('\n'); found = []; i = 0
    assert len(d) == 2100 * 85
    raw = [(v - zero) * scale for v in range(256)]
    sig = (lambda x: x) if max(d) and raw[max(d)] <= 1.01 and raw[min(d)] >= -0.01 else (lambda x: 1 / (1 + math.exp(-x)))
    for step in (8, 16, 32):
        for y in range(320 // step):
            for x in range(320 // step):
                r = d[i * 85:i * 85 + 85]; i += 1
                c = max(range(80), key=lambda k: r[5 + k])
                score = sig(raw[r[4]]) * sig(raw[r[5 + c]])
                if score > 0.3:
                    cx, cy = (raw[r[0]] + x) * step, (raw[r[1]] + y) * step
                    w, h = math.exp(raw[r[2]]) * step, math.exp(raw[r[3]]) * step
                    found.append((score, c, cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2))
    found.sort(reverse=True); kept = []
    def iou(a, b):
        w, h = min(a[4], b[4]) - max(a[2], b[2]), min(a[5], b[5]) - max(a[3], b[3])
        return max(w, 0) * max(h, 0) / ((a[4] - a[2]) * (a[5] - a[3]) + (b[4] - b[2]) * (b[5] - b[3]) - max(w, 0) * max(h, 0))
    for f in found:
        if all(f[1] != k[1] or iou(f, k) < 0.5 for k in kept):
            kept.append(f)
    for s, c, *b in kept:
        print(f'{names[c]:12} {s:.2f}  ' + ' '.join(f'{v:.0f}' for v in b))
    print(len(kept), 'objects')

if len(sys.argv) == 4 and sys.argv[1] in ('prepare', 'show'):
    globals()[sys.argv[1]](*sys.argv[2:])
else:
    sys.exit(__doc__)
