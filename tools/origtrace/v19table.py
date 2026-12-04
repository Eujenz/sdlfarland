"""V19: effect window (spell wave buffer set -> released) per step, original (v18poll / v19poll .poll.jsonl) vs port (FXT STAGE lines of a real-time v13port run).

  python v19table.py <steps.json> <orig prefix> <port log> <only,list> [<label>]

orig window = first record with buf != 0 -> first later record with buf == 0 (the end gate, same definition as v18post.py); port window = BUFSET (V34: the port's stand-in for the original's wave-buffer set, STAGE 2 + the load pause + 50 ms; V28 - V33: STAGE 2, V28 before: STAGE 3) -> STAGE 4
(`FXT <ms> 0 STAGE n abs <ms>` lines, FARLAND_FXTRACE=1).  A spell whose steps carry no wave (buf stays 0) prints '-'.  Output: one line per step, in
seconds, with the difference port - orig."""
import json
import re
import sys


def orig_windows(prefix):
    poll = {}
    last = 0
    for ln in open(prefix + '.poll.jsonl'):
        r = json.loads(ln)
        if 'ents' in r:
            continue
        if r['step']:       # records written between two steps carry step 0: they belong to the step before
            last = r['step']
        poll.setdefault(last, []).append(r)
    out = {}
    for n, pr in poll.items():
        b0 = next((r['t'] for r in pr if r['buf']), None)
        rel = None
        if b0 is not None:
            rel = next((r['t'] for r in pr if r['t'] > b0 and not r['buf']), None)
        out[n] = (rel - b0) if rel is not None else None
    return out


def port_windows(plog, only):
    """STAGE lines of the actions between two steps; a step's SEQ lines (printed after its action) tell which step the last action belongs to"""
    out, cur, seen = {}, None, set()
    for ln in open(plog):
        m = re.match(r'FXT \d+ 0 BUFSET abs (\d+)', ln)       # V34: where the original sets its wave buffer (the DB window start)
        if m and cur is not None:
            cur.setdefault('B', int(m.group(1)))
            continue
        m = re.match(r'FXT \d+ 0 STAGE (\d+) abs (\d+)', ln)
        if m:
            st, t = int(m.group(1)), int(m.group(2))
            if st == 0 or cur is None:
                cur = {}
            cur.setdefault(st, t)
            continue
        m = re.match(r'SEQ (\d+) ', ln)
        if m and int(m.group(1)) not in seen:
            seen.add(int(m.group(1)))
            a = cur or {}
            out[int(m.group(1))] = (a[4] - a.get('B', a.get(2, a[3]))) / 1000.0 if 3 in a and 4 in a else None
            cur = None
    return out


def main():
    steps = json.load(open(sys.argv[1]))
    ow = {}
    for pf in sys.argv[2].split(','):
        ow.update(orig_windows(pf))
    only = sorted(int(x) for x in sys.argv[4].split(','))
    pw = port_windows(sys.argv[3], only) if sys.argv[3] != '-' else {}
    for n in only:
        o, p = ow.get(n), pw.get(n)
        d = (p - o) if o is not None and p is not None else None
        print('%3d %-12s orig %s port %s d %s' % (n, steps[n - 1]['name'], '%6.2f' % o if o is not None else '     -', '%6.2f' % p if p is not None else '     -', '%+6.2f' % d if d is not None else '     -'))


if __name__ == '__main__':
    main()
