"""V28: find a game WAVE in the audio of a DOSBox AVI (normalised cross-correlation against the mixer output).

  python v28wav.py <avi> <WAVE name e.g. MAGIC19> <game dir FS|FS2> <t0> <t1> [--scale s]   -> best offset(s) in s, correlation, and the length it is audible

The wave is resampled to the capture's 44.1 kHz.  Music (MIDI) is in the mix; the correlation peak is the wave's start.  The play level is
estimated by least squares (gain of the wave inside the mix)."""
import os
import sys
import wave

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v28avi as V  # noqa: E402

GAMEDATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', '..', '..', '..')


def load_wave(path, rate):
    w = wave.open(path)
    n, sw, ch, fr = w.getnframes(), w.getsampwidth(), w.getnchannels(), w.getframerate()
    raw = w.readframes(n)
    if sw == 1:
        x = (np.frombuffer(raw, np.uint8).astype(np.float32) - 128.0) * 256.0
    else:
        x = np.frombuffer(raw, np.int16).astype(np.float32)
    x = x.reshape(-1, ch).mean(axis=1)
    t = np.arange(int(len(x) * rate / fr)) * fr / rate
    return np.interp(t, np.arange(len(x)), x)


def find(au, rate, wv, t0, t1):
    x = au.astype(np.float32).mean(axis=1)
    a, b = int(t0 * rate), min(len(x), int(t1 * rate))
    seg = x[a:b]
    # FFT correlation
    n = 1
    while n < len(seg) + len(wv):
        n *= 2
    F = np.fft.rfft(seg, n)
    G = np.fft.rfft(wv, n)
    c = np.fft.irfft(F * np.conj(G), n)[:len(seg) - len(wv) + 1]
    # normalise by local energy
    e = np.cumsum(np.concatenate([[0], seg ** 2]))
    loc = np.sqrt(np.maximum(e[len(wv):len(wv) + len(c)] - e[:len(c)], 1))
    r = c / (loc * np.sqrt((wv ** 2).sum()))
    i = int(np.argmax(r))
    gain = c[i] / (wv ** 2).sum()
    return (a + i) / rate, float(r[i]), float(gain)


if __name__ == '__main__':
    avi, name, game, t0, t1 = sys.argv[1], sys.argv[2], sys.argv[3], float(sys.argv[4]), float(sys.argv[5])
    au, rate = V.audio(avi)
    base = os.environ.get('FS_BASE', 'C:/Users/LeeWei/Documents/Farland Saga')
    wv = load_wave(os.path.join(base, 'gamedata', game, 'WAVE', name + '.WAV'), rate)
    t, r, g = find(au, rate, wv, t0, t1)
    print('%s start %.3f s corr %.2f gain %.2f length %.3f' % (name, t, r, g, len(wv) / rate))
