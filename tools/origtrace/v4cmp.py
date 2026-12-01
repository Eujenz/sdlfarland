"""V4: enemy AI over several turns, original vs port from the same save (party passes every turn: orig F10 + Alt+Y by v2run.py,
port FARLAND_TEST_PASS=1).  Per turn (state at the start of the player phase) it compares tile / facing of every slot >= 10 and
prints the matching share, the mismatching slots and the total.

  python v4cmp.py o.jsonl p.jsonl [maxturn]
Moves follow the board; hp / state follow RNG (not synced), so after the first differing attack the boards drift: the first turns
are the strict comparison, later ones are statistical."""
import json
import sys


def snaps(path):
    out = {}
    last_turn = None
    for ln in open(path, encoding='utf-8'):
        try:
            r = json.loads(ln)
        except Exception:
            continue
        if r.get('mode') != 'battle' or r.get('phase') != 'player' or not r.get('units'):
            continue
        t = r.get('turn')
        if t is None or t == last_turn:
            continue
        last_turn = t
        out.setdefault(t, {u['slot']: (u['x'], u['y'], u['f'], u['hp'], u['st']) for u in r['units']})
    return out


def main():
    o, p = snaps(sys.argv[1]), snaps(sys.argv[2])
    mt = int(sys.argv[3]) if len(sys.argv) > 3 else 99
    tot = same = 0
    for t in sorted(set(o) & set(p)):
        if t > mt:
            break
        a, b = o[t], p[t]
        slots = sorted(s for s in set(a) & set(b) if s >= 10)
        pos = [s for s in slots if a[s][:2] == b[s][:2]]
        full = [s for s in slots if a[s][:3] == b[s][:3]]
        bad = [(s, a[s][:3], b[s][:3]) for s in slots if a[s][:2] != b[s][:2]]
        miss = sorted(set(a) ^ set(b))
        tot += len(slots)
        same += len(pos)
        print('turn %d: %d enemy slots, tile same %d, tile+facing same %d, slot-set diff %s' % (t, len(slots), len(pos), len(full), miss[:8]))
        for x in bad[:6]:
            print('    slot %d orig %s port %s' % x)
    print('total tile match %d / %d' % (same, tot))


if __name__ == '__main__':
    main()
