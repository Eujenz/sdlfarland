"""V34: events of an `avi` run (video + audio + guest words) on ONE time base: guest ms from the buffer set (SET).

  python tools/origfarm/aviphases.py <results.json> [--media out/origdb/media] [--waves id=MAGICxx,...] [--only id]

The AVI is emulated time (video frame k = k / fps s).  The sync to the guest clock is the cast question popup (a small gray Windows dialog): the first frame with its
gray pixels = the guest mode word reading 0 (the poller's first row with mode 0), so  guest_rel_ms = (frame_time - t_popup_open) * 1000 + (g_open - g_fire).
Events (relative to SET): POPUP_CLOSE (the dialog's gray pixels gone), POSE (the next big picture change after it: the cast pose sheet's first frame), M3, onset of the
step's wave in the AVI audio, REL.  Caveat: `avi` disturbs the guest time of load-heavy steps (docs/archive/verify/v31-original-measurements.md); FS1 is mild."""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
sys.path.insert(0, os.path.join(HERE, '..'))
import numpy as np                     # noqa: E402
import v28avi as V                     # noqa: E402
from v28wav import load_wave           # noqa: E402
from v30wavstarts import starts        # noqa: E402
import fsroot                          # noqa: E402

GRAY = (192, 192, 192)


def gray_series(path, t1=30.0):
    """[(k, number of pure dialog-gray pixels, mean |diff to previous frame|)] per frame"""
    out, prev = [], None
    for k, a in V.frames_iter(path, 0.0, t1, 1):
        g = int(((a[:, :, 0] == GRAY[0]) & (a[:, :, 1] == GRAY[1]) & (a[:, :, 2] == GRAY[2])).sum())
        s = a[::4, ::4].astype(np.int16)
        d = float(np.abs(s - prev).mean()) if prev is not None else 0.0
        prev = s
        out.append((k, g, d))
    return out


def analyse(r, media, wavename, game):
    wr = r['wrows']
    g_open = next(g for g, v in wr if v['mode'] == 0)
    g_set = next(g for g, v in wr if v['buf'])
    g_rel = next(g for g, v in wr if g > g_set and not v['buf'])
    g_m3 = next((g for g, v in wr if g >= g_set and v['mode'] >= 2), None)
    g_q = next((g for g, v in wr if g > g_open and v['mode'] == 1), None)
    p = os.path.join(media, r['id'], 'r%d' % r['rep'], 'boot_000.avi')
    fps = V.fps_of(p)
    gs = gray_series(p)
    base = np.median([x[1] for x in gs[:5]])
    kopen = next(k for k, g, d in gs if g > base + 500 and k > 10)
    kclose = next(k for k, g, d in gs if k > kopen + 2 and g < base + 200)
    kpose = next((k for k, g, d in gs if k > kclose and d > 0.8), None)
    sync = lambda k: int(round((k - kopen) / fps * 1000)) + g_open - g_set
    ev = dict(rep=r['rep'], window=g_rel - g_set, Q_word=g_q - g_set, POPUP_OPEN=sync(kopen), POPUP_CLOSE=sync(kclose), POSE=sync(kpose) if kpose else None, SET=0,
              M3=g_m3 - g_set, REL=g_rel - g_set)
    if wavename:
        au, rate = V.audio(p)
        wv = load_wave(os.path.join(fsroot.base(), 'gamedata', 'FS2' if game == 2 else 'FS', 'WAVE', wavename + '.WAV'), rate)
        ts, _ = starts(au, rate, wv[:int(0.25 * rate)], 0.0, len(au) / rate, 0.4)
        ev['onsets'] = [sync(round(t * fps)) for t in ts]
    return ev


def main():
    res = json.load(open(sys.argv[1]))['results']
    media = sys.argv[sys.argv.index('--media') + 1] if '--media' in sys.argv else os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), '..', '..', 'origdb', 'media')
    waves = dict(x.split('=') for x in sys.argv[sys.argv.index('--waves') + 1].split(',')) if '--waves' in sys.argv else {}
    only = sys.argv[sys.argv.index('--only') + 1] if '--only' in sys.argv else None
    for r in res:
        if not r.get('ok') or not r.get('wrows') or (only and r['id'] != only):
            continue
        base = r['id'][:-1]
        try:
            ev = analyse(r, media, waves.get(base), 2 if base.startswith('fs2') else 1)
            print(r['id'], json.dumps(ev))
        except Exception as e:
            print(r['id'], r['rep'], 'FAILED', repr(e))


if __name__ == '__main__':
    main()
