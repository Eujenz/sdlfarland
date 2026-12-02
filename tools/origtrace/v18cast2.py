"""V18: cast pose span of the caster (first non-STAND pose to the first later STAND), original sampler vs port trace, and the time after it.

  python v18cast2.py <orig prefix> <port trace> <steps.json>"""
import json
import re
import sys


def load(fn):
    out = {}
    for ln in open(fn):
        try:
            d = json.loads(ln)
        except ValueError:
            continue
        s = d.get('step')
        if s:
            out.setdefault(s, []).append(d)
    return out


def poses(recs, actor):
    """list of (t, aname) changes of the actor's anim, plus the first `player` record after the last non-stand pose"""
    out = []
    last = None
    for r in recs:
        u = next((x for x in r['units'] if x['slot'] == actor), None)
        if u is None:
            continue
        a = u.get('aname')
        if a != last:
            out.append((r['t'], a))
            last = a
    return out


def main():
    opref, ptrace, steps_f = sys.argv[1:4]
    steps = json.load(open(steps_f))
    plans = {}
    for ln in open(opref + '.log'):
        m = re.match(r'PLAN (\d+) (.*)', ln)
        if m:
            plans[int(m.group(1))] = json.loads(m.group(2))
    orec, prec = load(opref + '.jsonl'), load(ptrace)
    poll = {}
    for ln in open(opref + '.poll.jsonl'):
        r = json.loads(ln)
        poll.setdefault(r['step'], []).append(r)
    for n in sorted(plans):
        a = plans[n]['actor']
        print('== step', n, steps[n - 1]['name'])
        for tag, recs in (('orig', orec.get(n, [])), ('port', prec.get(n, []))):
            ps = poses(recs, a)
            print(' ', tag, [(round((t - ps[0][0]) / 1000.0, 2), x) for t, x in ps][:8])
        if n in poll:
            pr = poll[n]
            t0 = pr[0]['t']
            print('  poll', [(round(r['t'] - t0, 2), 'buf' if r['buf'] else '-', r['mode'], r['rs']) for r in pr][:24])


if __name__ == '__main__':
    main()
