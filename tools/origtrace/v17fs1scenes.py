"""V17: FS1 scene lengths from a `v14scene.py --game 1 --chain` log (original).

  python v17fs1scenes.py out/v17/f1.jsonl
Per run of records with mode 8 (one STAFF_ROLL): host seconds first record -> mode leaves 8, the sub-scene timers (0x463604 = timeGetTime - 0x463608, the base is
taken right after the picture load by 0x443658), the load pause = host time from the first record to the first record whose base differs from the previous
scene's, and `len` = timeGetTime at the last record minus the first base = the length of the timeline the exe's own timers measure (load excluded)."""
import json
import sys


def main():
    recs = [json.loads(ln) for ln in open(sys.argv[1])]
    seg, segs = None, []
    for r in recs:
        if r['mode'] == 8:
            if seg is None:
                seg = dict(t0=r['t'], recs=[])
                segs.append(seg)
            seg['recs'].append(r)
        elif seg is not None:
            seg['t1'] = r['t']
            seg = None
    for s in segs:
        rs = s['recs']
        t1 = s.get('t1', rs[-1]['t'])
        bases = []
        for r in rs:
            if not bases or r['base'] != bases[-1][0]:
                bases.append((r['base'], r['t']))
        last = rs[-1]
        # bases[0] is the stale base of the previous scene; bases[1] is the base written right after this scene's picture load
        b1 = bases[1] if len(bases) > 1 else bases[0]
        load = b1[1] - s['t0']
        tl = ((last['base'] + last['el']) - b1[0]) & 0xFFFFFFFF
        print('host %8.3f s  load pause %6.3f s  timeline (first base -> last handler call) %7d ms  host after load %8.3f s  sub-bases %d' % (
            t1 - s['t0'], load, tl, t1 - s['t0'] - load, len(bases) - 1))
        prev, out = None, []
        for r in rs:
            if r['st'] != prev and r['base'] != bases[0][0]:
                out.append('%d@%d' % (r['st'], (r['base'] + r['el'] - b1[0]) & 0xFFFFFFFF))
                prev = r['st']
        print('      states(ms after first base):', ' '.join(out[:24]))


if __name__ == '__main__':
    main()
