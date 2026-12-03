"""V30: every START of a game WAVE in the audio of a DOSBox AVI (also restarts that cut the previous play short).

  python v30wavstarts.py <avi> <WAVE name e.g. MAGIC04> <game dir FS|FS2> <t0> <t1> [--prefix 0.25] [--thr 0.5]

Normalised cross-correlation of the first `prefix` seconds of the wave against the mixer output; local maxima above the threshold (at least
0.15 s apart) are printed as start time (s of the capture), correlation and gain."""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v28avi as V  # noqa: E402
from v28wav import load_wave  # noqa: E402

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot  # noqa: E402


def starts(au, rate, wv, t0, t1, thr):
    x = au.astype(np.float32).mean(axis=1)
    a, b = int(t0 * rate), min(len(x), int(t1 * rate))
    seg = x[a:b]
    n = 1
    while n < len(seg) + len(wv):
        n *= 2
    c = np.fft.irfft(np.fft.rfft(seg, n) * np.conj(np.fft.rfft(wv, n)), n)[:len(seg) - len(wv) + 1]
    e = np.cumsum(np.concatenate([[0], seg ** 2]))
    loc = np.sqrt(np.maximum(e[len(wv):len(wv) + len(c)] - e[:len(c)], 1))
    r = c / (loc * np.sqrt((wv ** 2).sum()))
    out = []
    order = np.argsort(-r)
    for i in order:
        if r[i] < thr:
            break
        if all(abs(i - j) > 0.15 * rate for j, _, _ in out):
            out.append((int(i), float(r[i]), float(c[i] / (wv ** 2).sum())))
    return sorted((a + i) / rate for i, _, _ in out), {(a + i) / rate: (rr, g) for i, rr, g in out}


if __name__ == '__main__':
    avi, name, game, t0, t1 = sys.argv[1], sys.argv[2], sys.argv[3], float(sys.argv[4]), float(sys.argv[5])
    pre = float(sys.argv[sys.argv.index('--prefix') + 1]) if '--prefix' in sys.argv else 0.25
    thr = float(sys.argv[sys.argv.index('--thr') + 1]) if '--thr' in sys.argv else 0.5
    au, rate = V.audio(avi)
    wv = load_wave(os.path.join(fsroot.base(), 'gamedata', game, 'WAVE', name + '.WAV'), rate)
    ts, info = starts(au, rate, wv[:int(pre * rate)], t0, t1, thr)
    for t in ts:
        print('%s start %.3f s corr %.2f gain %.2f' % (name, t, *info[t]))
