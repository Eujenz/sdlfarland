"""FS1 spell 9 (PHOENIX) timing from a run.py result that recorded the palette words (watch e20 / e60 / e90 / ed0), the guest clock and an AVI.

  python tools/origfarm/phoenix_timing.py <results.json> [--media out/origdb/media/<id>]

Per run, in GUEST ms from the effect window start (wave buffer set): when the palette halves green / blue, goes white, the held lift, the second
lift and the one-step restore (all from memory, no AVI time involved), and from the AVI (frame k = k / fps s) the flash frame, the decay length
to the hold colour and the end peak / decay, with the AVI-vs-guest offset taken at the white flash and checked at the second lift (drift)."""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import avibright  # noqa: E402


def palette_events(wr):
    """[(guest ms, label)] from the e20 word: normal 0x01010101 -> halved -> white 0x01ffffff -> lifted -> second lift -> restore"""
    ev = []
    last = None
    for g, v in wr:
        w = v['e20']
        if w != last:
            ev.append((g, w))
        last = w
    return ev


def analyse(r, media):
    """one run -> dict of the numbers (guest ms from the first palette change S unless noted)"""
    wr = r['wrows']
    g_set = next(g for g, v in wr if v['buf'])
    g_rel = next(g for g, v in wr if g > g_set and not v['buf'])
    ev = palette_events(wr)
    # normal 0x01010101 -> halved (S) -> lifted (+15 ms) -> [second lift] -> normal again (E)
    g_s = next(g for g, w in ev if g > g_set and w != 0x01010101)
    g_l = next(g for g, w in ev if g > g_s and (w & 0xff) >= 0x40 and w != 0x01010101)
    g_e = next(g for g, w in ev if g > g_l and w == 0x01010101)
    out = dict(rep=r['rep'], window=g_rel - g_set, S=g_s - g_set, lift=g_l - g_s, hold=g_e - g_l, tail=g_rel - g_e, E=g_e - g_set)
    avi = os.path.join(media, 'r%d' % r['rep'], 'boot_000.avi') if media else None
    if avi and os.path.exists(avi):
        fps, tr = avibright.trace(avi)
        L = [x[5] for x in tr]
        kf = next(i for i in range(1, len(L)) if L[i] - L[i - 1] > 40)                 # first jump to the flash
        kw = max(range(kf, kf + 3), key=lambda i: L[i])                                # the white frame
        hold = sum(L[kf + 50:kf + 60]) / 10.0
        kd = next(i for i in range(kw, len(L)) if L[i] <= hold + 3)                    # decay reached the hold colour
        ke = max(range(kf + 55, kf + 130), key=lambda i: tr[i][2] - tr[i - 12][2])    # end lift: the red rise
        r0 = sum(x[2] for x in tr[2:10]) / 8.0                                         # red before the effect (normal)
        kn = next(i for i in range(ke + 5, len(tr)) if tr[i][2] <= tr[-1][2] + 0.6 and tr[i][2] <= r0 + 0.6 or i == len(tr) - 1)
        ms = lambda a, b: round((tr[b][1] - tr[a][1]) * 1000.0)
        out.update(avi_flash_frame=kf, avi_white=ms(kf, kw), avi_flash_to_hold=ms(kf, kd), avi_flash_to_end=ms(kf, ke), avi_end_to_normal=ms(ke, kn),
                   flash_L=[round(L[kf]), round(L[kw])], hold_L=round(hold))
    return out


def main():
    res = json.load(open(sys.argv[1]))['results']
    media = sys.argv[sys.argv.index('--media') + 1] if '--media' in sys.argv else None
    for r in res:
        if not r.get('ok'):
            print(r['id'], r['rep'], 'FAILED', r.get('error'))
            continue
        print(json.dumps(analyse(r, media)))


if __name__ == '__main__':
    main()
