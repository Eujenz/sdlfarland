"""V34: per-step event timeline of the ORIGINAL from run.py results that recorded `wav` (sound-only capture) and a watch word (wrows), guest ms.

  python tools/origfarm/origphases.py <results.json> [--media out/origdb/media] [--ph compare.json] [--json out.json]

Per run (all guest ms; the capture's t = 0 is the Ctrl+F6 press: guest clock read just before / after the key, the later one is used):
  Q    cast question closed = the last mode / ui word change to (mode 1, ui 0) before the buffer was set (items: ui 4 -> 0)
  SET  wave buffer set (= the window start of the reference DB)        M3  mode word 3 (the effect loop)
  W1   first onset of the step's wave in the capture, WL last onset, WE end of the last wave (WL + wave length, never past REL)
  REL  buffer released (= the window end)
Printed per step (median over the runs): Q->SET, SET->M3, SET->W1, W1->WL, WL->REL, WE->REL, SET->REL, and the same from the port timeline when
--ph gives a compare.py result file (port: S2 = STAGE 2, W1 / WL / WI = the wave stopped sounding, S4 = STAGE 4)."""
import json
import os
import statistics
import sys
import wave as wavemod

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'origtrace'))
sys.path.insert(0, os.path.join(HERE, '..'))
import numpy as np                         # noqa: E402
import fsroot                              # noqa: E402
from v28wav import load_wave               # noqa: E402
from v30wavstarts import starts            # noqa: E402
from wavstarts import read_wav             # noqa: E402


WAV_KEY_DELAY_MS = 22


def wave_len(game, name):
    w = wavemod.open(os.path.join(fsroot.base(), 'gamedata', 'FS2' if game == 2 else 'FS', 'WAVE', name + '.WAV'), 'rb')
    n = w.getnframes() / float(w.getframerate())
    w.close()
    return n


def run_events(r, media, name, game, thr=0.4):
    wr = r['wrows']
    g_set = next((g for g, v in wr if v['buf']), None)
    g_rel = next((g for g, v in wr if g_set and g > g_set and not v['buf']), None)
    if g_set is None or g_rel is None:
        return None
    g_m3 = next((g for g, v in wr if g >= g_set and v['mode'] >= 2), None)
    g_q = None
    prev = None
    for g, v in wr:
        if g >= g_set:
            break
        if (v['mode'], v['ui']) == (1, 0) and prev != (1, 0):
            g_q = g
        prev = (v['mode'], v['ui'])
    ev = dict(rep=r['rep'], Q=g_q, SET=g_set, M3=g_m3, REL=g_rel, window=g_rel - g_set)
    cap = os.path.join(media, r['id'], 'r%d' % r['rep'])
    if r.get('wav') and os.path.isdir(cap) and name:
        au, rate = read_wav(os.path.join(cap, r['wav'][0]))
        wv = load_wave(os.path.join(fsroot.base(), 'gamedata', 'FS2' if game == 2 else 'FS', 'WAVE', name + '.WAV'), rate)
        ts, info = starts(au, rate, wv[:int(0.25 * rate)], 0.0, len(au) / rate, thr)
        k0, k1 = r['wav_key_ms']
        ev['key_spread'] = (k1 - k0) & 0xffffffff
        # the capture starts WAV_KEY_DELAY_MS after the guest clock read BEFORE the key (calibrated against AVI runs whose video is synced to the guest words by the cast
        # question popup: FS1 c31 / c38 / c4 / c9, the c9 palette flash agrees to 2 ms; the later reading k1 (what wavstarts.py uses) is 162 ms after k0 and ~140 ms too late)
        ons = [int(round(t * 1000)) + k0 + WAV_KEY_DELAY_MS for t in ts]
        ev['onsets'] = ons
        if ons:
            ev['W1'], ev['WL'] = ons[0], ons[-1]
            ev['WE'] = min(ons[-1] + int(wave_len(game, name) * 1000), g_rel)
    return ev


def med(xs):
    xs = [x for x in xs if x is not None]
    return int(round(statistics.median(xs))) if xs else None


def main():
    res = json.load(open(sys.argv[1]))['results']
    media = sys.argv[sys.argv.index('--media') + 1] if '--media' in sys.argv else os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), '..', '..', 'origdb', 'media')
    ph = {}
    if '--ph' in sys.argv:
        for row in json.load(open(sys.argv[sys.argv.index('--ph') + 1])):
            ph[row['id']] = row['ph']
    by = {}
    for r in res:
        if r.get('ok') and r.get('wrows'):
            by.setdefault(r['id'], []).append(r)
    out = {}
    print('ms from SET (orig: the wave buffer set; port: BUFSET).  orig W1 / WL = first / last onset of the step wave in the capture, tail = last wave end -> release (waves cut by the release: -)')
    print('%-9s %2s | %6s %6s %5s %6s %2s | %6s %6s %5s %6s %2s | %5s %5s %5s %5s' % ('step', 'n', 'W1', 'WL', 'tail', 'REL', 'nW', 'W1', 'WL', 'tail', 'S4', 'nW', 'dW1', 'dWL', 'dtail', 'dREL'))
    for sid, rs in sorted(by.items()):
        base = sid[:-1] if sid.endswith('w') else sid
        p = ph.get(base)
        name = p['wave0'] if p else None
        game = 2 if base.startswith('fs2') else 1
        evs = [e for e in (run_events(r, media, name, game) for r in rs) if e]
        if not evs:
            print('%-10s no buffer window in any run' % sid)
            continue
        m = lambda k: med([e[k] for e in evs if e.get(k) is not None])
        d = lambda a, b: med([e[b] - e[a] for e in evs if e.get(a) is not None and e.get(b) is not None])
        tail = None
        ts_ = [e['REL'] - e['WE'] for e in evs if e.get('WE') is not None and e['WE'] < e['REL'] and e['REL'] - e['WE'] > 0]
        row = dict(id=sid, n=len(evs), Q_SET=d('Q', 'SET'), SET_M3=d('SET', 'M3'), W1=d('SET', 'W1'), WL=d('SET', 'WL'), tail=med(ts_) if len(ts_) * 2 > len(evs) else None, REL=d('SET', 'REL'),
                   nons=med([len(e.get('onsets', [])) for e in evs]), runs=evs)
        if p:
            row.update(P_W1=p['W1'], P_WL=p['WL'], P_tail=None if p['WI'] is None else p['S4'] - p['WI'], P_S4=p['S4'], P_n=p['nwaves'], P_Q=-p['Q'], P_POSE=p['POSE'], P_CLOCK=p['CLOCK'],
                       P_S3=p['S3'], P_WI=p['WI'], P_FX1=p['FX1'])
        out[sid] = row
        df = lambda a, b: None if row.get(a) is None or row.get(b) is None else row[b] - row[a]
        print('%-9s %2d | %6s %6s %5s %6s %2s | %6s %6s %5s %6s %2s | %5s %5s %5s %5s' % (sid[:-1] if sid.endswith('w') else sid, len(evs), row['W1'], row['WL'], row['tail'], row['REL'], row['nons'],
              row.get('P_W1'), row.get('P_WL'), row.get('P_tail'), row.get('P_S4'), row.get('P_n'), df('W1', 'P_W1'), df('WL', 'P_WL'), df('tail', 'P_tail'), df('REL', 'P_S4')))
    if '--json' in sys.argv:
        json.dump(out, open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1)


if __name__ == '__main__':
    main()
