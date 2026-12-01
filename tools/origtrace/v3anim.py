"""V3: per step, the anim-name sequence (with durations in ms) of the actor and the target units, original vs port.

  python v3anim.py out/v3/o_fs1.jsonl out/v3/p_fs1.jsonl steps.json [step ...]
A unit is listed when its anim name changes during the step.  Busy window = from the first record of the step to the last
record in which a unit anim / hp changed or the phase is not 'player' (orig: ui != 0 or mode_raw != 1)."""
import json
import sys


def load(path):
    steps = {}
    for ln in open(path):
        try:
            d = json.loads(ln)
        except Exception:
            continue
        n = d.get('step')
        if n:
            steps.setdefault(n, []).append(d)
    return steps


def timeline(recs, slots):
    out = {}
    t0 = recs[0]['t']
    for s in slots:
        seq = []
        for r in recs:
            for u in r.get('units', []):
                if u['slot'] == s:
                    a = u.get('aname', '?')
                    if not seq or seq[-1][0] != a:
                        seq.append([a, r['t'] - t0, 0])
        for i in range(len(seq) - 1):
            seq[i][2] = seq[i + 1][1] - seq[i][1]
        out[s] = seq
    busy = [r['t'] for r in recs if r.get('phase') in ('act', 'enemy') or r.get('ui', 0) != 0 or r.get('mode_raw', 1) != 1]
    return out, (max(busy) - min(busy)) if busy else 0


def main():
    o, p = load(sys.argv[1]), load(sys.argv[2])
    steps = json.load(open(sys.argv[3]))
    want = [int(x) for x in sys.argv[4:]] or sorted(set(o) & set(p))
    for n in want:
        if n not in o or n not in p:
            continue
        st = steps[n - 1]
        slots = [st['actor'], st['tslot']]
        to, do = timeline(o[n], slots)
        tp, dp = timeline(p[n], slots)
        print('step %d %s  busy orig %d ms / port %d ms' % (n, st['name'], do, dp))
        for s in slots:
            f = lambda q: ' '.join('%s(%d)' % (a, d) for a, t, d in q)
            print('  slot %d orig: %s' % (s, f(to[s])))
            print('  slot %d port: %s' % (s, f(tp[s])))


if __name__ == '__main__':
    main()
