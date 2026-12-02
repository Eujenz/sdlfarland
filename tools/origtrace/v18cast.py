"""V18: full-cast time (cast pose start -> turn handed back), original vs port, with the original's phase breakdown.

  python v18cast.py <orig prefix (o.jsonl + o.poll.jsonl + o.log)> <port trace (p.jsonl, steps renumbered)> <steps.json>

Per step (actor from the original's PLAN line):
  orig : t0 = first sampler record whose actor pose is not a STAND pose, t_end = first later record with phase `player` and ui 0;
         from the 250 Hz poll: effect window (spell wave buffer != 0), result state `rs` changes (the exe's result-phase state word), mode 7 span
         (battle mode word 7 = the result / EXP display), end gate release.
  port : same markers from the port trace (phase `act` ... `player`).
Prints seconds; `d` = port - orig."""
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


def span(recs, actor):
    t0 = t1 = None
    for r in recs:
        u = next((x for x in r['units'] if x['slot'] == actor), None)
        if u is None:
            continue
        an = str(u.get('aname', ''))
        if t0 is None and an and 'STAND' not in an and 'WALK' not in an:
            t0 = r['t']
        if t0 is not None and r.get('phase') == 'player' and r.get('ui') == 0 and r['t'] > t0 + 200:
            t1 = r['t']
            break
    return t0, t1


def main():
    opref, ptrace, steps_f = sys.argv[1:4]
    steps = json.load(open(steps_f))
    plans = {}
    for ln in open(opref + '.log'):
        m = re.match(r'PLAN (\d+) (.*)', ln)
        if m:
            plans[int(m.group(1))] = json.loads(m.group(2))
    orec = load(opref + '.jsonl')
    prec = load(ptrace)
    poll = {}
    for ln in open(opref + '.poll.jsonl'):
        r = json.loads(ln)
        poll.setdefault(r['step'], []).append(r)
    print('%-10s %7s %7s %7s | orig: %6s %6s %6s %6s %6s' % ('step', 'orig', 'port', 'd', 'effect', 'gate>rs2', 'rs2>m7', 'm7', 'end'))
    for n in sorted(plans):
        st = steps[n - 1]
        actor = plans[n]['actor']
        o0, _ = span(orec.get(n, []), actor)
        p0, p1 = span(prec.get(n, []), actor)
        o1 = None
        if poll.get(n):
            o1 = round(poll[n][-1]['t'] * 1000)   # the original's turn is over at the last change of (buffer, mode, result state) in the step
        if o0 is None or o1 is None:
            print(n, st['name'], 'orig incomplete')
            continue
        ot = (o1 - o0) / 1000.0
        pt = (p1 - p0) / 1000.0 if p0 is not None and p1 is not None else None
        # poll breakdown (poll t = seconds, same origin as the sampler's ms)
        pr = poll.get(n, [])
        t_buf0 = next((r['t'] for r in pr if r['buf']), None)
        t_buf1 = next((r['t'] for r in pr if t_buf0 is not None and not r['buf'] and r['t'] > t_buf0), None)
        t_rs2 = next((r['t'] for r in pr if t_buf1 is not None and r['t'] >= t_buf1 and r['rs'] == 2), None)
        t_m7 = next((r['t'] for r in pr if t_buf1 is not None and r['t'] >= t_buf1 and r['mode'] == 7), None)
        t_m7e = next((r['t'] for r in pr if t_m7 is not None and r['t'] > t_m7 and r['mode'] != 7), None)
        f = lambda a, b: '%6.2f' % (b - a) if a is not None and b is not None else '     -'
        print('%-10s %7.2f %7s %7s | %s %s %s %s %6.2f' % (
            '%d %s' % (n, st['name']), ot, '%7.2f' % pt if pt is not None else '-', '%7.2f' % (pt - ot) if pt is not None else '-',
            f(t_buf0, t_buf1), f(t_buf1, t_rs2), f(t_rs2, t_m7), f(t_m7, t_m7e), (o1 / 1000.0 - (t_m7e or o1 / 1000.0))))


if __name__ == '__main__':
    main()
