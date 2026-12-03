"""Starts of game WAVEs in a DOSBox sound-only capture (Ctrl+F6), converted to guest ms with the key-press time that run.py recorded.

  python tools/origfarm/wavstarts.py <results.json> --media out/origdb/media/<id> --wave MAGIC22 --game FS2 [--thr 0.4] [--rep N]

For every run: [(guest ms from the effect window start, correlation, gain)].  The capture's t = 0 is the key press (guest clock read just before and after
the key: both printed; the later one is used)."""
import json
import os
import sys
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
sys.path.insert(0, os.path.join(HERE, '..'))
from v28wav import load_wave      # noqa: E402
from v30wavstarts import starts   # noqa: E402
import fsroot                     # noqa: E402


def read_wav(path):
    w = wave.open(path, 'rb')
    n, ch, rate = w.getnframes(), w.getnchannels(), w.getframerate()
    a = np.frombuffer(w.readframes(n), dtype=np.int16).reshape(-1, ch)
    w.close()
    return a, rate


def main():
    res = json.load(open(sys.argv[1]))['results']
    media = sys.argv[sys.argv.index('--media') + 1]
    name = sys.argv[sys.argv.index('--wave') + 1]
    game = sys.argv[sys.argv.index('--game') + 1]
    thr = float(sys.argv[sys.argv.index('--thr') + 1]) if '--thr' in sys.argv else 0.4
    only = int(sys.argv[sys.argv.index('--rep') + 1]) if '--rep' in sys.argv else None
    for r in res:
        if not r.get('ok') or not r.get('wav') or (only is not None and r['rep'] != only):
            continue
        au, rate = read_wav(os.path.join(media, 'r%d' % r['rep'], r['wav'][0]))
        wv = load_wave(os.path.join(fsroot.base(), 'gamedata', game, 'WAVE', name + '.WAV'), rate)
        ts, info = starts(au, rate, wv[:int(0.25 * rate)], 0.0, len(au) / rate, thr)
        g_key = r['wav_key_ms'][1]
        g_set = next(g for g, v in r['wrows'] if v['buf'])
        g_rel = next(g for g, v in r['wrows'] if g > g_set and not v['buf'])
        g_q = next((g for g, v in r['wrows'] if v['mode'] == 1 and g > r['wrows'][0][0] + 200), None)
        print('run %d: window %d ms, capture %.2f s' % (r['rep'], g_rel - g_set, len(au) / rate))
        for t in ts:
            print('   %s start at guest %+d ms from the window start (corr %.2f gain %.2f)' % (name, int(t * 1000) + g_key - g_set, *info[t]))


if __name__ == '__main__':
    main()
