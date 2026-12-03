"""V28: read a DOSBox AVI capture (ZMBV video 70.01 fps + 44.1 kHz stereo PCM audio) made by v28rec.py.

  python v28avi.py <file.avi> summary                       duration, per-second picture activity
  python v28avi.py <file.avi> sheet <t0> <t1> <step_s> <out.png> [cols]   contact sheet (frames at 1/4 size) of [t0, t1]
  python v28avi.py <file.avi> frames <t0> <t1> <outdir> [every]           full-size PNGs of [t0, t1] (every n-th frame)
  python v28avi.py <file.avi> activity <t0> <t1> [bin_s]                  mean |frame - previous frame| per bin

Frame k is at k / fps seconds of the capture.  Frames are streamed (one AVI of 100 s is 6 GB decoded): `frames_iter(path, t0, t1, scale)`
yields (k, rgb uint8 array); `audio(path)` returns (int16 [n, 2], rate)."""
import os
import sys

import av
import numpy as np


def frames_iter(path, t0=0.0, t1=1e9, scale=1):
    c = av.open(path)
    vs = c.streams.video[0]
    fps = float(vs.average_rate)
    k0 = int(t0 * fps)
    k1 = int(t1 * fps)
    k = 0
    for pkt in c.demux(vs):
        if pkt.size == 0:
            continue
        for f in pkt.decode():
            if k >= k0:
                a = f.to_ndarray(format='rgb24')
                yield k, (a[::scale, ::scale] if scale > 1 else a)
            k += 1
            if k > k1:
                c.close()
                return
    c.close()


def fps_of(path):
    c = av.open(path)
    r = float(c.streams.video[0].average_rate)
    c.close()
    return r


def audio(path):
    c = av.open(path)
    a = c.streams.audio[0]
    pcm = []
    rate = 44100
    for pkt in c.demux(a):
        if pkt.size == 0:
            continue
        for f in pkt.decode():
            x = f.to_ndarray()
            rate = f.sample_rate
            pcm.append(x.reshape(-1, 2))
    c.close()
    return (np.concatenate(pcm) if pcm else np.zeros((0, 2), np.int16)), rate


def activity(path, t0, t1, scale=4):
    """mean absolute difference to the previous frame, per frame index (list of (k, value))"""
    out = []
    prev = None
    for k, a in frames_iter(path, t0, t1, scale):
        g = a.astype(np.int16)
        if prev is not None:
            out.append((k, float(np.abs(g - prev).mean())))
        prev = g
    return out


def main():
    p, cmd = sys.argv[1], sys.argv[2]
    fps = fps_of(p)
    if cmd == 'summary':
        act = activity(p, 0, 1e9, 8)
        n = act[-1][0] + 1 if act else 0
        print('frames %d fps %.2f dur %.2f s' % (n, fps, n / fps))
        sec = {}
        for k, v in act:
            sec.setdefault(int(k / fps), []).append(v)
        print(' '.join('%d:%.2f' % (s, sum(v) / len(v)) for s, v in sorted(sec.items())))
    elif cmd == 'activity':
        t0, t1 = float(sys.argv[3]), float(sys.argv[4])
        b = float(sys.argv[5]) if len(sys.argv) > 5 else 0.1
        bins = {}
        for k, v in activity(p, t0, t1, 4):
            bins.setdefault(int(k / fps / b), []).append(v)
        for i, v in sorted(bins.items()):
            print('%.2f %.2f' % (i * b, sum(v) / len(v)))
    elif cmd == 'sheet':
        from PIL import Image, ImageDraw
        t0, t1, st, out = float(sys.argv[3]), float(sys.argv[4]), float(sys.argv[5]), sys.argv[6]
        cols = int(sys.argv[7]) if len(sys.argv) > 7 else 4
        want = [int((t0 + i * st) * fps) for i in range(int((t1 - t0) / st) + 1)]
        got = {}
        for k, a in frames_iter(p, t0, t1 + 0.1, 2):
            if k in want:
                got[k] = a
        w, h = 320, 240
        rows = (len(want) + cols - 1) // cols
        im = Image.new('RGB', (cols * w, rows * h))
        for i, k in enumerate(want):
            if k not in got:
                continue
            f = Image.fromarray(got[k]).resize((w, h))
            ImageDraw.Draw(f).text((4, 4), '%.2fs' % (k / fps), fill=(255, 255, 0))
            im.paste(f, ((i % cols) * w, (i // cols) * h))
        im.save(out)
    elif cmd == 'frames':
        from PIL import Image
        t0, t1, out = float(sys.argv[3]), float(sys.argv[4]), sys.argv[5]
        every = int(sys.argv[6]) if len(sys.argv) > 6 else 1
        os.makedirs(out, exist_ok=True)
        for k, a in frames_iter(p, t0, t1, 1):
            if (k % every) == 0:
                Image.fromarray(a).save(os.path.join(out, 'f%05d.png' % k))


if __name__ == '__main__':
    main()


def changes(path, t0, t1, thr=8, scale=1):
    """[(t seconds, changed pixels)] of every frame that differs from the previous one"""
    fps = fps_of(path)
    prev = None
    out = []
    for k, a in frames_iter(path, t0, t1, scale):
        g = a.astype(np.int16)
        if prev is not None:
            n = int((np.abs(g - prev).max(axis=2) > thr).sum())
            if n:
                out.append((k / fps, n))
        prev = g
    return out
