"""V35: effect-clock start of every measured step from the watch words of a results file (guest ms from the wave-buffer set).

  python tools/origfarm/clockphases.py <results.json> [<compare.json with ph>]

FS1: the first change of the effect-clock word 0x45d4cc after the buffer set (V34: the clock word is written when the effect clock starts).
FS2: the effect loop's last-pattern word 0x470108 turns -1 (35 - 52 ms, mean 42, before the clock measured from entry delays: V35 s71 - s77); clock = that + 42.
Prints the median over the runs next to the port's CLOCK (and the windows when a compare.py result file is given)."""
import json
import statistics
import sys


def clocks(r):
    wr = r.get('wrows') or []
    g0 = next((g for g, v in wr if v.get('buf')), None)
    if g0 is None:
        return None
    if 'clk' in wr[0][1]:
        c0 = wr[0][1]['clk']
        t = next((g - g0 for g, v in wr if g >= g0 and v['clk'] != c0), None)
        pat = next((g - g0 for g, v in wr if g >= g0 and v.get('cnt') == 0xffffffff), None)
        return t, pat
    pat = next((g - g0 for g, v in wr if g >= g0 and v.get('sq') == 0xffffffff), None)
    return (pat + 42 if pat is not None else None), pat


def main():
    res = json.load(open(sys.argv[1]))['results']
    ph = {r['id']: r for r in json.load(open(sys.argv[2]))} if len(sys.argv) > 2 else {}
    by = {}
    for r in res:
        if r.get('ok') and r.get('window_ms') is not None:
            by.setdefault(r['id'], []).append(r)
    out = {}
    for sid, rs in sorted(by.items()):
        cs = [clocks(r) for r in rs]
        t = [c[0] for c in cs if c and c[0] is not None]
        w = statistics.median([r['window_ms'] for r in rs])
        oc = int(statistics.median(t)) if t else None
        p = ph.get(sid)
        out[sid] = dict(orig_clock=oc, orig_window=w, port_clock=p['ph']['CLOCK'] if p and p.get('ph') else None, port=None if not p else p['port'])
        print('%-10s window %6d clock %s  | port clock %s window %s' % (sid, w, oc, out[sid]['port_clock'], None if not p or p['port'] is None else round(p['port'] * 1000)))
    json.dump(out, open('out/origfarm/results/clockphases.json', 'w'), indent=1)


if __name__ == '__main__':
    main()
